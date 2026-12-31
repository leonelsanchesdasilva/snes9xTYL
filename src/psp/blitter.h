#ifndef _blit_h_
#define _blit_h_

#include "ge_queue.h"



void blit_init(void);
void blit_reinit(void);

static inline void blit_shutdown()
{
	sceGuTerm();
}

void guDrawBuffer(u16* video_buffer,int src_w,int src_h,int src_pitch,int dst_w,int dst_h);
// Same for a frame of the emulator, with the overlay. With the GU engines the
// GE draws it and swaps the frame buffers while the CPU goes on.
void guDrawFrame(u16* video_buffer,int src_w,int src_h,int src_pitch,int dst_w,int dst_h);
void guClear(int dst_w,int dst_h);

// The overlay is shown while os9x_showfps is set. It has to be set again, from
// line 0, when guOverlayValid returns 0.
#define OVERLAY_LINES 13
#define OVERLAY_OFFSET (2*512*272*2+256*240*2+3*256*256*2+256*2*3+3*512*512)
int guOverlayValid(void);
void guSetOverlayLine(int line,const char *str);



#endif
