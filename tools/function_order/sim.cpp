// Runs a static ELF file of the PSP's CPU and counts cycles and cache misses.
//
// It knows the integer and FPU instructions the compiler generates, the 16 KB
// 2-way caches with 64 byte lines, and simple costs for stalls. There is no VFPU,
// no OS (only the system calls of harness.S) and no graphics hardware.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>
#include <elf.h>
#include <fcntl.h>
#include <unistd.h>

typedef uint8_t		u8;
typedef uint16_t	u16;
typedef uint32_t	u32;
typedef uint64_t	u64;
typedef int8_t		s8;
typedef int16_t		s16;
typedef int32_t		s32;
typedef int64_t		s64;

// Costs in cycles, on top of one per instruction. Those up to COST_MULTIPLY were
// measured on a PSP. STALL_LOAD and STALL_STORE are for the instruction right after:
// one less for the next one. For stores, that second part is a guess.
enum
{
	COST_MISS           = 51,
	COST_WRITE_BACK     = 55,
	COST_UNCACHED_READ  = 39,
	COST_UNCACHED_WRITE = 9,
	COST_JUMP           = 1,
	COST_BRANCH         = 2,
	COST_JUMP_REGISTER  = 2,
	STALL_LOAD          = 2,	// using the value
	STALL_STORE         = 2,	// using the memory
	COST_MULTIPLY       = 5,	// until the result can be read
	COST_DIVIDE         = 35,
	COST_FLOAT_DIVIDE   = 28,
	COST_LIST_ENQUEUE   = 300,
	COST_LIST_CALL      = 150
};

enum
{
	RAM_START   = 0x08000000, RAM_SIZE   = 0x04000000,
	VRAM_START  = 0x04000000, VRAM_SIZE  = 0x00200000,
	SCRATCH_START = 0x00010000, SCRATCH_SIZE = 0x4000,
	STACK_TOP   = 0x0bfff000,
	ARGV        = 0x0bfff040,
	ARGV_TEXT   = 0x0bfff100,
	HEAP_END    = 0x0bf00000
};

struct Function
{
	u32			start, end;
	std::string	name;
	bool		skipped;	// runs on the Media Engine in the real build
	u64			instructions, icacheMisses, dcacheMisses, cycles;
};

struct Cache
{
	u32		tag[128][2];
	u8		oldest[128];
	bool	dirty[128][2];

	Cache ()
	{
		memset(this, 0, sizeof(*this));
		memset(tag, 0xff, sizeof(tag));
	}

	// Returns true on a hit. "way" is where the line is, or where it has to go.
	bool find (u32 line, int &way)
	{
		u32	set = line & 127;
		way = tag[set][0] == line ? 0 : tag[set][1] == line ? 1 : -1;
		bool	hit = way >= 0;
		if (!hit)
		{
			way = oldest[set];
			tag[set][way] = line;
		}
		oldest[set] = way ^ 1;
		return hit;
	}
};

static u8		*ram, *vram, scratch[SCRATCH_SIZE];
static u32		r[32], hi, lo, pc;
static union { u32 u[32]; float f[32]; } fpu;
static bool		fpuCondition;
static Cache	icache, dcache;

static std::vector<Function>	functions;
static std::vector<int>			functionAt;		// for every instruction
static u32						textStart = ~0u, textEnd;
static u32						constructorsStart, constructorsEnd, heap;
static int						argCount;

static bool			counting;
static Function		*current;
static u64			instructions, icacheMisses, dcacheMisses, uncached, cycles, frameStart;
static std::vector<u64>	frames;

static const char		*traceFile;
static int				traceEvery = 1, tracedFrames;
static bool				tracing;
static std::vector<u32>	trace;

static int							showFunctions, showDataMisses;
static std::unordered_map<u64, u32>	dataMisses;		// function and line -> count

[[noreturn]] static void die (const char *what, u32 value)
{
	u32	index = (pc - textStart) / 4;
	fflush(stdout);
	fprintf(stderr, "simulator: %s %08x at %08x (%s), ra %08x\n", what, value, pc,
			index < functionAt.size() ? functions[functionAt[index]].name.c_str() : "?", r[31]);
	exit(9);
}

