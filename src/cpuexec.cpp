/*****************************************************************************\
     Snes9x - Portable Super Nintendo Entertainment System (TM) emulator.
                This file is licensed under the Snes9x License.
   For further information, consult the LICENSE file in the root directory.
\*****************************************************************************/

#include "snes9x.h"
#include "memmap.h"
#include "cpuops.h"
#include "dma.h"
#include "apu/apu.h"
#include "fxemu.h"
#include "snapshot.h"
#include "movie.h"
#ifdef DEBUGGER
#include "debug.h"
#include "missing.h"
#endif

#ifdef __PSP__
#include "psp/prof.h"
#endif

static inline void S9xReschedule (void);

// Advance the CPU clock to the next point where something outside the CPU can
// happen: an H-event or the H/V IRQ timer, whichever comes first. Does nothing
// if an interrupt is already on its way.
void S9xSkipToNextEvent (void)
{
	if (CPU.NMIPending || CPU.IRQLine || CPU.IRQExternal || (Timings.IRQFlagChanging & ~IRQ_END_FRAME))
		return;

	int32	target = CPU.NextEvent;
	if (Timings.NextIRQTimer < target)
		target = Timings.NextIRQTimer;

	if (target > CPU.Cycles)
	{
	#ifdef __PSP__
		g_prof_idle_cycles += target - CPU.Cycles;
	#endif
		CPU.Cycles = target;
	}
}

// Skips the rounds of loops that wait for something, without changing the timing.
//
// S9xCheckIdleLoop is called on taken short jumps backwards. A loop is accepted
// if other jumps in it only leave it, it only polls work RAM, $4210-$4212 or the SuperFX status,
// and gives the same result when it runs again with the same memory: registers are
// loaded in the loop before they are used, or never change in it. When a round ends
// with the same registers and polled bytes as the one before, the next rounds do so
// too, until a byte changes or an interrupt is due. Only whole rounds are skipped,
// and the last one before that point runs as usual.
//
// With the SA-1, the main CPU mostly polls memory that both CPUs share. While the SA-1
// waits as well, only an event can change that. Else, the SA-1 runs up to the next event
// first, or until it does something that the main CPU may notice.
//
// Loops that only count a register down are skipped in the same way.

#define IDLE_LOOPS			8		// remembered, by address
#define IDLE_BUSY			32		// addresses of loops that do something
#define IDLE_MAX_LENGTH		24		// bytes
#define IDLE_MAX_POLLED		6		// bytes in work RAM

enum { IDLE_REJECTED, IDLE_POLL, IDLE_DELAY };
enum { IDLE_UNKNOWN, IDLE_LEFT, IDLE_KNOWN };

struct SIdleLoop
{
	const uint8	*End;				// after the jump, NULL if unused
	uint16		Target;
	uint8		Kind;
	uint8		Length;				// without the jump
	uint8		Instructions;		// in a round
	uint8		Polled;
	bool8		PollsHardware;		// $4210-$4212
	bool8		PollsGSU;
	bool8		PollsSA1;			// memory shared with the SA-1
	bool8		InROM;
	uint8		Known;				// whether a round led from this state back to it, see IdleCheck
	bool8		Indexed;			// the polled addresses depend on X or Y
	uint8		DB;
	uint16		P, A, X, Y, D;		// when the last round ended
	const uint8	*BWRAM;				// for PollsSA1, the bank at $6000
	uint32		Flags;
	int32		Cycles;
	int32		V_Counter;
	uint32		Frame;
	uint32		Interrupts;
	int32		Speed;
	int32		Round;				// cycles, 0 if unknown
	int32		LastRound;
	uint8		Event;
	uint8		Value[IDLE_MAX_POLLED];
	const uint8	*Address[IDLE_MAX_POLLED];
	uint8		Code[IDLE_MAX_LENGTH];
};

static struct SIdleLoop	IdleLoops[IDLE_LOOPS];
static const uint8		*IdleBusy[IDLE_BUSY];
uint32					S9xInterruptCount;

void S9xForgetIdleLoops (void)
{
	for (int i = 0; i < IDLE_LOOPS; i++)
		IdleLoops[i].End = NULL;
	for (int i = 0; i < IDLE_BUSY; i++)
		IdleBusy[i] = NULL;
}

static bool IdleWatch (struct SIdleLoop *loop, const uint8 *p)
{
	if (loop->Polled == IDLE_MAX_POLLED)
		return (false);
	loop->Address[loop->Polled] = p;
	loop->Value[loop->Polled++] = *p;
	return (true);
}

// The same for a byte that the SA-1 can change
static bool IdlePollSA1 (struct SIdleLoop *loop, uint32 address)
{
	const uint32	offset = address & 0xffff;
	const uint8		*p = Memory.Map[(address & 0xffffff) >> MEMMAP_SHIFT];

	loop->PollsSA1 = TRUE;

	if (!(address & 0x400000) && offset == 0x2300)		// flags for the main CPU
		return (IdleWatch(loop, Memory.FillRAM + 0x2209) && IdleWatch(loop, Memory.FillRAM + 0x2300));
	if (!(address & 0x400000) && offset == 0x2301)		// for the SA-1, read together with them
		return (IdleWatch(loop, Memory.FillRAM + 0x2200) && IdleWatch(loop, Memory.FillRAM + 0x2301));

	if (p == (const uint8 *) CMemory::MAP_BWRAM)
		p = Memory.BWRAM + ((address & 0x7fff) - 0x6000);
	else
	if (p < (const uint8 *) CMemory::MAP_LAST)
		return (false);
	else
	{
		p += offset;
		if (!(p >= Memory.FillRAM + 0x3000 && p < Memory.FillRAM + 0x3800) &&
			!(p >= Memory.SRAM && p < Memory.SRAM + Memory.SRAM_SIZE))
			return (false);
	}

	return (IdleWatch(loop, p));
}

