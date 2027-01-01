 #define PASSWORD_XORED "watashihaos9xpspdesu."

/*******************************************************************************
  Snes9x - Portable Super Nintendo Entertainment System (TM) emulator.

  (c) Copyright 1996 - 2002 Gary Henderson (gary.henderson@ntlworld.com) and
                            Jerremy Koot (jkoot@snes9x.com)

  (c) Copyright 2001 - 2004 John Weidman (jweidman@slip.net)

  (c) Copyright 2002 - 2004 Brad Jorsch (anomie@users.sourceforge.net),
                            funkyass (funkyass@spam.shaw.ca),
                            Joel Yliluoma (http://iki.fi/bisqwit/)
                            Kris Bleakley (codeviolation@hotmail.com),
                            Matthew Kendora,
                            Nach (n-a-c-h@users.sourceforge.net),
                            Peter Bortas (peter@bortas.org) and
                            zones (kasumitokoduck@yahoo.com)

  C4 x86 assembler and some C emulation code
  (c) Copyright 2000 - 2003 zsKnight (zsknight@zsnes.com),
                            _Demo_ (_demo_@zsnes.com), and Nach

  C4 C++ code
  (c) Copyright 2003 Brad Jorsch

  DSP-1 emulator code
  (c) Copyright 1998 - 2004 Ivar (ivar@snes9x.com), _Demo_, Gary Henderson,
                            John Weidman, neviksti (neviksti@hotmail.com),
                            Kris Bleakley, Andreas Naive

  DSP-2 emulator code
  (c) Copyright 2003 Kris Bleakley, John Weidman, neviksti, Matthew Kendora, and
                     Lord Nightmare (lord_nightmare@users.sourceforge.net

  OBC1 emulator code
  (c) Copyright 2001 - 2004 zsKnight, pagefault (pagefault@zsnes.com) and
                            Kris Bleakley
  Ported from x86 assembler to C by sanmaiwashi

  SPC7110 and RTC C++ emulator code
  (c) Copyright 2002 Matthew Kendora with research by
                     zsKnight, John Weidman, and Dark Force

  S-DD1 C emulator code
  (c) Copyright 2003 Brad Jorsch with research by
                     Andreas Naive and John Weidman

  S-RTC C emulator code
  (c) Copyright 2001 John Weidman

  ST010 C++ emulator code
  (c) Copyright 2003 Feather, Kris Bleakley, John Weidman and Matthew Kendora

  Super FX x86 assembler emulator code
  (c) Copyright 1998 - 2003 zsKnight, _Demo_, and pagefault

  Super FX C emulator code
  (c) Copyright 1997 - 1999 Ivar, Gary Henderson and John Weidman


  SH assembler code partly based on x86 assembler code
  (c) Copyright 2002 - 2004 Marcus Comstedt (marcus@mc.pp.se)


  Specific ports contains the works of other authors. See headers in
  individual files.

  Snes9x homepage: http://www.snes9x.com

  Permission to use, copy, modify and distribute Snes9x in both binary and
  source form, for non-commercial purposes, is hereby granted without fee,
  providing that this license information and copyright notice appear with
  all copies and any derived work.

  This software is provided 'as-is', without any express or implied
  warranty. In no event shall the authors be held liable for any damages
  arising from the use of this software.

  Snes9x is freeware for PERSONAL USE only. Commercial users should
  seek permission of the copyright holders first. Commercial use includes
  charging money for Snes9x or software derived from Snes9x.

  The copyright holders request that bug fixes and improvements to the code
  should be forwarded to them so everyone can benefit from the modifications
  in future versions.

  Super NES and Super Nintendo Entertainment System are trademarks of
  Nintendo Co., Limited and its subsidiary companies.
*******************************************************************************/
#include <stdio.h>
#include <ctype.h>
#include <string.h>
#include "snes9x.h"
#include "prof.h"
#include "prof_log.h"
#include "fxemu.h"
#include "memmap.h"
#include "debug.h"
#include "cpuexec.h"
#include "ppu.h"
#include "snapshot.h"
#include "controls.h"
#ifdef ME_SOUND
#include "apu.h"
#include "soundux.h"
#include "spc700.h"
#else
#include "apu/apu.h"
#ifndef MAX_BUFFER_SIZE
#define MAX_BUFFER_SIZE (1024 * 16)
#endif
static struct {
	int sound_fd;
	int buffer_size;
	int sound_switch;
	bool8 mute_sound;
	bool8 encoded;
} stSoundStatus;
#endif
#include "display.h"
#include "gfx.h"
#include "psp/counter.h"
//#include "spc7110.h"

#include "psp/psp.h"
#include "psp/filer.h"
#include "psp/menu.h"
#include "psp/imageio.h"

#include "danzeff.h"


#include "psp/openspc++/os9xZ_openspc.h"

#include "tile_psp.h"

#include <pspaudio.h>

/* Define the module info section */
//PSP_MODULE_INFO("snes9xTYL", 0x1000, 0, 4);
__asm__ (
	".global __lib_ent_top;"
	".global __lib_ent_bottom;"
	".global __lib_stub_top;"
	".global __lib_stub_bottom;");

PSP_MODULE_INFO("snes9xTYL", 0, 1, 0);
/* Define the main thread's attribute value (optional) */
//PSP_MAIN_THREAD_ATTR(PSP_THREAD_ATTR_VFPU);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER|PSP_THREAD_ATTR_VFPU);
PSP_MAIN_THREAD_STACK_SIZE_KB(256); /* smaller stack for kernel thread */
//7000 not enough
//9000 not enough rom ok next ng
//11000 user ok me anime ng
//12000 ok
//14000x
//28000x
//PSP_HEAP_SIZE_MAX();
PSP_HEAP_SIZE_KB(-2048);

#ifdef PROFILE
profile_t profile_data;
#endif
#include "psp_net.h"
#include "cheats.h"
extern "C" {

#ifdef USE_ADHOC
#include "pspadhoc.h"
#endif

#include "img_jpeg.h"

#include "psp/blitter.h"

#include "message.c"
#include "decrypt.h"

#include "cptbl.h"

#ifdef HOME_HOOK
#include "homehook.h"
#endif
#include "clock.h"
#include "ge_queue.h"
#ifdef ME_SOUND
#include "me.h"
#endif

uint32 caCRC32(uint8 *array, uint32 size, register uint32 crc32 = 0xFFFFFFFF);
static int net_waitpause_state(int show_menu);
static void net_send_state();
static void net_receive_settings();
static void net_send_settings();
static void net_flush_net(int to_send);
static void before_pause();
static void after_pause();
static void set_cpu_clock();
#ifndef FW3X
int initUSBdrivers();
int endUSBdrivers();
#endif


float vfpumulsin(float mul,float angle,float range);

int inputBoxOK(const char *msg);
void msgBox(const char *msg,int delay_vblank=10);
int msgBoxLines(const char *msg,int delay_vblank=10);
int save_rom_settings(int game_crc32,const char *name);

extern int pg_drawframe;

int menu_modified;

int bypass_rom_settings;

char os9x_devicename[256];

u16 *clut256;


int swap_buf;


static SceKernelTimeval next1 = { 0, 0 };
static SceKernelTimeval next1_autofs = { 0, 0 };

static SceKernelTimeval os9x_autosavetimer_tv = {0,0};

int os9x_load(const char *ext);
int os9x_remove(const char *ext);
int os9x_loadfname(const char *fname);
int os9x_save(const char *ext);
int os9x_S9Xsave(const char *ext);
}


extern struct SCheatData Cheat;


const char *S9xGetSaveFilename( const char *e );

int os9x_apu_ratio,os9x_fpslimit;
int os9x_usballowed;

char str_tmp[256];
char LaunchDir[256];
char SaveDir[256];
char romPath[256];
char lastRom[256];
char os9x_viewfile_path[256];

char os9x_nickname[256];
int os9x_timezone,os9x_daylsavings;
int os9x_language=PSP_SYSTEMPARAM_LANGUAGE_ENGLISH; //need to be initialized for early error messages! (before calling getsysparam)
int os9x_menumusic,os9x_menufx,os9x_menupadbeep;
int os9x_autostart,os9x_osk;
int os9x_btn_positive_code;
int os9x_btn_negative_code;
const char *os9x_btn_positive_str;
const char *os9x_btn_negative_str;

IMAGE* bg_img;
int bg_img_mul;
int bg_img_num;

extern "C" {
IMAGE *icons[8];
int icons_col[8];
}
u16 os9x_savestate_mini[128*120];

int os9x_notfirstlaunch;

unsigned int __attribute__((aligned(64))) list[262144*4];

int debug_count=0;
int debug_counts[100];
char debug_str_value[128]="";
char * debug_str=debug_str_value;
char me_debug_str_value[128]="";
char * me_debug_str=(char*)UNCACHE_PTR(&me_debug_str_value);
#include "gammatab.h"

#define AUTO_FSKIP 10
#define SKEEZIX_FSKIP 11
#define MIN_AUTOFRAME_LAG 200  //0,2 ms
#define MAX_FRAME_LAG 50000  //50 ms, what faster frames have to make up for

int os9x_netplay,os9x_conId; //conId : 2 is client, 1 is server


uint8  __attribute__((aligned(64))) pkt_recv[NET_PKT_LEN],pkt_send[NET_PKT_LEN];

int os9x_updatepadcpt,os9x_updatepadFrame;
int os9x_padfirstcall;
int os9x_adhoc_active;
int os9x_padindex,os9x_netpadindex;
char os9x_IPaddr[32];
int os9x_vsync;
int os9x_screenLeft,os9x_screenTop,os9x_screenHeight,os9x_screenWidth;
int os9x_renderingpass,os9x_snesheight,os9x_forcepal_ntsc;
int os9x_externstate_mode,os9x_autosavesram;
int os9x_lowbat,os9x_autosavetimer;
int os9x_TurboMode;

int os9x_BG0,os9x_BG1,os9x_BG2,os9x_BG3,os9x_OBJ,os9x_easy,os9x_hack,os9x_applyhacks;
int os9x_SA1_exec;
int os9x_SFX_overclock;

int os9x_inputs[32],os9x_inputs_analog;
int os9x_snespad,os9x_oldsnespad,os9x_specialaction,os9x_specialaction_old;
int os9x_netsnespad[NET_DELAY][5];
int os9x_netcrc32[NET_DELAY][5];
int os9x_netsynclost;
int os9x_oldframe;

int os9x_getnewfile=0;
int os9x_showfps,os9x_showpass;
int os9x_padvalue,os9x_padvalue_ax,os9x_padvalue_ay;

int os9x_cpuclock;
extern "C" {uint32 os9x_ColorsChanged;}
uint32 os9x_gammavalue;
int os9x_fastsprite;
int32 os9x_ShowSub;
int os9x_render;
int os9x_softrendering,os9x_smoothing;

int os9x_fskipvalue;
uint32 os9x_autofskip_SkipFrames;
uint32 os9x_autofskip_MaxSkipFrames;
int os9x_CyclesPercentage;
int os9x_apuenabled;
int* os9x_apuenabled_ptr;
int os9x_DisableHDMA;
#ifdef DEBUGGER
int os9x_DisableIRQ;
#endif
int os9x_speedlimit;

int os9x_sndfreq;
int os9x_vol_adjust;
char rom_filename[256];
char shortrom_filename[64];

volatile int me_resume_flag_value=0;
volatile int *me_resume_flag_p=&me_resume_flag_value;
#define me_resumeing (*me_resume_flag_p)

//int testval;

int in_emu;

/*******************************/

static SceKernelTimeval	s_tvStart;
static int				s_iFrame,s_iFrameAuto,s_iFrameReal;
int				s_TotalFrame;


int os9x_paused=0;
int *os9x_paused_ptr;

volatile int			g_bLoop = true;
volatile int				g_sndthread = -1,g_updatethread= -1,g_mainthread=-1;
volatile int g_bSleep;

static int samples_error;
static int current_SoundBuffer=0;
static u32 snd_freqratio,snd_freqerr;
volatile uint16 __attribute__((aligned(64))) SoundBuffer[4][MAX_BUFFER_SIZE];

#ifdef ME_SOUND
typedef struct {
	uint8 *buffer[4];
	int buffer_idx;
	int sample_count;
	int freqratio;
	int freqerr;
	int *os9x_apuenabled_ptr;
	int *os9x_paused_ptr;
	int exit;
	int mixsample_flag;
	//uint8 *apu_ram;
} me_sound_t;

volatile me_sound_t __attribute__((aligned(64))) me_sound_data;
volatile struct me_struct *me_data;

int devkit_version;
bool8 s9xStandBy = false;

#endif

//static uint8 __attribute__((aligned(64))) 	GFX_Screen[SNES_WIDTH * SNES_HEIGHT_EXTENDED * 2];
static uint8 __attribute__((aligned(64))) 	GFX_SubScreen[SNES_WIDTH * SNES_HEIGHT_EXTENDED * 2];
static uint8 __attribute__((aligned(64))) 	GFX_ZBuffer[SNES_WIDTH * SNES_HEIGHT_EXTENDED * 2];
static uint8 __attribute__((aligned(64))) 	GFX_SubZBuffer[SNES_WIDTH * SNES_HEIGHT_EXTENDED * 2];


#define timercmp(a, b, CMP)	(((a)->tv_sec == (b)->tv_sec) ? ((a)->tv_usec CMP (b)->tv_usec) : ((a)->tv_sec CMP (b)->tv_sec))

