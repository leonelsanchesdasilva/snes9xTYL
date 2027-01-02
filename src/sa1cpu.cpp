/*****************************************************************************\
     Snes9x - Portable Super Nintendo Entertainment System (TM) emulator.
                This file is licensed under the Snes9x License.
   For further information, consult the LICENSE file in the root directory.
\*****************************************************************************/

#include "snes9x.h"
#include "memmap.h"

#define CPU								SA1
#define ICPU							SA1
#define Registers						SA1Registers
#define OpenBus							SA1OpenBus
#define S9xGetByte						S9xSA1GetByte
#define S9xGetWord						S9xSA1GetWord
#define S9xSetByte						S9xSA1SetByte
#define S9xSetWord						S9xSA1SetWord
#define S9xSetPCBase					S9xSA1SetPCBase
#define S9xOpcodesM1X1					S9xSA1OpcodesM1X1
#define S9xOpcodesM1X0					S9xSA1OpcodesM1X0
#define S9xOpcodesM0X1					S9xSA1OpcodesM0X1
#define S9xOpcodesM0X0					S9xSA1OpcodesM0X0
#define S9xOpcodesE1					S9xSA1OpcodesE1
#define S9xOpcodesSlow					S9xSA1OpcodesSlow
#define S9xOpcode_IRQ					S9xSA1Opcode_IRQ
#define S9xOpcode_NMI					S9xSA1Opcode_NMI
#define S9xUnpackStatus					S9xSA1UnpackStatus
#define S9xPackStatus					S9xSA1PackStatus
#define S9xFixCycles					S9xSA1FixCycles
#define Immediate8						SA1Immediate8
#define Immediate16						SA1Immediate16
#define Relative						SA1Relative
#define RelativeLong					SA1RelativeLong
#define Absolute						SA1Absolute
#define AbsoluteLong					SA1AbsoluteLong
#define AbsoluteIndirect				SA1AbsoluteIndirect
#define AbsoluteIndirectLong			SA1AbsoluteIndirectLong
#define AbsoluteIndexedIndirect			SA1AbsoluteIndexedIndirect
#define Direct							SA1Direct
#define DirectIndirectIndexed			SA1DirectIndirectIndexed
#define DirectIndirectIndexedLong		SA1DirectIndirectIndexedLong
#define DirectIndexedIndirect			SA1DirectIndexedIndirect
#define DirectIndexedX					SA1DirectIndexedX
#define DirectIndexedY					SA1DirectIndexedY
#define AbsoluteIndexedX				SA1AbsoluteIndexedX
#define AbsoluteIndexedY				SA1AbsoluteIndexedY
#define AbsoluteLongIndexedX			SA1AbsoluteLongIndexedX
#define DirectIndirect					SA1DirectIndirect
#define DirectIndirectLong				SA1DirectIndirectLong
#define StackRelative					SA1StackRelative
#define StackRelativeIndirectIndexed	SA1StackRelativeIndirectIndexed

#define SA1_OPCODES

#include "cpuops.cpp"

static void S9xSA1UpdateTimer (void);

/*
 Most of the time, the SA-1 waits in a short loop for the S-CPU to change a byte
 in memory. When it is at the same place again at the end of a time slice, one
 round is recorded: its instructions run as usual, but the memory they access is
 noted. If the round ends with the state it started with, and has only written
 what was there already, then the next rounds are the same. They are skipped until
 one of the bytes changes, an interrupt is due or an SA-1 register is written to.
 The cycles are counted for each instruction, so it all happens at the same time
 as without this.
*/

#define IDLE_MAX_LENGTH		16	// instructions
#define IDLE_MAX_BYTES		SA1_WAIT_MAX_BYTES
#define IDLE_PROBE_CALLS	8	// time slices until another place is tried
#define IDLE_RETRY_CALLS	32	// time slices to wait after it was no idle loop

enum { IDLE_NONE, IDLE_RECORDING, IDLE_SKIPPING };

