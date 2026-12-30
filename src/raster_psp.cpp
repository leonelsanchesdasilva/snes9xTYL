/* Raster splits for the PSP GU renderer. See raster_psp.h. */

#include "snes9x.h"
#include "memmap.h"
#include "raster_psp.h"

#define RASTER_FIRST	0x2123
#define RASTER_LAST		0x2132
#define RASTER_BIT(a)	(1u << ((a) - RASTER_FIRST))

// $212C, $212D: layer enables. $2130, $2131: colour math.
#define RASTER_FLUSH_MASK	(RASTER_BIT(0x212c) | RASTER_BIT(0x212d) | RASTER_BIT(0x2130) | RASTER_BIT(0x2131))

struct RasterSegment	RasterSegments[SNES_HEIGHT_EXTENDED + 1];
struct ClipDataPSP		RasterClips[SNES_HEIGHT_EXTENDED + 1][2];
int						RasterSegmentCount;
uint32					RasterQueueMask;
bool8					RasterApplying;

static int		SegmentStart;
static int		ClipCount;
static uint8	Queue[RASTER_LAST - RASTER_FIRST + 1];
static uint8	QueueRed, QueueGreen, QueueBlue;

void S9xRasterRestart (void)
{
	RasterSegmentCount = 0;
	ClipCount = 0;
	SegmentStart = IPPU.CurrentLine;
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
		S9xComputeClipWindows();
		PPU.RecomputeClipWindows = FALSE;
	}

	uint16	fixed = BUILD_PIXEL(IPPU.XB[PPU.FixedColourRed], IPPU.XB[PPU.FixedColourGreen], IPPU.XB[PPU.FixedColourBlue]);
	uint16	backdrop = IPPU.ScreenColors[0];

	// ClipPSP has no unset entries, so it can be compared as a block.
	if (ClipCount == 0 || memcmp(RasterClips[ClipCount - 1], IPPU.ClipPSP, sizeof(IPPU.ClipPSP)) != 0)
		memcpy(RasterClips[ClipCount++], IPPU.ClipPSP, sizeof(IPPU.ClipPSP));

	struct RasterSegment	*s = &RasterSegments[RasterSegmentCount];

	if (RasterSegmentCount > 0 && s[-1].Backdrop == backdrop && s[-1].Fixed == fixed && s[-1].Clip == ClipCount - 1)
		s[-1].EndY = end;
	else
	{
		s->StartY = SegmentStart;
		s->EndY = end;
		s->Backdrop = backdrop;
		s->Fixed = fixed;
		s->Clip = ClipCount - 1;
		RasterSegmentCount++;
	}

	SegmentStart = end + 1;
}

bool8 S9xRasterSameClip (int seg_a, int seg_b, int sub, int layer)
{
	const struct ClipDataPSP	*a = &RasterClips[RasterSegments[seg_a].Clip][sub];
	const struct ClipDataPSP	*b = &RasterClips[RasterSegments[seg_b].Clip][sub];

	if (a == b)
		return (TRUE);
	if (a->Count[layer] != b->Count[layer])
		return (FALSE);
	for (int c = 0; c < a->Count[layer]; c++)
		if (a->Left[c][layer] != b->Left[c][layer] || a->Right[c][layer] != b->Right[c][layer])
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

	for (int a = RASTER_FIRST; a < 0x2132; a++)
		if ((mask & RASTER_BIT(a)) && Queue[a - RASTER_FIRST] != Memory.FillRAM[a])
			changed |= RASTER_BIT(a);

	if ((mask & colour) && (QueueRed != PPU.FixedColourRed || QueueGreen != PPU.FixedColourGreen || QueueBlue != PPU.FixedColourBlue))
		changed |= colour;

	if (changed & RASTER_FLUSH_MASK)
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