extern "C"{

////////////////////////////////////////////////////////////////////////////////////////
// Check for exiting flag
////////////////////////////////////////////////////////////////////////////////////////
static int s_prev_snespad = 0;

static void psp_init_snes9x_controls(void)
{
	static const char *const kBtnNames[12] = {
		"Joypad1 R", "Joypad1 L", "Joypad1 X", "Joypad1 A",
		"Joypad1 Right", "Joypad1 Left", "Joypad1 Down", "Joypad1 Up",
		"Joypad1 Start", "Joypad1 Select", "Joypad1 Y", "Joypad1 B"
	};
	S9xUnmapAllControls();
	S9xSetController(0, CTL_JOYPAD, 0, 0, 0, 0);
	S9xSetController(1, CTL_JOYPAD, 1, 0, 0, 0);
	for (int i = 0; i < 12; i++)
		S9xMapButton((uint32)(i + 1), S9xGetCommandT(kBtnNames[i]), false);
	s_prev_snespad = 0;
}

static void psp_sync_snes9x_controls(int pad)
{
	int changed = pad ^ s_prev_snespad;
	if (!changed)
		return;
	for (int i = 0; i < 12; i++)
	{
		int mask = 0x10 << i;
		if (changed & mask)
			S9xReportButton((uint32)(i + 1), (pad & mask) != 0);
	}
	s_prev_snespad = pad;
}

int psp_ExitCheck(){
	return !g_bLoop;
}
static bool g_boot_stage_active = false;
static int g_boot_stage_frame = 0;
static int g_boot_log_y = 0;
extern "C" void psp_log_boot_stage(const char *stage)
{
#ifdef PSP_BOOT_STAGE_LOG
	char tmp_str[256];
	if (strcmp(stage, "Memory.Init\n") == 0) g_boot_log_y = 0;
	pgPrintAllBG(0, g_boot_log_y % 34, 0xffff, stage);
	g_boot_log_y++;
	snprintf(tmp_str, sizeof(tmp_str), "%s/boot_stage.txt", LaunchDir);
	int flags = (strcmp(stage, "Memory.Init\n") == 0)
		? (PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC)
		: (PSP_O_WRONLY | PSP_O_CREAT | PSP_O_APPEND);
	SceUID fd = sceIoOpen(tmp_str, flags, 0777);
	if (fd >= 0) {
		sceIoWrite(fd, stage, strlen(stage));
		sceIoClose(fd);
	}
	g_boot_stage_active = true;
#else
	(void)stage;
#endif
}
static void write_boot_stage(const char *stage)
{
	char line[128];
	snprintf(line, sizeof(line), "%s\n", stage);
	psp_log_boot_stage(line);
}
static void clear_boot_stage(void)
{
	if (!g_boot_stage_active) return;
	g_boot_stage_frame++;
	if (g_boot_stage_frame == 1) {
		pgFillAllvram(0);
		write_boot_stage("Frame1Deinit");
	} else if (g_boot_stage_frame == 3) {
		write_boot_stage("Frame3");
	} else if (g_boot_stage_frame == 10) {
		write_boot_stage("Frame10");
	} else if (g_boot_stage_frame == 60 || g_boot_stage_frame == 90 ||
	           g_boot_stage_frame == 120 || g_boot_stage_frame == 180 ||
	           g_boot_stage_frame == 240) {
		if (g_boot_stage_frame == 60) pgFillAllvram(0);
		char fmsg[32];
		snprintf(fmsg, sizeof(fmsg), "Frame%d", g_boot_stage_frame);
		write_boot_stage(fmsg);
#ifdef ME_SOUND
		{
			char me_dbg[160];
			snprintf(me_dbg, sizeof(me_dbg),
				"ME ag=%d ac=%d p=%02X,%02X,%02X,%02X w=%d/%d pc=%06X\n",
				(int)apu_glob_cycles, (int)Uncache_APU_Cycles,
				Uncache_APU_OutPorts[0], Uncache_APU_OutPorts[1],
				Uncache_APU_OutPorts[2], Uncache_APU_OutPorts[3],
				(int)APUPack.apu_ram_write_cpt1_me, (int)apu_ram_write_cpt2,
				(unsigned)Registers.PBPC);
			psp_log_boot_stage(me_dbg);
		}
#endif
		if (g_boot_stage_frame == 240) g_boot_stage_active = false;
	}
}

static void ErrorExit(const char *msg)
{
	FILE* f;
	char tmp_str[256];
	sprintf(tmp_str,"%s/error.txt",LaunchDir);
	f = fopen(tmp_str,"wb");
	if (f){
		fwrite(msg,1,strlen(msg),f);
		fclose(f);
	}
    sceKernelExitGame();
}
////////////////////////////////////////////////////////////////////////////////////////
// Read inputs
////////////////////////////////////////////////////////////////////////////////////////
static void update_pad(){
	SceCtrlData	ctl;

	//sceCtrlReadBufferPositive( &ctl, 1 );
	sceCtrlPeekBufferPositive( &ctl, 1 );

	if (!os9x_inputs_analog) {
		if (ctl.Ly >= 0xD0) ctl.Buttons|=PSP_CTRL_DOWN;  // DOWN
  	if (ctl.Ly <= 0x30) ctl.Buttons|=PSP_CTRL_UP;    // UP
  	if (ctl.Lx <= 0x30) ctl.Buttons|=PSP_CTRL_LEFT;  // LEFT
  	if (ctl.Lx >= 0xD0) ctl.Buttons|=PSP_CTRL_RIGHT; // RIGHT
	}

	os9x_padvalue=ctl.Buttons;
	os9x_padvalue_ax=ctl.Lx;
	os9x_padvalue_ay=ctl.Ly;

	os9x_oldsnespad=os9x_snespad;

#ifdef USE_ADHOC
	int i,j;
	if (os9x_netplay) {
		for (i=0;i<5;i++) {
			for (j=0;j<NET_DELAY-1;j++) {
				os9x_netsnespad[j][i]=os9x_netsnespad[j+1][i];
				os9x_netcrc32[j][i]=os9x_netcrc32[j+1][i];
			}
		}
	}
#endif

	os9x_snespad=0;
	os9x_specialaction=0;

#ifndef HOME_HOOK
	if ((os9x_inputs[PSP_TL_TR])&&(os9x_padvalue & PSP_CTRL_LTRIGGER)&&(os9x_padvalue & PSP_CTRL_RTRIGGER)) {
		os9x_snespad|=os9x_inputs[PSP_TL_TR];
		os9x_padvalue&=~(PSP_CTRL_LTRIGGER|PSP_CTRL_RTRIGGER);
	}
#endif
	if ((os9x_inputs[PSP_TL_START])&&(os9x_padvalue & PSP_CTRL_LTRIGGER)&&(os9x_padvalue & PSP_CTRL_START)) {
		os9x_snespad|=os9x_inputs[PSP_TL_START];
		os9x_padvalue&=~(PSP_CTRL_LTRIGGER|PSP_CTRL_START);
	}
	if ((os9x_inputs[PSP_TR_START])&&(os9x_padvalue & PSP_CTRL_RTRIGGER)&&(os9x_padvalue & PSP_CTRL_START)) {
		os9x_snespad|=os9x_inputs[PSP_TR_START];
		os9x_padvalue&=~(PSP_CTRL_RTRIGGER|PSP_CTRL_START);
	}
	if ((os9x_inputs[PSP_TL_SELECT])&&(os9x_padvalue & PSP_CTRL_LTRIGGER)&&(os9x_padvalue & PSP_CTRL_SELECT)) {
		os9x_snespad|=os9x_inputs[PSP_TL_SELECT];
		os9x_padvalue&=~(PSP_CTRL_LTRIGGER|PSP_CTRL_SELECT);
	}
	if ((os9x_inputs[PSP_TR_SELECT])&&(os9x_padvalue & PSP_CTRL_RTRIGGER)&&(os9x_padvalue & PSP_CTRL_SELECT)) {
		os9x_snespad|=os9x_inputs[PSP_TR_SELECT];
		os9x_padvalue&=~(PSP_CTRL_RTRIGGER|PSP_CTRL_SELECT);
	}
	if ((os9x_inputs[PSP_SELECT_START])&&(os9x_padvalue & PSP_CTRL_SELECT)&&(os9x_padvalue & PSP_CTRL_START)) {
		os9x_snespad|=os9x_inputs[PSP_SELECT_START];
		os9x_padvalue&=~(PSP_CTRL_SELECT|PSP_CTRL_START);
	}

	if (os9x_padvalue & PSP_CTRL_UP) os9x_snespad|=os9x_inputs[PSP_UP];
	if (os9x_padvalue & PSP_CTRL_DOWN) os9x_snespad|=os9x_inputs[PSP_DOWN];
	if (os9x_padvalue & PSP_CTRL_LEFT) os9x_snespad|=os9x_inputs[PSP_LEFT];
	if (os9x_padvalue & PSP_CTRL_RIGHT) os9x_snespad|=os9x_inputs[PSP_RIGHT];

	if (os9x_inputs_analog) {
		if (os9x_padvalue_ay<0x30) os9x_snespad|=os9x_inputs[PSP_AUP];
		if (os9x_padvalue_ay>0xA0) os9x_snespad|=os9x_inputs[PSP_ADOWN];
		if (os9x_padvalue_ax<0x30) os9x_snespad|=os9x_inputs[PSP_ALEFT];
		if (os9x_padvalue_ax>0xA0) os9x_snespad|=os9x_inputs[PSP_ARIGHT];
	}

	if (os9x_padvalue & PSP_CTRL_CIRCLE) os9x_snespad|=os9x_inputs[PSP_CIRCLE];
	if (os9x_padvalue & PSP_CTRL_CROSS) os9x_snespad|=os9x_inputs[PSP_CROSS];
	if (os9x_padvalue & PSP_CTRL_SQUARE) os9x_snespad|=os9x_inputs[PSP_SQUARE];
	if (os9x_padvalue & PSP_CTRL_TRIANGLE) os9x_snespad|=os9x_inputs[PSP_TRIANGLE];

	if (os9x_padvalue & PSP_CTRL_START) os9x_snespad|=os9x_inputs[PSP_START];
	if (os9x_padvalue & PSP_CTRL_SELECT) os9x_snespad|=os9x_inputs[PSP_SELECT];
	if (os9x_padvalue & PSP_CTRL_LTRIGGER) os9x_snespad|=os9x_inputs[PSP_TL];
	if (os9x_padvalue & PSP_CTRL_RTRIGGER) os9x_snespad|=os9x_inputs[PSP_TR];
	//if (os9x_padvalue & PSP_CTRL_NOTE) os9x_snespad|=os9x_inputs[PSP_NOTE];


	os9x_specialaction=os9x_snespad&0xFFFF0000;
	os9x_snespad&=0xFFFF;
	psp_sync_snes9x_controls(os9x_snespad);

	// NET STUFF HERE
	//  Standard PACKET is 8 bytes.
	//  Offset   What
	//  0        1 byte : command
	//  cmd = 0
	//  1				 frame number & 255.
	//	2        2*3 bytes : snes pad frame-3,snes pad frame-2,snes pad frame-1
	//
	//  cmd = 1  resync. If sent by client, ask server to do a resync
	//						  		 If sent by server, the savestate follows.
	//
	//  cmd = 2 => going to menu => pause
	//  cmd = 3 => unpause => load state
	//

#ifdef USE_ADHOC
	if (os9x_netplay) {

		os9x_netcrc32[NET_DELAY-1][os9x_netpadindex]=caCRC32((uint8*)&Registers,sizeof(SRegisters))&0xFFFF;
		os9x_netsnespad[NET_DELAY-1][os9x_netpadindex]=os9x_snespad;

		if(os9x_conId==1) { //server
			unsigned int length;
			int ret;

			if (os9x_padfirstcall) { //first call, initiate with ingame packet

				//frame counter ok, send pad data
				pkt_send[0]=0;
				pkt_send[1]=os9x_updatepadFrame&0xFF;
				for (j=0;j<NET_DELAY-1;j++) {
					pkt_send[2+j*4]=(os9x_netsnespad[j+1][os9x_netpadindex]>>8)&0xFF;
					pkt_send[3+j*4]=os9x_netsnespad[j+1][os9x_netpadindex]&0xFF;
					pkt_send[4+j*4]=(os9x_netcrc32[j+1][os9x_netpadindex]>>8)&0xFF;
					pkt_send[5+j*4]=os9x_netcrc32[j+1][os9x_netpadindex]&0xFF;
				}

				adhocSend(pkt_send, NET_PKT_LEN);
				os9x_padfirstcall=0;
			} else { //not first call

				//1st - receive a packet
				length=NET_PKT_LEN;
				if ((ret=adhocRecvBlocked(pkt_recv, &length,RECV_MAX_RETRY))<=0) {
					//pb while receiving data
					//sprintf(str,"Lost connection! %d",ret);
					//msgBoxLines(str,60);
					//os9x_netplay=0;adhocTerm();os9x_adhoc_active=0;
					os9x_netsynclost+=NET_SYNCLOST_TS;
				} else if (length==NET_PKT_LEN) {
					//2nd - received a packet, now act accordingly
					switch (pkt_recv[0]) {
						case 0: //ingame, check frame counter
							if (pkt_recv[1]!=(os9x_oldframe&0xFF))								{
								//lost sync, ask for a reset
								//char st[64];sprintf(st,"s lost sync : %d / %d",pkt_recv[1],os9x_oldframe&0xFF);
								//msgBoxLines(st,10);
								os9x_netsynclost++;
							} else {
								//frame counter ok, get pad data
									//os9x_netsnespad[1][1]=(((int)pkt_recv[2])<<8)|pkt_recv[3];
									//os9x_netsnespad[0][1]=(((int)pkt_recv[4])<<8)|pkt_recv[5];
								for (j=0;j<NET_DELAY-1;j++) {
									os9x_netsnespad[j][1]=(((int)pkt_recv[2+j*4])<<8)|pkt_recv[3+j*4];
									os9x_netcrc32[j][1]=(((int)pkt_recv[4+j*4])<<8)|pkt_recv[5+j*4];
								}

								//compare crc32
								//only 2 players right now
								if (os9x_netcrc32[0][0]!=os9x_netcrc32[0][1]) {os9x_netsynclost++;}
								else os9x_netsynclost=0;

								pkt_send[0]=0;
								pkt_send[1]=os9x_updatepadFrame&0xFF;

								//pkt_send[2]=(os9x_netsnespad[2][os9x_netpadindex]>>8)&0xFF;pkt_send[3]=os9x_netsnespad[2][os9x_netpadindex]&0xFF;
								//pkt_send[4]=(os9x_netsnespad[1][os9x_netpadindex]>>8)&0xFF;pkt_send[5]=os9x_netsnespad[1][os9x_netpadindex]&0xFF;
								for (j=0;j<NET_DELAY-1;j++) {
									pkt_send[2+j*4]=(os9x_netsnespad[j+1][os9x_netpadindex]>>8)&0xFF;
									pkt_send[3+j*4]=os9x_netsnespad[j+1][os9x_netpadindex]&0xFF;
									pkt_send[4+j*4]=(os9x_netcrc32[j+1][os9x_netpadindex]>>8)&0xFF;
									pkt_send[5+j*4]=os9x_netcrc32[j+1][os9x_netpadindex]&0xFF;
								}

								adhocSend(pkt_send, NET_PKT_LEN);
							}
							break;
						case 1: //ask for a resync
							net_waitpause_state(0);
							break;
						case 2: { //ask for a pause
							net_waitpause_state(1);
							net_receive_settings();
							break;
						}
						case 3:
							os9x_netsynclost=NET_SYNCLOST_TS; //ask for a reset
							break;
						default: //unknown command, probably something went wrong in network link
							{
								char str[64];
								sprintf(str, s9xTYL_msg[ADHOC_UNKNOWNCOMMAND], pkt_recv[0]);
								msgBoxLines(str, 60);
								//os9x_netplay=0;
								//os9x_netplay=0;adhocTerm();os9x_adhoc_active=0;
							}
					}
				}
				//handle here special stuff : reset, resync, ....
				if (os9x_netplay) {//if connection still available
					if (os9x_netsynclost>=NET_SYNCLOST_TS) {
						msgBoxLines(s9xTYL_msg[ADHOC_SYNCLOST_SERVER], 20);
						net_flush_net(1);
						before_pause();
						set_cpu_clock();
						net_send_state();
						after_pause();
					}
				}
			}
		}	else { //client
			unsigned int length;
			int ret;

			if (os9x_padfirstcall) { //first call, initiate with ingame packet

				//frame counter ok, send pad data
				pkt_send[0]=0;
				pkt_send[1]=os9x_updatepadFrame&0xFF;
				//pkt_send[2]=(os9x_netsnespad[2][os9x_netpadindex]>>8)&0xFF;pkt_send[3]=os9x_netsnespad[2][os9x_netpadindex]&0xFF;
				//pkt_send[4]=(os9x_netsnespad[1][os9x_netpadindex]>>8)&0xFF;pkt_send[5]=os9x_netsnespad[1][os9x_netpadindex]&0xFF;
				for (j=0;j<NET_DELAY-1;j++) {
					pkt_send[2+j*4]=(os9x_netsnespad[j+1][os9x_netpadindex]>>8)&0xFF;
					pkt_send[3+j*4]=os9x_netsnespad[j+1][os9x_netpadindex]&0xFF;
					pkt_send[4+j*4]=(os9x_netcrc32[j+1][os9x_netpadindex]>>8)&0xFF;
					pkt_send[5+j*4]=os9x_netcrc32[j+1][os9x_netpadindex]&0xFF;
				}

				adhocSend(pkt_send, NET_PKT_LEN);
				os9x_padfirstcall=0;
			} else {//not first call
				//1st - receive a packet

				length=NET_PKT_LEN;
				if ((ret=adhocRecvBlocked(pkt_recv, &length,RECV_MAX_RETRY))<=0) {
					//pb while receiving data
					//sprintf(str,"Lost connection! %d",ret);
					//msgBoxLines(str,60);
					//os9x_netplay=0;adhocTerm();os9x_adhoc_active=0;
					os9x_netsynclost+=NET_SYNCLOST_TS;
				} else if (length==NET_PKT_LEN) {
					//2nd - received a packet, now act accordingly

					switch (pkt_recv[0]) {
						case 0: //ingame, check frame counter
							if ((pkt_recv[1])!=(os9x_oldframe&0xFF)) {
								//lost sync, ask for a reset
								//char st[64];sprintf(st,"c lost sync : %d / %d",pkt_recv[1],os9x_oldframe&0xFF);
								//msgBoxLines(st,10);
								os9x_netsynclost++;
							} else {
								//frame counter ok, send pad data
								//frame counter ok, send pad data
								//os9x_netsnespad[1][0]=(((int)pkt_recv[2])<<8)|pkt_recv[3];
								//os9x_netsnespad[0][0]=(((int)pkt_recv[4])<<8)|pkt_recv[5];
								for (j=0;j<NET_DELAY-1;j++) {
									os9x_netsnespad[j][0]=(((int)pkt_recv[2+j*4])<<8)|pkt_recv[3+j*4];
									os9x_netcrc32[j][0]=(((int)pkt_recv[4+j*4])<<8)|pkt_recv[5+j*4];
								}

								//compare crc32
								//only 2 players right now
								if (os9x_netcrc32[0][0]!=os9x_netcrc32[0][1]) {os9x_netsynclost++;}
								else os9x_netsynclost=0;

								pkt_send[0]=0;
								pkt_send[1]=os9x_updatepadFrame&0xFF;
								//pkt_send[2]=(os9x_netsnespad[2][os9x_netpadindex]>>8)&0xFF;pkt_send[3]=os9x_netsnespad[2][os9x_netpadindex]&0xFF;
								//pkt_send[4]=(os9x_netsnespad[1][os9x_netpadindex]>>8)&0xFF;pkt_send[5]=os9x_netsnespad[1][os9x_netpadindex]&0xFF;
								for (j=0;j<NET_DELAY-1;j++) {
									pkt_send[2+j*4]=(os9x_netsnespad[j+1][os9x_netpadindex]>>8)&0xFF;
									pkt_send[3+j*4]=os9x_netsnespad[j+1][os9x_netpadindex]&0xFF;
									pkt_send[4+j*4]=(os9x_netcrc32[j+1][os9x_netpadindex]>>8)&0xFF;
									pkt_send[5+j*4]=os9x_netcrc32[j+1][os9x_netpadindex]&0xFF;
								}

								adhocSend(pkt_send,NET_PKT_LEN);
							}
							break;
						case 1: //received a resync
							net_waitpause_state(0);
							break;
						case 2: //ask for a pause
							net_waitpause_state(1);
							net_receive_settings();
							break;
						default: //unknown command, probably something went wrong in network link
							{
								char str[64];
								sprintf(str, s9xTYL_msg[ADHOC_UNKNOWNCOMMAND], pkt_recv[0]);
								msgBoxLines(str, 60);
								//os9x_netplay=0;
								//os9x_netplay=0;adhocTerm();os9x_adhoc_active=0;
							}
					}
				}
				//handle here special stuff : reset, resync, ....
				if (os9x_netplay) {//if connection still available
					if (os9x_netsynclost>=NET_SYNCLOST_TS) {
						msgBoxLines(s9xTYL_msg[ADHOC_SYNCLOST_CLIENT], 20);
						pkt_send[0]=3;
						adhocSend(pkt_send,NET_PKT_LEN);
					}
				}
			}
		}

	}
#endif
	os9x_oldframe=os9x_updatepadFrame;
}
}

////////////////////////////////////////////////////////////////////////////////////////
// set psp cpu clock
////////////////////////////////////////////////////////////////////////////////////////
static void set_cpu_clock(){

	switch (os9x_cpuclock){
		case 266:scePowerSetClockFrequency(266,266,133);break;
		case 300:scePowerSetClockFrequency(300,300,150);break;
		case 333:scePowerSetClockFrequency(333,333,166);break;
		default :scePowerSetClockFrequency(222,222,111);
	}
}


extern "C" {

////////////////////////////////////////////////////////////////////////////////////////
// debug print
////////////////////////////////////////////////////////////////////////////////////////
void debug_log( const char* message ){
#ifndef RELEASE
	static int	sy = 1;

	pgPrintAllBG( SNES_WIDTH / 8, sy, 0xffff, message );
	sy++;

	if ( sy >= CMAX_Y ){
		int 	x, y;
		uint16*	dest;

		dest = (uint16*)pgGetVramAddr( SNES_WIDTH, 0 );

		for ( y = 0; y < SCREEN_HEIGHT; y++ ){
			for ( x = 0; x < (SCREEN_WIDTH - SNES_WIDTH); x++ ){
				*dest++ = 0;
			}
			dest += (512 - (SCREEN_WIDTH - SNES_WIDTH));
		}
		sy = 1;
	}
#endif // RELEASE
}

void debug_int( const char* message, int value ){
	strcpy( String, message );
	format_int( &String[strlen( String )], value );

	debug_log( String );
}
////////////////////////////////////////////////////////////////////////////////////////
// debug print hex value
////////////////////////////////////////////////////////////////////////////////////////

};

//
// C++ Language
//

const char *S9xGetDirectory()
{
	return ".";
}

////////////////////////////////////////////////////////////////////////////////////////
// SRAM autosaver
////////////////////////////////////////////////////////////////////////////////////////
void S9xAutoSaveSRAM() {
	if (os9x_autosavesram&& (!os9x_lowbat)) Memory.SaveSRAM ((char*)S9xGetSaveFilename(".SRM"));
}

////////////////////////////////////////////////////////////////////////////////////////
//
////////////////////////////////////////////////////////////////////////////////////////
#ifdef ME_SOUND
bool8 S9xOpenSoundDevice( int mode, bool8 stereo, int buffer_size )
{
	(stSoundStatus.mute_sound)  = TRUE;
	if ( buffer_size <= 0 ){
		return FALSE;
	}
	(stSoundStatus.sound_switch) = 255;
	(stSoundStatus.buffer_size)  = buffer_size;
	(stSoundStatus.encoded)      = FALSE;
	// Initialize channel and allocate buffer
	(stSoundStatus.sound_fd) = sceAudioChReserve( -1, buffer_size, 0 );
	if ( (stSoundStatus.sound_fd) < 0 ){
		return FALSE;
	}
		(stSoundStatus.buffer_size) *= 2;
		(stSoundStatus.buffer_size) *= 2;
	if ( (stSoundStatus.buffer_size) > MAX_BUFFER_SIZE ){
		(stSoundStatus.buffer_size) = MAX_BUFFER_SIZE;
	}
	samples_error = 0;
	current_SoundBuffer = 0;
	S9xSetPlaybackRate( Settings.SoundPlaybackRate  );
	(stSoundStatus.mute_sound)  = FALSE;
	if (g_boot_stage_active && g_boot_stage_frame == 1)
		write_boot_stage("AfterGuDrawBuffer");

	return TRUE;
}
#else
bool8 S9xOpenSoundDevice( void )
{
	int buffer_size = Settings.SoundBufferSize > 0 ? (int)Settings.SoundBufferSize : 512;
	stSoundStatus.mute_sound  = TRUE;
	stSoundStatus.sound_switch = 255;
	stSoundStatus.buffer_size  = buffer_size;
	stSoundStatus.encoded      = FALSE;
	stSoundStatus.sound_fd = sceAudioChReserve( -1, buffer_size, 0 );
	if ( stSoundStatus.sound_fd < 0 ){
		return FALSE;
	}
	stSoundStatus.buffer_size *= 4;
	if ( stSoundStatus.buffer_size > MAX_BUFFER_SIZE ){
		stSoundStatus.buffer_size = MAX_BUFFER_SIZE;
	}
	samples_error = 0;
	current_SoundBuffer = 0;
	stSoundStatus.mute_sound  = FALSE;
	if (g_boot_stage_active && g_boot_stage_frame == 1)
		write_boot_stage("AfterGuDrawBuffer");

	return TRUE;
}
#endif

////////////////////////////////////////////////////////////////////////////////////////
//
////////////////////////////////////////////////////////////////////////////////////////
static void S9xCloseSoundDevice()
{
	if ( (stSoundStatus.sound_fd) >= 0 ){
		sceAudioChRelease( (stSoundStatus.sound_fd) );
		(stSoundStatus.sound_fd) = -1;
	}
}

////////////////////////////////////////////////////////////////////////////////////////
// Synchronous process of me-CPU and main-CPU by ruka

#ifdef ME_SOUND

#define	EVENT_SUSPEND	0
#define EVENT_RESUME	1

#define QUEUE_MASK		0x0F

typedef struct {
	uint8 wSuspend;			// me:w main:r
	uint8 wCallCount;		// me:w mian:r
	uint8  bMainQueuePtr;	// me:r main rw
	uint8  bMeQueuePtr;		// me rw
	uint32 dwTimeout;		// me:rw
	uint8 bMeWorking;		// me:w main:r
	uint8 abQueueData[31];	// me:r main:w
	uint32 dwDummy[6];		// aligned dummy
}PROCESS_EVENT;

volatile PROCESS_EVENT __attribute__((aligned(64))) g_stProcessEvent = {0}; // uncache access only
#endif




////////////////////////////////////////////////////////////////////////////////////////
//
////////////////////////////////////////////////////////////////////////////////////////
#ifdef ME_SOUND

static int me_Dummy(int v)
{
	return v;
}
#ifdef GFX_TILE_ME
void me_GFX_Execute();
#else
#define me_GFX_Execute()
#endif
#if 1
static int me_MixSound(me_sound_t *p){
	int i;
	u32 *src,*dst;
	memcpy(&APUPack,(void*)UNCACHE_PTR(&APUPack),sizeof(struct SAPUPACK));
	memcpy(&SoundData,(void*)UNCACHE_PTR(&SoundData),sizeof(SSoundData));
	memcpy((void*)NORMAL_PTR(IAPU.RAM),(void*)UNCACHE_PTR(IAPU.RAM),0x10000);
	int apuenabled = (*(p->os9x_apuenabled_ptr)==2)&&(!(*(p->os9x_paused_ptr)));
	APUPack.apu_event1_cpt1_me=apu_event1_cpt1;
	APUPack.apu_ram_write_cpt1_me=apu_ram_write_cpt1;
		if(me_resumeing)
		{
			//continue;
		}
		//check if reset or load snapshot occured
		if (apu_init_after_load) {
			int intc = pspSdkDisableInterrupts();
   // 		if ((apu_init_after_load)&1) {
			//	S9xResetSound (TRUE);
			//	//do it each time since it's updatable from menu
			//	for (i = 0; i < 256; i++) S9xAPUCycles [i] = (int)S9xAPUCycleLengths [i] * (int)(IAPU.OneCycle) *os9x_apu_ratio / 256;
	  //  		S9xSetEchoEnable (0);
   // 		}
			//if ((apu_init_after_load)&2) {
			//	//(IAPU.PC) = (IAPU.RAM) + (APURegisters.PC);

			//	//S9xAPUUnpackStatus ();
			//	//if (APUCheckDirectPage ()) (IAPU.DirectPage) = (IAPU.RAM) + 0x100;
			//	//else(IAPU.DirectPage) = (IAPU.RAM);
			//	//S9xFixSoundAfterSnapshotLoad ();
			//	//if ((*(p->os9x_apuenabled_ptr)==2)) S9xSetSoundMute( false );
			//}
			apu_init_after_load=0;
			pspSdkEnableInterrupts( intc );
		}
		for (;;) {
		if (p->exit) break;
		me_GFX_Execute();

		if (p->mixsample_flag) {
			int next_buffer_idx = p->buffer_idx + 1;
			//p->buffer_idx++;
			if (next_buffer_idx>2) next_buffer_idx=0;

			src=(u32*)(p->buffer[3]);
			dst=(u32*)(p->buffer[next_buffer_idx]);
//			sprintf(me_debug_str,"a%d,p%d\n",*(p->os9x_apuenabled_ptr),*(p->os9x_paused_ptr));
			if (apuenabled){
			//	if(apuenabled){
				if (p->freqratio==(1<<16)) { // 1/1
					S9xMixSamples((uint8*)dst,p->sample_count);
				} else if (p->freqratio==(1<<15)) { // 1/2
					S9xMixSamples((uint8*)src,p->sample_count>>1);
	 				for (i=p->sample_count>>2;i;i--) {
			 			*dst++=*src;
		 				*dst++=*src++;
				 	}
				} else if (p->freqratio==(1<<14)) { // 1/4
			 		S9xMixSamples((uint8*)src,p->sample_count>>2);
				 	for (i=p->sample_count>>3;i;i--) {
			 			*dst++=*src;
			 			*dst++=*src;
			 			*dst++=*src;
			 			*dst++=*src++;
				 	}
				} else { //generic case, missing some real interpolation
					int samples_count_corrected;
					samples_count_corrected=((p->sample_count*(p->freqratio)+(p->freqerr))>>16);
					S9xMixSamples((uint8*)src,samples_count_corrected);
					for (i=p->sample_count>>1;i;i--) {
						*dst++=*src;
						p->freqerr+=p->freqratio;
						if ((p->freqerr)&(1<<16)) {
			  			p->freqerr&=(1<<16)-1;
				 			src++;
			 			}
				 	}
				}
			} else { // paused or apu not enabled
				//sprintf(me_debug_str,"a%d,p%d\n",*(p->os9x_apuenabled_ptr),*(p->os9x_paused_ptr));
				register int i,j;
				for (i=0;i<1024*1024;i++) j=j+1;
			}

			p->buffer_idx = next_buffer_idx;
			p->mixsample_flag=0;
		}

		APU_EXECUTE3 ();


	}

	APURegisters.PC = IAPU.PC - IAPU.RAM;
	S9xAPUPackStatus ();
	memcpy((void*)UNCACHE_PTR(&APUPack),&APUPack,sizeof(struct SAPUPACK));
	memcpy((void*)UNCACHE_PTR(IAPU.RAM),(void*)NORMAL_PTR(IAPU.RAM),0x10000);
	memcpy((void*)UNCACHE_PTR(&SoundData),&SoundData,sizeof(SSoundData));
	apu_event1_cpt1=APUPack.apu_event1_cpt1_me;
	apu_ram_write_cpt1=APUPack.apu_ram_write_cpt1_me;
	return 1;
}
#else
static int me_MixSound(me_sound_t *p){
	int i;
	u32 *src,*dst;
	uint8 *apu_ram_save;
//	Uncache_APU_Cycles=Uncache_APU_Cycles+1000;
//apu_init_after_load=0;
//	testval=testval+50000;
//return 0;

	//memcpy(&APUPack,(void*)UNCACHE_PTR(&save_APUPACK_value),sizeof(struct SAPUPACK));
	//memcpy((void*)NORMAL_PTR(IAPU.RAM),(void*)UNCACHE_PTR(save_IAPU_RAM),0x10000);
	volatile int dummy=0;
	for (;;) {
//		while(*os9x_paused_ptr){dummy=dummy+1;}
		if (p->exit) break;
		//if(*p->os9x_paused_ptr){me_sleep(p->os9x_paused_ptr);continue;}
		if(me_resumeing)continue;
		//if(stSoundStatus.mute_sound)
		//	sprintf(me_debug_str,"stSoundStatus.mute_sound:%d\n",stSoundStatus.mute_sound);

		//check if reset or load snapshot occured
		if (apu_init_after_load) {
			int intc = pspSdkDisableInterrupts();
   // 		if ((apu_init_after_load)&1) {
			//	S9xResetSound (TRUE);
			//	//do it each time since it's updatable from menu
			//	for (i = 0; i < 256; i++) S9xAPUCycles [i] = (int)S9xAPUCycleLengths [i] * (int)(IAPU.OneCycle) *os9x_apu_ratio / 256;
	  //  		S9xSetEchoEnable (0);
   // 		}
			//if ((apu_init_after_load)&2) {
			//	(IAPU.PC) = (IAPU.RAM) + (APURegisters.PC);

			//	S9xAPUUnpackStatus ();
			//	if (APUCheckDirectPage ()) (IAPU.DirectPage) = (IAPU.RAM) + 0x100;
			//	else(IAPU.DirectPage) = (IAPU.RAM);
			//	S9xFixSoundAfterSnapshotLoad ();
			//	if ((*(p->os9x_apuenabled_ptr)==2)) S9xSetSoundMute( false );
			//}
			apu_init_after_load=0;
			pspSdkEnableInterrupts( intc );
		}


		if (p->mixsample_flag) {
			int next_buffer_idx = p->buffer_idx + 1;
			//p->buffer_idx++;
			if (next_buffer_idx>2) next_buffer_idx=0;

			src=(u32*)(p->buffer[3]);
			dst=(u32*)(p->buffer[next_buffer_idx]);
//			sprintf(me_debug_str,"a%d,p%d\n",*(p->os9x_apuenabled_ptr),*(p->os9x_paused_ptr));
			if ((*(p->os9x_apuenabled_ptr)==2)&&(!(*(p->os9x_paused_ptr))) ){
				if (p->freqratio==(1<<16)) { // 1/1
					S9xMixSamples((uint8*)dst,p->sample_count);
				} else if (p->freqratio==(1<<15)) { // 1/2
					S9xMixSamples((uint8*)src,p->sample_count>>1);
	 				for (i=p->sample_count>>2;i;i--) {
			 			*dst++=*src;
		 				*dst++=*src++;
				 	}
				} else if (p->freqratio==(1<<14)) { // 1/4
			 		S9xMixSamples((uint8*)src,p->sample_count>>2);
				 	for (i=p->sample_count>>3;i;i--) {
			 			*dst++=*src;
			 			*dst++=*src;
			 			*dst++=*src;
			 			*dst++=*src++;
				 	}
				} else { //generic case, missing some real interpolation
					int samples_count_corrected;
					samples_count_corrected=((p->sample_count*(p->freqratio)+(p->freqerr))>>16);
					S9xMixSamples((uint8*)src,samples_count_corrected);
					for (i=p->sample_count>>1;i;i--) {
						*dst++=*src;
						p->freqerr+=p->freqratio;
						if ((p->freqerr)&(1<<16)) {
			  			p->freqerr&=(1<<16)-1;
				 			src++;
			 			}
				 	}
				}
			} else { // paused or apu not enabled
				//sprintf(me_debug_str,"a%d,p%d\n",*(p->os9x_apuenabled_ptr),*(p->os9x_paused_ptr));
				register int i,j;
				for (i=0;i<1024*1024;i++) j=j+1;
			}

			p->buffer_idx = next_buffer_idx;
			p->mixsample_flag=0;
		}
		//else{sprintf(me_debug_str,"mixsample_flag:%d\n",p->mixsample_flag);}

		APU_EXECUTE3 ();


	}
	APURegisters.PC = IAPU.PC - IAPU.RAM;
	S9xAPUPackStatus ();
	memcpy((void*)UNCACHE_PTR(&APUPack),&APUPack,sizeof(struct SAPUPACK));
	memcpy((void*)UNCACHE_PTR(IAPU.RAM),(void*)NORMAL_PTR(IAPU.RAM),0x10000);
	memcpy((void*)UNCACHE_PTR(&SoundData),&SoundData,sizeof(SSoundData));
	//memcpy((void*)UNCACHE_PTR(&save_APUPACK_value),&APUPack,sizeof(struct SAPUPACK));
	//memcpy((void*)UNCACHE_PTR(save_IAPU_RAM),(void*)NORMAL_PTR(IAPU.RAM),0x10000);
	return 1;
}
#endif