struct SIdleState
{
	struct SSA1Registers	R;
	struct SOpcodes			*S9xOpcodes;
	uint8					*S9xOpLengths;
	uint8					*PCBase;
	uint32					ShiftedPB, ShiftedDB;
	int32					MemSpeed, MemSpeedx2;
	uint8					_Carry, _Zero, _Negative, _Overflow, OpenBus;
	uint32					WaitingForInterrupt;
};

static struct
{
	int			Mode;
	int			Position;			// next instruction
	int			Length;
	int32		Round;				// cycles
	bool		Timer;				// may it raise an interrupt?
	int32		HMax, VMax;			// where its counters wrap around
	uint32		ProbePC;
	int			Calls;
	uint16		Cycles[IDLE_MAX_LENGTH];
	struct SIdleState	State[IDLE_MAX_LENGTH + 1];	// before each instruction
}	Idle;

struct SSA1Wait		SA1Wait;
struct SSA1Ahead	SA1Ahead;

static void IdleSaveState (struct SIdleState *s)
{
	memset(s, 0, sizeof(*s));
	memcpy(&s->R, &SA1Registers, sizeof(s->R));
	s->S9xOpcodes = SA1.S9xOpcodes;
	s->S9xOpLengths = SA1.S9xOpLengths;
	s->PCBase = SA1.PCBase;
	s->ShiftedPB = SA1.ShiftedPB;
	s->ShiftedDB = SA1.ShiftedDB;
	s->MemSpeed = SA1.MemSpeed;
	s->MemSpeedx2 = SA1.MemSpeedx2;
	s->_Carry = SA1._Carry;
	s->_Zero = SA1._Zero;
	s->_Negative = SA1._Negative;
	s->_Overflow = SA1._Overflow;
	s->OpenBus = SA1OpenBus;
	s->WaitingForInterrupt = SA1.WaitingForInterrupt;
}

// Ends the skipping or recording. Has to be called before anything else reads or
// changes the state of the SA-1 CPU, its registers or its memory map.
void S9xSA1LeaveIdleLoop (void)
{
	if (Idle.Mode == IDLE_NONE && !SA1Wait.Pending)
		return;

	S9xSA1CatchUp();

	if (Idle.Mode == IDLE_SKIPPING)
	{
		const struct SIdleState	*s = &Idle.State[Idle.Position];

		memcpy(&SA1Registers, &s->R, sizeof(s->R));
		SA1.S9xOpcodes = s->S9xOpcodes;
		SA1.S9xOpLengths = s->S9xOpLengths;
		SA1.PCBase = s->PCBase;
		SA1.ShiftedPB = s->ShiftedPB;
		SA1.ShiftedDB = s->ShiftedDB;
		SA1.MemSpeed = s->MemSpeed;
		SA1.MemSpeedx2 = s->MemSpeedx2;
		SA1._Carry = s->_Carry;
		SA1._Zero = s->_Zero;
		SA1._Negative = s->_Negative;
		SA1._Overflow = s->_Overflow;
		SA1OpenBus = s->OpenBus;
		SA1.WaitingForInterrupt = s->WaitingForInterrupt;
	}

	Idle.Mode = IDLE_NONE;
	Idle.ProbePC = ~0;
	Idle.Calls = 0;
	SA1Wait.Active = FALSE;
}

// The same without changing the state, for when it has just been replaced
void S9xSA1ForgetIdleLoop (void)
{
	Idle.Mode = IDLE_NONE;
	Idle.ProbePC = ~0;
	Idle.Calls = 0;
	SA1Wait.Active = FALSE;
	SA1Wait.Pending = FALSE;
	SA1Ahead.Pending = FALSE;
}

// Adds a byte to those that must not change. False if it already did, or if
// there are too many.
static bool IdleWatch (const uint8 *p)
{
	for (int i = 0; i < SA1Wait.Bytes; i++)
		if (SA1Wait.Byte[i] == p)
			return (SA1Wait.Value[i] == *p);

	if (SA1Wait.Bytes == IDLE_MAX_BYTES)
		return (false);

	SA1Wait.Byte[SA1Wait.Bytes] = p;
	SA1Wait.Value[SA1Wait.Bytes++] = *p;
	return (true);
}