// Adds the bytes at an address to those the loop polls. False if anything but the
// CPU itself, DMA or an H-event can change them, or if reading has other effects.
static bool IdlePoll (struct SIdleLoop *loop, uint32 address, bool word)
{
	for (int i = 0; i <= (word ? 1 : 0); i++, address++)
	{
		const uint32	bank = (address >> 16) & 0xff, offset = address & 0xffff;
		const uint8		*p;

		if (bank == 0x7e || bank == 0x7f)
			p = Memory.RAM + (address & 0x1ffff);
		else
		if (Settings.SA1 && ((bank & 0x40) || (offset & ~1) == 0x2300 || (offset >> 12) == 3 || (offset >> 13) == 3))
		{
			if (!IdlePollSA1(loop, address))
				return (false);
			continue;
		}
		else
		if (bank & 0x40)
			return (false);
		else
		if (offset < 0x2000)
			p = Memory.RAM + offset;
		else
		if (offset >= 0x4210 && offset <= 0x4212)
		{
			loop->PollsHardware = TRUE;
			continue;
		}
		else
		if (Settings.SuperFX && (offset & ~1) == 0x3030)
		{
			loop->PollsGSU = TRUE;
			p = Memory.FillRAM + offset;
		}
		else
			return (false);

		if (!IdleWatch(loop, p))
			return (false);
	}

	return (true);
}

