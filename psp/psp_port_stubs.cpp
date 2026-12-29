#include "snes9x.h"
#include "memmap.h"
#include "controls.h"
#include "conffile.h"
#include "movie.h"
#include "crosshairs.h"
#include "fxemu.h"

extern char SaveDir[];
extern char LaunchDir[];

// Movie stubs (not used on PSP)
void S9xMovieUpdate (bool addFrame) { (void)addFrame; }
void S9xMovieUpdateOnReset (void) {}
void S9xMovieStop (bool8 suppress_message) { (void)suppress_message; }
bool8 S9xMovieActive (void) { return FALSE; }
bool8 S9xMoviePlaying (void) { return FALSE; }
uint32 S9xMovieGetFrameCounter (void) { return 0; }

// Controls / port stubs (PSP pad input is handled via psp/psp.cpp)
bool S9xPollButton (uint32 id, bool *pressed) { (void)id; if (pressed) *pressed = false; return false; }
bool S9xPollAxis (uint32 id, int16 *value) { (void)id; if (value) *value = 0; return false; }
bool S9xPollPointer (uint32 id, int16 *x, int16 *y) { (void)id; if (x) *x = 0; if (y) *y = 0; return false; }
void S9xHandlePortCommand (s9xcommand_t cmd, int16 data1, int16 data2) { (void)cmd; (void)data1; (void)data2; }
void S9xParsePortConfig (ConfigFile &conf, int pass) { (void)conf; (void)pass; }

// CLI / UI stubs
void S9xParseArg (char **argv, int &index, int argc) { (void)argv; (void)index; (void)argc; }
void S9xExtraUsage (void) {}
void S9xSetInfoString (const char *string) { (void)string; }
const char * S9xStringInput (const char *message) { (void)message; return NULL; }
void S9xToggleSoundChannel (int channel) { (void)channel; }
void S9xDrawCrosshair (const char *crosshair, uint8 fgcolor, uint8 bgcolor, int16 x, int16 y)
{
    (void)crosshair; (void)fgcolor; (void)bgcolor; (void)x; (void)y;
}

std::string S9xGetDirectory (enum s9x_getdirtype dirtype)
{
    if (dirtype == SRAM_DIR || dirtype == SNAPSHOT_DIR || dirtype == CHEAT_DIR)
        return std::string(SaveDir);
    return std::string(LaunchDir);
}

Stream * S9xMSU1OpenFile (const char *msu1_ext, bool skip_error)
{
    (void)msu1_ext; (void)skip_error;
    return NULL;
}

void S9xInitSuperFX (void)
{
    memset(&SuperFX, 0, sizeof(SuperFX));
    SuperFX.pvRegisters = Memory.FillRAM + 0x3000;
    SuperFX.nRamBanks = 2;
    SuperFX.pvRam = Memory.SRAM;
    SuperFX.nRomBanks = (2 * 1024 * 1024) / (32 * 1024);
    SuperFX.pvRom = (uint8 *)Memory.ROM;
}

void S9xResetSuperFX (void)
{
    SuperFX.vFlags = 0;
    FxReset(&SuperFX);
}

extern "C" {
void S9xExit_C (void) { S9xExit(); }
void S9xReset_C (void) { S9xReset(); }
}