static inline bool IdleInROM (const uint8 *p)
{
	return (p >= Memory.ROM && p < Memory.ROM + CMemory::MAX_ROM_SIZE);
}

// Notes an access to one or two bytes. False if it may have an effect or give
// another result next time. A byte that is written to is watched as well: if its
// value changes, that is noticed when it is used again or at the end of the round.
static bool IdleAccess (uint32 address, bool8 one, s9xwrap_t wrap = WRAP_NONE, bool write = false)
{
	for (int i = 0; i < (one ? 1 : 2); i++)
	{
		if (i)
			address = (wrap == WRAP_BANK) ? ((address & 0xff0000) | ((address + 1) & 0xffff)) : address + 1;

		const uint32	block = (address & 0xffffff) >> MEMMAP_SHIFT;
		const uint8		*p = write ? SA1.WriteMap[block] : SA1.Map[block];

		if (p >= (const uint8 *) CMemory::MAP_LAST)
			p += address & 0xffff;
		else
		switch ((pint) p)
		{
			case CMemory::MAP_LOROM_SRAM:
			case CMemory::MAP_HIROM_SRAM:
			case CMemory::MAP_SA1RAM:
				p = Memory.SRAM + (address & 0x3ffff);
				break;

			case CMemory::MAP_BWRAM:
				p = SA1.BWRAM + (address & 0x1fff);
				break;

			default:
				return (false);
		}

		if (!write && IdleInROM(p))
			continue;

		if (!IdleWatch(p))
			return (false);
	}

	return (true);
}

// The same through a pointer in the direct page
static bool IdleAccessIndirect (uint32 direct, bool isLong, uint16 index, bool8 one)
{
	if (!IdleAccess(direct, FALSE, WRAP_BANK) || (isLong && !IdleAccess((direct + 2) & 0xffff, TRUE)))
		return (false);

	// It is in plain memory, so reading it only takes time
	const int32	cycles = SA1.Cycles;
	uint32		address = S9xSA1GetWord(direct, WRAP_BANK);

	address |= isLong ? S9xSA1GetByte((direct + 2) & 0xffff) << 16 : SA1.ShiftedDB;
	SA1.Cycles = cycles;
	return (IdleAccess(address + index, one));
}

static inline bool IdlePush (bool8 one)
{
	return (IdleAccess((Registers.S.W - (one ? 0 : 1)) & 0xffff, one, WRAP_BANK, true));
}