void debug_dump(const char* filename);
////////////////////////////////////////////////////////////////////////////////////////
//
////////////////////////////////////////////////////////////////////////////////////////
static void me_StartSound (){

	RESET_APU_COUNTER();

	//debug_dump("");
	memcpy((void*)UNCACHE_PTR(&APUPack),&APUPack,sizeof(struct SAPUPACK));
	memcpy((void*)UNCACHE_PTR(IAPU.RAM),(void*)NORMAL_PTR(IAPU.RAM),0x10000);
	memcpy((void*)UNCACHE_PTR(&SoundData),&SoundData,sizeof(SSoundData));

	me_sound_t *p=(me_sound_t *)((int)(&me_sound_data)|0x40000000);

	//サウンドバグ暫定3
	sceKernelDcacheWritebackInvalidateAll();
	CallME(me_data, (int)(&me_Dummy),0, -1, 0, 0, 0); // all we want is the ME to inv its dcache

	p->buffer[0]=(uint8 *)( ((int)SoundBuffer[0])|0x40000000 );
	p->buffer[1]=(uint8 *)( ((int)SoundBuffer[1])|0x40000000 );
	p->buffer[2]=(uint8 *)( ((int)SoundBuffer[2])|0x40000000 );
	p->buffer[3]=(uint8 *)( ((int)SoundBuffer[3])|0x40000000 );
	p->buffer_idx=2;
	p->sample_count=((stSoundStatus.buffer_size))>>1;
	p->freqratio=snd_freqratio;
	p->os9x_apuenabled_ptr=(int*)( ((int)&os9x_apuenabled)|0x40000000);
	p->os9x_paused_ptr=(int*)( ((int)&os9x_paused)|0x40000000);
	p->exit=0;

	//debug_count++;
	BeginME(me_data, (int)(&me_MixSound), (int)p,-1,0,0, 0);
}
#endif
char* hexFormat(char* buf,void* debug_dump,int size)
{
	int id=0;
	int is=0;
	int col=0;
	char text[]={'0','1','2','3','4','5','6','7','8','9','A','B','C','D','E','F'};
	while ( size>0)
	{
		uint8 t=((uint8*)debug_dump)[is++];
		buf[id++]=text[t>>4];
		buf[id++]=text[t & 0xF];
		size--;
			if(col ==0xFF)
			{
				//buf[id++]='\r';
				buf[id++]='\n';
				col=0;
			}
			else
			{
				buf[id++]=' ';
				col++;
			}

	}
	buf[id++]=0;
	return buf;
}
ClipDataFix debug_ClipDataFix;
//int    debug_MainColorCount=0;
//uint8  debug_MainColorLines[256];
//uint16 debug_MainColorLog[256];
//int    debug_FixColorCount;
//uint8  debug_FixColorLines[256];
//uint16 debug_FixColorLog[256];
//int debug_start;
//int debug_end;
//int debug_Line[20]={0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0};
//int debug_Value[20]={0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0};

void debug_dump(const char* filename)
{
return;
#if 0
    char str [2000];
    FILE * f;
	static int idx=0;
	if(strlen(filename)==0)
		sprintf(str,"%s/APUDump%d.txt",LaunchDir,debug_count);
	else
		sprintf(str,"%s/%s%d.txt",LaunchDir,filename,idx++);

    f = fopen (str, "wb");
#endif

#if 0
	fprintf (f, "*************PPU 0x2100*************\n");
	for(int i=0;i<20;i++)
	{
		fprintf (f, "%d=%X\n",debug_Line[i],debug_Value[i]);
	}
#endif

#if 0
	fprintf (f, "*************FixColor*************\n");
	fprintf (f, "Count=%d\n",debug_FixColorCount);
	//fprintf (f, "Start=%d:End=%d\n",debug_counts[41],debug_counts[42]);

	for(int i=0;i<debug_FixColorCount;i++)
	{
		fprintf(f,"%3d:%3d:%4X\n",i,debug_FixColorLines[i],debug_FixColorLog[i]);
	}
#endif
#if 0
	fprintf (f, "*************Color*************\n");
	fprintf (f, "Count=%d\n",debug_MainColorCount);
	//fprintf (f, "Start=%d:End=%d\n",debug_counts[41],debug_counts[42]);

	for(int i=0;i<debug_MainColorCount;i++)
	{
		fprintf(f,"%3d:%3d:%4X\n",i,debug_MainColorLines[i],debug_MainColorLog[i]);
	}
#endif

#if 0
	extern ClipDataFix debug_ClipDataFix;
	ClipDataFix* pCurrentClipFix=&debug_ClipDataFix;
	fprintf (f, "Start=%d:End=%d\n",debug_start,debug_end);
	for (uint32 bg = 0; bg < 6 ; bg++) {
	for (uint32 g = 0; g < pCurrentClipFix->GroupCount [bg]; g++) {
  		for (uint32 c = 0; c < pCurrentClipFix->Count [bg][g]; c++) {
			fprintf (f, "[%d][%d][%d]=%d,%d,%d,%d\n",c,bg,g,pCurrentClipFix->Left [c][bg][g],pCurrentClipFix->Right [c][bg][g],pCurrentClipFix->Start [bg][g],pCurrentClipFix->End [bg][g]);
		}
	}
	}
#endif

#if 0
	fprintf (f, "*************APU*************\n");
	fprintf (f, "Cycles:%d\n",APUuncached.Cycles);
	fprintf (f, "ShowROM:%d\n",APUuncached.ShowROM);
	fprintf (f, "Flags:%d\n",APUuncached.Flags);
	fprintf (f, "KeyedChannels:%d\n",APUuncached.KeyedChannels);
	fprintf (f, "dummy_for_align:%d\n",APUuncached.dummy_for_align);
	fprintf (f, "OutPorts:%d\n",*(int*)APUuncached.OutPorts);
    fprintf (f, "DSP\n");
	fprintf (f, hexFormat(str,APUuncached.DSP,0x80));
    fprintf (f, "ExtraRAM\n");
	fprintf (f, hexFormat(str,APUuncached.ExtraRAM,60));
	fprintf (f, "Timer:%d,%d,%d\n",APUuncached.Timer[0],APUuncached.Timer[1],APUuncached.Timer[2]);
	fprintf (f, "TimerTarget:%d,%d,%d\n",APUuncached.TimerTarget[0],APUuncached.TimerTarget[1],APUuncached.TimerTarget[2]);
	fprintf (f, "TimerEnabled:%d,%d,%d\n",APUuncached.TimerEnabled[0],APUuncached.TimerEnabled[1],APUuncached.TimerEnabled[2]);
	fprintf (f, "TimerValueWritten:%d,%d,%d\n\n",APUuncached.TimerValueWritten[0],APUuncached.TimerValueWritten[1],APUuncached.TimerValueWritten[2]);

	fprintf (f, "*************SIAPU*************\n");
	fprintf (f, "PC:%d\n",IAPU.PC);
	fprintf (f, "DirectPage:%d\n",IAPU.DirectPage);
	fprintf (f, "APUExecuting:%d\n",IAPU.APUExecuting);
	fprintf (f, "Address:%d\n",IAPU.Address);
	fprintf (f, "WaitAddress1:%d\n",IAPU.WaitAddress1);
	fprintf (f, "WaitCounter:%d\n",IAPU.WaitCounter);
	fprintf (f, "WaitAddress2:%d\n",IAPU.WaitAddress2);
	fprintf (f, "Bit:%d\n",IAPU.Bit);
	fprintf (f, "_Carry:%d\n",IAPU._Carry);
	fprintf (f, "_Zero:%d\n",IAPU._Zero);
	fprintf (f, "_Overflow:%d\n",IAPU._Overflow);
	fprintf (f, "TimerErrorCounter:%d\n",IAPU.TimerErrorCounter);
	fprintf (f, "NextAPUTimerPos:%d\n",IAPU.NextAPUTimerPos);
	fprintf (f, "APUTimerCounter:%d\n",IAPU.APUTimerCounter);
	fprintf (f, "Scanline:%d\n",IAPU.Scanline);
	fprintf (f, "OneCycle:%d\n",IAPU.OneCycle);
	fprintf (f, "TwoCycles:%d\n\n",IAPU.TwoCycles);


	fprintf (f, "*************SAPURegisters*************\n");
	fprintf (f, "P:%d\n",APURegisters.P);
	fprintf (f, "Bit:%d\n",APURegisters.X);
	fprintf (f, "Address:%d\n",APURegisters.S);
	fprintf (f, "_Carry:%d\n",APURegisters.YA);
	fprintf (f, "_Zero:%d\n",APURegisters.PC);


	fprintf (f, "*************UNCashe*******************\n");
	fprintf (f, "apu_cycles_left:%d\n",apu_cycles_left);
	fprintf (f, "apu_glob_cycles:%d\n",*apu_glob_cycles_p);
	fprintf (f, "apu_glob_cycles_Main:%d\n",apu_glob_cycles_Main);
	fprintf (f, "apu_event1_cpt1:%d\n",apu_event1_cpt1);
	fprintf (f, "apu_event2_cpt1:%d\n",apu_event2_cpt1);
	fprintf (f, "apu_event1_cpt2:%d\n",apu_event1_cpt2);
	fprintf (f, "apu_event2_cpt2:%d\n",apu_event2_cpt2);
	fprintf (f, "apu_init_after_load:%d\n",apu_init_after_load);
	fprintf (f, "apu_can_execute:%d\n",apu_can_execute);
	fprintf (f, "apu_ram_write_cpt1:%d\n",apu_ram_write_cpt1);
	fprintf (f, "apu_ram_write_cpt2:%d\n",apu_ram_write_cpt2);
	fprintf (f, "Uncache_APU_Cycles:%d\n",Uncache_APU_Cycles);
	fprintf (f, "Uncache_APU_OutPorts:%d\n",*(int*)Uncache_APU_OutPorts);
	fprintf (f, "IAPU_APUExecuting:%d\n",IAPU_APUExecuting);


	fprintf (f, "*************SoundData*******************\n");
	fprintf (f, "master_volume_left:%d\n",SoundData.master_volume_left);
	fprintf (f, "master_volume_right:%d\n",SoundData.master_volume_right);
	fprintf (f, "echo_volume_left:%d\n",SoundData.echo_volume_left);
	fprintf (f, "echo_volume_right:%d\n",SoundData.echo_volume_right);
	fprintf (f, "echo_enable:%d\n",SoundData.echo_enable);
	fprintf (f, "echo_feedback:%d\n",SoundData.echo_feedback);
	fprintf (f, "echo_ptr:%d\n",SoundData.echo_ptr);
	fprintf (f, "echo_buffer_size:%d\n",SoundData.echo_buffer_size);
	fprintf (f, "echo_write_enabled:%d\n",SoundData.echo_write_enabled);
	fprintf (f, "echo_channel_enable:%d\n",SoundData.echo_channel_enable);
	fprintf (f, "pitch_mod:%d\n",SoundData.pitch_mod);
	fprintf (f, "dummy:%d,%d,%d\n",SoundData.dummy[0],SoundData.dummy[1],SoundData.dummy[2]);
	fprintf (f, "master_volume:%d,%d\n",SoundData.master_volume[0],SoundData.master_volume[1]);
	fprintf (f, "echo_volume:%d,%d\n",SoundData.echo_volume[0],SoundData.echo_volume[1]);
	fprintf (f, "noise_hertz:%d\n",SoundData.noise_hertz);
	fprintf (f, "no_filter:%d\n\n",SoundData.no_filter);
//NUM_CHANNELS
#define o(b)\
	fprintf (f, "state:%d\n",SoundData.channels[b].state);\
	fprintf (f, "type:%d\n",SoundData.channels[b].type);\
	fprintf (f, "volume_left:%d\n",SoundData.channels[b].volume_left);\
	fprintf (f, "volume_right:%d\n",SoundData.channels[b].volume_right);\
	fprintf (f, "hertz:%d\n",SoundData.channels[b].hertz);\
	fprintf (f, "frequency:%d\n",SoundData.channels[b].frequency);\
	fprintf (f, "count:%d\n",SoundData.channels[b].count);\
	fprintf (f, "envx:%d\n",SoundData.channels[b].envx);\
	fprintf (f, "left_vol_level:%d\n",SoundData.channels[b].left_vol_level);\
	fprintf (f, "right_vol_level:%d\n",SoundData.channels[b].right_vol_level);\
	fprintf (f, "envx_target:%d\n",SoundData.channels[b].envx_target);\
	fprintf (f, "sample:%d\n",SoundData.channels[b].sample);\
    fprintf (f, "decoded\n");\
	fprintf (f, hexFormat(str,SoundData.channels[b].decoded,32));\
	fprintf (f, "\nprevious16:%d,%d\n",SoundData.channels[b].previous16[0],SoundData.channels[b].previous16[1]);\
	fprintf (f, "block:%d\n",SoundData.channels[b].block);\
	fprintf (f, "env_error:%d\n",SoundData.channels[b].env_error);\
	fprintf (f, "erate:%d\n",SoundData.channels[b].erate);\
	fprintf (f, "direction:%d\n",SoundData.channels[b].direction);\
	fprintf (f, "attack_rate:%d\n",SoundData.channels[b].attack_rate);\
	fprintf (f, "decay_rate:%d\n",SoundData.channels[b].decay_rate);\
	fprintf (f, "sustain_rate:%d\n",SoundData.channels[b].sustain_rate);\
    fprintf (f, "release_rate:%d\n",SoundData.channels[b].release_rate);\
    fprintf (f, "sustain_level:%d\n",SoundData.channels[b].sustain_level);\
    fprintf (f, "sample_number:%d\n",SoundData.channels[b].sample_number);\
    fprintf (f, "last_block:%d\n",SoundData.channels[b].last_block);\
    fprintf (f, "needs_decode:%d\n",SoundData.channels[b].needs_decode);\
    fprintf (f, "block_pointer:%d\n",SoundData.channels[b].block_pointer);\
    fprintf (f, "sample_pointer:%d\n",SoundData.channels[b].sample_pointer);\
    fprintf (f, "echo_buf_ptr:%d\n",SoundData.channels[b].echo_buf_ptr);\
    fprintf (f, "mode:%d\n",SoundData.channels[b].mode);\
    fprintf (f, "envxx:%d\n",SoundData.channels[b].envxx);\
    fprintf (f, "next_sample:%d\n",SoundData.channels[b].next_sample);\
    fprintf (f, "interpolate:%d\n",SoundData.channels[b].interpolate);\
    fprintf (f, "previous:%d,%d\n",SoundData.channels[b].previous[0],SoundData.channels[b].previous[1]);\
    fprintf (f, "next_sample:%d\n",SoundData.channels[b].next_sample);\
    fprintf (f, "dummy:%d,%d,%d,%d,%d,%d,%d,%d\n",SoundData.channels[b].dummy[0],SoundData.channels[b].dummy[1],SoundData.channels[b].dummy[2],SoundData.channels[b].dummy[3],SoundData.channels[b].dummy[4],SoundData.channels[b].dummy[5],SoundData.channels[b].dummy[6],SoundData.channels[b].dummy[7]);\
    fprintf (f, "loop:%d\n\n",SoundData.channels[b].loop);

	o(0);o(1);o(2);o(3);o(4);o(5);o(6);o(7);
#undef o
#endif
#if 0
	fclose(f);
#endif
}
////////////////////////////////////////////////////////////////////////////////////////
//
////////////////////////////////////////////////////////////////////////////////////////
#ifdef ME_SOUND
static int S9xProcessSound (SceSize ,void *) {
	int i;
	u32 sample_count=(stSoundStatus.buffer_size)>>1;
	memset((char*)SoundBuffer[0],0,sample_count*2);
	memset((char*)SoundBuffer[1],0,sample_count*2);
	for (i = 0; i < 256; i++) S9xAPUCycles [i] = (int)S9xAPUCycleLengths [i] * (int)(IAPU.OneCycle) *os9x_apu_ratio / 256;
	me_StartSound();
	me_sound_t *p=(me_sound_t *)((int)(&me_sound_data)|0x40000000);
	do {
		if (!Settings.ThreadSound) break;
		i=p->buffer_idx;
		p->mixsample_flag=1;

		if ((os9x_apuenabled==2)&&(!os9x_paused)) {
			sceAudioOutputPannedBlocking( (stSoundStatus.sound_fd), MAXVOLUME, MAXVOLUME, (char*)((int)SoundBuffer[i]|0x00000000));
		} else {
			sceKernelDelayThread(200*1000);
		}
	} while (Settings.ThreadSound);
	p->exit=1;
	WaitME(me_data);
	memcpy(&APUPack,(void*)UNCACHE_PTR(&APUPack),sizeof(struct SAPUPACK));
	memcpy(&SoundData,(void*)UNCACHE_PTR(&SoundData),sizeof(SSoundData));
	memcpy((void*)NORMAL_PTR(IAPU.RAM),(void*)UNCACHE_PTR(IAPU.RAM),0x10000);
	return (0);
}
#else
static int S9xProcessSound (SceSize ,void *) {
	u32 sample_count=(stSoundStatus.buffer_size)>>1;
	memset((char*)SoundBuffer[0],0,sample_count*2);
	memset((char*)SoundBuffer[1],0,sample_count*2);
	do {
		if ((os9x_apuenabled==2)&&(!os9x_paused)) {
			if (S9xGetSampleCount() >= (int)sample_count) {
				S9xMixSamples((uint8*)SoundBuffer[current_SoundBuffer], sample_count);
				sceAudioOutputPannedBlocking(stSoundStatus.sound_fd, MAXVOLUME, MAXVOLUME, (char*)SoundBuffer[current_SoundBuffer]);
				current_SoundBuffer ^= 1;
			} else {
				sceKernelDelayThread(1000);
			}
		} else {
			S9xClearSamples();
			sceKernelDelayThread(200*1000);
		}
	} while (Settings.ThreadSound);
	return (0);
}
#endif
// main->call
void S9xSuspendSoundProcess(void)
{
#ifdef ME_SOUND
	me_resumeing=true;
	/*
	volatile PROCESS_EVENT *pEvent = (PROCESS_EVENT *)UNCACHE_PTR(&g_stProcessEvent);
	pEvent->abQueueData[pEvent->bMainQueuePtr] = EVENT_SUSPEND;
	pEvent->bMainQueuePtr = (pEvent->bMainQueuePtr + 1) &QUEUE_MASK;
	if (pEvent->bMeWorking) {
		// waits until me starts suspending.
		while (!pEvent->wSuspend) {
			{
				pgPrintBG(0,7,0xFFFF,"maybe deadlock");
				pgScreenFlipV();
			}
			;
		}
	}
*/
#endif
}

