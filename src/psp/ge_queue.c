#include "psp.h"

#include <pspge.h>
#include <pspgu.h>
#include "prof.h"
#include "ge_queue.h"

extern int os9x_vsync;

/* From libgu (guInternal.h) */
typedef struct {
	unsigned int *start;
	unsigned int *current;
	int parent_context;
} GuDisplayList;
extern GuDisplayList *gu_list;
extern int ge_list_executed[];

#define RING_SIZE   sizeof(list)		/* a power of two */
#define RING_TAIL   (1024*1024)			/* of one list, not for ge_list_memory */
#define COMMANDS    (8*1024)			/* room left after each reservation */
#define MAX_PENDING 32					/* the GE driver has 64 */

/* Positions count all bytes ever written; modulo RING_SIZE they give the
 * offset in the ring. They wrap around, so only compare differences. */
struct pending_list {
	unsigned int start;
	int id;
	int pass;
	unsigned short seq;
};

static struct pending_list pending[MAX_PENDING];
static unsigned int pending_first, pending_count;
static struct pending_list current;
static unsigned int ring_pos;
static unsigned short last_seq;
static int building;

/* Written by the finish interrupt. */
static volatile unsigned short done_seq;
static volatile unsigned short flip_seq;	/* list to flip after, 0 = none */
static volatile unsigned int flip_vcount;
static volatile int flip_waits;			/* the last flip happens at the vertical blank */

int ge_done_pass;
int ge_queue_busy;
int ge_queue_late;
unsigned int ge_frame;

#define PENDING(i) pending[(pending_first+(i))%MAX_PENDING]

static void ge_flip(void)
{
	flip_seq=0;
	flip_vcount=sceDisplayGetVcount();
	flip_waits=os9x_vsync && !ge_queue_late;
	guSwapBuffersBehaviour(flip_waits ? PSP_DISPLAY_SETBUF_NEXTFRAME : PSP_DISPLAY_SETBUF_IMMEDIATE);
	sceGuSwapBuffers();
	guSwapBuffersBehaviour(PSP_DISPLAY_SETBUF_IMMEDIATE);
}

/* Runs in an interrupt. Lists from other places have the id 0. */
static void ge_finished(int id)
{
	if (!id) return;
	done_seq=id;
	if (flip_seq==id) ge_flip();
}

void ge_queue_init(void)
{
	sceGuSetCallback(GU_CALLBACK_FINISH,ge_finished);
	pending_first=pending_count=0;
	flip_seq=0;
	flip_vcount=sceDisplayGetVcount()-1;
	building=ge_queue_busy=0;
}

/* Forgets the oldest n lists, which are done. */
static void ge_pop(unsigned int n)
{
	while (n--) {
		unsigned short seq=pending[pending_first].seq;

		ge_done_pass=pending[pending_first].pass;
		pending_first=(pending_first+1)%MAX_PENDING;
		pending_count--;

		/* Normally the interrupt has done this. */
		if (flip_seq==seq) {
			int intr=sceKernelCpuSuspendIntr();
			if (flip_seq==seq) ge_flip();
			sceKernelCpuResumeIntr(intr);
		}
	}
}

static void ge_pop_done(void)
{
	unsigned short done=done_seq;
	unsigned int n=0;

	while (n<pending_count && (short)(done-PENDING(n).seq)>=0) n++;
	ge_pop(n);
}

/* Waits for pending list i and all before it. */
static void ge_wait(unsigned int i)
{
	unsigned short seq=PENDING(i).seq;

	/* The driver reuses the ids of lists that are done, so only wait for one
	 * that is not. */
	if ((short)(done_seq-seq)<0) {
		int prof=prof_enter(PROF_GE);
		sceGeListSync(PENDING(i).id,0);
		prof_leave(prof);
	}
	ge_pop(i+1);
}

static unsigned int ge_pos(void)
{
	unsigned int offset=((unsigned int)gu_list->current&0x0fffffff)-((unsigned int)list&0x0fffffff);

	/* The end of the ring is the start of the next round. */
	return ring_pos+((offset-ring_pos)&(RING_SIZE-1));
}

/* Waits until no pending list needs the ring up to position "end". */
static void ge_wait_room(unsigned int end)
{
	unsigned int i=pending_count;

	while (i--)
		if ((int)(end-RING_SIZE-PENDING(i).start)>0) {
			ge_wait(i);
			return;
		}
}

void ge_list_begin(int pass)
{
	ge_pop_done();
	if (pending_count==MAX_PENDING) ge_wait(0);

	ring_pos=(ring_pos+63)&~63;
	if ((ring_pos&(RING_SIZE-1))+2*COMMANDS>RING_SIZE)
		ring_pos=(ring_pos+RING_SIZE-1)&~(RING_SIZE-1);
	ge_wait_room(ring_pos+2*COMMANDS);

	if (!++last_seq) last_seq=1;
	current.start=ring_pos;
	current.pass=pass;
	current.seq=last_seq;
	building=ge_queue_busy=1;

	sceGuStart(GU_DIRECT,(char*)list+(ring_pos&(RING_SIZE-1)));
	current.id=ge_list_executed[0];
}

static int ge_reserve(unsigned int bytes, unsigned int tail)
{
	unsigned int start,end;

	bytes+=COMMANDS;
	ring_pos=start=ge_pos();
	if ((start&(RING_SIZE-1))+bytes>RING_SIZE)
		start=(start+RING_SIZE-1)&~(RING_SIZE-1);
	end=start+bytes;
	if (end+tail-current.start>RING_SIZE) return 0;

	if (pending_count) ge_wait_room(end);

	if (start!=ring_pos) {
		/* Go on at the start of the ring. */
		unsigned int target=(unsigned int)list&0x0fffffff;

		gu_list->current[0]=0x10000000|((target>>8)&0x0f0000);	/* BASE */
		gu_list->current[1]=0x08000000|(target&0xffffff);		/* JUMP */
		gu_list->current=(unsigned int*)((unsigned int)list|0x40000000);
		ring_pos=start;
		sceGeListUpdateStallAddr(current.id,gu_list->current);
	}
	return 1;
}

int ge_list_reserve(unsigned int bytes)
{
	return ge_reserve(bytes,0);
}

void *ge_list_memory(unsigned int bytes)
{
	if (!ge_reserve(bytes,RING_TAIL)) return NULL;
	return sceGuGetMemory(bytes);
}

void ge_list_end(int flip)
{
	if (flip) {
		ge_frame++;
		flip_seq=current.seq;
	}
	PENDING(pending_count)=current;
	pending_count++;
	sceGuFinishId(current.seq);
	ring_pos=ge_pos();
	building=0;
}

void ge_queue_wait_flip(void)
{
	unsigned int i;

	ge_pop_done();
	if (flip_seq)
		for (i=0;i<pending_count;i++)
			if (PENDING(i).seq==flip_seq) {
				ge_wait(i);
				break;
			}

	if (flip_waits && sceDisplayGetVcount()==flip_vcount) {
		/* The old frame buffer is visible until the next vertical blank. */
		int prof=prof_enter(PROF_WAIT);
		sceDisplayWaitVblankStart();
		prof_leave(prof);
	}
}

void ge_queue_wait_pass(int pass)
{
	unsigned int i;

	ge_pop_done();
	for (i=0;i<pending_count;i++)
		if (PENDING(i).pass-pass>=0) {
			ge_wait(i);
			return;
		}
}

void ge_queue_finish(void)
{
	/* A list that is not complete never ends. */
	if (building) return;

	if (pending_count) ge_wait(pending_count-1);
	sceGeDrawSync(0);
	ge_queue_busy=0;
}