// Notes what the next instruction accesses. False if it can't be in an idle loop.
static bool IdleCheckInstruction (void)
{
	const uint8		*code = SA1.PCBase + Registers.PCw;
	const uint8		Op = code[0];
	const int		length = SA1.S9xOpLengths[Op];

	if ((Registers.PCw & MEMMAP_MASK) + length >= MEMMAP_BLOCK_SIZE || CheckEmulation())
		return (false);

	if (!IdleInROM(code))
		for (int i = 0; i < length; i++)
			if (!IdleWatch(code + i))
				return (false);

	const bool8		M = CheckMemory() != 0, X = CheckIndex() != 0;
	const uint32	direct = (Registers.D.W + code[1]) & 0xffff;
	const uint32	word = code[1] | (code[2] << 8);
	const uint32	absolute = SA1.ShiftedDB + word;
	const uint32	absolutelong = word | (code[3] << 16);
	const uint32	indexed = (word + Registers.X.W) & 0xffff;

	switch (Op)
	{
		// Only registers, or a jump
		case 0x0a: case 0x4a: case 0x2a: case 0x6a: case 0x1a: case 0x3a:	// ASL LSR ROL ROR INC DEC A
		case 0xe8: case 0xc8: case 0xca: case 0x88:							// INX INY DEX DEY
		case 0xaa: case 0xa8: case 0x8a: case 0x98: case 0x9b: case 0xbb:	// TAX TAY TXA TYA TXY TYX
		case 0x18: case 0x38: case 0xb8: case 0xeb: case 0xea: case 0xcb:	// CLC SEC CLV XBA NOP WAI
		case 0x09: case 0x29: case 0x49: case 0x89: case 0xa9: case 0xc9:	// ORA AND EOR BIT LDA CMP #
		case 0xa0: case 0xa2: case 0xc0: case 0xe0:							// LDY LDX CPY CPX #
		case 0x10: case 0x30: case 0x50: case 0x70: case 0x90: case 0xb0:	// branches
		case 0xd0: case 0xf0: case 0x80: case 0x82: case 0x4c:				// BNE BEQ BRA BRL JMP
			return (true);

		case 0xc2: case 0xe2:												// REP SEP
			return (!(code[1] & IRQ));

		case 0x05: case 0x24: case 0x25: case 0x45: case 0xa5: case 0xc5:	// ORA BIT AND EOR LDA CMP dp
			return (IdleAccess(direct, M, WRAP_BANK));
		case 0xa4: case 0xa6: case 0xc4: case 0xe4:							// LDY LDX CPY CPX dp
			return (IdleAccess(direct, X, WRAP_BANK));
		case 0x0d: case 0x2c: case 0x2d: case 0x4d: case 0xad: case 0xcd:	// ORA BIT AND EOR LDA CMP abs
			return (IdleAccess(absolute, M));
		case 0xac: case 0xae: case 0xcc: case 0xec:							// LDY LDX CPY CPX abs
			return (IdleAccess(absolute, X));
		case 0xbd:															// LDA abs,X
			return (IdleAccess(absolute + Registers.X.W, M));
		case 0xaf: case 0xcf:												// LDA CMP long
			return (IdleAccess(absolutelong, M));
		case 0xbf:															// LDA long,X
			return (IdleAccess(absolutelong + Registers.X.W, M));
		case 0xb2: case 0xd2:												// LDA CMP (dp)
			return (IdleAccessIndirect(direct, false, 0, M));
		case 0xa7: case 0xc7:												// LDA CMP [dp]
			return (IdleAccessIndirect(direct, true, 0, M));
		case 0xb7: case 0xd7:												// LDA CMP [dp],Y
			return (IdleAccessIndirect(direct, true, Registers.Y.W, M));

		case 0x85: return (IdleAccess(direct, M, WRAP_BANK, true));	// STA dp
		case 0x86: return (IdleAccess(direct, X, WRAP_BANK, true));	// STX dp
		case 0x84: return (IdleAccess(direct, X, WRAP_BANK, true));	// STY dp
		case 0x64: return (IdleAccess(direct, M, WRAP_BANK, true));				// STZ dp
		case 0x8d: return (IdleAccess(absolute, M, WRAP_NONE, true));	// STA abs
		case 0x8e: return (IdleAccess(absolute, X, WRAP_NONE, true));	// STX abs
		case 0x8c: return (IdleAccess(absolute, X, WRAP_NONE, true));	// STY abs
		case 0x9c: return (IdleAccess(absolute, M, WRAP_NONE, true));				// STZ abs

		case 0x48: return (IdlePush(M));							// PHA
		case 0xda: return (IdlePush(X));							// PHX
		case 0x5a: return (IdlePush(X));							// PHY
		case 0x68:																// PLA
			return (IdleAccess((Registers.S.W + 1) & 0xffff, M, WRAP_BANK));
		case 0xfa: case 0x7a:													// PLX PLY
			return (IdleAccess((Registers.S.W + 1) & 0xffff, X, WRAP_BANK));
		case 0x60:																// RTS
			return (IdleAccess((Registers.S.W + 1) & 0xffff, FALSE, WRAP_BANK));
		case 0x20:																// JSR abs
			return (IdlePush(FALSE));
		case 0xfc:																// JSR (abs,X)
			return (IdlePush(FALSE) && IdleAccess(SA1.ShiftedPB | indexed, FALSE, WRAP_BANK));
		case 0x7c:																// JMP (abs,X)
			return (IdleAccess(SA1.ShiftedPB | indexed, FALSE, WRAP_BANK));
		case 0x6c:																// JMP (abs)
			return (IdleAccess(word, FALSE, WRAP_BANK));

		default:
			return (false);
	}
}