// main->call
void S9xResumeSoundProcess(void)
{
#ifdef ME_SOUND
	sceKernelDcacheWritebackInvalidateAll();
	me_resumeing=false;
	/*PROCESS_EVENT *pEvent = (PROCESS_EVENT *)UNCACHE_PTR(&g_stProcessEvent);
	pEvent->abQueueData[pEvent->bMainQueuePtr] = EVENT_RESUME;
	pEvent->bMainQueuePtr = (pEvent->bMainQueuePtr + 1) &QUEUE_MASK;
	*/
#endif
}

////////////////////////////////////////////////////////////////////////////////////////
//
////////////////////////////////////////////////////////////////////////////////////////
extern "C" {

static void InitSoundThread(){
//	if (os9x_apuenabled<2) return;
	if (g_sndthread!=-1) return;
	//me_startproc((u32)me_function, (u32)me_data); // [jonny]

	g_sndthread = sceKernelCreateThread( "sound thread", (SceKernelThreadEntry)S9xProcessSound, 0x10, 64*1024, PSP_THREAD_ATTR_USER, 0 );
	if ( g_sndthread < 0 ){
		g_sndthread = -1;
		Settings.ThreadSound = false;
		S9xSetSoundMute( TRUE );
		msgBoxLines("Sound thread failed, audio disabled", 60);
		return;
	}
#ifdef ME_SOUND
	Settings.SoundPlaybackRate = os9x_sndfreq;
	snd_freqratio = (u32)(Settings.SoundPlaybackRate)*(1<<16) / 44100;
	snd_freqerr=0;
	samples_error=0;
	current_SoundBuffer=0;
	S9xSetPlaybackRate( Settings.SoundPlaybackRate  );
	//sceKernelDcacheWritebackInvalidateAll();

	Settings.ThreadSound = true;
	sceKernelStartThread( g_sndthread, 0, 0 );

	sceKernelDelayThread(100*1000);
	while (apu_init_after_load) {
		sceKernelDelayThread(100*1000);
	}
#else
	Settings.SoundPlaybackRate = os9x_sndfreq;
	Settings.SoundInputRate = 32040;
	samples_error = 0;
	current_SoundBuffer = 0;
	Settings.ThreadSound = true;
	sceKernelStartThread( g_sndthread, 0, 0 );
#endif
}

////////////////////////////////////////////////////////////////////////////////////////
//
////////////////////////////////////////////////////////////////////////////////////////
void StopSoundThread(){
	if ( g_sndthread !=-1 ){
		Settings.ThreadSound = false;
		sceKernelWaitThreadEnd( g_sndthread, NULL );
		sceKernelDeleteThread( g_sndthread );
		//me_stopproc();
		g_sndthread=-1;
	}
}

}

////////////////////////////////////////////////////////////////////////////////////////
//
////////////////////////////////////////////////////////////////////////////////////////
void S9xSetPalette(){
}

////////////////////////////////////////////////////////////////////////////////////////
//
////////////////////////////////////////////////////////////////////////////////////////
#ifdef BENCHMARK_BATCH
extern "C" int g_bench_active;
#endif
void S9xMessage( int type, int number, const char* message ){
#ifdef BENCHMARK_BATCH
	if (g_bench_active) return;
#endif
	msgBoxLines(message,30);
	//S9xSetInfoString( message );
	if ((type==-1)||(type==S9X_ERROR)) pgwaitPress();
}

////////////////////////////////////////////////////////////////////////////////////////
//
////////////////////////////////////////////////////////////////////////////////////////
bool8 S9xReadSuperScopePosition (int &x, int &y, uint32 &buttons)
{
	return FALSE;
}

////////////////////////////////////////////////////////////////////////////////////////
//
////////////////////////////////////////////////////////////////////////////////////////
bool8 S9xReadMousePosition (int which, int &x, int &y, uint32 &buttons)
{
	return FALSE;
}

////////////////////////////////////////////////////////////////////////////////////////
//
////////////////////////////////////////////////////////////////////////////////////////
uint32 S9xReadJoypad( int which1 ) {
	int val;
//#ifdef USE_ADHOC
	if (os9x_netplay) {
		if (which1<5) val=os9x_netsnespad[0][which1];
		else val=0;
	} else
//#endif
	{
		if ( which1 == os9x_padindex) val=os9x_snespad;
		else val=0;
	}
	return val | 0x80000000;
}



////////////////////////////////////////////////////////////////////////////////////////
//
////////////////////////////////////////////////////////////////////////////////////////
void S9xSyncSpeed()
{
	static int waited=1;
	static int lag;		//how far the last drawn frame was behind, in us
	SceKernelTimeval now;

	s_TotalFrame++;

	os9x_updatepadcpt++;

	if (os9x_netplay) {
		if (os9x_updatepadcpt>=NET_UPDATE_INTERVAL) {
			os9x_updatepadcpt=0;
			os9x_updatepadFrame++;
			update_pad(); //1 frame / 4
		}
	} else {
		if (os9x_updatepadcpt>=OFFLINE_UPDATE_INTERVAL) {
			update_pad(); //1 frame / 2
			os9x_updatepadcpt=0;
		}
	}

	s_iFrame++;
	s_iFrameAuto++;

	S9xProcessEvents( FALSE );

	sceKernelLibcGettimeofday( &now, 0 );
	if ( next1.tv_sec == 0 ){
		next1 = now;
		++next1.tv_usec;
	}
	if ( next1_autofs.tv_sec == 0 ){
		next1_autofs = now;
		++next1_autofs.tv_usec;
	}

	ge_queue_late = 0;
	if ( os9x_TurboMode ){
		if( ++IPPU.FrameSkip >= Settings.TurboSkipFrames ){
			IPPU.FrameSkip = 0;
			IPPU.SkippedFrames = 0;
			IPPU.RenderThisFrame = TRUE;
		} else {
			++IPPU.SkippedFrames;
			IPPU.RenderThisFrame = FALSE;
		}
		return;
	}

	if (os9x_speedlimit){
		waited=0;

		if (IPPU.RenderThisFrame) {//if we have draw a frame, sync speed
		  if ( timercmp( &next1, &now, < ) ){
		  	//too slow
				int late = MAX_FRAME_LAG + 1;
				if (now.tv_sec - next1.tv_sec <= 1)
					late = (now.tv_sec - next1.tv_sec) * 1000000 + now.tv_usec - next1.tv_usec;
				//only the frames before were too slow, not this one
				if (late <= lag) waited=1;
				if (late > MAX_FRAME_LAG) {
					//reset time
					next1 = now;
					late = 0;
				}
				lag = late;
		  } else {
		  	//too fast,
		  	//wait to sync
		  	lag = 0;
		  	waited = (now.tv_sec - next1.tv_sec) * 1000000 + now.tv_usec - next1.tv_usec;
		  	int prof = prof_enter(PROF_WAIT);
		  	while ( timercmp( &next1, &now, > ) ){
					sceKernelLibcGettimeofday( &now, 0 );
		  	}
		  	prof_leave(prof);
		  }
		}
		ge_queue_late = lag > 0;

	  // update next timer value
	  if (!os9x_fpslimit) {
	  	next1.tv_usec += ((Settings.PAL?1000000/50:1000000/60));
	  } else {
	  	next1.tv_usec += 1000000/os9x_fpslimit;
	  }
	  while ( next1.tv_usec >= 1000000 ){
	  	next1.tv_sec += 1;
      next1.tv_usec -= 1000000;
	  }
	}

	if (Settings.SkipFrames==AUTO_FRAMERATE) {
		//AUTO FRAME SKIPPING
		if (IPPU.RenderThisFrame) {
			//WE HAVE RENDERED A FRAME, so sync was performed
	  	if (!waited && (os9x_autofskip_SkipFrames<os9x_autofskip_MaxSkipFrames) ) {
	  		//it was too slow
				os9x_autofskip_SkipFrames++;
			} else {
				//it was too fast
				//perhaps add a limit to wait => if (wait>LIMIT) os9x_autofskip_SkipFrames--...
				if (os9x_autofskip_SkipFrames) os9x_autofskip_SkipFrames--;
			}
		}
		IPPU.RenderThisFrame = ++IPPU.SkippedFrames > os9x_autofskip_SkipFrames;
		if ( IPPU.RenderThisFrame ) IPPU.SkippedFrames = 0;
	} else {
		IPPU.RenderThisFrame = ++IPPU.SkippedFrames > Settings.SkipFrames;
		if ( IPPU.RenderThisFrame ) IPPU.SkippedFrames = 0;
	}


}

////////////////////////////////////////////////////////////////////////////////////////
//
////////////////////////////////////////////////////////////////////////////////////////
const char *S9xGetFilename( const char *e )
{
	static char filename [_MAX_PATH + 1];
	char drive [_MAX_DRIVE + 1];
	char dir [_MAX_DIR + 1];
	char fname [_MAX_FNAME + 1];
	char ext [_MAX_EXT + 1];

	_splitpath (Memory.ROMFilename.c_str(), drive, dir, fname, ext);
	_makepath (filename, drive, dir, fname, e);

	return (filename);
}

////////////////////////////////////////////////////////////////////////////////////////
//
////////////////////////////////////////////////////////////////////////////////////////
const char *S9xGetSaveFilename( const char *e ) {
	const char *p;
	const char *src;
	static char filename[_MAX_PATH + 1];
	char *dst = filename;

	src = SaveDir;
	while(*src) *dst++ = *src++;
	src = strrchr(Memory.ROMFilename.c_str(), '/');
	p = strrchr(src, '.');
	while(src < p) *dst++ = *src++;
	src = e;
	while((*dst++ = *src++)) ;

	return (filename);
}

////////////////////////////////////////////////////////////////////////////////////////
//
////////////////////////////////////////////////////////////////////////////////////////
unsigned int g_prof_us[PROF_COUNT];
unsigned int g_prof_last;
int g_prof_cur = PROF_CPU;
unsigned int g_prof_gu_calls;
unsigned int g_prof_idle_cycles;
#ifdef BENCHMARK_BATCH
extern "C" int g_bench_active = 0;
static int g_bench_measuring = 0;
#endif

// Start a fresh window; also keeps menu time out of the averages.
static void prof_reset() {
	memset(g_prof_us, 0, sizeof(g_prof_us));
	g_prof_gu_calls = 0;
	g_prof_idle_cycles = 0;
	g_prof_cur = PROF_CPU;
	g_prof_last = sceKernelGetSystemTimeLow();
	prof_log_restart();
}

static void prof_save() {
	char path[300], title[200];
	snprintf(path, sizeof(path), "%s/profile.txt", LaunchDir);
	snprintf(title, sizeof(title), "%s: clock setting %d, engine %d, zoom %d, smoothing %d, vsync %d, frame skip %d, speed limit %d, speed hacks %d, SuperFX %d%%, APU %d",
		Memory.ROMName, os9x_cpuclock, os9x_softrendering, os9x_render, os9x_smoothing, os9x_vsync, os9x_fskipvalue, os9x_speedlimit,
		os9x_applyhacks, (int)Settings.SuperFXClockMultiplier, os9x_apuenabled);
	prof_log_save(path, title);
}

bool8 S9xInitUpdate() {
	os9x_renderingpass=0;

	clear_boot_stage();

	if (g_boot_stage_active && g_boot_stage_frame == 1)
		write_boot_stage("AfterGuDrawBuffer");

	return TRUE;
}

////////////////////////////////////////////////////////////////////////////////////////
//
////////////////////////////////////////////////////////////////////////////////////////
static void resync_var(){

    if (os9x_fskipvalue==AUTO_FSKIP) {
    	Settings.SkipFrames=AUTO_FRAMERATE;
    	os9x_autofskip_SkipFrames=0;
    	os9x_speedlimit=1;
    } else Settings.SkipFrames=os9x_fskipvalue;

    //uncaching stuff
    int tmp=os9x_apuenabled;
    *os9x_apuenabled_ptr=tmp;
		Settings.NextAPUEnabled = Settings.APUEnabled = (os9x_apuenabled==1)||(os9x_apuenabled==2);

		/*if ((!os9x_apuenabled)||(os9x_apuenabled==3))*/ //os9x_hack|=APU_FIX;

		os9x_snesheight=(/*Settings.PAL&&*/(!os9x_forcepal_ntsc)?240:224);

		set_cpu_clock();

		sceKernelLibcGettimeofday( &s_tvStart, 0 );
		os9x_autosavetimer_tv=s_tvStart;
		s_iFrame = 0;
		s_iFrameReal = 0;
		prof_reset();

		//reset timer for synchro stuff
		next1.tv_sec = next1.tv_usec = 0;
}

////////////////////////////////////////////////////////////////////////////////////////
//
////////////////////////////////////////////////////////////////////////////////////////
static void before_pause(){
	ge_queue_sync();
	//os9x_paused=1;
	os9x_paused=*os9x_paused_ptr=1;
//#ifndef ME_SOUND
	StopSoundThread();
//#endif
#ifndef ME_SOUND
	scePowerSetClockFrequency(222,222,111);
#endif
	//scePowerSetClockFrequency(300,300,150);
	Settings.Paused = TRUE;
}

////////////////////////////////////////////////////////////////////////////////////////
//
////////////////////////////////////////////////////////////////////////////////////////
static void after_pause(){
	pgFillAllvram(0);
	Settings.Paused = false;
	//os9x_paused=0;
	os9x_paused=*os9x_paused_ptr=0;
	//reinit blitter
	blit_reinit();
	//invalidate all gfx caches
	if (IPPU.TileCached[TILE_2BIT]) ZeroMemory(IPPU.TileCached[TILE_2BIT], MAX_2BIT_TILES);
	if (IPPU.TileCached[TILE_4BIT]) ZeroMemory(IPPU.TileCached[TILE_4BIT], MAX_4BIT_TILES);
	if (IPPU.TileCached[TILE_8BIT]) ZeroMemory(IPPU.TileCached[TILE_8BIT], MAX_8BIT_TILES);
	tile_askforreset();
	if (os9x_getnewfile) return;
  //
	resync_var();
#ifdef ME_SOUND
	if (os9x_apuenabled==2)	S9xSetSoundMute( false );
	else S9xSetSoundMute( true );
#endif
	write_boot_stage("InitSoundThread");
	InitSoundThread();
#ifndef ME_SOUND
	S9xClearSamples();
	if (os9x_apuenabled==2)	S9xSetSoundMute( false );
	else S9xSetSoundMute( true );
#endif
}
////////////////////////////////////////////////////////////////////////////////////////
// Ge Callback
////////////////////////////////////////////////////////////////////////////////////////
SceKernelTimeval	now;
	unsigned long long	diff;
	static int fps_val=0;
	static int real_fps_val=0;
int g_cbid;
#define pg_vramtop ((char *)0x04000000)
// Ge render callback
static void GeCallback(int id, void *arg)
{
	char			buf[128];

	swap_buf^=1;
	pg_drawframe=swap_buf^1;

	/*if (os9x_showpass){
		sprintf(buf,"%03d",os9x_renderingpass);
		pgPrintBG(CMAX_X-8-strlen(buf),0,0xffff,buf);

#ifndef	RELEASE
		int Y=1;
		char str[64];
		#define LOG_PROFILE_FUNC(func,type) \
			sprintf(str,"%25s (...) =%u usecs\n", #func, type.time_##func); \
	    pgPrintBG (0,Y++,0xFFFF,str);

			LOG_PROFILE_FUNC (S9xMainLoop, profile_data)
			RESET_PROFILE_FUNC(S9xMainLoop)
#endif
	}
	os9x_renderingpass=0;*/


	if (os9x_TurboMode) {
		if ((s_TotalFrame>>6)&1) pgPrintBG(CMAX_X-5,33,0xffff,"TURBO");
		else pgPrintBG(CMAX_X-5,33,0xffff,"     ");
	}

	/*if (os9x_lowbat) {
		if (!((s_TotalFrame>>7)&15)) pgPrintBG(0,33,0xffff,"Low Battery/Saving disactivated");
		else pgPrintBGRev(0,33,0xffff,"                               ");
	}*/

	s_iFrameReal++;
	sceKernelLibcGettimeofday( &now, 0 );
	if (os9x_showfps) {
		diff  = (now.tv_sec - s_tvStart.tv_sec) * 1000000 + now.tv_usec - s_tvStart.tv_usec;
		diff /= 1000000;
		if ( diff>=2 ) {
				fps_val = s_iFrame/diff;
				real_fps_val = s_iFrameReal/diff;
				s_tvStart = now;
				s_iFrame  = 0;
				s_iFrameReal=0;
		}

		if (fps_val) {
			buf[0] = ((fps_val / 100)%10) + '0';
			buf[1] = ((fps_val / 10)%10) + '0';
			buf[2] = (fps_val % 10) + '0';
			buf[3] = 'F';
			buf[4] = 'P';
			buf[5] = 'S';
			buf[6] = '\0';
			pgPrintBG( CMAX_X - 7, 0, 0xffff, buf );
		}
		if (real_fps_val) {
			buf[0] = ((real_fps_val / 100)%10) + '0';
			buf[1] = ((real_fps_val / 10)%10) + '0';
			buf[2] = (real_fps_val % 10) + '0';
			pgPrintBG( CMAX_X - 7, 1, 0xffff, buf );
		}
	}
	//MyCounter_drawCount();
/*	{
		char st[108];
///////////////////////////////////////////////////////////////////////////////////////////////////////////////
///////////////////////////////////////////////////////////////////////////////////////////////////////////////
///////////////////////////////////////////////////////////////////////////////////////////////////////////////
//		volatile PROCESS_EVENT *pEvent = (PROCESS_EVENT *)UNCACHE_PTR(&g_stProcessEvent);
//		sprintf(st,"%02X, %02X, %02X, %02X, %02X",
//			pEvent->wCallCount, pEvent->wSuspend, pEvent->bMeWorking, pEvent->bMeQueuePtr, pEvent->bMainQueuePtr);
//		pgPrintBG(0,2,0xFFFF,st);
		SAPUEVENTS *pEvent2 = (SAPUEVENTS *)UNCACHE_PTR(&stAPUEvents);\
		sprintf(st,"E1[%04X,%04X] E2[%04X,%04X], RW[%04X,%04X]",
			pEvent2->apu_event1_cpt1&0xFFFF, pEvent2->apu_event1_cpt2&0xFFFF,
			pEvent2->apu_event2_cpt1&0xFFFF, pEvent2->apu_event2_cpt2&0xFFFF,
			pEvent2->apu_ram_write_cpt1&0xFFFF, pEvent2->apu_ram_write_cpt2&0xFFFF);
		pgPrintBG(0,2,0xFFFF,st);
		sprintf(st,"%08X, %08X, %08X",
			pEvent2->APU_Cycles, pEvent2->apu_glob_cycles, cpu_glob_cycles);
		pgPrintBG(0,3,0xFFFF,st);
		sprintf(st,"[%08X,%08X,%08X,%08X]",
			pEvent2->adwParam[0], pEvent2->adwParam[1], pEvent2->adwParam[2], pEvent2->adwParam[3]);
		pgPrintBG(0,4,0xFFFF,st);
	}*/

	/*{
		char st[32];
		sprintf(st,"%08X",os9x_updatepadFrame);
		pgPrintBG(CMAX_X-10,7,0xFFFF,st);
	}*/

	sceDisplaySetFrameBuf(pg_vramtop+(pg_drawframe?FRAMESIZE:0),LINESIZE,1,
		os9x_vsync ? PSP_DISPLAY_SETBUF_NEXTFRAME: PSP_DISPLAY_SETBUF_IMMEDIATE);
}

static void SetGeCallback(void)
{
	PspGeCallbackData cb;

	cb.signal_func = NULL;
	cb.signal_arg = NULL;
	cb.finish_func = GeCallback;
	cb.finish_arg = NULL;
	g_cbid = sceGeSetCallback(&cb);

}

////////////////////////////////////////////////////////////////////////////////////////
//
////////////////////////////////////////////////////////////////////////////////////////
bool8 S9xDeinitUpdate (int Width, int Height) {


	//if (os9x_hack & HIRES_FIX) {
	//	hires_swap++;
	//	if (hires_swap>=3) hires_swap=0;
	//	switch (hires_swap) {
	//		case 0:hires_offset=0;hires_offset2=0;hires_offsetV=0;hires_offsetV2=0;
	//			break;
	//		case 1:hires_offset=1;hires_offset2=0;hires_offsetV=1;hires_offsetV2=0;
	//			break;
	//		case 2:hires_offset=0;hires_offset2=1;hires_offsetV=0;hires_offsetV2=1;
	//			break;
	//	}
	//}

	clear_boot_stage();

	int prof_blit = prof_enter(PROF_GU);
	if (os9x_softrendering>=2) {
		switch (os9x_render) {
			case 0:
  						//could be faster since no stretch, use copyimage
  						guDrawFrame((u16*)(0x44000000+512*272*2*2+256*240*2+2*256*256*2),256,os9x_snesheight,256,256,os9x_snesheight);
  						break;
			case 1:
							guDrawFrame((u16*)(0x44000000+512*272*2*2+256*240*2+2*256*256*2),256,os9x_snesheight,256,256*272/os9x_snesheight,272);
				break;
			case 2:
							guDrawFrame((u16*)(0x44000000+512*272*2*2+256*240*2+2*256*256*2),256,os9x_snesheight,256,272*4/3,272);
							//pgBitBltFull((unsigned long*)(0x44000000+512*272*2*2+256*240*2+2*256*256*2),os9x_snesheight,0,272);
				break;
			case 3:
							guDrawFrame((u16*)(0x44000000+512*272*2*2+256*240*2+2*256*256*2),256,os9x_snesheight,256,320*272/os9x_snesheight,272);
				break;
			case 4:
							guDrawFrame((u16*)(0x44000000+512*272*2*2+256*240*2+2*256*256*2),256,os9x_snesheight,256,480,272);
				break;
			case 5:
							guDrawFrame((u16*)(0x44000000+512*272*2*2+256*240*2+2*256*256*2),256,os9x_snesheight-16,256,480,272);
				break;
		}
  } else {
		int sw_w = Width > 0 ? Width : 256;
		int sw_h = Height > 0 ? Height : os9x_snesheight;
		int sw_stride = (int)GFX.RealPPL;
		switch (os9x_render) {
			case 0:
				guDrawFrame(GFX.Screen, sw_w, sw_h, sw_stride, 256, sw_h);
				break;
			case 1:	guDrawFrame(GFX.Screen, sw_w, sw_h, sw_stride, 256*272/sw_h, 272);
				break;
			case 2:	guDrawFrame(GFX.Screen, sw_w, sw_h, sw_stride, 272*4/3, 272);
				break;
			case 3:	guDrawFrame(GFX.Screen, sw_w, sw_h, sw_stride, 320*272/sw_h, 272);
				break;
			case 4:	guDrawFrame(GFX.Screen, sw_w, sw_h, sw_stride, 480, 272);
				break;
			case 5:	guDrawFrame(GFX.Screen, sw_w, sw_h, sw_stride, 480, 272);
				break;
		}
	}

	prof_leave(prof_blit);

	if (os9x_showfps) {
		static int fps_emu = 0, fps_ren = 0;
		static char lines[PROF_COUNT + 3][8];
		int prof = prof_enter(PROF_OVERLAY);
		SceKernelTimeval fps_now;
		s_iFrameReal++;
		prof_log_frame();
		sceKernelLibcGettimeofday(&fps_now, 0);
		unsigned long long fps_diff = (unsigned long long)(fps_now.tv_sec - s_tvStart.tv_sec) * 1000000ULL + fps_now.tv_usec - s_tvStart.tv_usec;
		bool redraw = !guOverlayValid();
		if (fps_diff >= 1000000ULL && s_iFrame > 0
#ifdef BENCHMARK_BATCH
			&& !g_bench_measuring
#endif
		) {
			redraw = true;
			// Averages over the whole window, in ms per emulated frame.
			static const char names[PROF_COUNT + 1] = "CXDGSAVO";
			unsigned int frames = s_iFrame;
			unsigned int tenths = (unsigned int)(fps_diff / (100 * frames));
			unsigned int idle = (unsigned int)((unsigned long long)g_prof_idle_cycles * 100 /
				((unsigned long long)frames * Timings.H_Max_Master * Timings.V_Max_Master));
			prof_log_second((unsigned int)fps_diff, frames, s_iFrameReal, idle, PPU.BGMode);
			prof_log_restart();
			fps_emu = (int)((unsigned long long)s_iFrame * 1000000ULL / fps_diff);
			fps_ren = (int)((unsigned long long)s_iFrameReal * 1000000ULL / fps_diff);
			snprintf(lines[0], sizeof(lines[0]), "T:%3u.%u", (tenths / 10) % 1000, tenths % 10);
			for (int b = 0; b < PROF_COUNT; b++) {
				tenths = g_prof_us[b] / (100 * frames);
				snprintf(lines[b + 1], sizeof(lines[0]), "%c:%3u.%u", names[b], (tenths / 10) % 1000, tenths % 10);
				g_prof_us[b] = 0;
			}
			// GU passes per frame, and share of SNES time skipped as idle.
			tenths = g_prof_gu_calls * 10 / frames;
			snprintf(lines[PROF_COUNT + 1], sizeof(lines[0]), "N:%3u.%u", (tenths / 10) % 1000, tenths % 10);
			snprintf(lines[PROF_COUNT + 2], sizeof(lines[0]), "I:%4u%%", idle % 1000);
			g_prof_gu_calls = 0;
			g_prof_idle_cycles = 0;
			s_tvStart = fps_now;
			s_iFrame = 0;
			s_iFrameReal = 0;
		}
		if (redraw) {
			// The text is a texture that every frame is drawn with.
			char fps_buf[16];
			snprintf(fps_buf, sizeof(fps_buf), "%3dFPS", fps_emu);
			guSetOverlayLine(0, fps_buf);
			snprintf(fps_buf, sizeof(fps_buf), "%3dfps", fps_ren);
			guSetOverlayLine(1, fps_buf);
			for (int l = 0; l < PROF_COUNT + 3; l++)
				guSetOverlayLine(2 + l, lines[l]);
		}
		prof_leave(prof);
	}

	if (g_boot_stage_active && g_boot_stage_frame == 1)
		write_boot_stage("AfterGuDrawBuffer");

	return TRUE;
}

