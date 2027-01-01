/* Raster splits for the PSP GU renderer. See raster_psp.h. */

#include "snes9x.h"
#include "memmap.h"
#include "raster_psp.h"

#define RASTER_FIRST	0x2123
#define RASTER_LAST		0x2132
#define RASTER_BIT(a)	(1u << ((a) - RASTER_FIRST))

// $2130, $2131: colour math
#define RASTER_FLUSH_MASK	(RASTER_BIT(0x2130) | RASTER_BIT(0x2131))

// $212C, $212D: layer enables. With pseudo hires they choose how to draw.
#define RASTER_LAYER_MASK	(RASTER_BIT(0x212c) | RASTER_BIT(0x212d))

// $2126-$2129: window positions
#define RASTER_WINDOW_MASK	(RASTER_BIT(0x2126) | RASTER_BIT(0x2127) | RASTER_BIT(0x2128) | RASTER_BIT(0x2129))

struct RasterSegment	RasterSegments[SNES_HEIGHT_EXTENDED + 1];
struct RasterClip		RasterClips[SNES_HEIGHT_EXTENDED + 1];
int						RasterSegmentCount;
uint32					RasterQueueMask;
bool8					RasterApplying;
uint8					RasterMainLayers, RasterSubLayers;

static int		SegmentStart;
static int		ClipCount;
static struct RasterClip	CurrentClip;
static uint8	Queue[RASTER_LAST - RASTER_FIRST + 1];
static uint8	QueueRed, QueueGreen, QueueBlue;

// Palettes of closed segments that have been changed since. The current one is
// IPPU.ScreenColors, and is not copied before that.
static uint16	Palettes[RASTER_PALETTES - 1][256];
static uint8	PaletteFirst[RASTER_PALETTES], PaletteLast[RASTER_PALETTES];	// colours that differ from the one before
static int		CurrentPalette;

// As for passes in gfx.cpp: after this many palettes in a frame, each has to last
// for a minimum number of lines. Those in between get the later colours.
#define FREE_PALETTES		24
#define MIN_PALETTE_LINES	8

static int		PalettesInFrame, PaletteLine;

void S9xRasterRestart (void)
{
	RasterSegmentCount = 0;
	ClipCount = 0;
	SegmentStart = IPPU.CurrentLine;
	RasterMainLayers = RasterSubLayers = 0;
	CurrentPalette = 0;
	if (SegmentStart == 0)
		PalettesInFrame = PaletteLine = 0;
}

void S9xRasterSplit (void)
{
	int	end = IPPU.CurrentLine - 1;

	if (end >= PPU.ScreenHeight)
		end = PPU.ScreenHeight - 1;
	if (end < SegmentStart)
		return;

	if (PPU.RecomputeClipWindows)
	{
		S9xComputeRasterClip(&CurrentClip);
		PPU.RecomputeClipWindows = FALSE;
	}

	uint16	fixed = BUILD_PIXEL(IPPU.XB[PPU.FixedColourRed], IPPU.XB[PPU.FixedColourGreen], IPPU.XB[PPU.FixedColourBlue]);
	uint16	backdrop = IPPU.ScreenColors[0];

	// It has no unset entries or padding, so it can be compared as a block.
	if (ClipCount == 0 || memcmp(&RasterClips[ClipCount - 1], &CurrentClip, sizeof(CurrentClip)) != 0)
		RasterClips[ClipCount++] = CurrentClip;

	RasterMainLayers |= Memory.FillRAM[0x212c];
	RasterSubLayers |= Memory.FillRAM[0x212d];

	struct RasterSegment	*s = &RasterSegments[RasterSegmentCount];

	if (RasterSegmentCount > 0 && s[-1].Backdrop == backdrop && s[-1].Fixed == fixed &&
		s[-1].Clip == ClipCount - 1 && s[-1].Palette == CurrentPalette)
		s[-1].EndY = end;
	else
	{
		s->StartY = SegmentStart;
		s->EndY = end;
		s->Backdrop = backdrop;
		s->Fixed = fixed;
		s->Clip = ClipCount - 1;
		s->Palette = CurrentPalette;
		RasterSegmentCount++;
	}

	SegmentStart = end + 1;
}

void S9xRasterPaletteChange (int colour)
{
	if (PalettesInFrame >= FREE_PALETTES && IPPU.CurrentLine - PaletteLine < MIN_PALETTE_LINES && IPPU.CurrentLine < PPU.ScreenHeight)
		return;

	S9xRasterSplit();

	if (RasterSegmentCount > 0 && RasterSegments[RasterSegmentCount - 1].Palette == CurrentPalette)
	{
		PalettesInFrame++;
		PaletteLine = IPPU.CurrentLine;

		if (CurrentPalette == RASTER_PALETTES - 1)
		{
			FLUSH_REDRAW();
			return;
		}

		memcpy(Palettes[CurrentPalette++], IPPU.ScreenColors, sizeof(Palettes[0]));
		PaletteFirst[CurrentPalette] = PaletteLast[CurrentPalette] = colour;
	}
	else
	{
		if (colour < PaletteFirst[CurrentPalette])
			PaletteFirst[CurrentPalette] = colour;
		if (colour > PaletteLast[CurrentPalette])
			PaletteLast[CurrentPalette] = colour;
	}
}

const uint16 *S9xRasterPalette (int palette)
{
	return (palette == CurrentPalette ? IPPU.ScreenColors : Palettes[palette]);
}

bool8 S9xRasterSamePalette (int a, int b, int first, int last)
{
	while (++a <= b)
		if (PaletteFirst[a] <= last && PaletteLast[a] >= first)
			return (FALSE);
	return (TRUE);
}

