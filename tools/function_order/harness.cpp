// Replaces psp.cpp in the simulator: runs a game with random input and marks the
// frames to measure. Prints hashes of the machine state and the drawn picture, to
// compare builds.
//
// arguments: game, number of frames, seed of the input (0: none), first frame to
// measure

#include <string>
#include "snes9x.h"
#include "memmap.h"
#include "apu/apu.h"
#include "gfx.h"
#include "display.h"
#include "controls.h"
#include "conffile.h"
#include "movie.h"
#include "snapshot.h"
#include "ppu.h"
#include "cpuexec.h"
#include "65c816.h"

// The port prints to the screen
#undef printf

extern "C"
{
	void guDrawFrame (uint16 *, int, int, int, int, int);
	void blit_init (void);
	void sim_mark (int);
}

enum { MARK_RESET = 1, MARK_FRAME_START = 3, MARK_FRAME_END = 4 };

// Video memory, laid out as in psp.cpp
#define VIDEO_RAM		0x44000000
#define SCREENS			(512 * 272 * 2 * 2)
#define SNES_SCREEN		(VIDEO_RAM + SCREENS + 256 * 240 * 2 + 2 * 256 * 256 * 2)
#define TILE_TEXTURES	(VIDEO_RAM + SCREENS + 256 * 240 * 2 + 3 * 256 * 256 * 2 + 256 * 2 * 3)
#define TEXTURE_SIZE	(512 * 512)

extern uint8	*tile_texture[3];

// What the core needs from the port
void S9xMessage (int type, int, const char *text) { if (type <= 1) printf("%s\n", text); }
void S9xExit (void) { exit(3); }
void S9xExtraUsage (void) {}
void S9xParseArg (char **, int &, int) {}
void S9xParsePortConfig (ConfigFile &, int) {}
std::string S9xGetDirectory (enum s9x_getdirtype) { return "."; }
std::string S9xGetFilenameInc (std::string, enum s9x_getdirtype) { return ""; }
const char *S9xStringInput (const char *) { return NULL; }
bool8 S9xOpenSnapshotFile (const char *, bool8, STREAM *) { return FALSE; }
void S9xCloseSnapshotFile (STREAM) {}
void S9xAutoSaveSRAM (void) {}
bool8 S9xDoScreenshot (int, int) { return FALSE; }
bool8 S9xOpenSoundDevice (void) { return TRUE; }
void S9xToggleSoundChannel (int) {}
bool S9xPollButton (uint32, bool *) { return false; }
bool S9xPollAxis (uint32, int16 *) { return false; }
bool S9xPollPointer (uint32, int16 *, int16 *) { return false; }
void S9xHandlePortCommand (s9xcommand_t, int16, int16) {}
bool8 S9xInitUpdate (void) { return TRUE; }
bool8 S9xContinueUpdate (int, int) { return TRUE; }
bool8 S9xDeinitUpdate (int, int) { guDrawFrame((uint16 *) SNES_SCREEN, 256, 224, 256, 480, 272); return TRUE; }
void S9xUpdateFrameCounter (int) {}
void S9xSyncSpeed (void) { IPPU.RenderThisFrame = TRUE; S9xClearSamples(); }

bool8 S9xMovieActive (void) { return FALSE; }
bool8 S9xMoviePlaying (void) { return FALSE; }
bool8 S9xMovieReadOnly (void) { return FALSE; }
void S9xMovieStop (bool8) {}
void S9xMovieUpdate (bool) {}
void S9xMovieUpdateOnReset (void) {}
void S9xMovieFreeze (uint8 **, uint32 *) {}
int S9xMovieUnfreeze (uint8 *, uint32) { return 0; }
uint32 S9xMovieGetFrameCounter (void) { return 0; }

int	os9x_easy = 0, os9x_fastsprite = 0, os9x_softrendering = 3;

extern "C"
{
	unsigned int	list[262144 * 4] __attribute__((aligned(64)));
	unsigned int	g_prof_us[8], g_prof_last, g_prof_gu_calls, g_prof_idle_cycles;
	int				g_prof_cur, os9x_showfps, swap_buf, os9x_vsync = 0, os9x_smoothing = 1, os9x_snesheight = 224;
	int				os9x_screenHeight, os9x_screenLeft, os9x_screenTop, os9x_screenWidth;

	void psp_log_boot_stage (const char *) {}
	unsigned int sceKernelGetSystemTimeLow (void) { return 0; }

	int pthread_once (pthread_once_t *once, void (*function) (void))
	{
		int	*state = (int *) once;
		if (!state[1])
		{
			state[1] = 1;
			function();
		}
		return 0;
	}
}

static uint64_t	hash = 14695981039346656037ull;

static void addToHash (const void *data, size_t size)
{
	const uint8	*bytes = (const uint8 *) data;
	for (size_t i = 0; i < size; i++)
	{
		hash ^= bytes[i];
		hash *= 1099511628211ull;
	}
}