bool8 S9xContinueUpdate (int Width, int Height)
{
	return S9xDeinitUpdate(Width, Height);
}

////////////////////////////////////////////////////////////////////////////////////////
//
////////////////////////////////////////////////////////////////////////////////////////
void S9xInitDisplay(  )
{
	extern u8 *tile_texture[3];
	clut256 = (u16*)(0x44000000+2*512*272*2+256*240*2+3*256*256*2);
	tile_texture[0] = (u8*)(0x44000000+2*512*272*2+256*240*2+3*256*256*2+256*2*3);
	tile_texture[1] = tile_texture[0]+512*512;
	tile_texture[2] = tile_texture[1]+512*512;
//	Settings.Transparency = TRUE;
	Settings.SixteenBit   = TRUE;
	Settings.SupportHiRes = 0; //interpolate;
	memset( GFX_SubScreen,  0, SNES_WIDTH * SNES_HEIGHT_EXTENDED * 2 );
	memset( GFX_ZBuffer,    0, SNES_WIDTH * SNES_HEIGHT_EXTENDED  );
	memset( GFX_SubZBuffer, 0, SNES_WIDTH * SNES_HEIGHT_EXTENDED  );
	GPUPack.GFX.Pitch      = 256 * 2;
	//screen & zbuffer share the same memory location since they should not be used
	//at the same time for the same location
  GPUPack.GFX.Screen   = (uint8*)(0x44000000+512*272*2*2);
  GPUPack.GFX.SubScreen  = (uint8*)GFX_SubScreen;
	GPUPack.GFX.ZBuffer    = (uint8*)GFX_ZBuffer;
	GPUPack.GFX.SubZBuffer = (uint8*)GFX_SubZBuffer;
}

////////////////////////////////////////////////////////////////////////////////////////
//
////////////////////////////////////////////////////////////////////////////////////////
void S9xExit (){
	g_bLoop=0;
#if 0
	// Cleanup the games resources etc (if required)
	//debug_log("Exit Callback");

	//Settings.Paused = TRUE;

	//*os9x_paused_ptr=1;
	//StopSoundThread();
	//scePowerSetClockFrequency(222,222,111);
	sceKernelDelayThread(1000000); //a try to fix hang on 2.5
	if (g_sndthread>=0) sceKernelTerminateThread(g_sndthread);
	if (g_updatethread>=0) sceKernelTerminateThread(g_updatethread);
	//if (g_mainthread>=0) sceKernelTerminateThread(g_mainthread);

	if (!os9x_lowbat) {
		save_settings();
		if (in_emu==1) {
			Memory.SaveSRAM( (char*)S9xGetSaveFilename(".SRM") );
			//S9xSaveCheatFile( (char*)S9xGetSaveFilename( ".cht" ) );
			save_rom_settings(Memory.ROMCRC32,Memory.ROMName);
		}
		//pgWaitVn(60*1);//give some times to save files
	}

	// S9xCloseSoundDevice();
	//g_bLoop = false;
	// Exit game

	sceKernelExitGame();
#endif
	return;
}

////////////////////////////////////////////////////////////////////////////////////////
//
////////////////////////////////////////////////////////////////////////////////////////
const char *S9xBasename (const char *f)
{
  const char *p;
  if ((p = strrchr (f, '/')) != NULL || (p = strrchr (f, '\\')) != NULL)
    return (p + 1);
  return (f);
}

////////////////////////////////////////////////////////////////////////////////////////
//
////////////////////////////////////////////////////////////////////////////////////////
bool8 S9xOpenSnapshotFile (const char *fname, bool8 read_only, STREAM *file) {
  if (read_only) {
      if (!(*file = OPEN_STREAM(fname,"rb"))) return(false);
	} else {
    if (!(*file = OPEN_STREAM(fname,"wb"))) return(false);
	}
	char *ext;
	ext=strrchr(fname,'.');
	if (ext&&(strlen(ext)==4)) {
		if ((ext[1]=='z')&&(ext[2]=='a')) {
			if (os9x_externstate_mode) {
				msgBoxLines(s9xTYL_msg[LOADSAVE_EXPORTS9XSTATE], 0);
				os9x_externstate_mode=0;
			}
		}
  }


  if (os9x_externstate_mode) return true;

  if (read_only) {//reading savestate
		READ_STREAM(os9x_savestate_mini,128*120*2,*file);
	} else { //writing savestate
		int x,y;
		u16 *snes_image;
		ge_queue_sync();
		if (os9x_softrendering<2)	snes_image=(u16*)(0x44000000+512*272*2*2);
		else snes_image=(u16*)(0x44000000+2*512*272*2+256*240*2+2*256*256*2);
		for (y=0;y<os9x_snesheight/2;y++)
			for (x=0;x<128;x++) {
				int col2a=snes_image[(y*2)*256+(x*2)];
				int col2b=snes_image[(y*2+1)*256+(x*2)];
				int col2c=snes_image[(y*2)*256+(x*2+1)];
				int col2d=snes_image[(y*2+1)*256+(x*2+1)];
				int col2;
				col2=((((((col2a>>10)&31)+((col2b>>10)&31)+((col2c>>10)&31)+((col2d>>10)&31))>>2)/**2/3*/)<<10);
				col2|=((((((col2a>>5)&31)+((col2b>>5)&31)+((col2c>>5)&31)+((col2d>>5)&31))>>2)/**2/3*/)<<5);
				col2|=((((((col2a>>0)&31)+((col2b>>0)&31)+((col2c>>0)&31)+((col2d>>0)&31))>>2)/**2/3*/)<<0);
				os9x_savestate_mini[y*128+x]=col2;
			}
		WRITE_STREAM(os9x_savestate_mini,128*120*2,*file);
	}
  return (true);
}

////////////////////////////////////////////////////////////////////////////////////////
//
////////////////////////////////////////////////////////////////////////////////////////
void S9xCloseSnapshotFile (STREAM file) {
  CLOSE_STREAM (file);
}

extern "C" {

#include "psp_state.c"

#include "psp_utils.c"

}

////////////////////////////////////////////////////////////////////////////////////////
//
////////////////////////////////////////////////////////////////////////////////////////
void S9xProcessEvents( bool8 block ) {
	static int cpt=0;
	if (!(cpt&2047)) scePowerTick(0); //send powertick to avoid auto off
	if (!(cpt&2047)) {//check every 34s
		//check if battery is low
		check_battery();
	}
	cpt++;
	if (os9x_specialaction&OS9X_MENUACCESS) {
		if ((in_emu==1)&&os9x_netplay) {		//net pause
			net_flush_net(2);
		}
		before_pause();
		if (!os9x_lowbat) {
			prof_save();
			if (CPU.SRAMModified) {
				Memory.SaveSRAM( (char*)S9xGetSaveFilename(".SRM") );
				CPU.SRAMModified=0;
			}
		}
		//initUSBdrivers();

		root_menu();

#ifndef FW3X
		endUSBdrivers();
#endif
		os9x_specialaction=0;
		if (!os9x_lowbat) {
			if (menu_modified) {
				save_rom_settings(Memory.ROMCRC32,Memory.ROMName);
				save_settings();
				
				if (Settings.SuperFX)
					S9xResetSuperFX ();
			}
		}
		if ((in_emu==1)&&os9x_netplay&&os9x_getnewfile) {
			msgBoxLines(s9xTYL_msg[ADHOC_CLOSING], 60);
#ifdef USE_ADHOC
			os9x_netplay=0;adhocTerm();os9x_adhoc_active=0;
#else
			os9x_netplay=0;os9x_adhoc_active=0;
#endif
		}

		if ((in_emu==1)&&os9x_netplay) {		//net unpause
			set_cpu_clock();
			net_send_state();
			net_send_settings();
		}
		after_pause();
	}
	if ((os9x_specialaction&OS9X_GFXENGINE)&& (!(os9x_specialaction_old&OS9X_GFXENGINE))) {
		const char *str = NULL;

		os9x_softrendering++;
		if (os9x_softrendering==5) os9x_softrendering=0;
		//invalidate all cache
		ZeroMemory (IPPU.TileCached [TILE_2BIT], MAX_2BIT_TILES<<1);
  		ZeroMemory (IPPU.TileCached [TILE_4BIT], MAX_4BIT_TILES<<1);
  		ZeroMemory (IPPU.TileCached [TILE_8BIT], MAX_8BIT_TILES<<1);
  		tile_askforreset();

		switch (os9x_softrendering) {
			case 0:
				str = s9xTYL_msg[VIDEO_ENGINE_APPROX];
				break;
			case 1:
				str = s9xTYL_msg[VIDEO_ENGINE_ACCUR];
				break;
			case 2:
				str = s9xTYL_msg[VIDEO_ENGINE_ACCEL];
				break;
			case 3:
				str = s9xTYL_msg[VIDEO_ENGINE_ACCEL_ACCUR];
				break;
			case 4:
				str = s9xTYL_msg[VIDEO_ENGINE_ACCEL_APPROX];
				break;
		}
		msgBoxLines(str, 30);
		//reset timer for synchro stuff
		next1.tv_sec = next1.tv_usec = 0;
  }
	if ((os9x_specialaction&OS9X_FRAMESKIP_DOWN)&& (!(os9x_specialaction_old&OS9X_FRAMESKIP_DOWN))) {
		const char *str;

		if (os9x_fskipvalue) os9x_fskipvalue--;
		else os9x_fskipvalue=AUTO_FSKIP;

		if (os9x_fskipvalue==AUTO_FSKIP) {
			Settings.SkipFrames=AUTO_FRAMERATE;
			os9x_autofskip_SkipFrames=0;
			os9x_speedlimit=1;

			str = s9xTYL_msg[VIDEO_FSKIP_AUTO];
		} else {
			char _str[64];

			Settings.SkipFrames=os9x_fskipvalue;

			sprintf(_str, s9xTYL_msg[VIDEO_FSKIP_MANUAL], os9x_fskipvalue);
			str = _str;
		}
		msgBoxLines(str,10);
		//reset timer for synchro stuff
		next1.tv_sec = next1.tv_usec = 0;
	}
	if ((os9x_specialaction&OS9X_FRAMESKIP_UP) && (!(os9x_specialaction_old&OS9X_FRAMESKIP_UP))) {
		const char *str;

		if (os9x_fskipvalue<AUTO_FSKIP) os9x_fskipvalue++;
		else os9x_fskipvalue=0;
		if (os9x_fskipvalue==AUTO_FSKIP) {
			Settings.SkipFrames=AUTO_FRAMERATE;
			os9x_speedlimit=1;
			os9x_autofskip_SkipFrames=0;

			str = s9xTYL_msg[VIDEO_FSKIP_AUTO];
		} else {
			char _str[64];

			Settings.SkipFrames=os9x_fskipvalue;

			sprintf(_str, s9xTYL_msg[VIDEO_FSKIP_MANUAL], os9x_fskipvalue);
			str = _str;
		}
		msgBoxLines(str,10);
		//reset timer for synchro stuff
		next1.tv_sec = next1.tv_usec = 0;
	}
	if ((os9x_specialaction&OS9X_TURBO)&& (!(os9x_specialaction_old&OS9X_TURBO))) {
		if (os9x_TurboMode) {
			pgPrintAllBG(CMAX_X-5,33,0xffff,"     ");
			//reset timer for synchro stuff
			next1.tv_sec = next1.tv_usec = 0;
		}
		os9x_TurboMode^=1;
	}
	if ((os9x_specialaction&OS9X_SAVE_STATE)&& (!(os9x_specialaction_old&OS9X_SAVE_STATE))) {
		if ((in_emu==1)&&os9x_netplay) {		//net pause
			net_flush_net(2);
		}
		before_pause();

		switch (os9x_lowbat) {
			case 1:
				if(!inputBox(s9xTYL_msg[MENU_STATE_WARNING_LOWBAT])) break;
			default:
				msgBoxLines(s9xTYL_msg[MENU_STATE_ISSAVING], 10);
				os9x_save(".zat");
		}

		if ((in_emu==1)&&os9x_netplay) {		//net unpause
			set_cpu_clock();
			net_send_state();
			net_send_settings();
		}
		after_pause();
	}
	if ((os9x_specialaction&OS9X_LOAD_STATE)&& (!(os9x_specialaction_old&OS9X_LOAD_STATE))) {
		SceIoStat stat;

		if ((in_emu==1)&&os9x_netplay) {		//net pause
			net_flush_net(2);
		}
		before_pause();

		if (sceIoGetstat(S9xGetSaveFilename(".zat"),&stat)>=0) {
			if (inputBox(s9xTYL_msg[MENU_STATE_CONFIRMLOAD])) {
				msgBoxLines(s9xTYL_msg[MENU_STATE_ISLOADING], 10);
				os9x_load(".zat");
			}
		} else msgBoxLines(s9xTYL_msg[MENU_STATE_NOSTATE], 10);

		if ((in_emu==1)&&os9x_netplay) {		//net unpause
			set_cpu_clock();
			net_send_state();
			net_send_settings();
		}
		after_pause();
	}
	if (os9x_autosavetimer) {
		SceKernelTimeval now;
		int diff;
		sceKernelLibcGettimeofday( &now, 0 );
		diff  = (now.tv_sec - os9x_autosavetimer_tv.tv_sec) * 1000000 + now.tv_usec - os9x_autosavetimer_tv.tv_usec;
		diff/=1000000;
		if ( diff>=60*os9x_autosavetimer ) {
			os9x_autosavetimer_tv=now;
			if (!os9x_lowbat) {
				msgBoxLines(s9xTYL_msg[LOADSAVE_AUTOSAVETIMER], 0);
				os9x_save(".zat");
				//reset timer for synchro stuff
				next1.tv_sec = next1.tv_usec = 0;
			}
		}
	}
	os9x_specialaction_old=os9x_specialaction;
}