static uint8 IdleScan (struct SIdleLoop *loop, const uint8 *body)
{
	enum { A = 1, X = 2, Y = 4 };

	const uint8	*start = body, *end = body + loop->Length;
	const uint8	*next = CPU.PCBase + Registers.PCw;		// after the jump
	const uint8	*cleared[2];
	int			clears = 0;
	int			count = 1;
	int			used = 0, loaded = 0;	// registers
	bool		M = CheckMemory() != 0, I = CheckIndex() != 0;

	loop->Polled = 0;
	loop->PollsHardware = FALSE;
	loop->PollsGSU = FALSE;
	loop->PollsSA1 = FALSE;
	loop->BWRAM = Memory.BWRAM;
	loop->Indexed = FALSE;
	loop->Instructions = 2;

	if (loop->Length == 1 && (*body == 0xca || *body == 0x88 || *body == 0x3a))	// DEX DEY DEC A
		return (*end == 0xd0 ? IDLE_DELAY : IDLE_REJECTED);						// BNE

	while (body < end)
	{
		const uint8		Op = *body;
		const uint32	direct = (Registers.D.W + body[1]) & 0xffff;
		const uint32	absolute = ICPU.ShiftedDB + (body[1] | (body[2] << 8));
		uint32			address = 0;
		int				length, use = 0, load = 0;
		bool			poll = true, word = !M;

		switch (Op)
		{
			case 0xa5: load = A; length = 2; address = direct; break;					// LDA dp
			case 0xa6: load = X; length = 2; address = direct; word = !I; break;		// LDX dp
			case 0xa4: load = Y; length = 2; address = direct; word = !I; break;		// LDY dp
			case 0xad: load = A; length = 3; address = absolute; break;					// LDA abs
			case 0xae: load = X; length = 3; address = absolute; word = !I; break;		// LDX abs
			case 0xac: load = Y; length = 3; address = absolute; word = !I; break;		// LDY abs
			case 0xaf: load = A; length = 4; address = body[1] | (body[2] << 8) | (body[3] << 16); break;	// LDA long
			case 0xbd: load = A; use = X; length = 3; address = absolute + Registers.X.W; break;	// LDA abs,X
			case 0xb9: load = A; use = Y; length = 3; address = absolute + Registers.Y.W; break;	// LDA abs,Y

			case 0x24: case 0xc5: use = A; length = 2; address = direct; break;			// BIT CMP dp
			case 0x05: case 0x25: use = load = A; length = 2; address = direct; break;	// ORA AND dp
			case 0xe4: use = X; length = 2; address = direct; word = !I; break;			// CPX dp
			case 0xc4: use = Y; length = 2; address = direct; word = !I; break;			// CPY dp
			case 0x2c: case 0xcd: use = A; length = 3; address = absolute; break;		// BIT CMP abs
			case 0x0d: case 0x2d: use = load = A; length = 3; address = absolute; break;	// ORA AND abs
			case 0xec: use = X; length = 3; address = absolute; word = !I; break;		// CPX abs
			case 0xcc: use = Y; length = 3; address = absolute; word = !I; break;		// CPY abs
			case 0xcf: use = A; length = 4; address = body[1] | (body[2] << 8) | (body[3] << 16); break;	// CMP long

			case 0xa9: load = A; length = M ? 2 : 3; poll = false; break;				// LDA #
			case 0xa2: load = X; length = I ? 2 : 3; poll = false; break;				// LDX #
			case 0xa0: load = Y; length = I ? 2 : 3; poll = false; break;				// LDY #
			case 0xc9: case 0x89: use = A; length = M ? 2 : 3; poll = false; break;		// CMP BIT #
			case 0x09: case 0x29: use = load = A; length = M ? 2 : 3; poll = false; break;	// ORA AND #
			case 0xe0: use = X; length = I ? 2 : 3; poll = false; break;				// CPX #
			case 0xc0: use = Y; length = I ? 2 : 3; poll = false; break;				// CPY #
			case 0x3a: case 0x1a: use = load = A; length = 1; poll = false; break;		// DEC INC A
			case 0xea: length = 1; poll = false; break;									// NOP

			case 0xc2: case 0xe2:														// REP SEP
				if (body[1] & IRQ)
					return (IDLE_REJECTED);
				if (body[1] & MemoryFlag)
					M = Op == 0xe2;
				if (body[1] & IndexFlag)
					I = Op == 0xe2;
				length = 2;
				poll = false;
				break;

			case 0x64: case 0x9c:														// STZ dp abs
				address = Op == 0x64 ? direct : absolute;
				if (!M || clears == 2)
					return (IDLE_REJECTED);
				if ((address & 0xfe0000) == 0x7e0000)
					cleared[clears] = Memory.RAM + (address & 0x1ffff);
				else
				if (!(address & 0x400000) && (address & 0xffff) < 0x2000)
					cleared[clears] = Memory.RAM + (address & 0xffff);
				else
					return (IDLE_REJECTED);
				if (*cleared[clears++] != 0)
					return (IDLE_REJECTED);
				length = Op == 0x64 ? 2 : 3;
				poll = false;
				break;

			case 0x10: case 0x30: case 0x50: case 0x70:									// BPL BMI BVC BVS
			case 0x90: case 0xb0: case 0xd0: case 0xf0:									// BCC BCS BNE BEQ
			{
				// A round that starts like the last one takes the same way, which
				// was the one that stays in the loop.
				const uint8	*to = body + 2 + (int8) body[1];

				poll = false;
				if (to < start || to >= next)
					length = 2;
				else
				if (to == body + 5 && to <= end && body[2] == 0x82)						// over a BRL
				{
					to += (int16) (body[3] | (body[4] << 8));
					if (to >= start && to < next)
						return (IDLE_REJECTED);
					length = 5;
				}
				else
					return (IDLE_REJECTED);
				break;
			}

			default:
				return (IDLE_REJECTED);
		}

		// A register that changes has to be loaded before it is used
		used |= use & ~loaded;
		if (load & used)
			return (IDLE_REJECTED);
		// The address has to be the one of the next round
		if (Op == 0xbd || Op == 0xb9)
		{
			if (loaded & use)
				return (IDLE_REJECTED);
			loop->Indexed = TRUE;
		}
		loaded |= load;

		if (poll && !IdlePoll(loop, address & 0xffffff, word))
			return (IDLE_REJECTED);

		body += length;
		count++;
	}

	loop->Instructions = count;
	if (body != end)
		return (IDLE_REJECTED);

	for (int i = 0; i < clears; i++)
	{
		for (int k = 0; k < loop->Polled; k++)
			if (loop->Address[k] == cleared[i])
				return (IDLE_REJECTED);
		if (loop->Polled == IDLE_MAX_POLLED)
			return (IDLE_REJECTED);
		loop->Address[loop->Polled] = cleared[i];	// and it has to stay 0
		loop->Value[loop->Polled++] = 0;
	}

	return (IDLE_POLL);
}

#ifndef S9X_NO_IDLE_SKIP
// Whether the next event leaves the loop alone. It is processed at the end of the
// round that reaches it, which makes no difference to anything else.
static inline bool IdleEventHarmless (const struct SIdleLoop *loop)
{
	// Not close to the start of VBlank, which ends the frame
	if (CPU.V_Counter == PPU.ScreenHeight)
		return (false);

	// $4210-$4212 change with these, and HDMA can take until the next line
	const bool	hblank = CPU.WhichEvent == HC_HBLANK_START_EVENT || CPU.WhichEvent == HC_HDMA_START_EVENT;

	if (loop->PollsHardware && (hblank || CPU.WhichEvent == HC_HCOUNTER_MAX_EVENT))
		return (false);

	// The SuperFX runs at the end of the line
	return (!loop->PollsGSU || (CPU.Cycles + loop->Round < Timings.H_Max && !(hblank && PPU.HDMA)));
}

static inline bool IdleInterruptDue (void)
{
	return (CPU.NMIPending || Timings.IRQFlagChanging || (CPU.Flags & SCAN_KEYS_FLAG) ||
			(!CheckFlag(IRQ) && (CPU.IRQLine | CPU.IRQExternal)));
}

static inline bool IdleUnchanged (const struct SIdleLoop *loop)
{
	for (int i = 0; i < loop->Polled; i++)
		if (*loop->Address[i] != loop->Value[i])
			return (false);
	return (true);
}

