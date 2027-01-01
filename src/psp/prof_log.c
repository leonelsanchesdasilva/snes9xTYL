#include <stdio.h>
#include <string.h>
#include <psppower.h>
#include "prof.h"
#include "prof_log.h"

#define MAX_RECORDS 900			/* 15 minutes, then the oldest are dropped */

/* The buckets that are work of a frame: not the speed limiter and the overlay */
#define WORK_BUCKETS PROF_WAIT

struct record {
	unsigned int second;
	unsigned short fps, drawn;		/* 1/10 per second */
	unsigned short total;			/* times in 1/100 ms */
	unsigned short average[PROF_COUNT];
	unsigned short slowest_total;
	unsigned short slowest[WORK_BUCKETS];
	unsigned short passes;			/* 1/10 per frame */
	unsigned short cpu_mhz, bus_mhz;
	unsigned char idle, bg_mode;
};

static struct record records[MAX_RECORDS];
static unsigned int record_first, record_count;
static unsigned long long elapsed;

static unsigned int last_us[PROF_COUNT];
static unsigned int slowest_us[WORK_BUCKETS], slowest_total;

static unsigned short limit(unsigned int value)
{
	return value>65535 ? 65535 : value;
}

unsigned int prof_log_get_slowest_total(void)
{
	return slowest_total;
}

void prof_log_restart(void)
{
	memset(last_us,0,sizeof(last_us));
	memset(slowest_us,0,sizeof(slowest_us));
	slowest_total=0;
}

void prof_log_frame(void)
{
	unsigned int us[WORK_BUCKETS],total=0;
	int i;

	for (i=0;i<WORK_BUCKETS;i++) {
		us[i]=g_prof_us[i]-last_us[i];
		last_us[i]=g_prof_us[i];
		total+=us[i];
	}
	if (total>slowest_total) {
		slowest_total=total;
		memcpy(slowest_us,us,sizeof(us));
	}
}

void prof_log_second(unsigned int us, unsigned int frames, unsigned int drawn,
	unsigned int idle, int bg_mode)
{
	struct record *r;
	int i;

	if (!us || !frames) return;
	elapsed+=us;

	if (record_count==MAX_RECORDS) {
		record_first=(record_first+1)%MAX_RECORDS;
		record_count--;
	}
	r=&records[(record_first+record_count++)%MAX_RECORDS];

	r->second=(unsigned int)(elapsed/1000000);
	r->fps=limit((unsigned int)(frames*10000000ULL/us));
	r->drawn=limit((unsigned int)(drawn*10000000ULL/us));
	r->total=limit(us/(10*frames));
	for (i=0;i<PROF_COUNT;i++) r->average[i]=limit(g_prof_us[i]/(10*frames));
	r->slowest_total=limit(slowest_total/10);
	for (i=0;i<WORK_BUCKETS;i++) r->slowest[i]=limit(slowest_us[i]/10);
	r->passes=limit(g_prof_gu_calls*10/frames);
	r->cpu_mhz=scePowerGetCpuClockFrequencyInt();
	r->bus_mhz=scePowerGetBusClockFrequencyInt();
	r->idle=idle>100 ? 100 : idle;
	r->bg_mode=bg_mode;
}

static void write_ms(FILE *f, unsigned int value)
{
	fprintf(f," %3u.%02u",value/100,value%100);
}

void prof_log_save(const char *path, const char *title)
{
	FILE *f;
	unsigned int n;
	int i;

	if (!record_count) return;
	f=fopen(path,"a");
	if (!f) return;

	fprintf(f,"%s\n",title);
	fprintf(f,"Times in ms. Left: average per emulated frame. Right: slowest drawn frame of that second.\n"
		"C CPU+PPU, X SuperFX, D DMA, G building GE lists, S waiting for GE, A waiting for APU,\n"
		"V speed limit, O overlay, N GE passes per frame, I idle SNES time, M background mode\n");
	fprintf(f," sec   fps drawn  total      C      X      D      G      S      A      V      O     N   I M  MHz bus |"
		"  total      C      X      D      G      S      A\n");
	for (n=0;n<record_count;n++) {
		const struct record *r=&records[(record_first+n)%MAX_RECORDS];

		fprintf(f,"%4u %3u.%u %3u.%u",r->second,r->fps/10,r->fps%10,r->drawn/10,r->drawn%10);
		write_ms(f,r->total);
		for (i=0;i<PROF_COUNT;i++) write_ms(f,r->average[i]);
		fprintf(f," %3u.%u %3u %u %4u %3u |",r->passes/10,r->passes%10,r->idle,r->bg_mode,r->cpu_mhz,r->bus_mhz);
		write_ms(f,r->slowest_total);
		for (i=0;i<WORK_BUCKETS;i++) write_ms(f,r->slowest[i]);
		fprintf(f,"\n");
	}
	fprintf(f,"\n");
	fclose(f);
	record_first=record_count=0;
}
