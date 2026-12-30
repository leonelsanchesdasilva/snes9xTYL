/* On-screen profiler (active only while os9x_showfps is on).
 *
 * Accounting is exclusive: exactly one bucket is charged at any moment, and
 * entering a nested scope (e.g. a GU flush triggered from inside a DMA) stops
 * charging the outer one. PROF_CPU is whatever is left: 65c816 + PPU registers
 * + HDMA + everything not listed. */
#ifndef PSP_PROF_H
#define PSP_PROF_H

enum
{
	PROF_CPU,		/* C */
	PROF_GSU,		/* X: SuperFX */
	PROF_DMA,		/* D: general-purpose DMA */
	PROF_GU,		/* G: building GE lists, tile conversion */
	PROF_GE,		/* S: blocked in sceGuSync */
	PROF_APU,		/* A: blocked waiting for the Media Engine */
	PROF_WAIT,		/* V: vsync + speed limiter */
	PROF_OVERLAY,	/* O: drawing these numbers */
	PROF_COUNT
};

#ifdef __cplusplus
extern "C" {
#endif

extern int os9x_showfps;
extern unsigned int g_prof_us[PROF_COUNT];
extern unsigned int g_prof_last;
extern int g_prof_cur;
extern unsigned int g_prof_gu_calls;
extern unsigned int g_prof_idle_cycles;	/* SNES master cycles skipped by idle detection */
unsigned int sceKernelGetSystemTimeLow(void);

#ifdef __cplusplus
}
#endif

static inline int prof_enter(int bucket)
{
	int prev;
	unsigned int now;

	if (!os9x_showfps)
		return -1;
	now = sceKernelGetSystemTimeLow();
	prev = g_prof_cur;
	g_prof_us[prev] += now - g_prof_last;
	g_prof_last = now;
	g_prof_cur = bucket;
	return prev;
}

static inline void prof_leave(int prev)
{
	if (prev >= 0)
		prof_enter(prev);
}

#ifdef __cplusplus
struct ProfScope
{
	int prev;
	explicit ProfScope(int bucket) : prev(prof_enter(bucket)) {}
	~ProfScope() { prof_leave(prev); }
};
#endif

#endif