static inline bool IdleUnchanged (void)
{
	for (int i = 0; i < SA1Wait.Bytes; i++)
		if (*SA1Wait.Byte[i] != SA1Wait.Value[i])
			return (false);
	return (true);
}

// Whether S9xSA1MainLoop would do anything else than run instructions
static inline bool IdleInterruptDue (void)
{
	const uint8	control = Memory.FillRAM[0x2200], clear = Memory.FillRAM[0x220b];

	if (control & (0x60 | (0x10 & ~clear)))
		return (true);
	return (((Memory.FillRAM[0x220a] & 0x60) | (control & 0x80)) & ~clear && !SA1CheckFlag(IRQ));
}

static inline void IdleSkip (int32 cycles)
{
	int32	now = SA1.Cycles;
	int		position = Idle.Position;

	while (now < cycles)
	{
		if (position == 0)
			while (now + Idle.Round <= cycles)
				now += Idle.Round;
		if (now >= cycles)
			break;

		now += Idle.Cycles[position];
		if (++position == Idle.Length)
			position = 0;
	}

	SA1.Cycles = now;
	Idle.Position = position;
}

static void PassTime (int32 hMax, int32 vMax);

void S9xSA1PassTime (void)
{
	const bool	linear = (Memory.FillRAM[0x2210] & 0x80) != 0;

	PassTime(linear ? 0x800 : Timings.H_Max_Master, linear ? 0x200 : Timings.V_Max_Master);
}

// Adds up the time for which S9xSA1StillWaiting was true. Several small steps of
// the H counter have the same result as a large one.
void S9xSA1CatchUp (void)
{
	if (!SA1Wait.Pending)
		return;
	SA1Wait.Pending = FALSE;

	IdleSkip(SA1Wait.Until);
	PassTime(Idle.HMax, Idle.VMax);
}

static void PassTime (int32 hMax, int32 vMax)
{
	int32	h = SA1.HCounter + SA1.Cycles - SA1.PrevCycles;

	while (h >= hMax)
	{
		h -= hMax;
		if (++SA1.VCounter >= vMax)
			SA1.VCounter = 0;
	}

	SA1.HCounter = h;
	SA1.PrevCycles = SA1.Cycles;
}

static void IdleRecord (int32 cycles)
{
	while (SA1.Cycles < cycles)
	{
		if (Idle.Length == IDLE_MAX_LENGTH || !SA1.PCBase || !IdleCheckInstruction())
		{
			Idle.Mode = IDLE_NONE;
			Idle.ProbePC = ~0;
			Idle.Calls = -IDLE_RETRY_CALLS;
			return;
		}

		const int32	before = SA1.Cycles;
		const uint8	Op = SA1OpenBus = SA1.PCBase[Registers.PCw];

		SA1.Cycles += SA1.MemSpeed;
		Registers.PCw++;
		(*SA1.S9xOpcodes[Op].S9xOpcode)();

		Idle.Cycles[Idle.Length++] = SA1.Cycles - before;
		Idle.Round += SA1.Cycles - before;
		IdleSaveState(&Idle.State[Idle.Length]);

		if (!memcmp(&Idle.State[Idle.Length], &Idle.State[0], sizeof(Idle.State[0])) && IdleUnchanged())
		{
			Idle.Mode = IDLE_SKIPPING;
			Idle.Position = 0;
			Idle.Timer = (Memory.FillRAM[0x2210] & 0x03) != 0;
			Idle.HMax = (Memory.FillRAM[0x2210] & 0x80) ? 0x800 : Timings.H_Max_Master;
			Idle.VMax = (Memory.FillRAM[0x2210] & 0x80) ? 0x200 : Timings.V_Max_Master;
			IdleSkip(cycles);
			return;
		}
	}
}

static void SA1Run (void) __attribute__((noinline));
static void SA1Execute (int32 cycles);
static bool AheadDeliver (void) __attribute__((noinline));

