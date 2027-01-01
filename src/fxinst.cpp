/*****************************************************************************\
     Snes9x - Portable Super Nintendo Entertainment System (TM) emulator.
                This file is licensed under the Snes9x License.
   For further information, consult the LICENSE file in the root directory.
\*****************************************************************************/

#include "snes9x.h"
#include "fxinst.h"
#include "fxemu.h"

/*
 The GSU interpreter is a single function, so that the state every instruction
 needs (program counter, pipe, prefixes, condition flags, cycle count) stays in
 host registers instead of going through the GSU structure in memory.

 Instructions that differ only in the register or immediate value in the low
 4 bits of the opcode share one handler. That keeps the whole interpreter
 small enough for the 16 KB instruction cache of the PSP.

 Codes used:
   rn   = a GSU register (r0 - r15)
   #n   = 4 bit immediate value
   #pp  = 8 bit immediate value
   (yy) = 8 bit word address (0x0000 - 0x01fe)
   #xx  = 16 bit immediate value
   (xx) = 16 bit address (0x0000 - 0xffff)
*/

#define PREFIXES		(FLG_ALT1 | FLG_ALT2 | FLG_B)

// Two bitplanes of a tile row are two consecutive bytes, accessed as one halfword
typedef uint16 __attribute__((may_alias))	planes_t;

static const uint8 __attribute__((aligned(2)))	planePairs[4][2] =
{
	{ 0x00, 0x00 }, { 0xff, 0x00 }, { 0x00, 0xff }, { 0xff, 0xff }
};

static inline void fx_setPlanes (uint8 *row, uint32 color, uint32 mask)
{
	planes_t	*p = (planes_t *) row;
	uint32		old = *p;

	*p = old ^ ((old ^ *(const planes_t *) planePairs[color & 3]) & mask);
}

static inline uint32 fx_getPlanes (const uint8 *row, uint32 bit)
{
	return ((row[0] >> bit) & 1) | (((row[1] >> bit) & 1) << 1);
}

// Operand n of the opcode, as an immediate value or a register. op is the opcode
// times 4, the size of the registers and, on the PSP, of an opcode table entry.
#define N				((op >> 2) & 15)
#define RN				(*(uint32 *) ((uint8 *) G->avReg + (op & 0x3c)))

// Memory access
#define RAMBYTE(adr)	(G->pvRamBank[USEX16(adr)])
#define CYC(n)			(left -= (n))
#define LOADR14			(G->vRomBuffer = G->pvRomBank[USEX16(G->avReg[14])])

// Read the byte at the program counter into the pipe, charging the per-byte
// fetch cost: 1-2 cycles from the GSU cache (plus the fill of a 16-byte line
// the first time), 5-6 from ROM/RAM.
#define FETCH_ANYWHERE \
{ \
	uint32	fetchOffset = USEX16(pc - G->vCacheBaseReg); \
	pipe = prgBank[USEX16(pc)]; \
	if (G->bCacheActive && fetchOffset < 512) \
	{ \
		if (!((G->vCacheMask >> (fetchOffset >> 4)) & 1)) \
		{ \
			G->vCacheMask |= 1U << (fetchOffset >> 4); \
			CYC(G->vCostMem << 4); \
		} \
		CYC(G->vCostCache); \
	} \
	else \
		CYC(G->vCostMem); \
}

// Nearly all fetches are from a window of addresses that cost the same, see
// new_window
#define IN_WINDOW		__builtin_expect(pc - windowStart < windowSize, 1)

#define FETCH_IN_WINDOW \
{ \
	pipe = prgBank[pc]; \
	CYC(windowCost); \
}

// For common instructions, loads to R14 and R15 use FETCH_ANYWHERE to save code
#define FETCH \
{ \
	if (IN_WINDOW) \
		FETCH_IN_WINDOW \
	else \
		FETCH_ANYWHERE \
}

#define CLEAR_PREFIXES \
	table = TABLE_ALT0; \
	sreg = dreg = &G->avReg[0]

// End an instruction that does not write to the destination register
#define DONE \
	{ CLEAR_PREFIXES; pc++; goto next; }

// End an instruction by writing to the destination register. A write to R14
// reloads the ROM buffer, a write to R15 is a jump.
#define WRITE(value) \
	{ \
		pc++; \
		*dreg = (value); \
		if (__builtin_expect(dreg >= &G->avReg[14], 0)) \
			goto wrote_r14_r15; \
		CLEAR_PREFIXES; \
		goto next; \
	}

#define WRITE_SZ(value) \
	{ sign = zero = (value); WRITE(sign); }

// Turn the cache on at the program counter
#define START_CACHE \
	{ \
		G->vCacheFlags = 0; \
		G->vCacheMask = 0; \
		G->vCacheBaseReg = pc & 0xfff0; \
		G->bCacheActive = TRUE; \
		windowSize = 0; \
	}

// The interpreter reads its opcode table, the registers and the game's code for
// every instruction. The PSP's data cache only holds two lines with the same
// address bits, so the table and the registers should not overlap in it. Being in
// the same section of this file, the 2 KB of registers directly follow the 8 KB
// of tables. The cache repeats every 8 KB, so they overlap the first 2 KB of the
// tables, and those are for prefixes that games hardly use. The table can't be
// const then, as the registers aren't.
struct FxRegs_s	GSU;
#ifdef S9X_USE_GP
#define FX_TABLE	const void *
#else
#define FX_TABLE	const void * const
#endif

// The loops that Yoshi's Island draws rotated and scaled pictures with, from the
// instruction after merge to the delay slot of the branch back to merge. R7 and
// R8 are the coordinates in the texture, R4 its address, R5 the step.
#define TEXTURE_LOOP_MAX	10