static inline u8 *mapAddress (u32 address)
{
	u32	physical = address & 0x1fffffff;
	if (physical - RAM_START < RAM_SIZE)
		return ram + (physical - RAM_START);
	if (physical - VRAM_START < VRAM_SIZE)
		return vram + (physical - VRAM_START);
	if (physical - SCRATCH_START < SCRATCH_SIZE)
		return scratch + (physical - SCRATCH_START);
	return NULL;
}

static inline void spend (int count)
{
	cycles += count;
	current->cycles += count;
}

static inline void countData (u32 address, bool write)
{
	if (!counting)
		return;

	if (address & 0x40000000)
	{
		uncached++;
		spend(write ? COST_UNCACHED_WRITE : COST_UNCACHED_READ);
		return;
	}

	u32	line = address >> 6, set = line & 127;
	int	way;
	if (!dcache.find(line, way))
	{
		spend(COST_MISS + (dcache.dirty[set][way] ? COST_WRITE_BACK : 0));
		dcache.dirty[set][way] = false;
		dcacheMisses++;
		current->dcacheMisses++;
		if (showDataMisses)
			dataMisses[(u64) (current - &functions[0]) << 32 | line]++;
	}
	if (write)
		dcache.dirty[set][way] = true;
}

template<class T> static inline T load (u32 address)
{
	u8	*p = mapAddress(address);
	if (!p || (address & (sizeof(T) - 1)))
		die("bad load from", address);
	countData(address, false);
	T	value;
	memcpy(&value, p, sizeof(value));
	return value;
}

template<class T> static inline void store (u32 address, T value)
{
	u8	*p = mapAddress(address);
	if (!p || (address & (sizeof(T) - 1)))
		die("bad store to", address);
	countData(address, true);
	memcpy(p, &value, sizeof(value));
}

static inline u32 rotateRight (u32 value, int shift)
{
	return shift ? value >> shift | value << (32 - shift) : value;
}

static void writeTrace (void)
{
	FILE	*file = fopen(traceFile, "wb");
	if (!file)
		die("can't write the trace", 0);
	u32	count = functions.size();
	fwrite(&count, 4, 1, file);
	for (const Function &function : functions)
	{
		char	name[120] = "";
		u32		size = function.end - function.start;
		strncpy(name, function.name.c_str(), sizeof(name) - 1);
		fwrite(name, sizeof(name), 1, file);
		fwrite(&function.start, 4, 1, file);
		fwrite(&size, 4, 1, file);
	}
	count = trace.size();
	fwrite(&count, 4, 1, file);
	fwrite(trace.data(), 4, count, file);
	fclose(file);
}

static void report (void)
{
	if (traceFile)
		writeTrace();

	int	count = frames.size();
	if (!count)
		return;

	double	n = count;
	std::sort(frames.begin(), frames.end());
	fprintf(stderr, "RESULT frames=%d mcycles=%.3f median=%.3f slowest10=%.3f minstructions=%.3f icache=%.0f dcache=%.0f uncached=%.0f\n",
			count, cycles / 1e6 / n, frames[count / 2] / 1e6, frames[count * 9 / 10] / 1e6,
			instructions / 1e6 / n, icacheMisses / n, dcacheMisses / n, uncached / n);

	if (showDataMisses)
	{
		std::vector<std::pair<u32, u64>>	sorted;
		for (auto &entry : dataMisses)
			sorted.push_back(std::make_pair(entry.second, entry.first));
		std::sort(sorted.rbegin(), sorted.rend());
		for (int i = 0; i < showDataMisses && i < (int) sorted.size(); i++)
		{
			u32	line = (u32) sorted[i].second;
			fprintf(stderr, "DATA misses/frame %8.1f  set %3u  address %08x  %s\n", sorted[i].first / n,
					line & 127, line << 6, functions[sorted[i].second >> 32].name.c_str());
		}
	}

	if (showFunctions)
	{
		std::vector<Function>	sorted = functions;
		std::sort(sorted.begin(), sorted.end(), [](const Function &a, const Function &b) { return a.cycles > b.cycles; });
		for (int i = 0; i < showFunctions && i < (int) sorted.size() && sorted[i].cycles; i++)
		{
			const Function	&f = sorted[i];
			fprintf(stderr, "FUNCTION %6.2f%%  kcycles %8.1f  kinstructions %8.1f  icache %7.1f  dcache %7.1f  size %6u  %s\n",
					100.0 * f.cycles / cycles, f.cycles / 1e3 / n, f.instructions / 1e3 / n,
					f.icacheMisses / n, f.dcacheMisses / n, f.end - f.start, f.name.c_str());
		}
	}
}