void S9xSA1MainLoop (void)
{
	if (SA1Ahead.Pending && AheadDeliver())
		return;

	S9xSA1CatchUp();

	if (Idle.Mode == IDLE_SKIPPING)
	{
		if (IdleUnchanged())
		{
			#undef CPU
			const int32	cycles = CPU.Cycles * 3;
			#define CPU SA1

			// While the timer is off, only a write to a register can cause an
			// interrupt, and that ends the skipping.
			if (!Idle.Timer)
			{
				IdleSkip(cycles);

				// As in S9xSA1UpdateTimer
				SA1.PrevHCounter = SA1.HCounter;
				SA1.HCounter += SA1.Cycles - SA1.PrevCycles;
				if (SA1.HCounter >= Idle.HMax)
				{
					SA1.HCounter -= Idle.HMax;
					SA1.PrevHCounter -= Idle.HMax;
					if (++SA1.VCounter >= Idle.VMax)
						SA1.VCounter = 0;
				}

				SA1.PrevCycles = SA1.Cycles;
				SA1.TimerIRQLastState = FALSE;

				SA1Wait.Until = cycles;
				SA1Wait.Active = SA1.HCounter < Idle.HMax;
				return;
			}

			if (!IdleInterruptDue())
			{
				IdleSkip(cycles);
				S9xSA1UpdateTimer();
				return;
			}
		}

		S9xSA1LeaveIdleLoop();
	}

	SA1Run();
}

static void SA1Run (void)
{
	if (Idle.Mode == IDLE_RECORDING && IdleInterruptDue())
		S9xSA1LeaveIdleLoop();

	if (Memory.FillRAM[0x2200] & 0x60)
	{
		SA1.Cycles += 6; // FIXME
		S9xSA1UpdateTimer();
		return;
	}

	// SA-1 NMI
	if ((Memory.FillRAM[0x2200] & 0x10) && !(Memory.FillRAM[0x220b] & 0x10))
	{
		Memory.FillRAM[0x2301] |= 0x10;
		Memory.FillRAM[0x220b] |= 0x10;

		if (SA1.WaitingForInterrupt)
		{
			SA1.WaitingForInterrupt = FALSE;
			SA1Registers.PCw++;
		}

		S9xSA1Opcode_NMI();
	}
	else
	if (!SA1CheckFlag(IRQ))
	{
		// SA-1 Timer IRQ
		if ((Memory.FillRAM[0x220a] & 0x40) && !(Memory.FillRAM[0x220b] & 0x40))
		{
			Memory.FillRAM[0x2301] |= 0x40;

			if (SA1.WaitingForInterrupt)
			{
				SA1.WaitingForInterrupt = FALSE;
				SA1Registers.PCw++;
			}

			S9xSA1Opcode_IRQ();
		}
		else
		// SA-1 DMA IRQ
		if ((Memory.FillRAM[0x220a] & 0x20) && !(Memory.FillRAM[0x220b] & 0x20))
		{
			Memory.FillRAM[0x2301] |= 0x20;

			if (SA1.WaitingForInterrupt)
			{
				SA1.WaitingForInterrupt = FALSE;
				SA1Registers.PCw++;
			}

			S9xSA1Opcode_IRQ();
		}
		else
		// SA-1 IRQ
		if ((Memory.FillRAM[0x2200] & 0x80) && !(Memory.FillRAM[0x220b] & 0x80))
		{
			Memory.FillRAM[0x2301] |= 0x80;

			if (SA1.WaitingForInterrupt)
			{
				SA1.WaitingForInterrupt = FALSE;
				SA1Registers.PCw++;
			}

			S9xSA1Opcode_IRQ();
		}
	}

	#undef CPU
	int cycles = CPU.Cycles * 3;
	#define CPU SA1

	if (Idle.Mode == IDLE_NONE)
	{
		if (Registers.PBPC == Idle.ProbePC)
		{
			Idle.Mode = IDLE_RECORDING;
			Idle.Length = SA1Wait.Bytes = Idle.Round = 0;
			IdleSaveState(&Idle.State[0]);
		}
		else
		if (++Idle.Calls >= IDLE_PROBE_CALLS)
		{
			Idle.Calls = 0;
			Idle.ProbePC = Registers.PBPC;
		}
	}

	if (Idle.Mode == IDLE_RECORDING)
		IdleRecord(cycles);

	SA1Execute(cycles);
	S9xSA1UpdateTimer();
}