extern "C" {

////////////////////////////////////////////////////////////////////////////////////////
//
////////////////////////////////////////////////////////////////////////////////////////
static void initvar_withdefault() {
	bg_img_num=-1; //bg will be randomized

	os9x_menumusic=0; //no music
	os9x_menufx=0; //menu background FX disabled
	os9x_menupadbeep=1; //beep when selecting something
	os9x_autostart = 0; //do not auto-boot
	os9x_osk = 1; //danzeff
	os9x_usballowed=0; //no usb

	os9x_apu_ratio=256; //100%
	os9x_fpslimit=0; //AUTO
	os9x_padindex=0;

	g_bSleep=0;
	//////
	os9x_padvalue=0;
	os9x_padvalue_ax=0x80;
	os9x_padvalue_ay=0x80;
	//
	os9x_screenLeft=os9x_screenTop=os9x_screenWidth=os9x_screenHeight=0;

	os9x_autosavetimer=0;
	os9x_autosavesram=0;
	os9x_lowbat=0;
	check_battery();
	//if (scePowerIsBatteryExist()) os9x_lowbat=scePowerIsLowBattery();
	os9x_applyhacks=1;
	/*os9x_BG0=1;
	os9x_BG1=1;
	os9x_BG2=1;
	os9x_BG3=1;
	os9x_OBJ=1;*/
	os9x_easy=0;
	os9x_render=2;  //zoom 4/3 (tv mode)
	os9x_showfps=0;
	os9x_showpass=0;
	os9x_vsync=1;
	os9x_cpuclock=333;
	//os9x_SA1_exec=1;
	os9x_SFX_overclock=100;
	os9x_vol_adjust=100;
	
	os9x_apuenabled=2;

	os9x_gammavalue=0;
	os9x_fastsprite=0;
	os9x_softrendering=3;//psp accel+acur. soft
	os9x_smoothing=1;
	os9x_fskipvalue=0;
	os9x_autofskip_MaxSkipFrames=9;
	os9x_autofskip_SkipFrames=0;
	os9x_speedlimit=1;

	os9x_forcepal_ntsc=1; //most pal games have black bottom borders
#ifdef ME_SOUND
	os9x_sndfreq = 44100;
#else
	os9x_sndfreq = 22050;
#endif
	/** not in menu at the moment **/
	os9x_ShowSub=0;
	os9x_CyclesPercentage=100;
	os9x_DisableHDMA=0;
#ifdef DEBUGGER
	os9x_DisableIRQ=0;
#endif

	// special hack
	os9x_hack=0;

	//default inputs
	os9x_inputs_analog=0;
	memset(os9x_inputs,0,sizeof(os9x_inputs));
	os9x_inputs[PSP_UP]=SNES_UP_MASK;
	os9x_inputs[PSP_DOWN]=SNES_DOWN_MASK;
	os9x_inputs[PSP_LEFT]=SNES_LEFT_MASK;
	os9x_inputs[PSP_RIGHT]=SNES_RIGHT_MASK;
	os9x_inputs[PSP_START]=SNES_START_MASK;
	os9x_inputs[PSP_SELECT]=SNES_SELECT_MASK;
	os9x_inputs[PSP_CIRCLE]=SNES_A_MASK;
	os9x_inputs[PSP_CROSS]=SNES_B_MASK;
	os9x_inputs[PSP_SQUARE]=SNES_Y_MASK;
	os9x_inputs[PSP_TRIANGLE]=SNES_X_MASK;
	os9x_inputs[PSP_TL]=SNES_TL_MASK;
	os9x_inputs[PSP_TR]=SNES_TR_MASK;
	/*os9x_inputs[PSP_AUP]=OS9X_FRAMESKIP_UP;
	os9x_inputs[PSP_ADOWN]=OS9X_FRAMESKIP_DOWN;
	os9x_inputs[PSP_ALEFT]=OS9X_MENUACCESS;
	os9x_inputs[PSP_ARIGHT]=OS9X_TURBO;*/
#ifndef HOME_HOOK
  os9x_inputs[PSP_TL_TR]=OS9X_MENUACCESS; // [Shoey]
#endif
	os9x_inputs[PSP_TL_SELECT]=OS9X_TURBO;
	os9x_inputs[PSP_TL_START]=OS9X_GFXENGINE;
	os9x_inputs[PSP_TR_SELECT]=OS9X_FRAMESKIP_UP;
	os9x_inputs[PSP_TR_START]=OS9X_FRAMESKIP_DOWN;
	//os9x_inputs[PSP_NOTE]=OS9X_GFXENGINE;

	os9x_specialaction=os9x_specialaction_old=0;

	//
}







#ifndef NOKERNEL
static void MyExceptionHandler(PspDebugRegBlock *regs)
{
	// Do normal initial dump, setup screen etc
	pspDebugScreenInit();

	// I always felt BSODs were more interesting that white on black
	pspDebugScreenSetBackColor(0x00FF0000);
	pspDebugScreenSetTextColor(0xFFFFFFFF);
	pspDebugScreenClear();

	pspDebugScreenPrintf("I regret to inform you your psp has just crashed\n");
	pspDebugScreenPrintf("\nShit happens... :-(\n");
	pspDebugScreenPrintf("Exception Details:\n");
	pspDebugDumpException(regs);
	pspDebugScreenPrintf("\nWill exit to PSP menu in 10 seconds\n");

	pgWaitVn(60*10);

	sceKernelExitGame();
}
#endif

#ifdef ME_SOUND
////////////////////////////////////////////////////////////////////////////////////////
//Code based on PSPSDK Power Example
////////////////////////////////////////////////////////////////////////////////////////
/* Power Callback */
static int power_callback(int unknown, int pwrflags, void *common)
{
    /* check for power switch and suspending as one is manual and the other automatic */
    if (pwrflags & PSP_POWER_CB_POWER_SWITCH || pwrflags & PSP_POWER_CB_SUSPENDING)
	{
		if(!os9x_netplay)
		{
			if(os9x_getnewfile||(os9x_specialaction&OS9X_MENUACCESS))
			{
				KillME(me_data, devkit_version);
				scePowerUnlock(0);
			}
			else
			{
				s9xStandBy = true;
				Settings.Paused = true;
			}
		}
    }
	else if (pwrflags & PSP_POWER_CB_RESUMING)
	{
		s9xStandBy = false;
		scePowerLock(0);
		InitME(me_data, devkit_version);
		if(!os9x_getnewfile&&!(os9x_specialaction&OS9X_MENUACCESS))
		{
			after_pause();
		}
    }
    sceDisplayWaitVblankStart();

	return 0;
}
#endif

static int exit_callback(int arg1, int arg2, void *common)
{
	g_bLoop = 0;
	sceKernelExitGame();
	return 0;
}

/* Callback thread */
static int CallbackThread(SceSize args, void *argp)
{
    int cbid;
    cbid = sceKernelCreateCallback("Exit Callback", exit_callback, NULL);
    sceKernelRegisterExitCallback(cbid);
#ifdef ME_SOUND
    cbid = sceKernelCreateCallback("Power Callback", power_callback, NULL);
    scePowerRegisterCallback(0, cbid);
#endif
    sceKernelSleepThreadCB();

	return 0;
}

/* Sets up the callback thread and returns its thread id */
static int SetupCallbacks(void)
{
    int thid = 0;
    thid = sceKernelCreateThread("update_thread", CallbackThread, 0x11, 0xFA0, 0, 0);
    if (thid >= 0)
	sceKernelStartThread(thid, 0, 0);
    return thid;
}
////////////////////////////////////////////////////////////////////////////////////////
//
////////////////////////////////////////////////////////////////////////////////////////
static int user_main(SceSize args, void* argp);


////////////////////////////////////////////////////////////////////////////////////////
//
////////////////////////////////////////////////////////////////////////////////////////
int main(int argc,char **argv) {
	// Kernel mode thread
	/* Install our custom exception handler. If this was NULL then the default would be used */
#ifndef NOKERNEL
	pspDebugInstallErrorHandler(MyExceptionHandler);
#endif
	sceCtrlSetSamplingCycle(0);
	sceCtrlSetSamplingMode(0);
	/************/
  //pspDebugScreenInit();
  pgFillAllvram(0);
	sceDisplaySetMode( 0, SCREEN_WIDTH, SCREEN_HEIGHT );
	sceDisplaySetFrameBuf( (char*)VRAM_ADDR, 512, 1, 1 );

	pgScreenFrame(2,0);
	pgFillAllvram(0);

	strncpy(LaunchDir,argv[0],sizeof(LaunchDir)-1);
	LaunchDir[sizeof(LaunchDir)-1]=0;
	char *str_ptr=strrchr(LaunchDir,'/');
	if (str_ptr)
		*str_ptr=0;
  /* Clear the existing profile regs */
	//pspDebugProfilerClear();
	/* Enable profiling */
	//pspDebugProfilerEnable();
#if defined(ME_SOUND) || defined(HOME_HOOK)
	char str[256];
	devkit_version = sceKernelDevkitVersion();
	SceUID mod;
#endif
#ifdef ME_SOUND // [Shoey/Chilly]
	// have to do this before ME enabled or BOOOOOOOMMMMMM!!!!!!
	scePowerSetClockFrequency(333,333,166);

    sprintf(str,"%s/%s",LaunchDir,"mediaengine.prx");

    if( (mod = pspSdkLoadStartModule(str, PSP_MEMORY_PARTITION_KERNEL)) < 0 )
    {
		ErrorExit(" Error loading/mediaengine");
 		return 0;
    }

	me_data = (volatile struct me_struct*)malloc_64( sizeof( struct me_struct ) );  // [Shoey]
	if(!me_data)
	{
		ErrorExit(" malloc fail ME\n" );
		return 0;
	}

    me_data = (volatile struct me_struct*)(((int) me_data) | 0x40000000 );          // [Shoey]
    if( InitME( me_data, devkit_version ) )
    {
		ErrorExit(" Error Initializing ME\n" );
		return 0;
    }

#endif
#ifdef HOME_HOOK
//#ifndef ME_SOUND
//    // Don't call this if mediaengine.prx is already loaded
//    scePowerSetClockFrequency(333,333,166);
//#endif
    // Might want to set frequency here as well
    sprintf(str,"%s/%s",LaunchDir,"homehook.prx");
	  if ( (mod = pspSdkLoadStartModule(str, PSP_MEMORY_PARTITION_KERNEL)) < 0)
	  {
		ErrorExit(" Error loading/homehook");
//        sceKernelDelayThread(3*1000*1000);
 		return 0;
	  }
    initHomeButton(devkit_version);
#endif
//    sprintf(str,"%s/%s",LaunchDir,"clock.prx");
//	  if ( (mod = pspSdkLoadStartModule(str, PSP_MEMORY_PARTITION_KERNEL)) < 0)
//	  {
//		ErrorExit(" Error loading/clock");
////        sceKernelDelayThread(3*1000*1000);
// 		return 0;
//	  }
#ifndef FW3X
	//usb stuff
	//----------------
	loadUSBdrivers();
	//----------------
#endif

#ifdef USE_ADHOC
	//network stuff
	if (adhocLoadDrivers(&module_info) != 0) {
		//pspDebugScreenInit();
		//printf("Net driver load error\n");
		//pgWaitVn(60*2);
    //return 0;
    msgBoxLines(s9xTYL_msg[ADHOC_DRIVERLOAD_ERR], 60 * 2);
  }
#endif
/*#ifdef ME_SOUND
//  me_data = me_struct_init();               // [jonny]
//  me_startproc((u32)me_function, (u32)me_data); // [jonny]
#endif
	// create user thread, tweek stack size here if necessary
#ifdef ME_SOUND
//me_stopproc();
#endif*/
	//user_main(0,NULL);
  //user thread for network
	SetupCallbacks();

	SceUID g_mainthread = sceKernelCreateThread("User Mode Thread", user_main,
            0x12,
            2*256 * 1024, // stack size (256KB is regular default)
            PSP_THREAD_ATTR_USER|PSP_THREAD_ATTR_VFPU, NULL);
	if (g_mainthread < 0) {
		g_mainthread = sceKernelCreateThread("User Mode Thread", user_main,
				0x12,
				256 * 1024,
				PSP_THREAD_ATTR_USER|PSP_THREAD_ATTR_VFPU, NULL);
	}
	if (g_mainthread < 0) {
		ErrorExit("Main thread failed");
		return 0;
	}

  // start user thread, then wait for it to do everything else
  sceKernelStartThread(g_mainthread, 0, NULL);
  sceKernelWaitThreadEnd(g_mainthread, NULL);

  sceKernelExitGame();
  return 0;
}



////////////////////////////////////////////////////////////////////////////////////////
//
////////////////////////////////////////////////////////////////////////////////////////
static void low_level_init(){
	// init psp stuff
	pgFillAllvram(0);
	sceDisplaySetMode( 0, SCREEN_WIDTH, SCREEN_HEIGHT );
	sceDisplaySetFrameBuf( (char*)VRAM_ADDR, 512, 1, 1 );
	pgScreenFrame(2,0);
	pgFillAllvram(0);
	sceCtrlSetSamplingCycle( 0 );
	sceCtrlSetSamplingMode(PSP_CTRL_MODE_ANALOG);
#ifndef ME_SOUND
	scePowerSetClockFrequency(222,222,111);
#endif
#ifdef ME_SOUND
	scePowerLock(0); //sleep mode cannot be triggered with this :-)
#endif

	//init timezone, language, ...
	getsysparam();

	// psp_msg
	psp_msg_init();

	// create dirs if needed
	checkdirs();

	//blitter
	blit_init();


	os9x_adhoc_active=0;
	os9x_getnewfile=1;//start by choosing a file
	in_emu=0;
	os9x_notfirstlaunch=0;
	os9x_netplay=0;
	os9x_netpadindex=0;
	//default romPath is launch directory
	strcpy(romPath,LaunchDir);
	lastRom[0]=0;
	//do some uncaching stuff
	os9x_paused_ptr=(int*)UNCACHE_PTR(&os9x_paused);
	os9x_apuenabled_ptr=(int*)UNCACHE_PTR(&os9x_apuenabled);

	sceKernelDcacheWritebackInvalidateAll();
	(stSoundStatus.sound_fd) = -1;

	S9xInitAPU();

	// SetGeCallback(); // guDrawBuffer now syncs and swaps via sceGuSync/sceGuSwapBuffers

	//
	//sprintf(str_tmp,"%s/DATA/msg.ini",LaunchDir);
	//save_msg_list(str_tmp);
}

////////////////////////////////////////////////////////////////////////////////////////
//
////////////////////////////////////////////////////////////////////////////////////////
static void low_level_deinit(){
	blit_shutdown();

	msgBoxLines(s9xTYL_msg[INFO_EXITING], 0);

	for (int i=0;i<6;i++) {
		sceAudioChRelease(snd_beep1_handle[i]);
		//sceAudioChRelease(snd_beep2_handle[i]);
	}
	snd_beep1_current=0;
	//snd_beep2_current=0;

	S9xDeinitAPU();

	//OSK
	if (os9x_osk) danzeff_free();

	//network
#ifdef USE_ADHOC
	adhocTerm();
#endif
	sceKernelDelayThread(1000000); //a try to fix hang on 2.5
}

static int scroll_message_input(char *name,int limit) {
	struct Vertex *vertices,*vertices_ptr;
	u16 *scr_bg=(u16*)(0x44000000+(512*272*2)*2);

	SceCtrlData paddata;
	//int oldmenufx;
	int exit_osk;
	unsigned char key,name_pos;
	//oldmenufx=os9x_menufx;
	//os9x_menufx=1;

//	danzeff_load16(LaunchDir);
	if (os9x_osk) {
		if (!danzeff_isinitialized()) {
			msgBoxLines(s9xTYL_msg[ERR_INIT_OSK], 20);
			return 0;
		} else {
			danzeff_moveTo(20,20);
			exit_osk=0;
			name_pos=0;
			while (name[name_pos]) name_pos++;
			while (!exit_osk) {

				ge_queue_sync();
				sceGuStart(GU_DIRECT,list);
				sceGuEnable(GU_TEXTURE_2D);
				sceGuTexFilter(GU_NEAREST,GU_NEAREST);
				sceGuDisable(GU_DEPTH_TEST);
  				sceGuDisable(GU_ALPHA_TEST);
  				//sceGuDepthMask(GU_TRUE);
				sceGuTexMode(GU_PSM_5551,0,0,0); //16bit texture
				sceGuScissor(0,0,480,272);
				sceGuTexFunc(GU_TFX_REPLACE,GU_TCC_RGBA);
				sceGuTexImage(0,512,512,512,(u8*)scr_bg);
  				vertices = (struct Vertex*)sceGuGetMemory(2 * sizeof(struct Vertex));
  				vertices_ptr=vertices;
				vertices_ptr[0].u = 0; vertices_ptr[0].v = 0;
				vertices_ptr[0].x = 0; vertices_ptr[0].y = 0; vertices_ptr[0].z = 0;
				vertices_ptr[1].u = 480; vertices_ptr[1].v = 272;
				vertices_ptr[1].x = 480; vertices_ptr[1].y = 272; vertices_ptr[1].z = 0;
				sceGuDrawArray(GU_SPRITES,GU_TEXTURE_16BIT|GU_VERTEX_16BIT|GU_TRANSFORM_2D,2,0,vertices);
				sceGuFinish();
  				sceGuSync(0,0);

				sceCtrlPeekBufferPositive(&paddata, 1);
				switch (key=danzeff_readInput(paddata)) {
					case DANZEFF_START:exit_osk=1;break;
					case DANZEFF_SELECT:exit_osk=2;break;
					case 8://backspace
						if (name_pos>0) {
							name_pos--;
						}
						name[name_pos]=0;
						break;
					default:
						if (key>=32) {
							name[name_pos]=key;
							if (name_pos<limit-1) name_pos++;
								name[name_pos]=0;
						}
						break;
				}
				mh_printSel(200,20,name,0xFFFF);
				danzeff_render();

				sceDisplayWaitVblankStart();
  				sceGuSwapBuffers();
				pg_drawframe++;
				pg_drawframe&=1;
			}

			while (get_pad()) pgWaitV();

			return (exit_osk==1);
		}
	} else {
		int done = 0,i,j,k;
		// INIT OSK
		unsigned short intext[128]  = { 0 }; // text already in the edit box on start
		unsigned short outtext[128] = { 0 }; // text after input
		unsigned short desc[128]; // description
		SceUtilityOskData data[1];
		SceUtilityOskParams osk;
		struct Vertex *vertices,*vertices_ptr;
		u16 *scr_bg=(u16*)(0x44000000+(512*272*2)*2);

		unsigned const char *src = (unsigned const char *)s9xTYL_msg[SCROLL_OSK_DESC];
		for (i = 0; *src; i++) {
			if ((0x80 < *src && *src < 0xA0) || (0xDF < *src && *src < 0xF0)) {
				k = *src++;
				k += *src++ << 8;
			}
			else k = *src++;
			for (j = 0; j < TOTAL_TBL; j++)
				if (map[j][0] == k)
					break;
			if (j == TOTAL_TBL) {
				desc[i] = '?';
				continue;
			}
			desc[i] = map[j][1];
		}
		desc[i] = 0;

		memset(&data, 0, sizeof(data));
		data[0].language = os9x_language; // english
		data[0].lines = 1; // just online
		data[0].unk_24 = 1; // set to 1
		data[0].desc = desc;
		data[0].intext = intext;
		data[0].outtextlength = 128; // sizeof(outtext) / sizeof(unsigned short)
		data[0].outtextlimit = limit; // just allow n chars
		data[0].outtext = outtext;

		memset(intext,0,128*2);
		for(i = 0; name[i]; i++) {
			intext[i]=name[i];
		}

		memset(&osk, 0, sizeof(osk));
		osk.base.size = sizeof(osk);
		sceUtilityGetSystemParamInt(PSP_SYSTEMPARAM_ID_INT_LANGUAGE, &osk.base.language);
		sceUtilityGetSystemParamInt(PSP_SYSTEMPARAM_ID_INT_UNKNOWN, &osk.base.buttonSwap);
		osk.base.graphicsThread = 17;
		osk.base.accessThread = 19;
		osk.base.fontThread = 18;
		osk.base.soundThread = 16;
		osk.datacount = 1;
		osk.data = data;

	// Only ascii code is handled so only the input of the small letters is printed

		int rc = sceUtilityOskInitStart(&osk);
		if(rc) {
			return 0;
		}
		while(!done) {

			ge_queue_sync();
			sceGuStart(GU_DIRECT,list);
			sceGuEnable(GU_SCISSOR_TEST);
			sceGuEnable(GU_TEXTURE_2D);
			sceGuTexFilter(GU_NEAREST,GU_NEAREST);
			sceGuDisable(GU_DEPTH_TEST);
  			sceGuDisable(GU_ALPHA_TEST);
  			//sceGuDepthMask(GU_TRUE);
			sceGuTexScale(1.0f/512.0f,1.0f/512.0f);
			sceGuTexOffset(0,0);
			sceGuTexMode(GU_PSM_5551,0,0,0); //16bit texture
			sceGuScissor(0,0,480,272);
			sceGuTexFunc(GU_TFX_REPLACE,GU_TCC_RGBA);
			sceGuTexImage(0,512,512,512,(u8*)scr_bg);
  			vertices = (struct Vertex*)sceGuGetMemory(2 * sizeof(struct Vertex));
  			vertices_ptr=vertices;
			vertices_ptr[0].u = 0; vertices_ptr[0].v = 0;
			vertices_ptr[0].x = 0; vertices_ptr[0].y = 0; vertices_ptr[0].z = 0;
			vertices_ptr[1].u = 480; vertices_ptr[1].v = 272;
			vertices_ptr[1].x = 480; vertices_ptr[1].y = 272; vertices_ptr[1].z = 0;
			sceGuDrawArray(GU_SPRITES,GU_TEXTURE_16BIT|GU_VERTEX_16BIT|GU_TRANSFORM_2D,2,0,vertices);
			sceGuFinish();
  			sceGuSync(0,0);

			switch(sceUtilityOskGetStatus()) {
			case PSP_UTILITY_DIALOG_INIT :
				j=mh_length(s9xTYL_msg[INIT_OSK]);
				i=(480-j)/2;
				pgDrawFrame(i-5-1,125-1,i+j+5+1,145+1,12|(2<<5)|(2<<10));
  				pgDrawFrame(i-5-2,125-2,i+j+5+2,145+2,28|(10<<5)|(10<<10));
				pgFillBox(i-5,125,i+j+5,145,(20)|(4<<5)|(4<<10));
				mh_print(i, 130, s9xTYL_msg[INIT_OSK], 31 | (28 << 5) | (24 << 10));
				break;
			case PSP_UTILITY_DIALOG_VISIBLE :
				sceUtilityOskUpdate(2); // 2 is taken from ps2dev.org recommendation
				break;
			case PSP_UTILITY_DIALOG_QUIT :
				sceUtilityOskShutdownStart();
				break;
			case PSP_UTILITY_DIALOG_FINISHED :
				done = 1;
				break;
			case PSP_UTILITY_DIALOG_NONE :
			default :
				break;
			}

			sceDisplayWaitVblankStart();
			sceGuSwapBuffers();
			pg_drawframe++;
			pg_drawframe&=1;
		}

		if (data[0].result!=PSP_UTILITY_OSK_RESULT_CHANGED) return 0;

		j=0;
		for(i = 0; data[0].outtext[i]; i++) {
			for (k=0;k<TOTAL_TBL;k++) {
				if (data[0].outtext[i]==map[k][1]) {
					name[j++]=map[k][0]>>8;
					if (map[k][0] > 0xFF) name[j++]=map[k][0]&0xFF;
					break;
				}
			}
			if (k == TOTAL_TBL) name[j++]='?';
		}
		name[j]=0;

		return 1;
	}

	//os9x_menufx=oldmenufx;

//	danzeff_free();
}

int scroll_message(char **msg_lines, int lines, int start_pos, int intro_message, const char *title) {
		int i,j,l,pos,end_pos,oldpos,fakedpos,col1,savedf;
		u16 *scr_bg,*src,*dst,*srctxt,*srctxt2;
		struct Vertex* vertices,*vertices_ptr;
		int found=0;
		char tofind[32];
		tofind[0]=0;
		//2 pages, draw frame is 0
		pgScreenFrame(2,1);

		//cheap scroller, using 3 screens

		srctxt=(u16*)(0x44000000+(512*272*3)*2);
		memset(srctxt,0x0,272*512*2*2);
		for (i=0;(i<lines)&&(i<27);i++) if (msg_lines[i]) {
			if (intro_message) {
				if (i<(lines-2)) col1=0xffff;
				else if (i==(lines-2)) col1=10|(31<<5)|(10<<10);
				else col1=31|(10<<5)|(10<<10);
			} else col1=31|(31<<5)|(31<<10);

			mh_printLimit(0,i*10+272*3,480,272*5,msg_lines[i],col1);
		}
		for (i=0;i<270*512*2;i++) {
			if (!(srctxt[i])) srctxt[i]=0xFFFF;
		}

		//now show messages & ask to scroll until the end
		scr_bg=(u16*)(0x04000000+(512*272*2)*2);//(u16*)malloc(480*272*2);
		dst=scr_bg;
		show_background(bg_img_mul,(os9x_lowbat?0x600000:0));

		pgFillBoxHalfer(0,0,479,9);
		pgDrawFrame(0,9,479,9,(12<<10)|(8<<5)|5);
		pgDrawFrame(0,10,479,10,(16<<10)|(14<<5)|14);
		pgDrawFrame(0,11,479,11,(12<<10)|(8<<5)|5);


		pgFillBoxHalfer(0,261,479,271);
		pgDrawFrame(0,259,479,259,(12<<10)|(8<<5)|5);
		pgDrawFrame(0,260,479,260,(16<<10)|(14<<5)|14);
		pgDrawFrame(0,261,479,261,(12<<10)|(8<<5)|5);


		mh_print(0,0,title,31|(31<<5)|(31<<10));
		strcpy(str_tmp, s9xTYL_msg[SCROLL_TITLE]);
		mh_print(479-mh_length(str_tmp),0,(char*)str_tmp,31|(31<<5)|(31<<10));
		sprintf(str_tmp,"  " SJIS_UP "  " SJIS_DOWN "           L R              ");
		mh_print(479-mh_length(str_tmp),0,(char*)str_tmp,20|(31<<5)|(18<<10));

		if (!intro_message) {
			strcpy(str_tmp, s9xTYL_msg[SCROLL_STATUS_1]);
			mh_print(479-mh_length(str_tmp),262,(char*)str_tmp,31|(31<<5)|(31<<10));
			sprintf(str_tmp, "%s       SELECT       ", os9x_btn_negative_str);
			mh_print(479-mh_length(str_tmp),262,(char*)str_tmp,20|(31<<5)|(18<<10));
		}


		for (i=0;i<272;i++) {
			src = (u16*)pgGetVramAddr(0,i);
			memcpy(dst,src,480*2);
			dst+=512;
		}


		blit_reinit();
		oldpos=-10;
		pos=start_pos;

		int exit_message=0;
		int scroll_speed,scroll_accel;
		int pad_val,oldpad_val,lx,ly;
		scroll_accel=0;
		scroll_speed=1;
		pad_val=0;
		end_pos=(lines-26)*10;
		if (end_pos<0) end_pos=0;

		while (!exit_message) {

			fakedpos=pos%270;

			if (oldpos!=pos) {
				//scroll down / scroll down
				if (abs(oldpos-pos)>9) {
					pos=(pos/10)*10;
					fakedpos=pos%270;
					i=pos/10;
					j=fakedpos/10;
					srctxt=(u16*)(0x44000000+(512*(272*3+ j*10) )*2);
					memset(srctxt,0x0,272*512*2);

					savedf=pg_drawframe;
					pg_drawframe=0;
					for (l=i;(l<lines)&&(l<i+27);l++,j++) if (msg_lines[l]) {
						if (intro_message) {
							if (l<(lines-2)) col1=0xffff;
							else if (l==(lines-2)) col1=10|(31<<5)|(10<<10);
							else col1=31|(10<<5)|(10<<10);
						} else col1=31|(31<<5)|(31<<10);
						mh_printLimit(0,j*10+272*3,480,272*5,msg_lines[l],col1);
						//highlight searched string by drawing over a string with non searched part blanked
						if (found==l) {
							char *p,*q;
							strcpy(str_tmp,msg_lines[l]);
							p=str_tmp;
							while ((q=strstr(strupr(p),tofind))) {
								while (p<q) *p++=' ';
								p=q+strlen(tofind);
							}
							while (*p) *p++=' ';
							col1=10|(10<<5)|(31<<10);
							mh_printLimit(0,j*10+272*3,480,272*5,str_tmp,col1);
						}
					}
					pg_drawframe=savedf;
					for (i=0;i<270*512;i++) {
						if (!(srctxt[i])) srctxt[i]=0xFFFF;
					}
					if (fakedpos) {
						srctxt=(u16*)(0x44000000+(512*(272*3+ fakedpos) )*2);
						srctxt2=(u16*)(0x44000000+(512*(272*3+ 270+fakedpos) )*2);
						memcpy(srctxt2,srctxt,(270-fakedpos)*512*2);

						srctxt=(u16*)(0x44000000+(512*(272*3+ 270) )*2);
						srctxt2=(u16*)(0x44000000+(512*(272*3+ 0) )*2);
						memcpy(srctxt2,srctxt,(270-fakedpos)*512*2);
					} else {
						srctxt=(u16*)(0x44000000+(512*(272*3)*2));
						srctxt2=(u16*)(0x44000000+(512*(272*3+ 270) )*2);
						memcpy(srctxt2,srctxt,270*512*2);
					}
				}
				i=pos/10+(oldpos>pos?0:27);
				j=fakedpos/10+(oldpos>pos?0:27);
				l=fakedpos/10+(oldpos>pos?27:0);
				if (i<lines) {
					if (intro_message) {
						if (i<(lines-2)) col1=0xffff;
						else if (i==(lines-2)) col1=10|(31<<5)|(10<<10);
						else col1=31|(10<<5)|(10<<10);
					} else col1=31|(31<<5)|(31<<10);

					srctxt=(u16*)(0x44000000+(512*(272*3+ j*10) )*2);
					srctxt2=(u16*)(0x44000000+(512*(272*3+l*10 ))*2);
					memset(srctxt,0x00,512*11*2);
					if (msg_lines[i]) {
						savedf=pg_drawframe;
						pg_drawframe=0;
						mh_printLimit(0,j*10+272*3,480,272*5,msg_lines[i],col1);
						pg_drawframe=savedf;
					}
					for (j=0;j<11*512;j++) {
						if (!(srctxt[j])) srctxt[j]=0xFFFF;
						//if (!(srctxt2[j])) srctxt2[j]=0xFFFF;
					}
					memcpy(srctxt2,srctxt,512*11*2);
				}
			}

			oldpos=pos;
			ge_queue_sync();
			sceGuStart(GU_DIRECT,list);

			sceGuEnable(GU_TEXTURE_2D);
			sceGuTexFilter(GU_NEAREST,GU_NEAREST);
			sceGuDisable(GU_DEPTH_TEST);
  		sceGuDisable(GU_ALPHA_TEST);
  		//sceGuDepthMask(GU_TRUE);

			sceGuTexMode(GU_PSM_5551,0,0,0); //16bit texture
			sceGuScissor(0,0,480,272);


			sceGuTexFunc(GU_TFX_REPLACE,GU_TCC_RGBA);
			sceGuTexImage(0,512,512,512,(u8*)scr_bg);

  		vertices = (struct Vertex*)sceGuGetMemory(2 * sizeof(struct Vertex));
  		vertices_ptr=vertices;
		  vertices_ptr[0].u = 0; vertices_ptr[0].v = 0;
		  vertices_ptr[0].x = 0; vertices_ptr[0].y = 0; vertices_ptr[0].z = 0;
		  vertices_ptr[1].u = 480; vertices_ptr[1].v = 272;
		  vertices_ptr[1].x = 480; vertices_ptr[1].y = 272; vertices_ptr[1].z = 0;
		  sceGuDrawArray(GU_SPRITES,GU_TEXTURE_16BIT|GU_VERTEX_16BIT|GU_TRANSFORM_2D,2,0,vertices);

		  //sceGuTexFunc(GU_TFX_ADD,GU_TCC_RGBA);
		  sceGuEnable(GU_ALPHA_TEST);
		  sceGuAlphaFunc(GU_EQUAL,0,0x1);

		  sceGuScissor(0,12,480,259);
		  srctxt=(u16*)(0x44000000+(512*(272*3+fakedpos))*2);
		  sceGuTexImage(0,512,512,512,(u8*)srctxt);
		  sceGuDrawArray(GU_SPRITES,GU_TEXTURE_16BIT|GU_VERTEX_16BIT|GU_TRANSFORM_2D,2,0,vertices);

		  sceGuFinish();
  		sceGuSync(0,0);


  		//memset(pgGetVramAddr(0,272-10),0,512*10*2);
		  sprintf(str_tmp, s9xTYL_msg[SCROLL_STATUS_0], pos / 10 + 26, lines, (pos / 10 + 26) / 27, lines / 27);
		  mh_print(0,272-10,str_tmp,((31)|(28<<5)|(31<<10)));

  		sceDisplayWaitVblankStart();
  		sceGuSwapBuffers();
			pg_drawframe++;
			pg_drawframe&=1;

			for (;;) {
				oldpad_val=pad_val;
				while (!(pad_val=get_pad2(&lx,&ly))) {
					if (abs(lx-128)>20) break;
					if (abs(ly-128)>20) break;
					pgWaitV();scroll_speed=0;scroll_accel=0;
				}

				if ((pad_val&PSP_CTRL_RTRIGGER)&&(pos<end_pos)) {
					if (oldpad_val==pad_val) {
						if (scroll_accel<1024) {
							scroll_accel++;
							scroll_speed=(scroll_accel>>3)+1;
						}
					} else {
						scroll_speed=0;scroll_accel=0;
					}
					pos+=5*27*scroll_speed;
					if (pos>=end_pos) pos=end_pos;
					break;
				} else if ((pad_val&PSP_CTRL_LTRIGGER)&&(pos>0)) {
					if (oldpad_val==pad_val) {
						if (scroll_accel<1024) {
							scroll_accel++;
							scroll_speed=(scroll_accel>>3)+1;
						}
					} else {
						scroll_speed=0;scroll_accel=0;
					}
					pos-=5*27*scroll_speed;
					if (pos<0) pos=0;
					break;
				} else if ((pad_val&PSP_CTRL_DOWN)&&(pos<end_pos)) {
					if (oldpad_val==pad_val) {
						if (scroll_accel<256) {
							scroll_accel++;
							scroll_speed=(scroll_accel>>5)+1;
						}
					} else {
						scroll_speed=0;scroll_accel=0;
					}
					pos+=scroll_speed;
					if (pos>=end_pos) pos=end_pos;
					break;
				} else if ((pad_val&PSP_CTRL_UP)&&(pos>=0)) {
					if (oldpad_val==pad_val) {
						if (scroll_accel<256) {
							scroll_accel++;
							scroll_speed=(scroll_accel>>5)+1;
						}
					} else {
						scroll_speed=0;scroll_accel=0;
					}
					pos-=scroll_speed;
					if (pos<0) pos=0;
					break;
				} else if ((ly>=128+40)&&(pos<end_pos)) {
					int r=ly-128;
					if (r<127) pos+= r/16;
					else pos += 270;
					if (pos>end_pos) pos=end_pos;
					break;
				} else if ((ly<=128-20)&&(pos>0)) {
					int r=128-ly;
					if (r<127) pos-= r/16;
					else pos -= 270;
					if (pos<0) pos=0;
					break;
				}

				if (intro_message) {
					if (pos>=end_pos) { //reached the end of message
						if (pad_val&(PSP_CTRL_CIRCLE|PSP_CTRL_CROSS)) {exit_message=1;break;}
						if (pad_val&(PSP_CTRL_TRIANGLE|PSP_CTRL_SQUARE|PSP_CTRL_SQUARE/*|PSP_CTRL_LTRIGGER|PSP_CTRL_RTRIGGER*/)) {
							S9xExit();
							exit_message=1;break;
						}
					}
				} else {
					if (pad_val&os9x_btn_negative_code) { //exit
						exit_message=1;
						break;
					}	else if (pad_val&PSP_CTRL_SELECT) { //minihelp
						sprintf(str_tmp, s9xTYL_msg[SCROLL_HELP],
							os9x_btn_positive_str, os9x_btn_negative_str, os9x_btn_negative_str);
						msgBoxLines(str_tmp, 0);
						while (!(get_pad()&os9x_btn_negative_code));
						while (get_pad());
						break;
					} else if (pad_val&PSP_CTRL_TRIANGLE) { //search from position
						if (scroll_message_input(tofind,31)) {
							found=0;
							if (tofind[0]) {
								msgBoxLines(s9xTYL_msg[SCROLL_SEARCHING], 0);
								strcpy(tofind,strupr(tofind));
								j=pos/10-1;
								if (j<0) j=0;
								for (i=j;i<lines;i++)
									if (msg_lines[i]) {
										if (strstr(strupr(msg_lines[i]),tofind)) {found=i;pos=(i-2)*10;if (pos<0) pos=0;break;}
									}
							}
							if (!found) msgBoxLines(s9xTYL_msg[SCROLL_STRNOTFOUND], 30);
						}
						break;
					}	else if ((pad_val&os9x_btn_positive_code)&&found) { //search again from position & loop if needed
						msgBoxLines(s9xTYL_msg[SCROLL_SEARCHING], 0);
						i=pos/10+2;
						if (i>=lines) i=0;
						j=i; //just to be safe, should not be needed
						for (;;) {
							i++;
							if (i>=lines) i=0;
							if (i==j) break; //just to be safe, should not be needed
							if (msg_lines[i]) {
								if (strstr(strupr(msg_lines[i]),tofind))  {found=i;pos=(i-2)*10;if (pos<0) pos=0;break;}
							}
						}
						break;
					}	else if ((pad_val&PSP_CTRL_SQUARE)&&found) { //search again from position & loop if needed
						msgBoxLines(s9xTYL_msg[SCROLL_SEARCHING], 0);
						i=pos/10+2;
						if (i>=lines) i=0;
						j=i; //just to be safe, should not be needed
						for (;;) {
							i--;
							if (i<0) i=lines-1;
							if (i==j) break; //just to be safe, should not be needed
							if (msg_lines[i]) {
								if (strstr(strupr(msg_lines[i]),tofind))  {found=i;pos=(i-2)*10;if (pos<0) pos=0;break;}
							}
						}
						break;
					}
				}
			}
		}
		while (get_pad()) pgWaitV();
		return pos;
}
////////////////////////////////////////////////////////////////////////////////////////
//
////////////////////////////////////////////////////////////////////////////////////////
static void show_message() {
#define BLANK_LINES 18
		char *decrypted_message,*p;
		int message_size;
		char password[32];
		char **msg_lines;
		int i,lines;


		strcpy(password,PASSWORD_XORED);
		message_size=sizeof(message);
		decrypted_message=(char*)malloc(message_size+1);
		decrypt((char*)message,decrypted_message,message_size,password);

		//pgFillBox(240-150+1,136-60+1,240+150-1,136+50-1,(16<<10)|(10<<5)|7);
		//pgDrawFrame(240-150,136-60,240+150,136+50,(12<<10)|(8<<5)|5);

		//prepare message to be diplayed

		//decrypt
		p=decrypted_message;
		p[message_size]=0;
		// 'lineify' it
		lines=0;
		while (*p) {
			i=0;
			//get new line
			while ((p[i]!=0x0D)&&(p[i])) i++;
			//if line carriage return, skip it & put a '0' / end of string
			if (p[i]==0x0D) {
				p[i]=0;p[i+1]=0; //0x0D 0x0A
				i+=2;
			}
			lines++;
			p=p+i;
		}

		lines+=BLANK_LINES;
		msg_lines=(char**)malloc(sizeof(char*)*lines);
		for (i=0;i<BLANK_LINES ;i++) {
			msg_lines[i]=NULL;
		}
		p=decrypted_message;
		for (i=BLANK_LINES ;i<lines;i++){
			msg_lines[i]=(char*)malloc(strlen(p)+1);
			strcpy(msg_lines[i],p);
			p=p+strlen(p)+2;
		}
		//free decrypted raw message
		free(decrypted_message);

		scroll_message(msg_lines, lines, 0, 1, s9xTYL_msg[SCROLL_DISCLAIMER]);

		//free 'linified' message
		for (i=0;i<lines;i++) if (msg_lines[i]) free(msg_lines[i]);
		free(msg_lines);

		//free(scr_bg);
}


////////////////////////////////////////////////////////////////////////////////////////
//
////////////////////////////////////////////////////////////////////////////////////////
static void welcome_message(){
	char str[256];
	int res,show_msg=1;
	SceIoStat stat;

	sprintf(str,"%s/%s",LaunchDir,"s9xTYL.ini");
	res=sceIoGetstat("s9xTYL.ini",&stat);
	if (res<0) res=sceIoGetstat(str,&stat);
	if (res>=0) {
		time_t cur_time;
		sceKernelLibcTime(&cur_time);
		cur_time+=os9x_timezone*60+os9x_daylsavings*3600;;
		show_msg=0;
	}
	if (show_msg) show_message();

#ifdef ME_SOUND
	//if (show_msg) msgBoxLines("WARNING EXPERIMENTAL BETA VERSION\n\nSound is emulated by MEDIA ENGINE\n\nSLEEP MODE IS NOT SUPPORTED",2*60);
#endif

}

////////////////////////////////////////////////////////////////////////////////////////
//
////////////////////////////////////////////////////////////////////////////////////////
static int os9x_getfile() {
#ifdef __DEBUG_SNES_
	sprintf(rom_filename,__DEBUG__ROM__);
	strcpy(LastPath,"ms0:/PSP/GAME/snes9xTYL/");
#else
	strcpy(rom_filename,lastRom);

	bypass_rom_settings=getFilePath(rom_filename,os9x_notfirstlaunch)-1;
	if (bypass_rom_settings<0) return 0;

	strcpy(lastRom,os9x_shortfilename(rom_filename));
	strcpy(romPath,LastPath);
#endif
	char *file_ext=strrchr((const char *)rom_filename,'/');
	if (!file_ext) file_ext=rom_filename;
  strcpy(shortrom_filename,file_ext+1);

	if (strcasecmp(os9x_filename_ext(rom_filename),"spc")==0) {
		return 2;
	}
	return 1;
}

////////////////////////////////////////////////////////////////////////////////////////
// Additional Settings
////////////////////////////////////////////////////////////////////////////////////////

static void (*S9x_Current_Main_Loop)();

static void setup_Main_Loops()
{
	S9x_Current_Main_Loop = &S9xMainLoop;
}

////////////////////////////////////////////////////////////////////////////////////////
//
////////////////////////////////////////////////////////////////////////////////////////
static int init_snes_rom() {
	///////////////////
	//Settings
	///////////////////
	memset( &Settings, 0, sizeof( Settings ) );
	S9xInitCheatData();
	S9xDeleteCheats();
	// ROM Options
	Settings.SDD1Pack = true;
  Settings.ForceLoROM = false;
  Settings.ForceInterleaved = false;
  Settings.ForceNotInterleaved = false;
  Settings.ForceInterleaved = false;
  Settings.ForceInterleaved2 = false;
  Settings.ForcePAL = false;
  Settings.ForceNTSC = false;
  Settings.ForceHeader = false;
  Settings.ForceNoHeader = false;
  // Sound options
  Settings.SoundSync = 0;
  Settings.InterpolatedSound = true;
  Settings.SoundEnvelopeHeightReading = true;
  Settings.DisableSoundEcho = false;
  Settings.DisableMasterVolume = false;
  Settings.Mute = FALSE;
  Settings.SoundSkipMethod = 0;
  Settings.SoundPlaybackRate = os9x_sndfreq;
  Settings.SixteenBitSound = true;
  Settings.Stereo = true;
  Settings.AltSampleDecode = 0;//os9x_sampledecoder;
  Settings.ReverseStereo = FALSE;
  Settings.SoundBufferSize = 1024;//4;
  Settings.SoundMixInterval = 0;//20;
	Settings.DisableSampleCaching=TRUE;
	Settings.FixFrequency = true;
	// Tracing options
  Settings.TraceDMA = false;
  Settings.TraceHDMA = false;
  Settings.TraceVRAM = false;
  Settings.TraceUnknownRegisters = false;
  Settings.TraceDSP = false;
  // Joystick options
  Settings.SwapJoypads = false;
  Settings.JoystickEnabled = false;
	// ROM timing options (see also H_Max above)
  Settings.PAL = false;
  Settings.FrameTimePAL = 20;
  Settings.FrameTimeNTSC = 17;
  // CPU options
  Settings.CyclesPercentage = os9x_CyclesPercentage;
  Settings.Shutdown = true;
  Settings.ShutdownMaster = true;
  Settings.NextAPUEnabled = Settings.APUEnabled = (os9x_apuenabled==1)||(os9x_apuenabled==2);
#ifdef DEBUGGER
  Settings.DisableIRQ = os9x_DisableIRQ;
#endif
  Settings.Paused = false;
  Settings.H_Max = SNES_CYCLES_PER_SCANLINE;
  Settings.HBlankStart = (256 * Settings.H_Max) / SNES_HCOUNTER_MAX;
  if (os9x_fskipvalue==AUTO_FSKIP) {
  	Settings.SkipFrames=AUTO_FRAMERATE;
  	os9x_autofskip_SkipFrames=0;
  } else Settings.SkipFrames=os9x_fskipvalue;
  // ROM image and peripheral options
  Settings.ForceSuperFX = false;
  Settings.ForceNoSuperFX = false;
  Settings.MultiPlayer5 = true;
  Settings.Mouse = true;
  Settings.SuperScope = true;
  Settings.MultiPlayer5Master = true;
  Settings.SuperScopeMaster = true;
  Settings.MouseMaster = true;
  Settings.SuperFX = false;
  // SNES graphics options
  Settings.BGLayering = false;
  Settings.DisableGraphicWindows = false;
  Settings.ForceTransparency = false;
  Settings.ForceNoTransparency = false;
  Settings.DisableHDMA = os9x_DisableHDMA;
  Settings.Mode7Interpolate = false;
  Settings.DisplayFrameRate = false;

  Settings.SixteenBit = 1;
  Settings.Transparency = 1;
  Settings.SupportHiRes = false;

	Settings.AutoSaveDelay = 1;
	Settings.ApplyCheats = true;
	S9xCheatsEnable();
	Settings.IgnorePatchChecksum = (os9x_hack & PATCH_IGNORE_CHECKSUM) ? TRUE : FALSE;

  os9x_TurboMode = 0;
  Settings.TurboSkipFrames = 20;
  Settings.AutoMaxSkipFrames = 10;

  Settings.SuperFXClockMultiplier = os9x_SFX_overclock;
  Settings.OverclockMode = 0;
  Settings.SeparateEchoBuffer = false;
  Settings.DisableGameSpecificHacks = false;
  Settings.BlockInvalidVRAMAccessMaster = true;
  Settings.HDMATimingHack = 100;
  Settings.MaxSpriteTilesPerLine = 34;
  Settings.DisableGSUCycleMode = false;
  Settings.InterpolationMethod = 2;
  Settings.SoundInputRate = 32040;

  Settings.ForcedPause = 0;
  Settings.StopEmulation = FALSE;
  Settings.Paused = FALSE;
  Settings.HBlankStart = (256 * Settings.H_Max) / SNES_HCOUNTER_MAX;
  
  os9x_SFX_overclock = 100;
  os9x_vol_adjust=100;
  os9x_applyhacks = 1;
    
  Settings.SNESAdvanceHack = false;
  ///////////////////
  ///////////////////
  g_boot_stage_frame = 0;
  write_boot_stage("Memory.Init");
  if (  !Memory.Init() ) {
  	msgBoxLines(s9xTYL_msg[ERR_INIT_SNES], 2 * 60);
		return -1;
	}
  write_boot_stage("S9xInitSound");
#ifdef ME_SOUND
	S9xInitSound( Settings.SoundPlaybackRate, Settings.Stereo, Settings.SoundBufferSize );
#else
	S9xInitSound( Settings.SoundBufferSize );
#endif
	S9xSetSoundMute( TRUE );

	uint32 saved_flags = CPU.Flags;

	//msgBoxLines("Loading ROM...",0);
	pgCopyScreen();

	write_boot_stage("Memory.LoadROM");
	if ( !Memory.LoadROM( rom_filename ) ){
		msgBoxLines(s9xTYL_msg[ERR_LOADING_ROM], 60 * 2);
		return -1;
	} else {
		Memory.LoadSRAM( (char*)S9xGetSaveFilename( ".SRM" ) );

		if (!bypass_rom_settings) {
			if (int ret=load_rom_settings(Memory.ROMCRC32)) {
				if (ret==-3) {
					msgBoxLines(s9xTYL_msg[SETTINGS_NOTCOMPLETE], 60 * 3);
				}
				else {
					msgBoxLines(s9xTYL_msg[SETTINGS_NOTFOUND], 10);
					if (load_rom_settings(0)) {
						if (!os9x_lowbat) save_rom_settings(0,"default");
					}
				}
			}
		} else {
			msgBoxLines(s9xTYL_msg[SETTINGS_FORCING_DEFAULT], 10);
			if (load_rom_settings(0)) {
					if (!os9x_lowbat) save_rom_settings(0,"default");
			}
		}

		//net stuff, called here to have settings loaded and so server can broadcast them
		if (os9x_netplay) {
#ifdef USE_ADHOC
				if (os9x_adhoc_active) { //if adhoc active, close it first
					adhocTerm();
					os9x_adhoc_active=0;
				}
				if (psp_initadhocgame()) { //try to initiate a adhoc game
					msgBoxLines(s9xTYL_msg[ADHOC_INIT_ERR], 60);
					adhocTerm();  //unavailable, no netplay
					os9x_adhoc_active=0;
					os9x_netplay=0;
				} else {
					os9x_adhoc_active=1; //netplay ready
					os9x_padfirstcall=1;
					os9x_applyhacks=0;

					if (os9x_conId==1) { //server
						sceKernelDelayThread(4000000); //wait 4s
						net_send_settings();
					} else {
						net_receive_settings();
					}
				}
#endif
		}

		if ((os9x_applyhacks)&&(os9x_findhacks(Memory.ROMCRC32))) {
			msgBox("Found speedhacks, applying...",30);
		}
	}

	CPU.Flags = saved_flags;
	psp_init_snes9x_controls();

	write_boot_stage("S9xGraphicsInit");
	S9xInitDisplay();
	if ( !S9xGraphicsInit() ){
		msgBoxLines(s9xTYL_msg[ERR_INIT_GFX], 60 * 2);
		return -1;
	}

	if (os9x_apuenabled==2){
		S9xSetSoundMute( false );
	}
#ifdef __DEBUG_SNES_
	os9x_load(DEBUG_SAVE_SLOT);
#endif

	os9x_paused=*os9x_paused_ptr=0;
	resync_var();
	write_boot_stage("InitSoundThread");
	InitSoundThread();
	if (os9x_apuenabled==2)	S9xSetSoundMute( false );
	else S9xSetSoundMute( true );

	in_emu=1;

	s_iFrame = 0;
	s_TotalFrame = 0;
	os9x_updatepadFrame = 0;
	os9x_snespad=0;
	os9x_oldsnespad=0;
	memset(os9x_netsnespad,0,sizeof(os9x_netsnespad));;memset(os9x_netcrc32,0,sizeof(os9x_netcrc32));
	os9x_netsynclost=0;
	os9x_oldframe=0;
	os9x_updatepadcpt=0;

	write_boot_stage("S9xMainLoop");
	setup_Main_Loops();

	return 0;
}

////////////////////////////////////////////////////////////////////////////////////////
//
////////////////////////////////////////////////////////////////////////////////////////
static void close_snes_rom(){
	os9x_paused=*os9x_paused_ptr=1;
	StopSoundThread();
	if (!os9x_lowbat
#ifdef BENCHMARK_BATCH
		&& !g_bench_active
#endif
	) prof_save();
#ifndef ME_SOUND
	scePowerSetClockFrequency(222,222,111);
#endif
	Settings.Paused = TRUE;

	S9xGraphicsDeinit();
	Memory.Deinit();

	S9xCloseSoundDevice();
}

//struct SAPUPACK
//{
//	struct SAPURegisters APURegisters;	// 8bytes
//	struct SIAPU IAPU;					// 20bytes
//	struct SAPU APU;					// 228bytes
//};
#if 0
void me_apu_debug_me_StartSound (){
	me_sound_t *p=(me_sound_t *)((int)(&me_sound_data)|0x40000000);

	sceKernelDcacheWritebackInvalidateAll();
	CallME(me_data, (int)(&me_Dummy),0, -1, 0, 0, 0); // all we want is the ME to inv its dcache

	//p->buffer[0]=(uint8 *)( ((int)SoundBuffer[0])|0x40000000 );
	//p->buffer[1]=(uint8 *)( ((int)SoundBuffer[1])|0x40000000 );
	//p->buffer[2]=(uint8 *)( ((int)SoundBuffer[2])|0x40000000 );
	//p->buffer[3]=(uint8 *)( ((int)SoundBuffer[3])|0x40000000 );
	//if(p->buffer_idx<0 || p->buffer_idx>2)
	//	p->buffer_idx=2;
	//p->sample_count=((stSoundStatus.buffer_size))>>1;
	//p->freqratio=snd_freqratio;
	//p->os9x_apuenabled_ptr=(int*)( ((int)&os9x_apuenabled)|0x40000000);
	//p->os9x_paused_ptr=(int*)( ((int)&os9x_paused)|0x40000000);
	p->exit=0;
	BeginME(me_data, (int)(&me_MixSound), (int)p,-1,0,-1, 0);
}
int me_apu_debug_S9xProcessSound (SceSize ,void *) {
	int i;
	uint8 *apu_ram_save;
	//u32 sample_count=(stSoundStatus.buffer_size)>>1;
	//memset((char*)SoundBuffer[0],0,sample_count*2);
	//memset((char*)SoundBuffer[1],0,sample_count*2);
	//for (i = 0; i < 256; i++) S9xAPUCycles [i] = (int)S9xAPUCycleLengths [i] * (int)(IAPU.OneCycle) *os9x_apu_ratio / 256;
	//me_apu_debug_me_StartSound();
	me_sound_t *p=(me_sound_t *)((int)(&me_sound_data)|0x40000000);
	p->mixsample_flag=0;
	me_apu_debug_me_StartSound();
	do {
		if (!Settings.ThreadSound) break;
		i=p->buffer_idx;
		p->mixsample_flag=1;
		if ((os9x_apuenabled==2)&&(!os9x_paused)) {
			sceAudioOutputPannedBlocking( (stSoundStatus.sound_fd), MAXVOLUME, MAXVOLUME, (char*)((int)SoundBuffer[i]|0x00000000));
			//sprintf(me_debug_str,"mixsample_flag:%d\n",p->mixsample_flag);
		} else {
			sprintf(me_debug_str,"a:%dp:%d\n",os9x_apuenabled,os9x_paused);
			sceKernelDelayThread(200*1000);//200ms wait
		}
	} while (Settings.ThreadSound);
	p->exit=1;
	WaitME(me_data);
  return (0);
}
void me_apu_debug(int flag)
{
	if(flag==0)
	{
//		os9x_paused=*os9x_paused_ptr=1;
		StopSoundThread();
//		Settings.Paused = TRUE;

		msgBoxLines(s9xTYL_msg[APU_DEBUGGING], 10);

//		pgFillAllvram(0);
//		Settings.Paused = false;
		//os9x_paused=0;
//		os9x_paused=*os9x_paused_ptr=0;
		//reinit blitter
//		blit_reinit();
		//invalidate all gfx caches
//		ZeroMemory (IPPU.TileCached [TILE_2BIT], MAX_2BIT_TILES<<1);
//		ZeroMemory (IPPU.TileCached [TILE_4BIT], MAX_4BIT_TILES<<1);
//		ZeroMemory (IPPU.TileCached [TILE_8BIT], MAX_8BIT_TILES<<1);
//		tile_askforreset();
//		resync_var();
//		if (os9x_apuenabled==2)	S9xSetSoundMute( false );
//		else S9xSetSoundMute( true );
			apu_init_after_load|=4;

			//InitSoundThread();

		if (g_sndthread!=-1) {ErrorExit( "Thread Exist" );return;}
		g_sndthread = sceKernelCreateThread( "sound thread", (SceKernelThreadEntry)me_apu_debug_S9xProcessSound, 0x10, 64*1024, PSP_THREAD_ATTR_USER, 0 );
		if ( g_sndthread < 0 ){ErrorExit( "Thread failed" );return;}
//		Settings.SoundPlaybackRate = os9x_sndfreq;
//		snd_freqratio = (u32)(Settings.SoundPlaybackRate)*(1<<16) / 44100;
//		snd_freqerr=0;
//		samples_error=0;
////		current_SoundBuffer=0;
//		S9xSetPlaybackRate( Settings.SoundPlaybackRate  );
		Settings.ThreadSound = true;
		sceKernelStartThread( g_sndthread, 0, 0 );
		sceKernelDelayThread(100*1000);
		while (apu_init_after_load) {
			sceKernelDelayThread(100*1000);
		}

	}
}
#endif

////////////////////////////////////////////////////////////////////////////////////////
//
////////////////////////////////////////////////////////////////////////////////////////
static void open_snes_rom() {
	if (init_snes_rom()) {
		close_snes_rom();
		return;
	}
	os9x_getnewfile=0;
	os9x_notfirstlaunch=1;
	pgFillAllvram(0);pgScreenFrame(2,0);
}

////////////////////////////////////////////////////////////////////////////////////////
//
////////////////////////////////////////////////////////////////////////////////////////
#ifdef BENCHMARK_BATCH
static void format_chips(char *buf, size_t sz) {
	buf[0] = 0;
	auto add = [&](const char *name) {
		if (buf[0]) strncat(buf, "+", sz - strlen(buf) - 1);
		strncat(buf, name, sz - strlen(buf) - 1);
	};
	if (Settings.SuperFX) add("SuperFX");
	if (Settings.SA1) add("SA1");
	if (Settings.SDD1) add("SDD1");
	if (Settings.C4) add("C4");
	if (Settings.DSP) {
		char d[16];
		snprintf(d, sizeof(d), "DSP%d", (int)Settings.DSP);
		add(d);
	}
	if (Settings.SPC7110) add("SPC7110");
	if (Settings.OBC1) add("OBC1");
	if (Settings.SETA) add("SETA");
	if (Settings.SRTC) add("SRTC");
	if (!buf[0]) snprintf(buf, sz, "None");
}

static void csv_escape(const char *src, char *dst, size_t sz) {
	size_t j = 0;
	if (j + 1 < sz) dst[j++] = '"';
	for (size_t i = 0; src[i] && j + 3 < sz; i++) {
		unsigned char c = (unsigned char)src[i];
		if (c < 32 || c > 126) c = ' ';
		if (c == '"') {
			dst[j++] = '"';
			dst[j++] = '"';
		} else {
			dst[j++] = (char)c;
		}
	}
	if (j + 1 < sz) dst[j++] = '"';
	dst[j] = 0;
}

static void run_benchmark_batch() {
	char list_path[300], res_path[300], cur_path[300], done_path[300], base_dir[256];
	snprintf(base_dir, sizeof(base_dir), "%s", LaunchDir);
	snprintf(list_path, sizeof(list_path), "%s/bench_list.txt", base_dir);
	FILE *fl = fopen(list_path, "r");
	if (!fl) return;

	g_bench_active = 1;
	snprintf(res_path, sizeof(res_path), "%s/bench_results.csv", base_dir);
	snprintf(cur_path, sizeof(cur_path), "%s/bench_current.txt", base_dir);
	snprintf(done_path, sizeof(done_path), "%s/bench_done.txt", base_dir);

	int need_header = 1;
	FILE *ftest = fopen(res_path, "r");
	if (ftest) {
		fseek(ftest, 0, SEEK_END);
		if (ftell(ftest) > 0) need_header = 0;
		fclose(ftest);
	}

	FILE *fr = fopen(res_path, "a");
	if (!fr) {
		fclose(fl);
		return;
	}
	if (need_header) {
		fprintf(fr, "filename,status,rom_name,rom_size_kb,mapper,region,chips,frames,drawn,elapsed_ms,fps,drawn_fps,total_ms,cpu_ms,gsu_ms,dma_ms,gu_ms,ge_ms,apu_ms,wait_ms,ovl_ms,slowest_ms,ge_passes,idle_pct,bg_mode\n");
		fflush(fr);
	}

	char line[256];
	while (fgets(line, sizeof(line), fl)) {
		size_t len = strlen(line);
		while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r')) {
			line[--len] = 0;
		}
		if (len == 0) continue;

		FILE *fc = fopen(cur_path, "w");
		if (fc) {
			fprintf(fc, "%s\n", line);
			fclose(fc);
		}

		snprintf(rom_filename, sizeof(rom_filename), "%s/ROMS/%s", base_dir, line);
		char *slash = strrchr(rom_filename, '/');
		snprintf(shortrom_filename, sizeof(shortrom_filename), "%s", slash ? slash + 1 : line);

		bypass_rom_settings = 1;
		os9x_showfps = 1;
		os9x_vsync = 0;
		os9x_speedlimit = 0;
		os9x_fskipvalue = 0;
		os9x_apuenabled = 2;
		os9x_softrendering = 3;
		os9x_cpuclock = 333;

		char esc_file[520];
		csv_escape(line, esc_file, sizeof(esc_file));

		if (init_snes_rom()) {
			fprintf(fr, "%s,LOAD_ERROR,,,,,,,,,,,,,,,,,,,,,,,\n", esc_file);
			fflush(fr);
			close_snes_rom();
			in_emu = 0;
			continue;
		}

		os9x_showfps = 1;
		os9x_vsync = 0;
		os9x_speedlimit = 0;
		os9x_fskipvalue = 0;
		Settings.SkipFrames = 0;
		os9x_apuenabled = 2;
		resync_var();
		S9xSetSoundMute(false);

		// 20 warmup frames
		for (int f = 0; f < 20; f++) {
			(*S9x_Current_Main_Loop)();
		}

		prof_reset();
		s_iFrame = 0;
		s_iFrameReal = 0;
		g_bench_measuring = 1;
		SceKernelTimeval t0, t1;
		sceKernelLibcGettimeofday(&t0, 0);

		unsigned int bench_frames = 0;
		unsigned long long elapsed_us = 0;
		while (bench_frames < 120) {
			(*S9x_Current_Main_Loop)();
			bench_frames++;
			sceKernelLibcGettimeofday(&t1, 0);
			elapsed_us = (unsigned long long)(t1.tv_sec - t0.tv_sec) * 1000000ULL + t1.tv_usec - t0.tv_usec;
			if (bench_frames >= 60 && elapsed_us >= 3000000ULL) break;
		}

		prof_enter(PROF_CPU);
		sceKernelLibcGettimeofday(&t1, 0);
		elapsed_us = (unsigned long long)(t1.tv_sec - t0.tv_sec) * 1000000ULL + t1.tv_usec - t0.tv_usec;
		g_bench_measuring = 0;

		if (elapsed_us == 0) elapsed_us = 1;
		double fps = (double)bench_frames * 1000000.0 / (double)elapsed_us;
		double drawn_fps = (double)s_iFrameReal * 1000000.0 / (double)elapsed_us;
		double total_ms = (double)elapsed_us / (1000.0 * (double)bench_frames);
		double b_ms[PROF_COUNT];
		for (int b = 0; b < PROF_COUNT; b++) {
			b_ms[b] = (double)g_prof_us[b] / (1000.0 * (double)bench_frames);
		}
		double slowest_ms = (double)prof_log_get_slowest_total() / 1000.0;
		double ge_passes = (double)g_prof_gu_calls / (double)bench_frames;
		double idle_pct = (double)g_prof_idle_cycles * 100.0 /
			((double)bench_frames * (double)Timings.H_Max_Master * (double)Timings.V_Max_Master);
		if (idle_pct > 100.0) idle_pct = 100.0;

		char esc_rom[128], chips[128];
		csv_escape(Memory.ROMName, esc_rom, sizeof(esc_rom));
		format_chips(chips, sizeof(chips));

		fprintf(fr,
			"%s,OK,%s,%u,%s,%s,%s,%u,%d,%.2f,%.2f,%.2f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.2f,%.1f,%d\n",
			esc_file,
			esc_rom,
			(unsigned int)(Memory.CalculatedSize / 1024),
			Memory.HiROM ? "HiROM" : "LoROM",
			Settings.PAL ? "PAL" : "NTSC",
			chips,
			bench_frames,
			s_iFrameReal,
			(double)elapsed_us / 1000.0,
			fps,
			drawn_fps,
			total_ms,
			b_ms[PROF_CPU],
			b_ms[PROF_GSU],
			b_ms[PROF_DMA],
			b_ms[PROF_GU],
			b_ms[PROF_GE],
			b_ms[PROF_APU],
			b_ms[PROF_WAIT],
			b_ms[PROF_OVERLAY],
			slowest_ms,
			ge_passes,
			idle_pct,
			(int)PPU.BGMode);
		fflush(fr);

		close_snes_rom();
		in_emu = 0;
	}

	fclose(fr);
	fclose(fl);

	FILE *fd = fopen(done_path, "w");
	if (fd) {
		fprintf(fd, "DONE\n");
		fclose(fd);
	}
	sceKernelExitGame();
}
#endif

