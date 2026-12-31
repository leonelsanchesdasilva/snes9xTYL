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
	if (CPU.NMIPending || CPU.IRQLine || CPU.IRQExternal || Timings.IRQFlagChanging)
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

// True if the CPU itself (in an interrupt handler), DMA or an H-event is the
// only thing that can change what this address reads as: work RAM, plus
// $4210-$4212. APU ports and coprocessor-shared memory must not be added here.
static inline bool IdleAddress (uint32 address)
{
	uint32	bank = (address >> 16) & 0xff;

	address &= 0xffff;
	if (bank == 0x7e || bank == 0x7f)
		return (true);
	if (bank & 0x40)
		return (false);
	return (address < 0x2000 || (address >= 0x4210 && address <= 0x4212) || (Settings.SuperFX && address == 0x3030));
}

// Called on a taken short backward branch. If the loop body only loads and
// compares idle addresses, every pass gives the same result until the next
// event, so go straight there. Any other instruction rejects the loop.
void S9xCheckIdleLoop (uint16 target)
{
	if (!CPU.PCBase)
		return;

	const uint8	*body = CPU.PCBase + target;
	int			left = (int) Registers.PCw - (int) target - 2;

	while (left > 0)
	{
		int		length;
		uint32	address;

		switch (*body)
		{
			case 0x24: case 0xa4: case 0xa5: case 0xa6:		// BIT LDY LDA LDX dp
			case 0xc4: case 0xc5: case 0xe4:				// CPY CMP CPX dp
				length = 2;
				address = (Registers.D.W + body[1]) & 0xffff;
				break;

			case 0x2c: case 0xac: case 0xad: case 0xae:		// BIT LDY LDA LDX abs
			case 0xcc: case 0xcd: case 0xec:				// CPY CMP CPX abs
				length = 3;
				address = ICPU.ShiftedDB | body[1] | (body[2] << 8);
				break;

			case 0xaf: case 0xcf:							// LDA CMP long
				length = 4;
				address = body[1] | (body[2] << 8) | (body[3] << 16);
				break;

			case 0x29: case 0x89: case 0xc9:				// AND BIT CMP #
				length = CheckMemory() ? 2 : 3;
				address = 0;
				break;

			case 0xc0: case 0xe0:							// CPY CPX #
				length = CheckIndex() ? 2 : 3;
				address = 0;
				break;

			default:
				return;
		}

		if (!IdleAddress(address))
			return;

		body += length;
		left -= length;
	}

	if (left == 0)
		S9xSkipToNextEvent();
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
		// of a frame and WAI.
		if (S9X_LIKELY(!(CPU.Pending | Timings.IRQFlagChanging | (CPU.Flags & SCAN_KEYS_FLAG)) && CPU.Cycles < Timings.NextIRQTimer))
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
			int32	before = CPU.Cycles;

			S9xSkipToNextEvent();
			if (CPU.Cycles == before)
				CPU.Cycles += ONE_CYCLE;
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

		if (SA1Active && CPU.V_Counter < Timings.V_Max)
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
					SA1.Cycles -= Timings.H_Max * 3;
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