// Sound emulation is done by the Media Engine, except with --sound 1
static bool	withSound = false;

static bool isSkipped (const std::string &name)
{
	if (withSound)
		return false;

	static const char	*skipped[] =
	{
		"13S9xAPUExecute", "14S9xAPUReadPort", "15S9xAPUWritePort", "17S9xAPUEndScanline", "15S9xClearSamples"
	};
	for (const char *part : skipped)
		if (name.find(part) != std::string::npos)
			return true;
	return name.compare(0, 6, "S9xAPU") == 0;
}

static u32 loadElf (const char *path)
{
	FILE	*file = fopen(path, "rb");
	if (!file)
	{
		perror(path);
		exit(1);
	}
	fseek(file, 0, SEEK_END);
	std::vector<u8>	data(ftell(file));
	rewind(file);
	bool	complete = fread(data.data(), 1, data.size(), file) == data.size();
	fclose(file);
	if (!complete || data.size() < sizeof(Elf32_Ehdr) || memcmp(data.data(), ELFMAG, SELFMAG))
	{
		fprintf(stderr, "%s is not an ELF file\n", path);
		exit(1);
	}

	const u8			*base = data.data();
	const Elf32_Ehdr	*header = (const Elf32_Ehdr *) base;
	const Elf32_Phdr	*segments = (const Elf32_Phdr *) (base + header->e_phoff);
	const Elf32_Shdr	*sections = (const Elf32_Shdr *) (base + header->e_shoff);
	const char			*sectionNames = (const char *) base + sections[header->e_shstrndx].sh_offset;

	for (int i = 0; i < header->e_phnum; i++)
	{
		if (segments[i].p_type != PT_LOAD)
			continue;
		memcpy(mapAddress(segments[i].p_vaddr), base + segments[i].p_offset, segments[i].p_filesz);
		heap = std::max(heap, segments[i].p_vaddr + segments[i].p_memsz);
	}
	heap = (heap + 4095) & ~4095;

	for (int i = 0; i < header->e_shnum; i++)
	{
		const Elf32_Shdr	&section = sections[i];
		u32					end = section.sh_addr + section.sh_size;
		if ((section.sh_flags & SHF_EXECINSTR) && section.sh_size)
		{
			textStart = std::min(textStart, section.sh_addr);
			textEnd = std::max(textEnd, end);
		}
		if (!strcmp(sectionNames + section.sh_name, ".ctors"))
		{
			constructorsStart = section.sh_addr;
			constructorsEnd = end;
		}
		if (section.sh_type == SHT_SYMTAB)
		{
			const Elf32_Sym	*symbols = (const Elf32_Sym *) (base + section.sh_offset);
			const char		*names = (const char *) base + sections[section.sh_link].sh_offset;
			bool			sa1 = false;
			for (u32 k = 0; k < section.sh_size / sizeof(*symbols); k++)
			{
				const char	*name = names + symbols[k].st_name;

				// The local symbols of a source file follow its name
				if (ELF32_ST_TYPE(symbols[k].st_info) == STT_FILE)
					sa1 = !strcmp(name, "sa1cpu.cpp");
				else if (ELF32_ST_TYPE(symbols[k].st_info) == STT_FUNC && symbols[k].st_size)
				{
					std::string	fullName = (sa1 && ELF32_ST_BIND(symbols[k].st_info) == STB_LOCAL ? "sa1cpu:" : "") + std::string(name);
					functions.push_back({symbols[k].st_value, symbols[k].st_value + symbols[k].st_size, fullName, isSkipped(name), 0, 0, 0, 0});
				}
			}
		}
	}

	// Number 0 stands for code outside of all functions
	functions.push_back({0, 0, "?", false, 0, 0, 0, 0});
	std::sort(functions.begin(), functions.end(), [](const Function &a, const Function &b) { return a.start < b.start; });
	functionAt.assign((textEnd - textStart) / 4 + 1, 0);
	for (size_t k = 1; k < functions.size(); k++)
		for (u32 a = functions[k].start; a < functions[k].end; a += 4)
			if (a >= textStart && a < textEnd)
				functionAt[(a - textStart) / 4] = k;

	return header->e_entry;
}