static int user_main(SceSize args, void* argp) {
#ifdef GFX_TILE_ME
	ME_GFX->count=0;
#endif
	low_level_init();

	initvar_withdefault();
	load_settings();

#ifdef BENCHMARK_BATCH
	run_benchmark_batch();
#endif

	//OSK
	if (os9x_osk) danzeff_load16(LaunchDir);

	load_background();

	load_icons();

	welcome_message();

	filer_init(s9xTYL_msg[FILER_TITLE], romPath);

	sprintf(os9x_viewfile_path,"%s/FAQS/",LaunchDir);

	//sound stuff for menu
	for (int i=0;i<6;i++) {
		snd_beep1_handle[i]=sceAudioChReserve( -1, ((size_snd_beep2-44)/8)&(~63), 0 );
		//snd_beep2_handle[i]=sceAudioChReserve( -1, ((size_snd_beep2-44)/4)&(~63), 0 );
	}

	if (os9x_autostart) {
		strcpy(rom_filename, romPath);
		strncat(rom_filename, lastRom, 255 - strlen(romPath));
		open_snes_rom();
	}

	while ( g_bLoop ) {

		if (os9x_getnewfile) {
			pgFillAllvram(0);
			pgScreenFrame(2,0);

			if (in_emu==1) {//currently emulating a game => save SRAM before loading new one
				if (!os9x_lowbat) {
					Memory.SaveSRAM( (char*)S9xGetSaveFilename(".SRM") );
					//S9xSaveCheatFile( (char*)S9xGetSaveFilename( ".cht" ) );
				}
				before_pause();
			}

			//initUSBdrivers();

			//1 is snes rom, 2 is spc file
			switch (os9x_getfile()) {
				case 0:
					if (in_emu==1) {
						after_pause();
					}
					os9x_getnewfile=0;
					pgFillAllvram(0);pgScreenFrame(2,0);
					break;
				case 1:
					if (in_emu==1) { //a snes rom was being emulated, close stuff
						close_snes_rom();
						in_emu=0;
					}
					save_settings();
					open_snes_rom();
				break;
				case 2:
					if (in_emu==1) { //a snes rom was being emulated, close stuff
						close_snes_rom();
						in_emu=0;
					}
					pgFillAllvram(0);pgScreenFrame(2,0);

					in_emu=2;
					//play spc, blocking
					msgBoxLines(s9xTYL_msg[BGMUSIC_PLAYING], 0);
					OSPC_Play(rom_filename,0,MAXVOLUME);
					blit_reinit();
					set_cpu_clock();

					//ask for a new file since we finished playing the current one
					os9x_getnewfile=1;
					os9x_notfirstlaunch=0;
					pgFillAllvram(0);pgScreenFrame(2,0);
					in_emu=0;
				break;
			}

#ifndef FW3X
			endUSBdrivers();
#endif
		}

		if ((in_emu==1) && ( !Settings.Paused ))
		{
			//Memory.ApplySpeedHackPatches();
			//S9xMainLoop();
			
			(*S9x_Current_Main_Loop)();
			
			/*static int printed=false;
			extern uint32 g_nCount;
			if(g_nCount>200 && printed==false)
			{
				printed=true;
				debug_dump("PPU2100Dump");
			}*/
		}
#ifdef ME_SOUND
		else if (s9xStandBy == true)
		{
			before_pause();
			KillME(me_data, devkit_version);
			scePowerUnlock(0);
			sceKernelDelayThread(3000000);
		}
#else
		if (g_bSleep){
			while(g_bSleep) pgWaitV();
			pgWaitVn(60*3);//give some times to wake up, 3seconds
			resync_var();
			write_boot_stage("InitSoundThread");
	InitSoundThread();
			if (os9x_apuenabled==2)	S9xSetSoundMute( false );
			else S9xSetSoundMute( true );
			*os9x_paused_ptr=0;
		}
#endif

#ifdef HOME_HOOK
    if( readHomeButton() > 0 )
    {
			os9x_specialaction|=OS9X_MENUACCESS;
			S9xProcessEvents(false);
    }
#endif
	}

	if (!os9x_lowbat) {
		save_settings();
		if (in_emu==1) {
			Memory.SaveSRAM( (char*)S9xGetSaveFilename(".SRM") );
			//S9xSaveCheatFile( (char*)S9xGetSaveFilename( ".cht" ) );
			save_rom_settings(Memory.ROMCRC32,Memory.ROMName);
			close_snes_rom();
			in_emu=0;
		}
	}
#ifdef ME_SOUND
	KillME(me_data, devkit_version);
#endif
	low_level_deinit();

	if (bg_img) image_free(bg_img);
	for (int i=0;i<8;i++) if (icons[i]) {free(icons[i]);icons[i]=NULL;}

	return 0;
}


}
/////////////////////////////////////////////////////////////////////
// カウンタ実態