static void printHash (int frame)
{
	addToHash(Memory.RAM, 0x20000);
	addToHash(Memory.VRAM, 0x10000);
	addToHash(Memory.SRAM, 0x20000);
	addToHash(Memory.FillRAM, 0x8000);
	addToHash(PPU.CGDATA, 512);
	addToHash(&Registers, sizeof(Registers));
	addToHash(&CPU.Cycles, 4);
	addToHash(&CPU.V_Counter, 4);
	addToHash(tile_texture[0], 3 * TEXTURE_SIZE);
	printf("%d %08lx%08lx PC %06x\n", frame, (unsigned long) (hash >> 32), (unsigned long) hash, (unsigned) Registers.PBPC);
}

static void initSettings (void)
{
	memset(&Settings, 0, sizeof(Settings));
	Settings.FrameTimePAL = 20000;
	Settings.FrameTimeNTSC = 16667;
	Settings.SoundPlaybackRate = 32040;
	Settings.SoundInputRate = 32040;
	Settings.Stereo = TRUE;
	Settings.SixteenBitSound = TRUE;
	Settings.InterpolationMethod = 2;
	Settings.Transparency = TRUE;
	Settings.HDMATimingHack = 100;
	Settings.BlockInvalidVRAMAccessMaster = TRUE;
	Settings.SuperFXClockMultiplier = 100;
	Settings.OneClockCycle = 6;
	Settings.OneSlowClockCycle = 8;
	Settings.TwoClockCycles = 12;
	Settings.MaxSpriteTilesPerLine = 34;
}

static void initGraphics (void)
{
	GFX.Screen = (uint16 *) calloc(1, 1024 * 2 * 512);
	GPUPack.GFX.Pitch = 512;
	S9xGraphicsInit();
	for (int i = 0; i < 3; i++)
		tile_texture[i] = (uint8 *) (TILE_TEXTURES + i * TEXTURE_SIZE);
	blit_init();
}

static const char	*buttons[] = { "B", "Y", "Select", "Start", "Up", "Down", "Left", "Right", "A", "X", "L", "R" };
#define BUTTON_COUNT	12
#define BUTTON_B		0
#define BUTTON_START	3

static void initInput (void)
{
	S9xSetController(0, CTL_JOYPAD, 0, 0, 0, 0);
	S9xUnmapAllControls();
	for (int i = 0; i < BUTTON_COUNT; i++)
		S9xMapButton(i, S9xGetCommandT((std::string("Joypad1 ") + buttons[i]).c_str()), false);
}

// Presses Start for 20 of every 160 frames, random buttons in the others. Without
// a seed, it presses nothing, so that intros and demos run. With a negative one,
// it only presses Start once, at that frame, which shows title screens. INPUT_MENUS
// presses Start and B in turns, which starts a round in the PGA Tour games.
#define INPUT_MENUS	1000

static void updateInput (int frame, int seed, unsigned int &random)
{
	if (seed < 0)
	{
		S9xReportButton(BUTTON_START, frame >= -seed && frame < 10 - seed);
		return;
	}
	if (seed == INPUT_MENUS)
	{
		bool	press = frame > 100 && frame % 50 < 6;

		S9xReportButton(BUTTON_START, press && !(frame / 50 % 2));
		S9xReportButton(BUTTON_B, press && frame / 50 % 2);
		return;
	}
	if (!seed || frame % 20)
		return;
	random = random * 1103515245 + 12345;
	for (int i = 0; i < BUTTON_COUNT; i++)
		S9xReportButton(i, frame % 160 < 20 ? i == BUTTON_START : (random >> (i + 8) & 3) == 0);
}

int main (int argc, char **argv)
{
	if (argc < 5)
		return 1;

	int				frames = atoi(argv[2]), seed = atoi(argv[3]), first = atoi(argv[4]);
	unsigned int	random = seed * 7919 + 13;

	initSettings();
	Memory.Init();
	S9xInitAPU();
	S9xInitSound(0);
	initGraphics();
	initInput();
	if (!Memory.LoadROM(argv[1]))
	{
		puts("The game can't be loaded");
		return 2;
	}

	for (int frame = 0; frame < frames; frame++)
	{
		updateInput(frame, seed, random);

		if (frame == first)
			sim_mark(MARK_RESET);
		if (frame >= first)
			sim_mark(MARK_FRAME_START);
		S9xMainLoop();
		if (frame >= first)
			sim_mark(MARK_FRAME_END);

		if (frame % ((frames + 9) / 10) == 0 || frame == frames - 1)
			printHash(frame + 1);
		if (Settings.StopEmulation)
		{
			printf("The game stopped at frame %d\n", frame);
			return 4;
		}
	}
	fflush(stdout);
	return 0;
}
