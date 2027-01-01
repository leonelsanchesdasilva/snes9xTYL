/* Log of the on-screen profiler, active while the FPS overlay is shown.
 *
 * Keeps one record per second in memory, and appends them to a text file when
 * the menu is opened or the game is closed, as writing to the memory stick would
 * disturb the measurement. */
#ifndef PSP_PROF_LOG_H
#define PSP_PROF_LOG_H

#ifdef __cplusplus
extern "C" {
#endif

/* The counters in g_prof_us start again at 0. */
void prof_log_restart(void);

/* A frame has been drawn; looks for the slowest one of each second. */
void prof_log_frame(void);

/* A second is over. Call before clearing the counters. "us" is its real length,
 * "frames" and "drawn" count emulated and drawn frames, "idle" is the share of
 * SNES time skipped in %. */
void prof_log_second(unsigned int us, unsigned int frames, unsigned int drawn,
	unsigned int idle, int bg_mode);

/* Appends the records to the file and forgets them. "title" is the first line. */
void prof_log_save(const char *path, const char *title);

/* Returns the slowest frame work time (in microseconds) since last restart. */
unsigned int prof_log_get_slowest_total(void);

#ifdef __cplusplus
}
#endif

#endif