static inline void SA1Step (void) __attribute__((always_inline));

static inline void SA1Step (void)
{
#ifdef DEBUGGER
	if (SA1.Flags & TRACE_FLAG)
		S9xSA1Trace();
#endif

	uint8				Op;
	struct SOpcodes	*Opcodes;

	if (SA1.PCBase)
	{
		SA1OpenBus = Op = SA1.PCBase[Registers.PCw];
		Opcodes = SA1.S9xOpcodes;
		SA1.Cycles += SA1.MemSpeed;
	}
	else
	{
		Op = S9xSA1GetByte(Registers.PBPC);
		Opcodes = S9xOpcodesSlow;
	}

	// Instructions have at most 4 bytes, so look up the length only for the last 4 of
	// a block
	if (!S9X_LIKELY((SA1Registers.PCw & MEMMAP_MASK) < MEMMAP_BLOCK_SIZE - 4) &&
		(SA1Registers.PCw & MEMMAP_MASK) + SA1.S9xOpLengths[Op] >= MEMMAP_BLOCK_SIZE)
	{
		uint32	oldPC = SA1Registers.PBPC;
		S9xSA1SetPCBase(SA1Registers.PBPC);
		SA1Registers.PBPC = oldPC;
		Opcodes = S9xSA1OpcodesSlow;
	}

	Registers.PCw++;
	(*Opcodes[Op].S9xOpcode)();
}

// Runs at least one instruction, up to the given time or until one writes to a register.
// Returns when the last one started.
static int32 SA1Steps (int32 cycles) __attribute__((noinline));

static int32 SA1Steps (int32 cycles)
{
	int32	at;

	SA1Ahead.Stop = FALSE;
	do
	{
		at = SA1.Cycles;
		SA1Step();
	}
	while (SA1.Cycles < cycles && !SA1Ahead.Stop);

	return (at);
}

static void SA1Execute (int32 cycles)
{
	// Only a write to a register can stop the SA-1
	while (SA1.Cycles < cycles && !S9xSA1IsStopped())
		SA1Steps(cycles);
}

// Runs the SA-1 up to the given time, while the main CPU does nothing but to read the
// watched bytes. Returns false if that is not possible now. SA1Ahead.Pending is set if
// it had to stop, at SA1Ahead.At. What changed is undone until AheadDeliver.
bool S9xSA1RunAhead (int32 cycles, const uint8 *const *watched, const uint8 *values, int count)
{
	const uint8	control = Memory.FillRAM[0x2200];

	// Interrupts depend on when S9xSA1MainLoop is called
	if (SA1Ahead.Pending || Idle.Mode != IDLE_NONE || (Memory.FillRAM[0x2210] & 0x03) || (control & 0x60) ||
		((Memory.FillRAM[0x220a] & 0x60) | (control & 0x90)) & ~Memory.FillRAM[0x220b])
		return (false);

	#undef CPU
	const bool8	irq = CPU.IRQExternal;
	#define CPU SA1

	int32		at = 0;
	bool		stop = false, memory = false;

	for (int i = 0; i < count; i++)
		memory |= (size_t) (watched[i] - (Memory.FillRAM + 0x2200)) >= 0x200;

	SA1Ahead.Stop = FALSE;
	SA1Ahead.Running = TRUE;

	// Registers only change with a write to one
	if (!memory && SA1.Cycles < cycles)
	{
		at = SA1Steps(cycles);
		stop = SA1Ahead.Stop;
	}

	while (SA1.Cycles < cycles && !stop)
	{
		at = SA1.Cycles;
		SA1Step();
		stop = SA1Ahead.Stop;
		for (int i = 0; i < count; i++)
			stop |= *watched[i] != values[i];
	}

	SA1Ahead.Running = FALSE;
	S9xSA1PassTime();
	SA1.TimerIRQLastState = FALSE;

	if (stop)
	{
		SA1Ahead.Pending = TRUE;
		SA1Ahead.At = at;
		SA1Ahead.Bytes = count;
		for (int i = 0; i < count; i++)
		{
			SA1Ahead.Byte[i] = (uint8 *) watched[i];
			SA1Ahead.Value[i] = *watched[i];
		}
		for (int i = 0; i < count; i++)
			*SA1Ahead.Byte[i] = values[i];

		#undef CPU
		SA1Ahead.IRQExternal = CPU.IRQExternal;
		CPU.IRQExternal = irq;
		#define CPU SA1
	}

	return (true);
}