static const uint8	textureLoops[2][TEXTURE_LOOP_MAX] =
{
	// to r14, add r4, with r8, sub r5, getc, bpl merge, plot
	{ 0x1e, 0x54, 0x28, 0x65, 0xdf, 0x0a, 0xf8, 0x4c },
	// to r14, add r4, with r8, add r5, from r3, sub r8, getc, bpl merge, plot
	{ 0x1e, 0x54, 0x28, 0x55, 0xb3, 0x68, 0xdf, 0x0a, 0xf6, 0x4c }
};

static const uint32	textureLoopSize[2] = { 8, 10 };

// Bits 0-3 of a color in the top bit of 4 bytes
static const uint32	colorPlanes[16] =
{
	0x00000000, 0x00000001, 0x00000100, 0x00000101, 0x00010000, 0x00010001, 0x00010100, 0x00010101,
	0x01000000, 0x01000001, 0x01000100, 0x01000101, 0x01010000, 0x01010001, 0x01010100, 0x01010101
};

// Returns the number of the loop that follows a merge instruction before pc, or
// -1. All of it has to be in the GSU cache, so that every byte costs the same,
// and in ROM, so that it does not change.
static int fx_findTextureLoop (const struct FxRegs_s *G)
{
	const uint32	pc = USEX16(G->avReg[15]);
	const uint32	offset = USEX16(pc - 1 - G->vCacheBaseReg);

	if (!G->bCacheActive || offset + TEXTURE_LOOP_MAX >= 512 || pc + TEXTURE_LOOP_MAX > 0xffff)
		return (-1);

	if ((G->vPrgBankReg & 0x7c) == 0x70 || (G->vRomBankReg & 0x7c) == 0x70)
		return (-1);

	for (int n = 0; n < 2; n++)
	{
		const uint32	lines = (1U << (offset >> 4)) | (1U << ((offset + textureLoopSize[n]) >> 4));

		if ((G->vCacheMask & lines) == lines && !memcmp(G->pvPrgBank + pc, textureLoops[n], textureLoopSize[n]))
			return (n);
	}

	return (-1);
}

// Writes the last pixels of a tile row. The most recent one, at column x, is in
// bit 0 of each byte.
static inline void fx_flushPixels (uint8 *row, uint32 x, uint32 low, uint32 high, uint32 mask, uint32 mode)
{
	const uint32	shift = 7 - (x & 7);
	planes_t		*p = (planes_t *) row;

	mask = (mask << shift) * 0x0101;
	low <<= shift;
	high <<= shift;

	p[0] ^= (p[0] ^ low) & mask;
	if (mode)
	{
		p[8] ^= (p[8] ^ (low >> 16)) & mask;
		if (mode == 3)
		{
			p[16] ^= (p[16] ^ high) & mask;
			p[24] ^= (p[24] ^ (high >> 16)) & mask;
		}
	}
}

// Called by the interpreter's caller instead of a merge instruction whose byte
// has already been replaced in the pipe. Runs whole rounds of a texture loop as
// long as the interpreter would neither leave nor end the loop in them, then the
// merge. That sets all flags, so the ones within the rounds don't matter.
static void __attribute__((noinline)) fx_textureLoop (struct FxRegs_s *G, uint32 limit)
{
	const int		loop = fx_findTextureLoop(G);
	const uint32	options = G->vPlotOptionReg;
	const uint32	mode = G->vMode;

	if (loop >= 0 && !((options & PLOT_DITHER) && mode != 3))
	{
		// Every byte is fetched once, including the operand of the branch
		const uint32	cost = (textureLoopSize[loop] + 1) * G->vCostCache + ((G->vCostMem << ((mode + 3) >> 1)) >> 3) + 1;
		const uint32	r3 = USEX16(G->avReg[3]), r4 = G->avReg[4], r5 = USEX16(G->avReg[5]);
		const uint32	r7 = G->avReg[7] & 0xff00;
		const uint8		*texture = G->pvRomBank;
		const uint32	y = USEX8(G->avReg[2]);
		const bool		visible = y < G->vScreenHeight;
		const uint32	solid = (options & PLOT_TRANSPARENT) ? 1 : 0;
		const uint32	colorMask = (mode == 3 && !(options & PLOT_FREEZEHIGH)) ? 0xff : 0x0f;
		const uint32	kept = (options & PLOT_FREEZEHIGH) ? G->vColorReg & 0xf0 : 0;
		const uint32	keptMask = (options & PLOT_FREEZEHIGH) ? 0x0f : 0xff;
		uint8 *const	line = visible ? G->apvScreen[y >> 3] + ((y & 7) << 1) : NULL;
		uint32			r1 = G->avReg[1], r8 = G->avReg[8], cycles = G->vCycles;
		uint32			adr = 0, texel = 0, color = 0;
		uint32			low = 0, high = 0, mask = 0;
		bool			any = false;

		while (cycles + cost < limit)
		{
			uint32	step = loop ? USEX16(r8) + r5 : USEX16(r8) - r5;

			// The last round is left to the interpreter
			if ((loop ? r3 - USEX16(step) : step) & 0x8000)
				break;

			adr = USEX16(r7 | (USEX16(r8) >> 8)) + USEX16(r4);
			texel = texture[USEX16(adr)];
			r8 = step;
			cycles += cost;
			any = true;

			color = texel;
			if (options & PLOT_HIGHNIBBLE)
				color = (color & 0xf0) | (color >> 4);
			color = kept | (color & keptMask);

			low = (low << 1) | colorPlanes[color & 15];
			if (mode == 3)
				high = (high << 1) | colorPlanes[color >> 4];
			mask = (mask << 1) | (solid | ((color & colorMask) != 0));

			if ((r1 & 7) == 7)
			{
				if (visible)
					fx_flushPixels(line + G->x[USEX8(r1) >> 3], r1, low, high, mask, mode);
				low = high = mask = 0;
			}
			r1++;
		}

		if (any)
		{
			if (visible && mask)
				fx_flushPixels(line + G->x[USEX8(r1 - 1) >> 3], r1 - 1, low, high, mask, mode);

			G->avReg[1] = r1;
			G->avReg[8] = r8;
			G->avReg[14] = adr;
			G->vRomBuffer = texel;
			G->vColorReg = color;
			G->vCycles = cycles;
		}
	}

	const uint32	v = (G->avReg[7] & 0xff00) | ((G->avReg[8] & 0xff00) >> 8);
	G->vOverflow = (v & 0xc0c0) ? 0x8000 : 0;
	G->vZero = !(v & 0xf0f0);
	G->vSign = v | (v << 8);
	G->vCarry = (v & 0xe0e0) != 0;
	G->avReg[0] = v;
	G->avReg[15]++;
}