static void storeArguments (int count, char **arguments)
{
	u32	text = ARGV_TEXT;
	argCount = count;
	for (int i = 0; i < count; i++)
	{
		store<u32>(ARGV + i * 4, text);
		strcpy((char *) mapAddress(text), arguments[i]);
		text += strlen(arguments[i]) + 1;
	}
}

// The harness marks where the measured part and its frames start and end
static void mark (u32 what)
{
	if (what == 1)
	{
		for (Function &function : functions)
			function.instructions = function.icacheMisses = function.dcacheMisses = function.cycles = 0;
		instructions = icacheMisses = dcacheMisses = uncached = cycles = 0;
	}
	else if (what == 3)
	{
		tracing = traceFile && tracedFrames++ % traceEvery == 0;
		counting = true;
		frameStart = cycles;
	}
	else if (what == 4)
	{
		tracing = counting = false;
		frames.push_back(cycles - frameStart);
	}
}

static void listCall (int result, int cost)
{
	r[2] = result;
	if (counting)
		cycles += cost;
}

// The numbers are those of harness.S
static void systemCall (void)
{
	u32	a = r[4], b = r[5], c = r[6];
	switch (r[2])
	{
		case 1:
			report();
			fflush(stdout);
			exit(a);
		case 2:		// files are only read: whatever is written goes nowhere
			r[2] = (b & 3) ? open("/dev/null", O_RDWR) : open((char *) mapAddress(a), O_RDONLY);
			break;
		case 3:
			r[2] = a > 2 ? close(a) : 0;
			break;
		case 4:
			r[2] = read(a, mapAddress(b), c);
			break;
		case 5:
			fflush(stdout);
			r[2] = write(a, mapAddress(b), c);
			break;
		case 6:
			r[2] = lseek(a, (s32) b, c);
			break;
		case 7:
			r[2] = heap;
			heap += a;
			if (heap > HEAP_END)
				die("out of memory", heap);
			break;
		case 8:
			r[2] = argCount;
			r[3] = ARGV;
			break;
		case 9:
			mark(a);
			break;
		case 10:
			listCall(1, COST_LIST_ENQUEUE);
			break;
		case 11:
		case 12:
			listCall(0, COST_LIST_CALL);
			break;
		case 13:
			r[2] = constructorsStart;
			r[3] = constructorsEnd;
			break;
		default:
			die("system call", r[2]);
	}
}

static inline void countInstruction (u32 op, int loaded)
{
	int			index = functionAt[(pc - textStart) / 4];
	static u32	last = ~0u, beforeLast = ~0u;

	current = &functions[index];

	if (tracing)
	{
		// Function and 16 byte block. Repeats of the last two change no cache.
		u32	event = (u32) index << 12 | (pc - current->start) >> 4;
		if (event != last)
		{
			if (event != beforeLast)
				trace.push_back(event);
			beforeLast = last;
			last = event;
		}
	}

	instructions++;
	current->instructions++;
	spend(1);

	int	way;
	if (!icache.find(pc >> 6, way))
	{
		icacheMisses++;
		current->icacheMisses++;
		spend(COST_MISS);
	}

	// How long ago, in instructions, the registers were loaded and memory was written
	static int	loadedBefore = -1;
	static bool	stored = false, storedBefore = false;
	static u64	productAt = 0;
	const int	code = op >> 26, rs = op >> 21 & 31, rt = op >> 16 & 31;
	const bool	readsRt = code == 0 || code == 4 || code == 5 || code == 0x14 || code == 0x15 || code == 0x1f || code >= 0x28;
	const bool	isStore = (code >= 0x28 && code <= 0x2e) || code == 0x39, isLoad = (code >= 0x20 && code <= 0x26) || code == 0x31;
	auto		reads = [&](int index) { return index > 0 && code != 2 && code != 3 && (rs == index || (rt == index && readsRt)); };

	int	stall = reads(loaded) ? STALL_LOAD : reads(loadedBefore) ? STALL_LOAD - 1 : 0;
	if (isStore || isLoad)
		stall = std::max(stall, stored ? STALL_STORE : storedBefore ? STALL_STORE - 1 : 0);
	if (code == 0)
	{
		const int	function = op & 63;
		if ((function == 0x10 || function == 0x12) && cycles < productAt)	// mfhi, mflo
			stall = std::max(stall, (int) (productAt - cycles));
		if (function == 0x18 || function == 0x19 || function == 0x1c || function == 0x1d || function == 0x2e || function == 0x2f)
			productAt = cycles + stall + 1 + COST_MULTIPLY;
	}
	if (stall)
		spend(stall);
	loadedBefore = stall ? -1 : loaded;
	storedBefore = stall ? false : stored;
	stored = isStore;
}

