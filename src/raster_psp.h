/*
 * Raster splits for the PSP GU renderer.
 *
 * Starting a GE pass is expensive, so register changes that only alter where
 * or with which constant colour lines are drawn do not flush the pending
 * lines. They close a segment instead, and all segments up to the next real
 * flush are drawn from one display list.
 *
 * Writes to $2123-$2132 are additionally queued and applied when the next line
 * is rendered. Only the value in force at that point is visible, so a register
 * that is changed and restored within a line causes neither flush nor split.
 *
 * Layers that are switched on or off are treated like ones that a window hides.
 * Palette changes also only close a segment: each one knows its palette.
 */
#ifndef _RASTER_PSP_H_
#define _RASTER_PSP_H_

// The windows of a line. They split it into regions, each layer (BG1-4, sprites
// and the colour window) is visible in some of them. Only edges that a layer
// uses are kept, so what looks the same is the same.
struct RasterClip
{
	uint16	Edges[6];				// Region r is from Edges[r] to Edges[r + 1]
	uint8	Visible[2][6];			// main and sub screen: bit r for region r
	uint8	Regions;
	uint8	Pad;
};

struct RasterSegment
{
	int		StartY, EndY;			// inclusive
	uint16	Backdrop;				// colour 0
	uint16	Fixed;					// $2132 colour, after brightness
	int		Clip;					// index into RasterClips
	int		Palette;				// see S9xRasterPalette
};

extern struct RasterSegment	RasterSegments[];
extern struct RasterClip		RasterClips[];
extern int					RasterSegmentCount;

// $212C and $212D: layers that are on in at least one segment.
extern uint8				RasterMainLayers, RasterSubLayers;

#define RASTER_PALETTES	16

// Closes the segment that ends at the last rendered line, using the current
// register state. Call before changing that state.
void S9xRasterSplit (void);

// Forgets all segments; the next one starts at IPPU.CurrentLine.
void S9xRasterRestart (void);

// Closes the segment if its lines need the old palette. Call before changing a
// colour other than 0, which is only used for the backdrop.
void S9xRasterPaletteChange (int colour);

// The 256 colours of a segment.
const uint16 *S9xRasterPalette (int palette);

// Whether two palettes have the same colours from "first" to "last". b >= a.
bool8 S9xRasterSamePalette (int a, int b, int first, int last);

// Queues a write to $2123-$2132.
void S9xRasterQueue (uint8 Byte, uint16 Address);

// Applies queued writes, flushing or splitting first if a value changed.
void S9xRasterCommitQueue (void);

// Drops queued writes, for when the PPU state is being replaced.
void S9xRasterDiscardQueue (void);

extern uint32	RasterQueueMask;

static inline void S9xRasterCommit (void)
{
	if (RasterQueueMask)
		S9xRasterCommitQueue();
}

// First segment at or after "from" whose layer clip differs from that of
// "from". Layer 5 is the colour window.
int S9xRasterClipRun (int from, int sub, int layer);

// Whether two segments have the same clip for a layer.
bool8 S9xRasterSameClip (int a, int b, int sub, int layer);

// The clip of a layer in the form that the renderer uses.
void S9xRasterGetClip (int seg, int sub, int layer, struct ClipDataPSP *clip);

static inline bool8 S9xRasterNothingVisible (int seg, int sub, int layer)
{
	return (RasterClips[RasterSegments[seg].Clip].Visible[sub][layer] == 0);
}

static inline bool8 S9xRasterAllVisible (int seg, int sub, int layer)
{
	const struct RasterClip	*clip = &RasterClips[RasterSegments[seg].Clip];
	return (clip->Visible[sub][layer] == (1 << clip->Regions) - 1);
}

// Fills in the clip for the current registers. In clip.cpp.
void S9xComputeRasterClip (struct RasterClip *clip);

#endif