// The loops that Yoshi's Island copies and fills RAM with, from the address in
// R13 to the delay slot of the loop instruction
#define RAM_LOOP_MAX	7

static const uint8	ramLoops[2][RAM_LOOP_MAX] =
{
	// ldw (r1), stw (r10), inc r1, inc r1, inc r10, loop, inc r10
	{ 0x41, 0x3a, 0xd1, 0xd1, 0xda, 0x3c, 0xda },
	// stw (r1), inc r1, loop, inc r1
	{ 0x31, 0xd1, 0x3c, 0xd1 }
};

static const uint32	ramLoopSize[2] = { 7, 4 };

// Called by the interpreter's caller after a loop instruction that jumped back.
// Runs whole rounds, from the delay slot to the next time that it jumps back, for
// as long as the interpreter would not leave in them.
static void __attribute__((noinline)) fx_ramLoop (struct FxRegs_s *G, uint32 limit)
{
	const uint32	pc = USEX16(G->avReg[15]);
	const int		loop = (G->vPipe == ramLoops[0][RAM_LOOP_MAX - 1]) ? 0 : 1;
	const uint32	size = ramLoopSize[loop];
	const uint32	offset = USEX16(pc - G->vCacheBaseReg);

	// As in fx_findTextureLoop, the loop has to be in the GSU cache and in ROM
	if (!G->bCacheActive || offset + size > 512 || pc + size > 0x10000 || (G->vPrgBankReg & 0x7c) == 0x70)
		return;

	const uint32	lines = (1U << (offset >> 4)) | (1U << ((offset + size - 1) >> 4));

	if ((G->vCacheMask & lines) != lines || memcmp(G->pvPrgBank + pc, ramLoops[loop], size))
		return;

	// Every byte is fetched once, and words take two accesses
	const uint32	cost = size * G->vCostCache + (loop ? 2 : 4) * G->vCostMem;
	uint32			rounds = USEX16(G->avReg[12] - 1);

	if (G->vCycles >= limit)
		return;
	if (rounds > (limit - G->vCycles - 1) / cost)
		rounds = (limit - G->vCycles - 1) / cost;
	if (!rounds)
		return;

	uint8 *const	ram = G->pvRamBank;
	uint32			r1 = G->avReg[1];

	G->vCycles += rounds * cost;
	G->avReg[12] -= rounds;
	G->vSign = G->vZero = G->avReg[12];

	// The two bytes of a word are at adr and adr ^ 1
	if (loop)
	{
		const uint32	v = G->avReg[0];
		const uint32	word = (r1 & 1) ? USEX16(v) : ((v & 0xff) << 8) | USEX8(v >> 8);

		// The delay slot comes first
		for (r1++; rounds; rounds--, r1 += 2)
			*(planes_t *) (ram + (r1 & 0xfffe)) = word;

		r1--;
		G->vLastRamAdr = r1 - 1;
	}
	else
	{
		const uint32	swap = (r1 ^ (G->avReg[10] + 1)) & 1;
		uint32			r10 = G->avReg[10] + 1;
		uint32			v;

		do
		{
			v = *(const planes_t *) (ram + (r1 & 0xfffe));
			*(planes_t *) (ram + (r10 & 0xfffe)) = swap ? (v << 8) | (v >> 8) : v;
			r1 += 2;
			r10 += 2;
		} while (--rounds);

		G->avReg[0] = (r1 & 1) ? USEX16(v << 8) | (v >> 8) : v;
		G->avReg[10] = r10 - 1;
		G->vLastRamAdr = r10 - 2;
	}

	G->avReg[1] = r1;
}

// Why the interpreter returned
enum
{
	FX_DONE,			// no cycles left, or the GSU stopped
	FX_NEW_SCREEN,		// the screen layout changed
	FX_TEXTURE_LOOP,	// fx_textureLoop has to run the current merge instruction
	FX_RAM_LOOP			// fx_ramLoop may run some rounds of a loop
};

