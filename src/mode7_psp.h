/*
 * Mode 7 background to 8-bit indexed texture conversion.
 *
 * The GE cannot step a texture lookup through the SNES tile map, and the
 * matrix may change on every scanline, so the CPU resolves the map into a
 * 256-pixel-wide indexed buffer that is then drawn as one CLUT texture.
 *
 * Pixels are the raw VRAM bytes: bit 7 (the EXTBG priority) is kept, and
 * pixels outside a non-repeating map are 0, which the CLUT makes transparent.
 * The arithmetic matches DrawTileNormal / DrawTileMosaic in tileimpl.h.
 *
 * Kept free of PSP headers so it can be compiled and tested on a host.
 */
#ifndef _MODE7_PSP_H_
#define _MODE7_PSP_H_

#define M7_BUF_WIDTH 256

// VRAM holds the 128x128 map in the even bytes and the 8x8x8bpp tiles in the
// odd bytes. x and y are 10.8 fixed point; higher bits are ignored (wrap).
#define M7_TEXEL(x, y)	((((y) >> 4) & 0x70) | (((x) >> 7) & 0x0e))

static inline int m7_sext13 (int v)
{
	return ((int) ((unsigned int) v << 19)) >> 19;
}

static inline int m7_clip10 (int v)
{
	return (v & 0x2000) ? (v | ~0x3ff) : (v & 0x3ff);
}

#ifdef __PSP__
// Bit fields: the Allegrex moves them in one instruction, GCC needs two or three.
#define M7_EXT(dst, src, pos, size)	__asm__ ("ext %0, %1, " #pos ", " #size : "=r" (dst) : "r" (src))
#define M7_INS(dst, src, pos, size)	__asm__ ("ins %0, %1, " #pos ", " #size : "+r" (dst) : "r" (src))
#else
#define M7_EXT(dst, src, pos, size)	((dst) = ((uint32) (src) >> (pos)) & ((1u << (size)) - 1))
#define M7_INS(dst, src, pos, size)	((dst) = ((dst) & ~(((1u << (size)) - 1) << (pos))) | (((uint32) (src) & ((1u << (size)) - 1)) << (pos)))
#endif

static inline uint32 m7_wrap (const uint8 *vram, int x, int y)
{
	uint32	map, texel, row;

	M7_EXT(map, x, 11, 7);
	M7_EXT(row, y, 11, 7);
	M7_INS(map, row, 7, 7);
	M7_EXT(texel, x, 8, 3);
	M7_EXT(row, y, 8, 3);
	M7_INS(texel, row, 3, 3);
	M7_INS(texel, vram[map << 1], 6, 8);

	return vram[(texel << 1) + 1];
}

// The same with the addresses of the rows of the map and of the tiles for one y
static inline uint32 m7_row (const uint8 *map, const uint8 *tex, int x)
{
	uint32	column, texel;

	M7_EXT(column, x, 11, 7);
	M7_EXT(texel, x, 8, 3);
	M7_INS(texel, map[column << 1], 6, 8);

	return tex[texel << 1];
}

// Repeat modes 2 (transparent outside the map) and 3 (tile 0 outside the map).
static inline uint8 m7_bounded (const uint8 *vram, int x, int y, int repeat)
{
	if (((x | y) & ~0x3ffff) == 0)
		return m7_wrap(vram, x, y);
	return (repeat == 3) ? vram[1 + M7_TEXEL(x, y)] : 0;
}

static void m7_line (uint8 *dst, const uint8 *vram, int x, int y, int dx, int dy, int repeat, int step)
{
	uint8	*end = dst + M7_BUF_WIDTH;

	if (step > 1)
	{
		// Mosaic: sample the left pixel of each block and spread it.
		while (dst < end)
		{
			uint8	b = repeat ? m7_bounded(vram, x, y, repeat) : m7_wrap(vram, x, y);
			for (int i = 0; i < step && dst < end; i++)
				*dst++ = b;
			x += dx * step;
			y += dy * step;
		}
	}
	else
	if (repeat)
	{
		for (; dst < end; dst++, x += dx, y += dy)
			*dst = m7_bounded(vram, x, y, repeat);
	}
	else
	if (dy == 0)
	{
		// No rotation: the whole line comes from one row of the map.
		const uint8	*map = vram + ((y >> 3) & 0x7f00);
		const uint8	*tex = vram + 1 + ((y >> 4) & 0x70);

		for (; dst < end; dst += 4)
		{
			uint32	p  = m7_row(map, tex, x); x += dx;
			uint32	p1 = m7_row(map, tex, x); x += dx;
			uint32	p2 = m7_row(map, tex, x); x += dx;
			uint32	p3 = m7_row(map, tex, x); x += dx;
		#ifdef LSB_FIRST
			M7_INS(p, p1, 8, 8);
			M7_INS(p, p2, 16, 8);
			M7_INS(p, p3, 24, 8);
			*(uint32 *) dst = p;
		#else
			dst[0] = p; dst[1] = p1; dst[2] = p2; dst[3] = p3;
		#endif
		}
	}
	else
	{
		for (; dst < end; dst += 4)
		{
			uint32	p = m7_wrap(vram, x, y); x += dx; y += dy;
			uint32	p1 = m7_wrap(vram, x, y); x += dx; y += dy;
			uint32	p2 = m7_wrap(vram, x, y); x += dx; y += dy;
			uint32	p3 = m7_wrap(vram, x, y); x += dx; y += dy;
		#ifdef LSB_FIRST
			M7_INS(p, p1, 8, 8);
			M7_INS(p, p2, 16, 8);
			M7_INS(p, p3, 24, 8);
			*(uint32 *) dst = p;
		#else
			dst[0] = p; dst[1] = p1; dst[2] = p2; dst[3] = p3;
		#endif
		}
	}
}