void S9xRasterGetClip (int seg, int sub, int layer, struct ClipDataPSP *clip)
{
	const struct RasterClip	*c = &RasterClips[RasterSegments[seg].Clip];
	const uint32			visible = c->Visible[sub][layer];
	int						count = 0;

	if (visible == 0)
	{
		clip->Left[0] = 1;
		clip->Right[0] = 0;
		count = 1;
	}
	else
	if (visible != (1u << c->Regions) - 1)
	{
		for (int r = 0; r < c->Regions; r++)
		{
			if (!(visible & (1 << r)))
				continue;
			clip->Left[count] = c->Edges[r];
			while (visible & (2 << r))
				r++;
			clip->Right[count++] = c->Edges[r + 1];
		}
	}

	clip->Count = count;
}

bool8 S9xRasterSameClip (int seg_a, int seg_b, int sub, int layer)
{
	const struct RasterClip	*a = &RasterClips[RasterSegments[seg_a].Clip];
	const struct RasterClip	*b = &RasterClips[RasterSegments[seg_b].Clip];

	if (a == b)
		return (TRUE);

	const uint32	visible = a->Visible[sub][layer];

	if (a->Regions == b->Regions && visible == b->Visible[sub][layer])
	{
		// The edges between a visible and a hidden region
		uint32	used = (visible ^ (visible >> 1)) & ((1 << (a->Regions - 1)) - 1);

		for (int r = 1; used; r++, used >>= 1)
			if ((used & 1) && a->Edges[r] != b->Edges[r])
				return (FALSE);
		return (TRUE);
	}

	struct ClipDataPSP	clip_a, clip_b;

	S9xRasterGetClip(seg_a, sub, layer, &clip_a);
	S9xRasterGetClip(seg_b, sub, layer, &clip_b);

	if (clip_a.Count != clip_b.Count)
		return (FALSE);
	for (int c = 0; c < clip_a.Count; c++)
		if (clip_a.Left[c] != clip_b.Left[c] || clip_a.Right[c] != clip_b.Right[c])
			return (FALSE);
	return (TRUE);
}

int S9xRasterClipRun (int from, int sub, int layer)
{
	int	i = from + 1;
	while (i < RasterSegmentCount && S9xRasterSameClip(from, i, sub, layer))
		i++;
	return (i);
}

void S9xRasterQueue (uint8 Byte, uint16 Address)
{
	if (Address == 0x2132)
	{
		if (!(RasterQueueMask & RASTER_BIT(0x2132)))
		{
			QueueRed   = PPU.FixedColourRed;
			QueueGreen = PPU.FixedColourGreen;
			QueueBlue  = PPU.FixedColourBlue;
		}

		if (Byte & 0x80)
			QueueBlue  = Byte & 0x1f;
		if (Byte & 0x40)
			QueueGreen = Byte & 0x1f;
		if (Byte & 0x20)
			QueueRed   = Byte & 0x1f;
	}

	Queue[Address - RASTER_FIRST] = Byte;
	RasterQueueMask |= RASTER_BIT(Address);
}

void S9xRasterDiscardQueue (void)
{
	RasterQueueMask = 0;
}

void S9xRasterCommitQueue (void)
{
	const uint32	colour = RASTER_BIT(0x2132);
	uint32	mask = RasterQueueMask, changed = 0;

	RasterQueueMask = 0;

	for (uint32 left = mask & ~colour; left; left &= left - 1)
	{
		int	r = __builtin_ctz(left);
		if (Queue[r] != Memory.FillRAM[RASTER_FIRST + r])
			changed |= 1u << r;
	}

	if ((mask & colour) && (QueueRed != PPU.FixedColourRed || QueueGreen != PPU.FixedColourGreen || QueueBlue != PPU.FixedColourBlue))
		changed |= colour;

	if (changed & (RASTER_FLUSH_MASK | ((Memory.FillRAM[0x2133] & 8) ? RASTER_LAYER_MASK : 0)))
		FLUSH_REDRAW();
	else
	if (changed)
		S9xRasterSplit();

	if (mask & colour)
	{
		PPU.FixedColourRed   = QueueRed;
		PPU.FixedColourGreen = QueueGreen;
		PPU.FixedColourBlue  = QueueBlue;
		Memory.FillRAM[0x2132] = Queue[0x2132 - RASTER_FIRST];
		changed &= ~colour;
	}

	// Window positions, which games change on every line
	if (changed & RASTER_WINDOW_MASK)
	{
		if (changed & RASTER_BIT(0x2126))
			PPU.Window1Left = Memory.FillRAM[0x2126] = Queue[0x2126 - RASTER_FIRST];
		if (changed & RASTER_BIT(0x2127))
			PPU.Window1Right = Memory.FillRAM[0x2127] = Queue[0x2127 - RASTER_FIRST];
		if (changed & RASTER_BIT(0x2128))
			PPU.Window2Left = Memory.FillRAM[0x2128] = Queue[0x2128 - RASTER_FIRST];
		if (changed & RASTER_BIT(0x2129))
			PPU.Window2Right = Memory.FillRAM[0x2129] = Queue[0x2129 - RASTER_FIRST];
		PPU.RecomputeClipWindows = TRUE;
		changed &= ~RASTER_WINDOW_MASK;
	}

	if (!changed)
		return;

	// Go through the normal decoding. This may run in the middle of a DMA,
	// whose direction checks do not concern these writes.
	bool8	dma = CPU.InDMAorHDMA;
	CPU.InDMAorHDMA = FALSE;
	RasterApplying = TRUE;

	for (int a = RASTER_FIRST; a < 0x2132; a++)
		if (changed & RASTER_BIT(a))
			S9xSetPPU(Queue[a - RASTER_FIRST], a);

	RasterApplying = FALSE;
	CPU.InDMAorHDMA = dma;
}