/*uint32 g_nCount;
clock_t g_ulStart;

void MyCounter_Init(void)
{
	g_nCount = 0;
	g_ulStart = sceKernelLibcClock();
	debug_count=0;
	//for(int i=0;i<100;i++)debug_counts[i]=0;
}
void MyCounter_drawCount()
{
	//if(!os9x_showcounter)
	//	return;
	if(!os9x_showfps)
		return;

	if (g_ulStart != 0xFFFFFFFF) {
		clock_t dwTime = sceKernelLibcClock();
		if (20000000 < dwTime - g_ulStart) {
			g_ulStart = 0xFFFFFFFF;
		}
		else {
			g_nCount++;
		}
	}
	char szBuf[16];
	sprintf(szBuf,"%d",g_nCount);
	pgPrintBG(0,0,0xffff,szBuf);
return;
	//pgPrintBG(0,1,0xffff,debug_str);
	//sprintf(szBuf,"%d",debug_count);
	//pgPrintBG(0,2,0xffff,szBuf);
	////pgPrintBG(0,2,0xffff,debug_str);
	//pgPrintBG(0,3,0xffff,me_debug_str);


	//sprintf(szBuf,"%d:%d:%d",debug_counts[0],debug_counts[1],debug_counts[2]);
	//pgPrintBG(0,4,0xffff,szBuf);
	//sprintf(szBuf,"%d:%d:%d",debug_counts[3],debug_counts[4],debug_counts[5]);
	//pgPrintBG(0,5,0xffff,szBuf);
	//sprintf(szBuf,"%d:%d:%d",debug_counts[6],debug_counts[7],debug_counts[8]);
	//pgPrintBG(0,6,0xffff,szBuf);
	//sprintf(szBuf,"%d:%d:%d",debug_counts[9],debug_counts[10],debug_counts[11]);
	//pgPrintBG(0,7,0xffff,szBuf);
	//sprintf(szBuf,"%d:%d:%d",debug_counts[12],debug_counts[13],debug_counts[14]);
	//pgPrintBG(0,8,0xffff,szBuf);
	//sprintf(szBuf,"%d:%d:%d",debug_counts[15],debug_counts[16],debug_counts[17]);
	//pgPrintBG(0,9,0xffff,szBuf);
	//sprintf(szBuf,"%d:%d:%d",debug_counts[18],debug_counts[19],debug_counts[20]);
	//pgPrintBG(0,10,0xffff,szBuf);
	//sprintf(szBuf,"%d:%d:%d",debug_counts[21],debug_counts[22],debug_counts[23]);
	//pgPrintBG(0,11,0xffff,szBuf);
	//sprintf(szBuf,"%d:%d:%d",debug_counts[24],debug_counts[25],debug_counts[26]);
	//pgPrintBG(0,12,0xffff,szBuf);
	//sprintf(szBuf,"%d:%d:%d",debug_counts[30],debug_counts[31],debug_counts[32]);//IPPU.ClipFixMaxCount;
	//pgPrintBG(0,14,0x8fff,szBuf);
	//sprintf(szBuf,"BG:%d",PPU.BGMode);
	//pgPrintBG(0,15,0xffff,szBuf);
	//sprintf(szBuf,"SC%d:MC%d",debug_counts[SUBSCREEN_COLOUR_WINDOW],debug_counts[MAINSCREEN_COLOUR_WINDOW]);//subscreen colour window handling
	//pgPrintBG(0,16,0xffff,szBuf);

	//sprintf(szBuf,"FIX:%d,%d,%d,%d,%d",debug_counts[FIXCOLORCOUNT_ON_NO_COLOUR_WINDOW],debug_counts[FIXCOLORCOUNT_ON_COLOUR_WINDOW],
	//	debug_counts[44],debug_counts[45],debug_counts[46]);
	//pgPrintBG(0,18,0xffff,szBuf);
	//sprintf(szBuf,"COL:%d,%d,%d",debug_counts[MAINCOLORCOUNT_NO_CLIP],debug_counts[MAINCOLORCOUNT_CLIP],debug_counts[PALETTE_CAHNGE_COUNT]);
	//pgPrintBG(0,19,0xffff,szBuf);
	//sprintf(szBuf,"TRANS:%d,%d",debug_counts[TRANCE_COUNT],debug_counts[NO_TRANCE_COUNT]);
	//pgPrintBG(0,20,0xffff,szBuf);

	//sprintf(szBuf,"STRC:%d,%d",Settings.SRTC,Memory.HiROM);
	//pgPrintBG(0,18,0xffff,szBuf);

	//
	//
	for(int i=0;i<100;i++)debug_counts[i]=0;
	//
	//sprintf(szBuf,"%d",APURegistersUncached.PC);
	//pgPrintBG(0,4,0xffff,szBuf);
	//sprintf(szBuf,"M%d",apu_glob_cycles_Main>>5);
	//pgPrintBG(0,5,0xffff,szBuf);
	//sprintf(szBuf,"A%d",apu_event1_cpt1>>5);
	//pgPrintBG(0,6,0xffff,szBuf);

}*/

time_t GetCurrentTime()
{
	time_t cur_time;
	sceKernelLibcTime(&cur_time);
	cur_time += os9x_timezone * 60 + os9x_daylsavings * 3600;
	return cur_time;
}