// Skips rounds, the number of which is limited for loops that count
static int32 IdleSkip (const struct SIdleLoop *loop, int32 limit)
{
	const int32		round = loop->Round;
	// Saves a division for each event. Exact, as an event is never more than a line away.
	const uint32	inverse = (1 << 22) / round + 1;
	int32			skipped = 0;
	// Then only an event can end the waiting of either CPU
	const bool		bothWait = Settings.SA1 && S9xSA1IsWaiting();

	while (skipped < limit && !IdleInterruptDue())
	{
		const int32	last = (CPU.NextEvent < Timings.NextIRQTimer ? CPU.NextEvent : Timings.NextIRQTimer) - 1;
		int32		rounds = last - CPU.Cycles;

		rounds = rounds >= round ? (int32) ((rounds * inverse) >> 22) : 0;
		if (rounds > limit - skipped)
			rounds = limit - skipped;

		if (Settings.SA1 && !bothWait)
		{
			if (!rounds)
				break;

			if (S9xSA1IsStopped())
				S9xSA1PassStopped(rounds * loop->Instructions);
			else
			{
				if (!S9xSA1RunAhead((CPU.Cycles + rounds * round) * 3, loop->Address, loop->Value, loop->PollsSA1 ? loop->Polled : 0))
					break;

				// Go on with the round in which the main CPU gets to that point
				if (SA1Ahead.Pending)
					rounds = SA1Ahead.At > CPU.Cycles * 3 ? (SA1Ahead.At / 3 - CPU.Cycles) / round : 0;
			}

			CPU.Cycles += rounds * round;
			skipped += rounds;
			break;
		}

		CPU.Cycles += rounds * round;
		skipped += rounds;

		if (bothWait && rounds)
		{
			SA1Wait.Until = CPU.Cycles * 3;
			SA1Wait.Pending = TRUE;
		}

		// The next round reaches the event, or the IRQ timer. The event, or another
		// one right after it, can take time as well: HDMA up to a line.
		const int32	margin = CPU.WhichEvent == HC_RENDER_EVENT || CPU.WhichEvent == HC_WRAM_REFRESH_EVENT ?
							 SNES_WRAM_REFRESH_CYCLES : SNES_CYCLES_PER_SCANLINE;

		if (skipped == limit || CPU.Cycles + round + margin >= Timings.NextIRQTimer || !IdleEventHarmless(loop))
			break;

		// The counters of the SA-1 depend on when its time is added up before this event
		if (bothWait && CPU.WhichEvent == HC_HCOUNTER_MAX_EVENT)
			break;

		CPU.Cycles += round;
		skipped++;
		while (CPU.Cycles >= CPU.NextEvent)
			S9xDoHEventProcessing();

		if (!IdleUnchanged(loop) || (bothWait && !S9xSA1IsWaiting()))
			break;

		if (bothWait)
		{
			SA1Wait.Until = CPU.Cycles * 3;
			SA1Wait.Pending = TRUE;
		}
	}

#ifdef __PSP__
	g_prof_idle_cycles += skipped * round;
#endif
	return (skipped);
}

static void IdleCheck (uint16 target, int jumpLength) S9X_NOINLINE;

static void IdleCheck (uint16 target, int jumpLength)
{
	const uint8			*end = CPU.PCBase + Registers.PCw;
	struct SIdleLoop	*loop = &IdleLoops[(Registers.PCw ^ (Registers.PCw >> 3)) & (IDLE_LOOPS - 1)];

	if (!CPU.PCBase)
		return;

	const uint32	flags = ICPU._Carry | (ICPU._Zero << 8) | (ICPU._Negative << 16) | (ICPU._Overflow << 24);
	const uint8		*body = CPU.PCBase + target;
	const uint16	P = Registers.P.W & (MemoryFlag | IndexFlag | Emulation);
	const int32		speed = CPU.MemSpeed | (CPU.FastROMSpeed << 8);

	if (loop->End == end && loop->Target == target && loop->P == P && loop->D == Registers.D.W && loop->DB == Registers.DB &&
		(!loop->Indexed || (loop->X == Registers.X.W && loop->Y == Registers.Y.W)) &&
		(!loop->PollsSA1 || loop->BWRAM == Memory.BWRAM) &&
		(loop->InROM || !memcmp(loop->Code, body, loop->Length)))
	{
		// Has nothing else happened since the last round?
		const bool	undisturbed = loop->Event == CPU.WhichEvent && loop->V_Counter == CPU.V_Counter && loop->Frame == ICPU.Frame &&
								  loop->Interrupts == S9xInterruptCount && loop->Speed == speed && CPU.Cycles > loop->Cycles;

		if (loop->Speed != speed)
			loop->Round = 0;

		if (loop->Kind == IDLE_DELAY)
		{
			if (undisturbed && (loop->A - Registers.A.W) + (loop->X - Registers.X.W) + (loop->Y - Registers.Y.W) == 1)
				loop->Round = CPU.Cycles - loop->Cycles;

			if (loop->Round)
			{
				// The register is not 0 yet, and it has to get there in a real round.
				// That also sets the flags.
				pair	*r = *body == 0xca ? &Registers.X : *body == 0x88 ? &Registers.Y : &Registers.A;

				if (*body == 0x3a ? CheckMemory() : CheckIndex())
					r->B.l -= IdleSkip(loop, r->B.l - 1);
				else
					r->W -= IdleSkip(loop, r->W - 1);
			}
		}
		else
		{
			const bool	same = loop->A == Registers.A.W && loop->X == Registers.X.W && loop->Y == Registers.Y.W && loop->Flags == flags &&
							   IdleUnchanged(loop);

			// The loop could have ended and been entered again since the last time.
			// Its length is only known when two rounds took the same time.
			const int32	elapsed = same && undisturbed ? CPU.Cycles - loop->Cycles : 0;

			if (elapsed && elapsed == loop->LastRound)
				loop->Round = elapsed;
			loop->LastRound = elapsed;

			if (same)
			{
				// A byte can change after the loop has read it. So the same state as at
				// the end of an earlier round is not enough: a round has to have started
				// with it as well.
				if (loop->Known || (loop->Round && elapsed == loop->Round))
					loop->Known = IDLE_KNOWN;

				// The hardware registers may have changed since the loop read them
				if (loop->Known && loop->Round && (elapsed == loop->Round || !loop->PollsHardware))
					IdleSkip(loop, 0x7fffffff);
			}
			else
			if (loop->Known == IDLE_KNOWN)
				loop->Known = IDLE_LEFT;	// The next waiting is often for the same change
			else
			{
				loop->Known = IDLE_UNKNOWN;
				for (int i = 0; i < loop->Polled; i++)
					loop->Value[i] = *loop->Address[i];
			}

			if (loop->Known)
				goto remember;
		}
	}
	else
	{
		loop->Target = target;
		loop->Length = Registers.PCw - target - jumpLength;
		loop->InROM = body >= Memory.ROM && body < Memory.ROM + CMemory::MAX_ROM_SIZE;
		loop->P = P;
		loop->D = Registers.D.W;
		loop->DB = Registers.DB;
		loop->Round = 0;
		loop->LastRound = 0;
		loop->Known = IDLE_UNKNOWN;
		loop->Kind = IdleScan(loop, body);
		loop->End = end;
		if (loop->Kind == IDLE_REJECTED)
		{
			// Leave the place to others, and don't look at this loop again in this frame
			loop->End = NULL;
			IdleBusy[Registers.PCw & (IDLE_BUSY - 1)] = end;
			return;
		}
		if (!loop->InROM)
			memcpy(loop->Code, body, loop->Length);
	}

	loop->A = Registers.A.W;
	loop->X = Registers.X.W;
	loop->Y = Registers.Y.W;
	loop->Flags = flags;
remember:
	loop->Cycles = CPU.Cycles;
	loop->V_Counter = CPU.V_Counter;
	loop->Event = CPU.WhichEvent;
	loop->Frame = ICPU.Frame;
	loop->Interrupts = S9xInterruptCount;
	loop->Speed = speed;
}
#endif

