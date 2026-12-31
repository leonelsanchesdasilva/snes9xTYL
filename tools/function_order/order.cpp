// Searches for a function order that causes few instruction cache misses.
//
// It replays the traces of sim.cpp through a model of the cache (16 KB, 2-way,
// 64 byte lines) and moves functions around at random as long as that helps.

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

typedef uint32_t	u32;
typedef uint64_t	u64;

struct Function
{
	std::string	name;
	u32			address, size;
	u64			events;
	bool		movable;
};

static std::vector<Function>		functions;
static std::map<std::string, int>	numbers;
static std::vector<u32>				events;		// function << 12 | 16 byte block

[[noreturn]] static void fail (const std::string &message)
{
	fprintf(stderr, "order: %s\n", message.c_str());
	exit(1);
}

static FILE *openFile (const char *path, const char *mode)
{
	FILE	*file = fopen(path, mode);
	if (!file)
		fail(std::string("can't open ") + path);
	return file;
}

static void readExactly (void *data, size_t size, FILE *file, const char *path)
{
	if (size && fread(data, size, 1, file) != 1)
		fail(std::string("incomplete trace ") + path);
}

static std::vector<std::string> readNames (const char *path)
{
	std::vector<std::string>	names;
	char						name[1000];
	FILE						*file = openFile(path, "r");
	while (fscanf(file, "%999s", name) == 1)
		names.push_back(name);
	fclose(file);
	return names;
}

// The SA-1 core has functions with the same names as the main CPU core, so its
// functions are called sa1cpu:name. The symbols only tell that for local ones.
static std::string fullName (const std::string &name, const std::set<std::string> &movable)
{
	return !movable.count(name) && movable.count("sa1cpu:" + name) ? "sa1cpu:" + name : name;
}

static void readTrace (const char *path, const std::set<std::string> &movable)
{
	FILE	*file = openFile(path, "rb");
	u32		count;
	readExactly(&count, 4, file, path);

	std::vector<Function>	local(count);
	std::vector<int>		number(count);
	for (u32 i = 0; i < count; i++)
	{
		char	text[121] = "";
		readExactly(text, 120, file, path);
		std::string	name = fullName(text, movable);
		readExactly(&local[i].address, 4, file, path);
		readExactly(&local[i].size, 4, file, path);
		auto	entry = numbers.insert(std::make_pair(name, (int) functions.size()));
		if (entry.second)
			functions.push_back({name, local[i].address, local[i].size, 0, movable.count(name) > 0});
		number[i] = entry.first->second;
	}

	readExactly(&count, 4, file, path);
	size_t	start = events.size();
	events.resize(start + count);
	readExactly(events.data() + start, (size_t) count * 4, file, path);
	fclose(file);

	for (size_t i = start; i < events.size(); i++)
	{
		// Of several functions with the same name, the one that runs counts
		u32			from = events[i] >> 12;
		Function	&function = functions[number[from]];
		function.address = local[from].address;
		function.size = local[from].size;
		function.events++;
		events[i] = (u32) number[from] << 12 | (events[i] & 4095);
	}
}

// Takes the addresses and sizes of the real build: lines of "address size name",
// sorted by address
static void readSizes (const char *path, const std::set<std::string> &movable)
{
	std::set<std::string>	seen;
	char					text[1000];
	u32						address, size;
	u64						total = 0, different = 0;
	FILE					*file = openFile(path, "r");
	while (fscanf(file, "%x %x %999s", &address, &size, text) == 3)
	{
		std::string	name = fullName(text, movable);
		auto	entry = numbers.find(name);
		if (entry == numbers.end() || !seen.insert(name).second)
			continue;
		Function	&function = functions[entry->second];
		if (function.size != size)
			different += function.events;
		function.address = address;
		function.size = size;
	}
	fclose(file);
	for (const Function &function : functions)
		total += function.events;
	fprintf(stderr, "functions with another size in the real build: %.1f%% of the trace\n", 100.0 * different / total);
}

static long countMisses (const std::vector<u32> &address)
{
	u32		tag[128][2];
	uint8_t	oldest[128] = {0};
	long	misses = 0;
	memset(tag, 0xff, sizeof(tag));
	for (u32 event : events)
	{
		u32	line = (address[event >> 12] + ((event & 4095) << 4)) >> 6, set = line & 127;
		if (tag[set][0] == line)
			oldest[set] = 1;
		else if (tag[set][1] == line)
			oldest[set] = 0;
		else
		{
			int	way = oldest[set];
			tag[set][way] = line;
			oldest[set] = way ^ 1;
			misses++;
		}
	}
	return misses;
}