// Runs at least one instruction, then goes on until the cycle count reaches
// the limit or the GSU stops. Without a function call in here, all registers are
// available, so it returns for the rare things that need one.
static int __attribute__((noinline, noclone)) fx_interpret (struct FxRegs_s *G, uint32 limit)
{
#define X2(l)			&&l, &&l
#define X4(l)			X2(l), X2(l)
#define X6(l)			X4(l), X2(l)
#define X12(l)			X6(l), X6(l)
#define X14(l)			X12(l), X2(l)
#define X15(l)			X14(l), &&l
#define X16(l)			X14(l), X2(l)
#define TABLE(to, to14, to15, with, from, alt1, alt2, st, ld, plot, color, add, sub, and_, mult, asr, jmp, fmult, ibt, ibt14, ibt15, or_, getc, getb, iwt, iwt14, iwt15) \
	/* 00 */ &&op_stop, &&op_nop, &&op_cache, &&op_lsr, &&op_rol, &&op_bra, &&op_bge, &&op_blt, \
	/* 08 */ &&op_bne, &&op_beq, &&op_bpl, &&op_bmi, &&op_bcc, &&op_bcs, &&op_bvc, &&op_bvs, \
	/* 10 */ X14(to), &&to14, &&to15, \
	/* 20 */ X16(with), \
	/* 30 */ X12(st), &&op_loop, &&alt1, &&alt2, &&op_alt3, \
	/* 40 */ X12(ld), &&plot, &&op_swap, &&color, &&op_not, \
	/* 50 */ X16(add), \
	/* 60 */ X16(sub), \
	/* 70 */ &&op_merge, X15(and_), \
	/* 80 */ X16(mult), \
	/* 90 */ &&op_sbk, X4(op_link), &&op_sex, &&asr, &&op_ror, \
	/* 98 */ X6(jmp), &&op_lob, &&fmult, \
	/* a0 */ X14(ibt), &&ibt14, &&ibt15, \
	/* b0 */ X16(from), \
	/* c0 */ &&op_hib, X15(or_), \
	/* d0 */ X14(op_inc), &&op_inc_r14, &&getc, \
	/* e0 */ X14(op_dec), &&op_dec_r14, &&getb, \
	/* f0 */ X14(iwt), &&iwt14, &&iwt15

#define TO			op_to, op_to_r14, op_to_r15
#define MOVE		op_move, op_move_r14, op_move_r15
#define TABLE0(...) \
	TABLE(__VA_ARGS__, op_alt1, op_alt2, op_stw, op_ldw, op_plot, op_color, op_add, op_sub, op_and, op_mult, op_asr, op_jmp, op_fmult, \
		  op_ibt, op_ibt_r14, op_ibt_r15, op_or, op_getc, op_getb, op_iwt, op_iwt_r14, op_iwt_r15)
#define TABLE1(...) \
	TABLE(__VA_ARGS__, op_alt1, op_alt3, op_stb, op_ldb, op_rpix, op_cmode, op_adc, op_sbc, op_bic, op_umult, op_div2, op_ljmp, op_lmult, \
		  op_lms, op_lms_r14, op_lms_r15, op_xor, op_getc, op_getbh, op_lm, op_lm_r14, op_lm_r15)
#define TABLE2(...) \
	TABLE(__VA_ARGS__, op_alt3, op_alt2, op_stw, op_ldw, op_plot, op_color, op_add_i, op_sub_i, op_and_i, op_mult_i, op_asr, op_jmp, op_fmult, \
		  op_sms, op_sms, op_sms, op_or_i, op_ramb, op_getbl, op_sm, op_sm, op_sm)
#define TABLE3(...) \
	TABLE(__VA_ARGS__, op_alt3, op_alt3, op_stb, op_ldb, op_rpix, op_cmode, op_adc_i, op_cmp, op_bic_i, op_umult_i, op_div2, op_ljmp, op_lmult, \
		  op_lms, op_lms_r14, op_lms_r15, op_xor_i, op_romb, op_getbs, op_lm, op_lm_r14, op_lm_r15)

	// One table for each combination of prefixes
	static FX_TABLE	opcodes[8 * 256] S9X_NEAR =
	{
		TABLE1(MOVE, op_with_alt1, op_moves),
		TABLE2(MOVE, op_with_alt2, op_moves),
		TABLE3(MOVE, op_with_alt3, op_moves),
		TABLE0(MOVE, op_with, op_moves),
		TABLE0(TO, op_with, op_from),
		TABLE1(TO, op_with_alt1, op_from),
		TABLE2(TO, op_with_alt2, op_from),
		TABLE3(TO, op_with_alt3, op_from)
	};

#define TABLE_B(alt)	(opcodes + ((((alt) - 1) & 3) << 8))
#define TABLE_ALT(alt)	(opcodes + ((4 + (alt)) << 8))
#define TABLE_ALT0		TABLE_ALT(0)

	// At the start of an instruction, R15 in memory is the same as pc. Later in
	// the instruction only pc is valid.
	uint32			pc        = G->avReg[15];
	uint32			pipe      = G->vPipe;
	const uint32	alt       = (G->vStatusReg >> 8) & 3;
	FX_TABLE		*table    = (G->vStatusReg & FLG_B) ? TABLE_B(alt) : TABLE_ALT(alt);	// for the prefixes
	uint32			*sreg     = G->pvSreg;
	uint32			*dreg     = G->pvDreg;
	uint32			sign      = G->vSign;		// bit 15
	uint32			zero      = G->vZero;		// low 16 bits all 0
	uint32			carry     = G->vCarry;		// 0 or 1
	uint32			overflow  = G->vOverflow;	// 0 or not 0
	int32			left      = limit - G->vCycles;	// cycles until the limit
	const uint8		*prgBank  = G->pvPrgBank;
	uint32			windowStart = 0, windowSize = 0, windowCost = 0;
	int				reason = FX_DONE;
	uint32			op, taken;

	goto step;

wrote_r14_r15:
	if (dreg == &G->avReg[14])
		LOADR14;
	else
		pc = G->avReg[15];
	CLEAR_PREFIXES;

next:
	if (__builtin_expect(left <= 0, 0))
		goto leave;

step:
	op = pipe << 2;
	G->avReg[15] = pc;
	if (!IN_WINDOW)
		goto new_window;
	FETCH_IN_WINDOW;

fetched:
	goto **(FX_TABLE *) ((const uint8 *) table + op * (sizeof(void *) / 4));

// Fetch from outside of the window, and find the largest one around the address:
// the loaded lines of the GSU cache, everything before or behind the cache, or
// the whole bank. It never wraps around, so pc needs no masking in it.
new_window:
	FETCH_ANYWHERE;
	windowSize = 0;
	if (left > 0 && pc <= 0xffff)	// not for the last instruction
	{
		const int32	base = USEX16(G->vCacheBaseReg);
		const uint32	offset = USEX16(pc - base);
		int32			start = 0, end = 0x10000;

		windowCost = G->vCostMem;
		if (G->bCacheActive)
		{
			if (offset < 512)
			{
				const uint32	line = offset >> 4;
				const uint32	missingBefore = ~(G->vCacheMask << (31 - line));
				const uint32	missingBehind = ~(G->vCacheMask >> line);

				start = end = pc - (offset & 15);
				start -= ((missingBefore ? __builtin_clz(missingBefore) : 32) - 1) << 4;
				end += (missingBehind ? __builtin_ctz(missingBehind) : 32) << 4;
				windowCost = G->vCostCache;
			}
			else
			if ((int32) pc >= base)
				start = base + 512;
			else
			{
				start = base + 512 - 0x10000;
				end = base;
			}
		}

		if (start < 0)
			start = 0;
		if (end > 0x10000)
			end = 0x10000;
		windowStart = start;
		windowSize = end - start;
	}
	goto fetched;

// 00 - stop - stop GSU execution (and maybe generate an IRQ)
op_stop:
	G->vStatusReg &= ~FLG_G;
	G->vCounter = 0;
	G->vInstCount = 0;
	if (!(G->pvRegisters[GSU_CFGR] & 0x80))
		G->vStatusReg |= FLG_IRQ;
	G->vPlotOptionReg = 0;
	pipe = 1;
	CLEAR_PREFIXES;
	pc++;
	goto leave;

// 01 - nop - no operation
op_nop:
	DONE;

// 02 - cache - reintialize GSU cache
op_cache:
	if (G->vCacheBaseReg != (pc & 0xfff0) || !G->bCacheActive)
		START_CACHE;
	DONE;

// 03 - lsr - logic shift right
op_lsr:
	carry = *sreg & 1;
	WRITE_SZ(USEX16(*sreg) >> 1);

// 04 - rol - rotate left
op_rol:
{
	uint32	v = USEX16((*sreg << 1) + carry);
	carry = (*sreg >> 15) & 1;
	WRITE_SZ(v);
}

// 05-0f - branches, relative to the instruction in the delay slot. They keep
// the prefixes for that instruction.
#define TEST_S	((sign >> 15) & 1)
#define TEST_OV	(overflow != 0)
#define TEST_Z	(USEX16(zero) == 0)

op_bra:	taken = 1;						goto branch;
op_bge:	taken = (TEST_S == TEST_OV);	goto branch;
op_blt:	taken = (TEST_S != TEST_OV);	goto branch;
op_bne:	taken = !TEST_Z;				goto branch;
op_beq:	taken = TEST_Z;					goto branch;
op_bpl:	taken = !TEST_S;				goto branch;
op_bmi:	taken = TEST_S;					goto branch;
op_bcc:	taken = !carry;					goto branch;
op_bcs:	taken = carry;					goto branch;
op_bvc:	taken = !TEST_OV;				goto branch;
op_bvs:	taken = TEST_OV;				goto branch;

branch:
{
	uint32	distance = taken ? (uint32) SEX8(pipe) : 1;
	pc++;
	FETCH;
	pc += distance;
	goto next;
}

// 10-1f - to rn - set register n as destination register
op_to:
	dreg = &RN;
	pc++;
	goto next;

op_to_r14:
	dreg = &G->avReg[14];
	pc++;
	goto next;

op_to_r15:
	dreg = &G->avReg[15];
	pc++;
	goto next;

// 10-1f (B) - move rn - move one register to another (if B flag is set)
op_move:
	RN = *sreg;
	DONE;

op_move_r14:
	G->avReg[14] = *sreg;
	LOADR14;
	DONE;

op_move_r15:
	pc = *sreg;
	CLEAR_PREFIXES;
	goto next;

// 20-2f - with rn - set register n as source and destination register
#define WITH(alt) \
	{ \
		table = TABLE_B(alt); \
		sreg = dreg = &RN; \
		pc++; \
		goto next; \
	}

op_with:		WITH(0);
op_with_alt1:	WITH(1);
op_with_alt2:	WITH(2);
op_with_alt3:	WITH(3);

// 30-3b - stw (rn) - store word
op_stw:
{
	uint32	adr = RN, v = *sreg;
	CYC(G->vCostMem << 1);
	G->vLastRamAdr = adr;
	RAMBYTE(adr) = (uint8) v;
	RAMBYTE(adr ^ 1) = (uint8) (v >> 8);
	DONE;
}

// 30-3b (ALT1) - stb (rn) - store byte
op_stb:
	CYC(G->vCostMem);
	G->vLastRamAdr = RN;
	RAMBYTE(RN) = (uint8) *sreg;
	DONE;

// 3c - loop - decrement loop counter, and branch on not zero
op_loop:
	sign = zero = --G->avReg[12];
	CLEAR_PREFIXES;
	if (USEX16(zero) != 0)
	{
		const uint32	length = pc - G->avReg[13];

		pc = G->avReg[13];
		if ((length == 3 && pipe == ramLoops[1][3]) || (length == 6 && pipe == ramLoops[0][6]))
		{
			reason = FX_RAM_LOOP;
			goto leave;
		}
	}
	else
		pc++;
	goto next;

// 3d-3f - alt1, alt2, alt3 - select the meaning of the next instruction
op_alt1:
	table = TABLE_ALT(1);
	pc++;
	goto next;

op_alt2:
	table = TABLE_ALT(2);
	pc++;
	goto next;

op_alt3:
	table = TABLE_ALT(3);
	pc++;
	goto next;

// 40-4b - ldw (rn) - load word from RAM
op_ldw:
{
	uint32	adr = RN;
	CYC(G->vCostMem << 1);
	G->vLastRamAdr = adr;
	WRITE(RAMBYTE(adr) | ((uint32) RAMBYTE(adr ^ 1) << 8));
}

// 40-4b (ALT1) - ldb (rn) - load byte
op_ldb:
{
	uint32	adr = RN;
	CYC(G->vCostMem);
	G->vLastRamAdr = adr;
	WRITE(RAMBYTE(adr));
}

// 4c - plot - plot pixel with R1, R2 as x, y and the color register as the color
op_plot:
{
	const uint32	mode = G->vMode;
	const uint32	x = USEX8(G->avReg[1]);
	const uint32	y = USEX8(G->avReg[2]);
	const uint32	options = G->vPlotOptionReg;
	uint32			c = G->vColorReg;

	// 2, 4, 4 or 8 bits per pixel
	CYC(((G->vCostMem << ((mode + 3) >> 1)) >> 3) + 1);
	CLEAR_PREFIXES;
	pc++;
	G->avReg[1]++;

	if (y >= G->vScreenHeight)
		goto next;

	if (!(options & PLOT_TRANSPARENT))
	{
		if (!(c & ((mode == 3 && !(options & PLOT_FREEZEHIGH)) ? 0xff : 0x0f)))
			goto next;
	}

	if ((options & PLOT_DITHER) && mode != 3 && ((x ^ y) & 1))
		c = USEX8(c) >> 4;

	uint8	*a = G->apvScreen[y >> 3] + G->x[x >> 3] + ((y & 7) << 1);
	uint32	mask = 0x8080 >> (x & 7);

	fx_setPlanes(a, c, mask);
	if (mode)
	{
		fx_setPlanes(a + 0x10, c >> 2, mask);
		if (mode == 3)
		{
			fx_setPlanes(a + 0x20, c >> 4, mask);
			fx_setPlanes(a + 0x30, c >> 6, mask);
		}
	}
	goto next;
}

// 4c (ALT1) - rpix - read color of the pixel with R1, R2 as x, y
op_rpix:
{
	const uint32	mode = G->vMode;
	const uint32	x = USEX8(G->avReg[1]);
	const uint32	y = USEX8(G->avReg[2]);

	CYC(G->vCostMem << ((mode + 3) >> 1));

	if (y >= G->vScreenHeight)
	{
		pc++;
		goto next;
	}

	const uint8		*a = G->apvScreen[y >> 3] + G->x[x >> 3] + ((y & 7) << 1);
	const uint32	bit = 7 - (x & 7);
	uint32			v = fx_getPlanes(a, bit);

	if (mode)
	{
		v |= fx_getPlanes(a + 0x10, bit) << 2;
		if (mode == 3)
		{
			v |= fx_getPlanes(a + 0x20, bit) << 4;
			v |= fx_getPlanes(a + 0x30, bit) << 6;
			zero = v;
		}
	}
	WRITE(v);
}

// 4d - swap - swap upper and lower byte of a register
op_swap:
	WRITE_SZ((USEX8(*sreg) << 8) | USEX8(*sreg >> 8));

// 4e - color - copy source register to color register
op_color:
	taken = USEX8(*sreg);
	goto set_color;

// df - getc - transfer ROM buffer to color register
op_getc:
	taken = G->vRomBuffer;

set_color:
{
	uint32	c = taken;
	if (G->vPlotOptionReg & PLOT_HIGHNIBBLE)
		c = (c & 0xf0) | (c >> 4);
	if (G->vPlotOptionReg & PLOT_FREEZEHIGH)
		c = (G->vColorReg & 0xf0) | (c & 0x0f);
	G->vColorReg = c;
	DONE;
}

// 4e (ALT1) - cmode - set plot option register
op_cmode:
	G->vPlotOptionReg = *sreg;
	// OBJ Mode (for drawing into sprites)
	G->vScreenHeight = (G->vPlotOptionReg & PLOT_OBJECT) ? 256 : G->vScreenRealHeight;
	CLEAR_PREFIXES;
	pc++;
	reason = FX_NEW_SCREEN;
	goto leave;

// 4f - not - perform exclusive exor with 1 on all bits
op_not:
	WRITE_SZ(~*sreg);

// 50-5f - add rn, adc rn, add #n, adc #n
#define ADD(operand, carryIn) \
	{ \
		uint32	a = *sreg, b = (operand); \
		uint32	s = USEX16(a) + USEX16(b) + (carryIn); \
		carry = s >> 16; \
		overflow = ~(a ^ b) & (b ^ s) & 0x8000; \
		WRITE_SZ(s); \
	}

op_add:		ADD(RN, 0);
op_adc:		ADD(RN, carry);
op_add_i:	ADD(N, 0);
op_adc_i:	ADD(N, carry);

// 60-6f - sub rn, sbc rn, sub #n, cmp rn
#define SUBTRACT(operand, borrow) \
	uint32	a = *sreg, b = (operand); \
	uint32	s = USEX16(a) - USEX16(b) - (borrow); \
	carry = (int32) s >= 0; \
	overflow = (a ^ b) & (a ^ s) & 0x8000;

op_sub:		{ SUBTRACT(RN, 0); WRITE_SZ(s); }
op_sbc:		{ SUBTRACT(RN, carry ^ 1); WRITE_SZ(s); }
op_sub_i:	{ SUBTRACT(N, 0); WRITE_SZ(s); }
op_cmp:		{ SUBTRACT(RN, 0); sign = zero = s; DONE; }

// 70 - merge - R7 as upper byte, R8 as lower byte (used for texture-mapping)
op_merge:
	if (pipe == textureLoops[0][0] && table == TABLE_ALT0 && dreg == &G->avReg[0])
	{
		sreg = dreg;
		reason = FX_TEXTURE_LOOP;
		goto leave;
	}
{
	uint32	v = (G->avReg[7] & 0xff00) | ((G->avReg[8] & 0xff00) >> 8);
	overflow = v & 0xc0c0;
	zero = !(v & 0xf0f0);
	sign = v | (v << 8);
	carry = (v & 0xe0e0) != 0;
	WRITE(v);
}

// 71-7f - and rn, bic rn, and #n, bic #n
op_and:		WRITE_SZ(*sreg & RN);
op_bic:		WRITE_SZ(*sreg & ~RN);
op_and_i:	WRITE_SZ(*sreg & N);
op_bic_i:	WRITE_SZ(*sreg & ~N);

// 80-8f - mult rn, umult rn, mult #n, umult #n - 8 bit to 16 bit multiply
op_mult:	CYC(G->vCostMult); WRITE_SZ((uint32) (SEX8(*sreg) * SEX8(RN)));
op_umult:	CYC(G->vCostMult); WRITE_SZ(USEX8(*sreg) * USEX8(RN));
op_mult_i:	CYC(G->vCostMult); WRITE_SZ((uint32) (SEX8(*sreg) * (int32) N));
op_umult_i:	CYC(G->vCostMult); WRITE_SZ(USEX8(*sreg) * N);

// 90 - sbk - store word to last accessed RAM address
op_sbk:
{
	uint32	adr = G->vLastRamAdr, v = *sreg;
	CYC(G->vCostMem << 1);
	RAMBYTE(adr) = (uint8) v;
	RAMBYTE(adr ^ 1) = (uint8) (v >> 8);
	DONE;
}

// 91-94 - link #n - R11 = R15 + immediate
op_link:
	G->avReg[11] = pc + N;
	DONE;

// 95 - sex - sign extend 8 bit to 16 bit
op_sex:
	WRITE_SZ((uint32) SEX8(*sreg));

// 96 - asr - aritmetric shift right by one
op_asr:
	carry = *sreg & 1;
	WRITE_SZ((uint32) (SEX16(*sreg) >> 1));

// 96 (ALT1) - div2 - aritmetric shift right by one, rounding -1 to 0
op_div2:
{
	int32	s = SEX16(*sreg);
	carry = s & 1;
	WRITE_SZ((s == -1) ? 0 : (uint32) (s >> 1));
}

// 97 - ror - rotate right by one
op_ror:
{
	uint32	v = (USEX16(*sreg) >> 1) | (carry << 15);
	carry = *sreg & 1;
	WRITE_SZ(v);
}

// 98-9d - jmp rn - jump to address of register
op_jmp:
	pc = RN;
	CLEAR_PREFIXES;
	goto next;

// 98-9d (ALT1) - ljmp rn - set program bank to source register and jump to address of register
op_ljmp:
	G->vPrgBankReg = RN & 0x7f;
	prgBank = G->pvPrgBank = G->apvRomBank[G->vPrgBankReg];
	pc = *sreg;
	START_CACHE;
	CLEAR_PREFIXES;
	goto next;

// 9e - lob - set upper byte to zero (keep low byte)
op_lob:
{
	uint32	v = USEX8(*sreg);
	sign = zero = v << 8;
	WRITE(v);
}

// c0 - hib - move high-byte to low-byte
op_hib:
{
	uint32	v = USEX8(*sreg >> 8);
	sign = zero = v << 8;
	WRITE(v);
}

// 9f - fmult - 16 bit to 32 bit signed multiplication, upper 16 bits only
op_fmult:
{
	uint32	c = (uint32) (SEX16(*sreg) * SEX16(G->avReg[6]));
	CYC(G->vCostFmult);
	carry = (c >> 15) & 1;
	WRITE_SZ(c >> 16);
}

// 9f (ALT1) - lmult - 16 bit to 32 bit signed multiplication
op_lmult:
{
	uint32	c = (uint32) (SEX16(*sreg) * SEX16(G->avReg[6]));
	CYC(G->vCostFmult);
	G->avReg[4] = c;
	carry = (c >> 15) & 1;
	WRITE_SZ(c >> 16);
}

// a0-af - ibt rn, #pp - immediate byte transfer
#define READ_BYTE(v, FETCH_NEXT) \
	uint32	v = pipe; \
	pc++; \
	FETCH_NEXT

op_ibt:		{ READ_BYTE(v, FETCH); RN = SEX8(v); DONE; }
op_ibt_r14:	{ READ_BYTE(v, FETCH_ANYWHERE); G->avReg[14] = SEX8(v); LOADR14; DONE; }
op_ibt_r15:	{ READ_BYTE(v, FETCH_ANYWHERE); pc = SEX8(v); CLEAR_PREFIXES; goto next; }

// a0-af (ALT1) - lms rn, (yy) - load word from RAM (short address)
#define LOAD_SHORT(v, FETCH_NEXT) \
	READ_BYTE(v, FETCH_NEXT); \
	CYC(G->vCostMem << 1); \
	v <<= 1; \
	G->vLastRamAdr = v; \
	v = RAMBYTE(v) | ((uint32) RAMBYTE(v + 1) << 8)

op_lms:		{ LOAD_SHORT(v, FETCH); RN = v; DONE; }
op_lms_r14:	{ LOAD_SHORT(v, FETCH_ANYWHERE); G->avReg[14] = v; LOADR14; DONE; }
op_lms_r15:	{ LOAD_SHORT(v, FETCH_ANYWHERE); pc = v; CLEAR_PREFIXES; goto next; }

// a0-af (ALT2) - sms (yy), rn - store word in RAM (short address)
// XXX: If rn == r15, is the value of r15 before or after the extra byte is read ?
op_sms:
{
	uint32	v = RN;
	READ_BYTE(adr, FETCH);
	CYC(G->vCostMem << 1);
	adr <<= 1;
	G->vLastRamAdr = adr;
	RAMBYTE(adr) = (uint8) v;
	RAMBYTE(adr + 1) = (uint8) (v >> 8);
	DONE;
}

// b0-bf - from rn - set source register
op_from:
	sreg = &RN;
	pc++;
	goto next;

// b0-bf (B) - moves rn - move register to register, and set flags, (if B flag is set)
op_moves:
{
	uint32	v = RN;
	overflow = v & 0x80;
	WRITE_SZ(v);
}

// c1-cf - or rn, xor rn, or #n, xor #n
op_or:		WRITE_SZ(*sreg | RN);
op_xor:		WRITE_SZ(*sreg ^ RN);
op_or_i:	WRITE_SZ(*sreg | N);
op_xor_i:	WRITE_SZ(*sreg ^ N);

// d0-de - inc rn - increase by one
op_inc:
	sign = zero = ++RN;
	DONE;

op_inc_r14:
	sign = zero = ++G->avReg[14];
	LOADR14;
	DONE;

// df (ALT2) - ramb - set current RAM bank
op_ramb:
	G->vRamBankReg = *sreg & (FX_RAM_BANKS - 1);
	G->pvRamBank = G->apvRamBank[G->vRamBankReg];
	DONE;

// df (ALT3) - romb - set current ROM bank
op_romb:
	G->vRomBankReg = *sreg & 0x7f;
	G->pvRomBank = G->apvRomBank[G->vRomBankReg];
	DONE;

// e0-ee - dec rn - decrement by one
op_dec:
	sign = zero = --RN;
	DONE;

op_dec_r14:
	sign = zero = --G->avReg[14];
	LOADR14;
	DONE;

// ef - getb, getbh, getbl, getbs - get byte from ROM at address R14
op_getb:	CYC(G->vCostMem); WRITE((uint32) G->vRomBuffer);
op_getbh:	CYC(G->vCostMem); WRITE(USEX8(*sreg) | ((uint32) G->vRomBuffer << 8));
op_getbl:	CYC(G->vCostMem); WRITE((*sreg & 0xff00) | G->vRomBuffer);
op_getbs:	CYC(G->vCostMem); WRITE((uint32) SEX8(G->vRomBuffer));

// f0-ff - iwt rn, #xx - immediate word transfer to register
#define READ_WORD_OPERAND(v, FETCH_NEXT) \
	READ_BYTE(v, FETCH_NEXT); \
	pc++; \
	v |= pipe << 8; \
	FETCH_NEXT

op_iwt:		{ READ_WORD_OPERAND(v, FETCH); RN = v; DONE; }
op_iwt_r14:	{ READ_WORD_OPERAND(v, FETCH_ANYWHERE); G->avReg[14] = v; LOADR14; DONE; }
op_iwt_r15:	{ READ_WORD_OPERAND(v, FETCH_ANYWHERE); pc = v; CLEAR_PREFIXES; goto next; }

// f0-ff (ALT1) - lm rn, (xx) - load word from RAM
#define LOAD_LONG(v, FETCH_NEXT) \
	READ_WORD_OPERAND(v, FETCH_NEXT); \
	CYC(G->vCostMem << 1); \
	G->vLastRamAdr = v; \
	v = RAMBYTE(v) | ((uint32) RAMBYTE(v ^ 1) << 8)

op_lm:		{ LOAD_LONG(v, FETCH); RN = v; DONE; }
op_lm_r14:	{ LOAD_LONG(v, FETCH_ANYWHERE); G->avReg[14] = v; LOADR14; DONE; }
op_lm_r15:	{ LOAD_LONG(v, FETCH_ANYWHERE); pc = v; CLEAR_PREFIXES; goto next; }

// f0-ff (ALT2) - sm (xx), rn - store word in RAM
// XXX: If rn == r15, is the value of r15 before or after the extra bytes are read ?
op_sm:
{
	uint32	v = RN;
	READ_WORD_OPERAND(adr, FETCH);
	CYC(G->vCostMem << 1);
	G->vLastRamAdr = adr;
	RAMBYTE(adr) = (uint8) v;
	RAMBYTE(adr ^ 1) = (uint8) (v >> 8);
	DONE;
}

leave:
	G->avReg[15]     = pc;
	G->vPipe         = pipe;
	op               = (table - opcodes) >> 8;
	G->vStatusReg    = (G->vStatusReg & ~PREFIXES) | ((op < 4) ? (FLG_B | (((op + 1) & 3) << 8)) : ((op - 4) << 8));
	G->pvSreg        = sreg;
	G->pvDreg        = dreg;
	G->vSign         = sign;
	G->vZero         = zero;
	G->vCarry        = carry;
	G->vOverflow     = overflow ? 0x8000 : 0;
	G->vCycles       = limit - left;

	return (reason);
}

// GSU executions functions

static inline void fx_interpretMore (uint32 limit)
{
	int	reason = fx_interpret(&GSU, limit);

	if (reason == FX_NEW_SCREEN)
		fx_computeScreenPointers();
	else
	if (reason == FX_TEXTURE_LOOP)
		fx_textureLoop(&GSU, limit);
	else
	if (reason == FX_RAM_LOOP)
		fx_ramLoop(&GSU, limit);
}

uint32 fx_run (uint32 nInstructions)
{
	if (GSU.bCycleMode)
	{
		// nInstructions is a master-cycle budget in this mode; each instruction
		// accrues its real cost into GSU.vCycles (fetch source, memory ops).
		GSU.vCycles = 0;
		while (TF(G) && GSU.vCycles < nInstructions)
			fx_interpretMore(nInstructions);

		return (0);
	}

	// With no cycles to spend, the interpreter runs a single instruction
	GSU.vCycles = 0;
	GSU.vCounter = nInstructions;
	while (TF(G) && (GSU.vCounter-- > 0))
		fx_interpretMore(0);

	return (nInstructions - GSU.vInstCount);
}