// The jump has not been made yet: PCw is the address after it. Most loops that get
// here do some work, so this has to be quick for them.
void S9xCheckIdleLoop (uint16 target, int jumpLength)
{
#ifndef S9X_NO_IDLE_SKIP
	if (IdleBusy[Registers.PCw & (IDLE_BUSY - 1)] != CPU.PCBase + Registers.PCw)
		IdleCheck(target, jumpLength);
#endif
	Registers.PCw = target;
}

uint32 S9xCatchUpEvents (uint32 value)
{
	do
		S9xDoHEventProcessing();
	while (CPU.Cycles >= CPU.NextEvent);

	return (value);
}

// A stopped CPU never spends the cycles that would trigger the next event.
void S9xCheckDeadlock (void)
{
	if (CPU.Cycles > 1000000)
	{
		Settings.StopEmulation = true;
		CPU.Flags |= HALTED_FLAG | SCAN_KEYS_FLAG;
		Timings.IRQFlagChanging |= IRQ_END_FRAME;
		S9xMessage(S9X_FATAL_ERROR, 0, "CPU is deadlocked");
	}
}

// SA1Active is a template parameter so that games without the SA-1 do not test
// for it after every instruction.
template<bool SA1Active>
static void MainLoop (void)
{
	#define CHECK_FOR_IRQ_CHANGE() \
	if (Timings.IRQFlagChanging) \
	{ \
		if (Timings.IRQFlagChanging & IRQ_TRIGGER_NMI) \
		{ \
			CPU.NMIPending = TRUE; \
			Timings.NMITriggerPos = CPU.Cycles + 6; \
		} \
		if (Timings.IRQFlagChanging & IRQ_CLEAR_FLAG) \
			ClearIRQ(); \
		else if (Timings.IRQFlagChanging & IRQ_SET_FLAG) \
			SetIRQ(); \
		Timings.IRQFlagChanging = IRQ_NONE; \
	}

	for (;;)
	{
	#ifndef DEBUGGER
		// Everything between here and "execute" is only for interrupts, the end
		// of a frame and WAI. IRQ_END_FRAME is set together with SCAN_KEYS_FLAG.
		if (S9X_LIKELY(!(CPU.Pending | Timings.IRQFlagChanging) && CPU.Cycles < Timings.NextIRQTimer))
			goto execute;
	#endif

		if (CPU.NMIPending)
		{
			#ifdef DEBUGGER
			if (Settings.TraceHCEvent)
			    S9xTraceFormattedMessage ("Comparing %d to %d\n", Timings.NMITriggerPos, CPU.Cycles);
			#endif
			if (Timings.NMITriggerPos <= CPU.Cycles)
			{
				CPU.NMIPending = FALSE;
				Timings.NMITriggerPos = 0xffff;
				if (CPU.WaitingForInterrupt)
				{
					CPU.WaitingForInterrupt = FALSE;
					Registers.PCw++;
					CPU.Cycles += TWO_CYCLES + ONE_DOT_CYCLE / 2;
					while (CPU.Cycles >= CPU.NextEvent)
						S9xDoHEventProcessing();
				}

				CHECK_FOR_IRQ_CHANGE();
				S9xOpcode_NMI();
			}
		}

		if (CPU.Cycles >= Timings.NextIRQTimer && CPU.V_Counter < Timings.V_Max)
		{
			#ifdef DEBUGGER
			S9xTraceMessage ("Timer triggered\n");
			#endif

			S9xUpdateIRQPositions(false);
			CPU.IRQLine = TRUE;
		}

		if (CPU.IRQLine || CPU.IRQExternal)
		{
			if (CPU.WaitingForInterrupt)
			{
				CPU.WaitingForInterrupt = FALSE;
				CPU.Cycles += ONE_DOT_CYCLE;
				Registers.PCw++;
				CPU.Cycles += TWO_CYCLES + ONE_DOT_CYCLE / 2;
				while (CPU.Cycles >= CPU.NextEvent)
					S9xDoHEventProcessing();
			}

			if (!CheckFlag(IRQ))
			{
				/* The flag pushed onto the stack is the new value */
				CHECK_FOR_IRQ_CHANGE();
				S9xOpcode_IRQ();
			}
		}

		/* Change IRQ flag for instructions that set it only on last cycle */
		CHECK_FOR_IRQ_CHANGE();

	#ifdef DEBUGGER
		if ((CPU.Flags & BREAK_FLAG) && !(CPU.Flags & SINGLE_STEP_FLAG))
		{
			for (int Break = 0; Break != 6; Break++)
			{
				if (S9xBreakpoint[Break].Enabled &&
					S9xBreakpoint[Break].Bank == Registers.PB &&
					S9xBreakpoint[Break].Address == Registers.PCw)
				{
					if (S9xBreakpoint[Break].Enabled == 2)
						S9xBreakpoint[Break].Enabled = TRUE;
					else
						CPU.Flags |= DEBUG_MODE_FLAG;
				}
			}
		}

		if (CPU.Flags & DEBUG_MODE_FLAG)
			break;

		if (CPU.Flags & TRACE_FLAG)
			S9xTrace();

		if (CPU.Flags & SINGLE_STEP_FLAG)
		{
			CPU.Flags &= ~SINGLE_STEP_FLAG;
			CPU.Flags |= DEBUG_MODE_FLAG;
		}
	#endif

		if (CPU.Flags & SCAN_KEYS_FLAG)
		{
			break;
		}
		if (CPU.WaitingForInterrupt)
		{
			CPU.Cycles += ONE_CYCLE;
		#ifndef S9X_NO_IDLE_SKIP
			// The CPU waits in steps of ONE_CYCLE
			if (CPU.Cycles < CPU.NextEvent && CPU.Cycles < Timings.NextIRQTimer &&
				!CPU.NMIPending && !CPU.IRQLine && !CPU.IRQExternal && !Timings.IRQFlagChanging)
			{
				int32	left = (CPU.NextEvent < Timings.NextIRQTimer ? CPU.NextEvent : Timings.NextIRQTimer) - CPU.Cycles;

				left = (left + ONE_CYCLE - 1) / ONE_CYCLE * ONE_CYCLE;
			#ifdef __PSP__
				g_prof_idle_cycles += left;
			#endif
				CPU.Cycles += left;
			}
		#endif
			while (CPU.Cycles >= CPU.NextEvent)
				S9xDoHEventProcessing();
		}
		else
	#ifndef DEBUGGER
	execute:
	#endif
		{
			uint8				Op;
			struct	SOpcodes	*Opcodes;

			if (CPU.PCBase)
			{
				Op = CPU.PCBase[Registers.PCw];
				CPU.Cycles += CPU.MemSpeed;
				Opcodes = ICPU.S9xOpcodes;
			}
			else
			{
				Op = S9xGetByte(Registers.PBPC);
				OpenBus = Op;
				Opcodes = S9xOpcodesSlow;
			}

			// Instructions have at most 4 bytes, so look up the length only for
			// the last 4 of a block.
			if (!S9X_LIKELY((Registers.PCw & MEMMAP_MASK) < MEMMAP_BLOCK_SIZE - 4) &&
				(Registers.PCw & MEMMAP_MASK) + ICPU.S9xOpLengths[Op] >= MEMMAP_BLOCK_SIZE)
			{
				uint8	*oldPCBase = CPU.PCBase;

				CPU.PCBase = S9xGetBasePointer(ICPU.ShiftedPB + ((uint16) (Registers.PCw + 4)));
				if (oldPCBase != CPU.PCBase || (Registers.PCw & ~MEMMAP_MASK) == (0xffff & ~MEMMAP_MASK))
					Opcodes = S9xOpcodesSlow;
			}

			Registers.PCw++;
			(*Opcodes[Op].S9xOpcode)();
		}

		if (SA1Active && CPU.V_Counter < Timings.V_Max && !S9xSA1StillWaiting(CPU.Cycles * 3))
			S9xSA1MainLoop();
	}
}