// Functions are aligned to 16 bytes, see the makefile
static void place (const std::vector<int> &order, std::vector<u32> &address)
{
	u32	position = 0;
	for (int i : order)
	{
		address[i] = position;
		position += (functions[i].size + 15) & ~15;
	}
}

struct Random
{
	u64	state;
	u32 operator() (u32 limit)
	{
		state = state * 6364136223846793005ull + 1442695040888963407ull;
		return (u32) (state >> 33) % limit;
	}
};

static void change (std::vector<int> &order, Random &random, double totalEvents)
{
	u32	count = order.size(), from;

	// Mostly pick functions that run a lot
	do
		from = random(count);
	while (random(100) > 5 + 20000 * functions[order[from]].events / totalEvents);

	if (random(3) == 0)
	{
		std::swap(order[from], order[random(count)]);
		return;
	}

	// Move one function, or a few that are next to each other
	u32	length = random(3) == 0 ? 1 + random(5) : 1;
	length = std::min(length, count - from);
	std::vector<int>	moved(order.begin() + from, order.begin() + from + length);
	order.erase(order.begin() + from, order.begin() + from + length);
	order.insert(order.begin() + random(order.size() + 1), moved.begin(), moved.end());
}

int main (int argc, char **argv)
{
	if (argc < 7)
		fail("usage: order seconds threads movable.txt sizes.txt initial_order.txt trace...");

	int							seconds = atoi(argv[1]), threadCount = std::max(1, atoi(argv[2]));
	std::vector<std::string>	movableNames = readNames(argv[3]);
	std::set<std::string>		movable(movableNames.begin(), movableNames.end());
	for (int i = 6; i < argc; i++)
		readTrace(argv[i], movable);
	if (events.empty())
		fail("the traces are empty");
	readSizes(argv[4], movable);

	// Start with the current order, then add functions that are new in the traces
	std::vector<int>	best;
	std::set<int>		used;
	for (const std::string &name : readNames(argv[5]))
	{
		auto	entry = numbers.find(name);
		if (entry != numbers.end() && functions[entry->second].events && functions[entry->second].movable && used.insert(entry->second).second)
			best.push_back(entry->second);
	}
	size_t	known = best.size();
	for (size_t i = 0; i < functions.size(); i++)
		if (functions[i].events && functions[i].movable && !used.count(i))
			best.push_back(i);
	if (best.empty())
		fail("no functions to move");
	auto	density = [](int i) { return (double) functions[i].events / functions[i].size; };
	std::sort(best.begin() + known, best.end(), [&](int a, int b) { return density(a) > density(b); });

	std::vector<u32>	fixed;
	double				totalEvents = 0;
	for (const Function &function : functions)
		fixed.push_back(function.address);
	for (int i : best)
		totalEvents += functions[i].events;

	std::vector<u32>	address = fixed;
	place(best, address);
	long				bestMisses = countMisses(address);
	fprintf(stderr, "%zu functions, %zu of them new, %zu events, %ld misses\n", best.size(), best.size() - known, events.size(), bestMisses);

	std::mutex					mutex;
	std::vector<std::thread>	threads;
	const time_t				end = time(NULL) + seconds;
	const std::vector<int>		initial = best;
	const long					initialMisses = bestMisses;
	for (int t = 0; t < threadCount; t++)
		threads.emplace_back([&, t]
		{
			Random				random = {(u64) t * 7919 + 1 + (u64) end * 31};
			std::vector<int>	order = initial;
			std::vector<u32>	place_ = fixed;
			long				misses = initialMisses;
			for (int round = 1; time(NULL) < end; round++)
			{
				std::vector<int>	candidate = order;
				change(candidate, random, totalEvents);
				place(candidate, place_);
				long	result = countMisses(place_);
				if (result <= misses)
				{
					order = candidate;
					misses = result;
				}
				if (round % 60 == 0)
				{
					// Share good results, and give up on much worse ones
					std::lock_guard<std::mutex>	lock(mutex);
					if (misses < bestMisses)
					{
						bestMisses = misses;
						best = order;
					}
					else if (bestMisses < misses * 0.97)
					{
						misses = bestMisses;
						order = best;
					}
				}
			}
			std::lock_guard<std::mutex>	lock(mutex);
			if (misses < bestMisses)
			{
				bestMisses = misses;
				best = order;
			}
		});
	for (std::thread &thread : threads)
		thread.join();

	fprintf(stderr, "%ld misses after %d seconds\n", bestMisses, seconds);
	for (int i : best)
		puts(functions[i].name.c_str());
}