// Is the main CPU still before the point where the SA-1 stopped?
static bool AheadDeliver (void)
{
	#undef CPU
	const int32	cycles = CPU.Cycles * 3;

	if (cycles <= SA1Ahead.At)
		return (true);

	SA1Ahead.Pending = FALSE;
	for (int i = 0; i < SA1Ahead.Bytes; i++)
		*SA1Ahead.Byte[i] = SA1Ahead.Value[i];
	CPU.IRQExternal = SA1Ahead.IRQExternal;
	#define CPU SA1

	// The rest of this time slice. An interrupt has to wait for the next one.
	SA1Execute(cycles);
	S9xSA1UpdateTimer();
	return (true);
}

// The stopped SA-1 takes 6 cycles for each call of S9xSA1MainLoop
void S9xSA1PassStopped (int32 calls)
{
	S9xSA1LeaveIdleLoop();
	SA1.Cycles += calls * 6;
	S9xSA1PassTime();
}

static void S9xSA1UpdateTimer (void) // FIXME
{
	SA1.PrevHCounter = SA1.HCounter;

	if (Memory.FillRAM[0x2210] & 0x80)
	{
		SA1.HCounter += (SA1.Cycles - SA1.PrevCycles);
		if (SA1.HCounter >= 0x800)
		{
			SA1.HCounter -= 0x800;
			SA1.PrevHCounter -= 0x800;
			if (++SA1.VCounter >= 0x200)
				SA1.VCounter = 0;
		}
	}
	else
	{
		SA1.HCounter += (SA1.Cycles - SA1.PrevCycles);
		if (SA1.HCounter >= Timings.H_Max_Master)
		{
			SA1.HCounter -= Timings.H_Max_Master;
			SA1.PrevHCounter -= Timings.H_Max_Master;
			if (++SA1.VCounter >= Timings.V_Max_Master)
				SA1.VCounter = 0;
		}
	}

	SA1.PrevCycles = SA1.Cycles;

	if (S9X_LIKELY(!(Memory.FillRAM[0x2210] & 0x03)))
	{
		SA1.TimerIRQLastState = FALSE;
		return;
	}

	bool8	thisIRQ = Memory.FillRAM[0x2210] & 0x03;

	if (Memory.FillRAM[0x2210] & 0x01)
	{
		if (SA1.PrevHCounter >= SA1.HTimerIRQPos * ONE_DOT_CYCLE || SA1.HCounter < SA1.HTimerIRQPos * ONE_DOT_CYCLE)
			thisIRQ = FALSE;
	}

	if (Memory.FillRAM[0x2210] & 0x02)
	{
		if (SA1.VCounter != SA1.VTimerIRQPos * ONE_DOT_CYCLE)
			thisIRQ = FALSE;
	}

	// SA-1 Timer IRQ control
	if (!SA1.TimerIRQLastState && thisIRQ)
	{
		Memory.FillRAM[0x2301] |= 0x40;
		if (Memory.FillRAM[0x220a] & 0x40)
		{
			Memory.FillRAM[0x220b] &= ~0x40;
		#ifdef DEBUGGER
			S9xTraceFormattedMessage("--- SA-1 Timer IRQ triggered  prev HC:%04d  curr HC:%04d  HTimer:%d Pos:%04d  VTimer:%d Pos:%03d",
				SA1.PrevHCounter, SA1.HCounter,
				(Memory.FillRAM[0x2210] & 0x01) ? 1 : 0, SA1.HTimerIRQPos * ONE_DOT_CYCLE,
				(Memory.FillRAM[0x2210] & 0x02) ? 1 : 0, SA1.VTimerIRQPos);
		#endif
		}
	}

	SA1.TimerIRQLastState = thisIRQ;
}