void S9xMainLoop (void)
{
	if (CPU.Flags & SCAN_KEYS_FLAG)
	{
		CPU.Flags &= ~SCAN_KEYS_FLAG;
		S9xMovieUpdate();
	}

	// A state may have been loaded, or a cheat may have changed the code
	S9xForgetIdleLoops();

	if (Settings.SA1)
	{
		MainLoop<true>();
		S9xSA1LeaveIdleLoop();
	}
	else
		MainLoop<false>();

	S9xPackStatus();
}

static inline void S9xReschedule (void)
{
	switch (CPU.WhichEvent)
	{
		case HC_HBLANK_START_EVENT:
			CPU.WhichEvent = HC_HDMA_START_EVENT;
			CPU.NextEvent  = Timings.HDMAStart;
			break;

		case HC_HDMA_START_EVENT:
			CPU.WhichEvent = HC_HCOUNTER_MAX_EVENT;
			CPU.NextEvent  = Timings.H_Max;
			break;

		case HC_HCOUNTER_MAX_EVENT:
			CPU.WhichEvent = HC_HDMA_INIT_EVENT;
			CPU.NextEvent  = Timings.HDMAInit;
			break;

		case HC_HDMA_INIT_EVENT:
			CPU.WhichEvent = HC_RENDER_EVENT;
			CPU.NextEvent  = Timings.RenderPos;
			break;

		case HC_RENDER_EVENT:
			CPU.WhichEvent = HC_WRAM_REFRESH_EVENT;
			CPU.NextEvent  = Timings.WRAMRefreshPos;
			break;

		case HC_WRAM_REFRESH_EVENT:
			CPU.WhichEvent = HC_HBLANK_START_EVENT;
			CPU.NextEvent  = Timings.HBlankStart;
			break;
	}
}

