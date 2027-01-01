/* Queue of GE lists that are drawn while the CPU goes on.
 *
 * The lists of the emulator are written one after the other into "list", which
 * is used as a ring. The CPU only waits for the GE when it needs something that
 * an unfinished list still reads: room in the ring, a tile in the texture, a
 * frame buffer. Everything else that starts a list, or touches VRAM or the
 * frame buffers with the CPU, calls ge_queue_sync() first. */
#ifndef PSP_GE_QUEUE_H
#define PSP_GE_QUEUE_H

#ifdef __cplusplus
extern "C" {
#endif

/* Call after sceGuInit. */
void ge_queue_init(void);

/* Starts a list. "pass" is the render_timestamp of the tiles it draws. */
void ge_list_begin(int pass);

/* Makes room for the next "bytes" of commands and vertices of this list. Returns
 * 0, and does nothing, if the list would no longer fit in the ring. */
int ge_list_reserve(unsigned int bytes);

/* sceGuGetMemory for vertices and palettes, with room for the commands that
 * follow. Returns NULL if the list is too long; the end of the ring is kept for
 * the commands that must not be left out. */
void *ge_list_memory(unsigned int bytes);

/* Ends the list and lets the GE draw it. If "flip" is set, the frame buffers are
 * swapped as soon as it is done. */
void ge_list_end(int flip);

/* Waits until the frame buffers have been swapped as asked by ge_list_end, so
 * the next frame can be drawn to the one that was visible before. */
void ge_queue_wait_flip(void);

/* The emulation is behind: show frames at once, even with V-sync, so that it can
 * catch up. */
extern int ge_queue_late;

/* Pass up to which the GE is known to be done, and the wait for a later one. */
extern int ge_done_pass;
void ge_queue_wait_pass(int pass);

/* Frames ended with ge_list_end(1). Buffers that are filled by the CPU for the
 * GE alternate with its lowest bit. */
extern unsigned int ge_frame;

/* Waits until everything is drawn and swapped. */
extern int ge_queue_busy;
void ge_queue_finish(void);
static inline void ge_queue_sync(void)
{
	if (ge_queue_busy) ge_queue_finish();
}

#ifdef __cplusplus
}
#endif

#endif
