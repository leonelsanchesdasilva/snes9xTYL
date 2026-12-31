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
#define M7_MAP(x, y)	((((y) >> 3) & 0x7f00) | (((x) >> 10) & 0xfe))
#define M7_TEXEL(x, y)	((((y) >> 4) & 0x70) | (((x) >> 7) & 0x0e))

static inline int m7_sext13 (int v)
{
	return ((int) ((unsigned int) v << 19)) >> 19;
}

static inline int m7_clip10 (int v)
{
	return (v & 0x2000) ? (v | ~0x3ff) : (v & 0x3ff);
}

static inline uint8 m7_wrap (const uint8 *vram, int x, int y)
{
	return vram[1 + (vram[M7_MAP(x, y)] << 7) + M7_TEXEL(x, y)];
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
			uint8	p0 = tex[(map[(x >> 10) & 0xfe] << 7) + ((x >> 7) & 0x0e)]; x += dx;
			uint8	p1 = tex[(map[(x >> 10) & 0xfe] << 7) + ((x >> 7) & 0x0e)]; x += dx;
			uint8	p2 = tex[(map[(x >> 10) & 0xfe] << 7) + ((x >> 7) & 0x0e)]; x += dx;
			uint8	p3 = tex[(map[(x >> 10) & 0xfe] << 7) + ((x >> 7) & 0x0e)]; x += dx;
		#ifdef LSB_FIRST
			*(uint32 *) dst = (uint32) p0 | ((uint32) p1 << 8) | ((uint32) p2 << 16) | ((uint32) p3 << 24);
		#else
			dst[0] = p0; dst[1] = p1; dst[2] = p2; dst[3] = p3;
		#endif
		}
	}
	else
	{
		for (; dst < end; dst += 4)
		{
			uint8	p0 = m7_wrap(vram, x, y); x += dx; y += dy;
			uint8	p1 = m7_wrap(vram, x, y); x += dx; y += dy;
			uint8	p2 = m7_wrap(vram, x, y); x += dx; y += dy;
			uint8	p3 = m7_wrap(vram, x, y); x += dx; y += dy;
		#ifdef LSB_FIRST
			*(uint32 *) dst = (uint32) p0 | ((uint32) p1 << 8) | ((uint32) p2 << 16) | ((uint32) p3 << 24);
		#else
			dst[0] = p0; dst[1] = p1; dst[2] = p2; dst[3] = p3;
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

// Fills lines StartY..EndY of buf, which starts at screen line 0.
static void m7_convert (uint8 *buf, const uint8 *vram, const struct SLineMatrixData *lines, const struct M7Params *p)
{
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

		uint8	*dst = buf + line * M7_BUF_WIDTH;
		m7_line(dst, vram, x, y, dx, dy, p->Repeat, p->HMosaic);

		for (line++, offset++; offset < p->VMosaic && line <= p->EndY; line++, offset++)
			memcpy(buf + line * M7_BUF_WIDTH, dst, M7_BUF_WIDTH);
	}
}

#endif