void S9xDoHEventProcessing (void)
{
#ifdef DEBUGGER
	static char	eventname[7][32] =
	{
		"",
		"HC_HBLANK_START_EVENT",
		"HC_HDMA_START_EVENT  ",
		"HC_HCOUNTER_MAX_EVENT",
		"HC_HDMA_INIT_EVENT   ",
		"HC_RENDER_EVENT      ",
		"HC_WRAM_REFRESH_EVENT"
	};
#endif

#ifdef DEBUGGER
	if (Settings.TraceHCEvent)
		S9xTraceFormattedMessage("--- HC event processing  (%s)  expected HC:%04d  executed HC:%04d VC:%04d",
			eventname[CPU.WhichEvent], CPU.NextEvent, CPU.Cycles, CPU.V_Counter);
#endif

	switch (CPU.WhichEvent)
	{
		case HC_HBLANK_START_EVENT:
			S9xReschedule();
			break;

		case HC_HDMA_START_EVENT:
			S9xReschedule();

			if (PPU.HDMA && CPU.V_Counter <= PPU.ScreenHeight)
			{
			#ifdef DEBUGGER
				S9xTraceFormattedMessage("*** HDMA Transfer HC:%04d, Channel:%02x", CPU.Cycles, PPU.HDMA);
			#endif
				PPU.HDMA = S9xDoHDMA(PPU.HDMA);
			}

			break;

		case HC_HCOUNTER_MAX_EVENT:
			if (CPU.V_Counter < Timings.V_Max)
			{
				if (Settings.SuperFX)
				{
					if (!SuperFX.oneLineDone)
						S9xSuperFXExec();
					SuperFX.oneLineDone = FALSE;
				}

				S9xAPUEndScanline();
				CPU.Cycles -= Timings.H_Max;
				if (Timings.NMITriggerPos != 0xffff)
					Timings.NMITriggerPos -= Timings.H_Max;
				if (Timings.NextIRQTimer != 0x0fffffff)
					Timings.NextIRQTimer -= Timings.H_Max;
#ifndef ME_SOUND
				S9xAPUSetReferenceTime(CPU.Cycles);
#endif

				PPU.CentreXLatched = false;
				PPU.CentreYLatched = false;
				PPU.M7HOFSLatched = false;
				PPU.M7VOFSLatched = false;

				if (Settings.SA1)
				{
					S9xSA1CatchUp();
					SA1.Cycles -= Timings.H_Max * 3;
					SA1Wait.Until -= Timings.H_Max * 3;
				}
			}
			else
			{
				CPU.Cycles -= Timings.H_Max;
			}

			CPU.V_Counter++;

			// V ranges from 0 to Timings.V_Max - 1. On overclock, we go past that.
			if (CPU.V_Counter >= Timings.V_Max +
				(Settings.OverclockMode == 4 ? Settings.OverclockExtraScanlines : 0))
			{
				CPU.V_Counter = 0;

				// From byuu:
				// [NTSC]
				// interlace mode has 525 scanlines: 263 on the even frame, and 262 on the odd.
				// non-interlace mode has 524 scanlines: 262 scanlines on both even and odd frames.
				// [PAL] <PAL info is unverified on hardware>
				// interlace mode has 625 scanlines: 313 on the even frame, and 312 on the odd.
				// non-interlace mode has 624 scanlines: 312 scanlines on both even and odd frames.
				if (IPPU.Interlace && S9xInterlaceField())
					Timings.V_Max = Timings.V_Max_Master + 1;	// 263 (NTSC), 313?(PAL)
				else
					Timings.V_Max = Timings.V_Max_Master;		// 262 (NTSC), 312?(PAL)

				Memory.FillRAM[0x213F] ^= 0x80;
				PPU.RangeTimeOver = 0;

				// FIXME: reading $4210 will wait 2 cycles, then perform reading, then wait 4 more cycles.
				Memory.FillRAM[0x4210] = Model->_5A22;

				ICPU.Frame++;
				PPU.HVBeamCounterLatched = 0;
			}

			// From byuu:
			// In non-interlace mode, there are 341 dots per scanline, and 262 scanlines per frame.
			// On odd frames, scanline 240 is one dot short.
			// In interlace mode, there are always 341 dots per scanline. Even frames have 263 scanlines,
			// and odd frames have 262 scanlines.
			// Interlace mode scanline 240 on odd frames is not missing a dot.
			if (CPU.V_Counter == 240 && !IPPU.Interlace && S9xInterlaceField())	// V=240
				Timings.H_Max = Timings.H_Max_Master - ONE_DOT_CYCLE;	// HC=1360
			else
				Timings.H_Max = Timings.H_Max_Master;					// HC=1364

			if (Model->_5A22 == 2)
			{
				if (CPU.V_Counter != 240 || IPPU.Interlace || !S9xInterlaceField())	// V=240
				{
					if (Timings.WRAMRefreshPos == SNES_WRAM_REFRESH_HC_v2 - ONE_DOT_CYCLE)	// HC=534
						Timings.WRAMRefreshPos = SNES_WRAM_REFRESH_HC_v2;					// HC=538
					else
						Timings.WRAMRefreshPos = SNES_WRAM_REFRESH_HC_v2 - ONE_DOT_CYCLE;	// HC=534
				}
			}
			else
				Timings.WRAMRefreshPos = SNES_WRAM_REFRESH_HC_v1;

			if (CPU.V_Counter == PPU.ScreenHeight + FIRST_VISIBLE_LINE)	// VBlank starts from V=225(240).
			{
				S9xEndScreenRefresh();
				#ifdef DEBUGGER
					if (!(CPU.Flags & FRAME_ADVANCE_FLAG))
				#endif
				{
					S9xSyncSpeed();
				}

				CPU.Flags |= SCAN_KEYS_FLAG;
				Timings.IRQFlagChanging |= IRQ_END_FRAME;

				PPU.HDMA = 0;
				// Bits 7 and 6 of $4212 are computed when read in S9xGetPPU.
			#ifdef DEBUGGER
				missing.dma_this_frame = 0;
			#endif
				IPPU.MaxBrightness = PPU.Brightness;
				PPU.ForcedBlanking = (Memory.FillRAM[0x2100] >> 7) & 1;

				if (!PPU.ForcedBlanking)
				{
					PPU.OAMAddr = PPU.SavedOAMAddr;

					uint8	tmp = 0;

					if (PPU.OAMPriorityRotation)
						tmp = (PPU.OAMAddr & 0xFE) >> 1;
					if ((PPU.OAMFlip & 1) || PPU.FirstSprite != tmp)
					{
						PPU.FirstSprite = tmp;
						IPPU.OBJChanged = TRUE;
					}

					PPU.OAMFlip = 0;
				}

				// FIXME: writing to $4210 will wait 6 cycles.
				Memory.FillRAM[0x4210] = 0x80 | Model->_5A22;
				if (Memory.FillRAM[0x4200] & 0x80)
				{
#ifdef DEBUGGER
					if (Settings.TraceHCEvent)
					    S9xTraceFormattedMessage ("NMI Scheduled for next scanline.");
#endif
					// FIXME: triggered at HC=6, checked just before the final CPU cycle,
					// then, when to call S9xOpcode_NMI()?
					CPU.NMIPending = TRUE;
					Timings.NMITriggerPos = 6 + 6;
				}

			}

			if (CPU.V_Counter == PPU.ScreenHeight + 3)	// FIXME: not true
			{
				if (Memory.FillRAM[0x4200] & 1)
					S9xDoAutoJoypad();
			}

			if (CPU.V_Counter == FIRST_VISIBLE_LINE)	// V=1
				S9xStartScreenRefresh();



			S9xReschedule();

			break;

		case HC_HDMA_INIT_EVENT:
			S9xReschedule();

			if (CPU.V_Counter == 0)
			{
			#ifdef DEBUGGER
				S9xTraceFormattedMessage("*** HDMA Init     HC:%04d, Channel:%02x", CPU.Cycles, PPU.HDMA);
			#endif
				S9xStartHDMA();
			}

			break;

		case HC_RENDER_EVENT:
			if (CPU.V_Counter >= FIRST_VISIBLE_LINE && CPU.V_Counter <= PPU.ScreenHeight)
				RenderLine((uint8) (CPU.V_Counter - FIRST_VISIBLE_LINE));

			S9xReschedule();

			break;

		case HC_WRAM_REFRESH_EVENT:
		#ifdef DEBUGGER
			S9xTraceFormattedMessage("*** WRAM Refresh  HC:%04d", CPU.Cycles);
		#endif

			CPU.Cycles += SNES_WRAM_REFRESH_CYCLES;

			S9xReschedule();

			break;

		default:
			S9xMessage(S9X_FATAL_ERROR, 0, "Invalid H-event state.\n");
			abort();
			break;
	}

#ifdef DEBUGGER
	if (Settings.TraceHCEvent)
		S9xTraceFormattedMessage("--- HC event rescheduled (%s)  expected HC:%04d  current  HC:%04d",
			eventname[CPU.WhichEvent], CPU.NextEvent, CPU.Cycles);
#endif
}