struct M7Params
{
	int		StartY, EndY;			// inclusive
	int		HMosaic, VMosaic;		// 1 = off
	int		MosaicStart;			// first line of the mosaic grid
	bool	HFlip, VFlip;
	int		Repeat;
};

// What a line of a buffer was made from. Two lines with the same key are equal.
struct M7LineKey
{
	int		X, Y;
	int		Step;			// matrix A and C
	int		Mode;			// repeat, mosaic and flip
	uint32	VRAM;			// generation, never 0
};

// Fills lines StartY..EndY of buf, which starts at screen line 0. Lines that are
// already in buf are kept. "generation" has to change whenever the first 32 KB of
// VRAM do. Returns the number of lines from *first to *last that may have changed.
static int m7_convert (uint8 *buf, struct M7LineKey *keys, const uint8 *vram, uint32 generation,
					   const struct SLineMatrixData *lines, const struct M7Params *p, int *first, int *last)
{
	const int	mode = p->Repeat | (p->HMosaic << 8) | (p->HFlip ? 0x10000 : 0);

	*first = p->EndY + 1;
	*last  = p->StartY - 1;

	int	line = p->StartY;

	while (line <= p->EndY)
	{
		// All lines of a vertical mosaic block use its first line.
		int	offset = (p->VMosaic > 1) ? (int) ((uint32) (line - p->MosaicStart) % p->VMosaic) : 0;
		int	src    = line - offset;
		const struct SLineMatrixData	*l = &lines[src];

		int	CentreX = m7_sext13(l->CentreX);
		int	CentreY = m7_sext13(l->CentreY);
		int	xx = m7_clip10(m7_sext13(l->M7HOFS) - CentreX);
		int	yy = m7_clip10(m7_sext13(l->M7VOFS) - CentreY);
		int	starty = p->VFlip ? 255 - (src + 1) : src + 1;
		int	startx = 0, dx = l->MatrixA, dy = l->MatrixC;

		if (p->HFlip)
		{
			// The mosaic grid is rounded up to whole blocks.
			startx = (M7_BUF_WIDTH + p->HMosaic - 1) / p->HMosaic * p->HMosaic - 1;
			dx = -dx;
			dy = -dy;
		}

		int	x = l->MatrixA * startx + ((l->MatrixA * xx) & ~63) +
				((l->MatrixB * starty) & ~63) + ((l->MatrixB * yy) & ~63) + CentreX * 256;
		int	y = l->MatrixC * startx + ((l->MatrixC * xx) & ~63) +
				((l->MatrixD * starty) & ~63) + ((l->MatrixD * yy) & ~63) + CentreY * 256;

		const int	step = ((uint32) (uint16) l->MatrixA << 16) | (uint16) l->MatrixC;
		uint8		*dst = buf + line * M7_BUF_WIDTH;
		uint8		*block = dst;

		do
		{
			struct M7LineKey	*k = &keys[line];

			if (k->X != x || k->Y != y || k->Step != step || k->Mode != mode || k->VRAM != generation)
			{
				k->X = x;
				k->Y = y;
				k->Step = step;
				k->Mode = mode;
				k->VRAM = generation;

				if (dst == block)
					m7_line(dst, vram, x, y, dx, dy, p->Repeat, p->HMosaic);
				else
					memcpy(dst, block, M7_BUF_WIDTH);

				if (line < *first)
					*first = line;
				*last = line;
			}

			dst += M7_BUF_WIDTH;
			line++;
			offset++;
		}
		while (offset < p->VMosaic && line <= p->EndY);
	}

	return (*last >= *first ? *last - *first + 1 : 0);
}

#endif