static void run (u32 entry)
{
	u32		next = entry + 4;
	int		loaded = -1;
	bool	skipping = false;
	u32		skipEnd = 0;

	pc = entry;
	current = &functions[0];

	for (;;)
	{
		if (pc - textStart >= textEnd - textStart)
			die("jump to", pc);

		const u32	op = *(u32 *) mapAddress(pc);

		if (!skipping && counting)
		{
			const Function	&function = functions[functionAt[(pc - textStart) / 4]];
			if (function.skipped && pc == function.start)
			{
				skipping = true;
				skipEnd = r[31];
				counting = false;
			}
		}
		if (skipping && pc == skipEnd)
		{
			skipping = false;
			counting = true;
		}
		if (counting)
			countInstruction(op, loaded);

		u32			&rs = r[op >> 21 & 31], &rt = r[op >> 16 & 31], &rd = r[op >> 11 & 31];
		const int	rtIndex = op >> 16 & 31, rdIndex = op >> 11 & 31, sa = op >> 6 & 31;
		const s32	imm = (s16) op;
		const u32	uimm = op & 0xffff;
		u32			afterNext = next + 4;
		int			extra = 0;
		bool		skipSlot = false;

		loaded = -1;

		auto	branch = [&](bool taken, bool likely)
		{
			if (taken)
			{
				afterNext = pc + 4 + (imm << 2);
				extra = COST_BRANCH;
			}
			else if (likely)
				skipSlot = true;
		};
		auto	setAccumulator = [&](u64 value)
		{
			lo = (u32) value;
			hi = (u32) (value >> 32);
		};
		const u64	accumulator = (u64) hi << 32 | lo;

		switch (op >> 26)
		{
			case 0x00:
				switch (op & 63)
				{
					case 0x00: rd = rt << sa; break;
					case 0x02: rd = (op >> 21 & 1) ? rotateRight(rt, sa) : rt >> sa; break;
					case 0x03: rd = (s32) rt >> sa; break;
					case 0x04: rd = rt << (rs & 31); break;
					case 0x06: rd = (op >> 6 & 1) ? rotateRight(rt, rs & 31) : rt >> (rs & 31); break;
					case 0x07: rd = (s32) rt >> (rs & 31); break;
					case 0x08: afterNext = rs; extra = COST_JUMP_REGISTER; break;
					case 0x09: afterNext = rs; rd = pc + 8; extra = COST_JUMP_REGISTER; break;
					case 0x0a: if (!rt) rd = rs; break;
					case 0x0b: if (rt) rd = rs; break;
					case 0x0c: systemCall(); break;
					case 0x0f: break;
					case 0x10: rd = hi; break;
					case 0x11: hi = rs; break;
					case 0x12: rd = lo; break;
					case 0x13: lo = rs; break;
					case 0x16: rd = rs ? __builtin_clz(rs) : 32; break;
					case 0x17: rd = ~rs ? __builtin_clz(~rs) : 32; break;
					case 0x18: setAccumulator((s64) (s32) rs * (s32) rt); break;
					case 0x19: setAccumulator((u64) rs * rt); break;
					case 0x1a:
						if (rs == 0x80000000u && rt == ~0u)
						{
							lo = rs;
							hi = 0;
						}
						else if (rt)
						{
							lo = (s32) rs / (s32) rt;
							hi = (s32) rs % (s32) rt;
						}
						extra = COST_DIVIDE;
						break;
					case 0x1b:
						if (rt)
						{
							lo = rs / rt;
							hi = rs % rt;
						}
						extra = COST_DIVIDE;
						break;
					case 0x1c: setAccumulator(accumulator + (u64) ((s64) (s32) rs * (s32) rt)); break;
					case 0x1d: setAccumulator(accumulator + (u64) rs * rt); break;
					case 0x20: case 0x21: rd = rs + rt; break;
					case 0x22: case 0x23: rd = rs - rt; break;
					case 0x24: rd = rs & rt; break;
					case 0x25: rd = rs | rt; break;
					case 0x26: rd = rs ^ rt; break;
					case 0x27: rd = ~(rs | rt); break;
					case 0x2a: rd = (s32) rs < (s32) rt; break;
					case 0x2b: rd = rs < rt; break;
					case 0x2c: rd = std::max((s32) rs, (s32) rt); break;
					case 0x2d: rd = std::min((s32) rs, (s32) rt); break;
					case 0x2e: setAccumulator(accumulator - (u64) ((s64) (s32) rs * (s32) rt)); break;
					case 0x2f: setAccumulator(accumulator - (u64) rs * rt); break;
					case 0x34: if (rs == rt) die("trap", op); break;
					default: die("unknown instruction", op);
				}
				break;

			case 0x01:
			{
				bool	negative = (s32) rs < 0;
				if (rtIndex & 0x10)
					r[31] = pc + 8;
				if (rtIndex & 0x0c)
					die("unknown instruction", op);
				branch(negative != (rtIndex & 1), rtIndex & 2);
				break;
			}

			case 0x03: r[31] = pc + 8;	// fall through
			case 0x02: afterNext = ((pc + 4) & 0xf0000000) | (op & 0x3ffffff) << 2; extra = COST_JUMP; break;
			case 0x04: case 0x14: branch(rs == rt, op >> 30); break;
			case 0x05: case 0x15: branch(rs != rt, op >> 30); break;
			case 0x06: case 0x16: branch((s32) rs <= 0, op >> 30); break;
			case 0x07: case 0x17: branch((s32) rs > 0, op >> 30); break;
			case 0x08: case 0x09: rt = rs + imm; break;
			case 0x0a: rt = (s32) rs < imm; break;
			case 0x0b: rt = rs < (u32) imm; break;
			case 0x0c: rt = rs & uimm; break;
			case 0x0d: rt = rs | uimm; break;
			case 0x0e: rt = rs ^ uimm; break;
			case 0x0f: rt = op << 16; break;

			case 0x11:
			{
				const int	format = op >> 21 & 31, ft = rtIndex, fs = rdIndex, fd = sa;
				const float	a = fpu.f[fs], b = fpu.f[ft];
				if (format == 0)
					rt = fpu.u[fs];
				else if (format == 4)
					fpu.u[fs] = rt;
				else if (format == 2)
					rt = (u32) fpuCondition << 23;
				else if (format == 6)
					;
				else if (format == 8)
					branch(fpuCondition == (ft & 1), ft & 2);
				else if (format == 20)
					fpu.f[fd] = (float) (s32) fpu.u[fs];
				else if (format == 16)
				{
					const int	code = op & 63;
					switch (code)
					{
						case 0: fpu.f[fd] = a + b; break;
						case 1: fpu.f[fd] = a - b; break;
						case 2: fpu.f[fd] = a * b; break;
						case 3: fpu.f[fd] = a / b; extra = COST_FLOAT_DIVIDE; break;
						case 4: fpu.f[fd] = sqrtf(a); extra = COST_FLOAT_DIVIDE; break;
						case 5: fpu.f[fd] = fabsf(a); break;
						case 6: fpu.f[fd] = a; break;
						case 7: fpu.f[fd] = -a; break;
						case 12: case 36: fpu.u[fd] = (s32) rintf(a); break;
						case 13: fpu.u[fd] = (s32) a; break;
						case 14: fpu.u[fd] = (s32) ceilf(a); break;
						case 15: fpu.u[fd] = (s32) floorf(a); break;
						default:
						{
							if (code < 48)
								die("unknown instruction", op);
							bool	unordered = std::isnan(a) || std::isnan(b);
							fpuCondition = unordered ? code & 1 : ((code & 2) && a == b) || ((code & 4) && a < b);
						}
					}
				}
				else
					die("unknown instruction", op);
				break;
			}

			case 0x1f:
				switch (op & 63)
				{
					case 0x00: rt = (rs >> sa) & ((2u << rdIndex) - 1); break;
					case 0x04:
					{
						int	width = rdIndex - sa + 1;
						u32	mask = (width == 32 ? ~0u : (1u << width) - 1) << sa;
						rt = (rt & ~mask) | (rs << sa & mask);
						break;
					}
					case 0x20:
						switch (sa)
						{
							case 2: rd = (rt & 0xff00ff) << 8 | (rt >> 8 & 0xff00ff); break;
							case 3: rd = __builtin_bswap32(rt); break;
							case 16: rd = (s32) (s8) rt; break;
							case 20:
							{
								u32	value = rt, reversed = 0;
								for (int k = 0; k < 32; k++)
									reversed = reversed << 1 | (value >> k & 1);
								rd = reversed;
								break;
							}
							case 24: rd = (s32) (s16) rt; break;
							default: die("unknown instruction", op);
						}
						break;
					default: die("unknown instruction", op);
				}
				break;

			case 0x20: rt = (s32) load<s8>(rs + imm); loaded = rtIndex; break;
			case 0x21: rt = (s32) load<s16>(rs + imm); loaded = rtIndex; break;
			case 0x23: rt = load<u32>(rs + imm); loaded = rtIndex; break;
			case 0x24: rt = load<u8>(rs + imm); loaded = rtIndex; break;
			case 0x25: rt = load<u16>(rs + imm); loaded = rtIndex; break;
			case 0x28: store<u8>(rs + imm, rt); break;
			case 0x29: store<u16>(rs + imm, rt); break;
			case 0x2b: store<u32>(rs + imm, rt); break;

			case 0x22: case 0x26: case 0x2a: case 0x2e:		// lwl, lwr, swl, swr
			{
				const u32	address = rs + imm;
				const int	shift = (address & 3) * 8;
				u8			*p = mapAddress(address & ~3);
				if (!p)
					die("bad access to", address);
				countData(address, op >> 29 & 1);
				u32			word;
				memcpy(&word, p, 4);
				switch (op >> 26)
				{
					case 0x22: rt = (rt & (0x00ffffff >> shift)) | word << (24 - shift); loaded = rtIndex; break;
					case 0x26: rt = (rt & (shift ? ~0u << (32 - shift) : 0)) | word >> shift; loaded = rtIndex; break;
					case 0x2a: word = (word & (shift == 24 ? 0 : 0xffffff00u << shift)) | rt >> (24 - shift); break;
					case 0x2e: word = (word & (shift ? ~0u >> (32 - shift) : 0)) | rt << shift; break;
				}
				if (op >> 29 & 1)
					memcpy(p, &word, 4);
				break;
			}

			case 0x2f: break;
			case 0x30: rt = load<u32>(rs + imm); break;
			case 0x38: store<u32>(rs + imm, rt); rt = 1; break;
			case 0x31: fpu.u[rtIndex] = load<u32>(rs + imm); break;
			case 0x39: store<u32>(rs + imm, fpu.u[rtIndex]); break;
			default: die("unknown instruction", op);
		}

		r[0] = 0;
		if (counting && extra)
			spend(extra);

		pc = skipSlot ? next + 4 : next;
		next = skipSlot ? next + 8 : afterNext;
	}
}

int main (int argc, char **argv)
{
	int	i = 1;
	for (; i + 1 < argc && !strncmp(argv[i], "--", 2); i += 2)
	{
		if (!strcmp(argv[i], "--trace"))
			traceFile = argv[i + 1];
		else if (!strcmp(argv[i], "--every"))
			traceEvery = std::max(1, atoi(argv[i + 1]));
		else if (!strcmp(argv[i], "--functions"))
			showFunctions = atoi(argv[i + 1]);
		else if (!strcmp(argv[i], "--sound"))
			withSound = atoi(argv[i + 1]) != 0;
		else if (!strcmp(argv[i], "--data-misses"))
			showDataMisses = atoi(argv[i + 1]);
		else
			break;
	}
	if (i >= argc || !strncmp(argv[i], "--", 2))
	{
		fprintf(stderr, "usage: sim [--trace file] [--every n] [--functions n] [--data-misses n] [--sound 0|1] file.elf [arguments]\n");
		return 1;
	}

	ram = (u8 *) calloc(1, RAM_SIZE);
	vram = (u8 *) calloc(1, VRAM_SIZE);
	if (!ram || !vram)
		return 1;

	u32	entry = loadElf(argv[i]);
	storeArguments(argc - i, argv + i);
	run(entry);
}
