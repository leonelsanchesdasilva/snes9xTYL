#include "snes9x.h"
#include "memmap.h"
#include "controls.h"
#include "conffile.h"
#include "movie.h"
#include "crosshairs.h"
#include "fxemu.h"
#include "fscompat.h"
#include "cheats.h"
#include <cstdio>
#include <cstring>

extern char SaveDir[];
extern char LaunchDir[];

// Movie stubs (not used on PSP)
void S9xMovieUpdate (bool addFrame) { (void)addFrame; }
void S9xMovieUpdateOnReset (void) {}
void S9xMovieStop (bool8 suppress_message) { (void)suppress_message; }
bool8 S9xMovieActive (void) { return FALSE; }
bool8 S9xMoviePlaying (void) { return FALSE; }
uint32 S9xMovieGetFrameCounter (void) { return 0; }
void S9xMovieFreeze (uint8 **buf, uint32 *size) { (void)buf; if (size) *size = 0; }
int S9xMovieUnfreeze (uint8 *buf, uint32 size) { (void)buf; (void)size; return 0; }
bool8 S9xMovieReadOnly (void) { return FALSE; }
void S9xUpdateFrameCounter (int offset) { (void)offset; }

// Controls / port stubs (PSP pad input is handled via psp/psp.cpp)
bool S9xPollButton (uint32 id, bool *pressed) { (void)id; if (pressed) *pressed = false; return false; }
bool S9xPollAxis (uint32 id, int16 *value) { (void)id; if (value) *value = 0; return false; }
bool S9xPollPointer (uint32 id, int16 *x, int16 *y) { (void)id; if (x) *x = 0; if (y) *y = 0; return false; }
void S9xHandlePortCommand (s9xcommand_t cmd, int16 data1, int16 data2) { (void)cmd; (void)data1; (void)data2; }
void S9xParsePortConfig (ConfigFile &conf, int pass) { (void)conf; (void)pass; }

// CLI / UI stubs
void S9xParseArg (char **argv, int &index, int argc) { (void)argv; (void)index; (void)argc; }
void S9xExtraUsage (void) {}
const char * S9xStringInput (const char *message) { (void)message; return NULL; }
void S9xToggleSoundChannel (int channel) { (void)channel; }

std::string S9xGetDirectory (enum s9x_getdirtype dirtype)
{
    if (dirtype == SRAM_DIR || dirtype == SNAPSHOT_DIR || dirtype == CHEAT_DIR)
        return std::string(SaveDir);
    return std::string(LaunchDir);
}

std::string S9xGetFilenameInc (std::string ext, enum s9x_getdirtype dirtype)
{
    return S9xGetDirectory(dirtype) + "/snes9x" + ext;
}

extern "C" {
void S9xExit_C (void) { S9xExit(); }
void S9xReset_C (void) { S9xReset(); }

int psp_cheat_count(void)
{
    return (int)Cheat.group.size();
}

void psp_cheat_get(int idx, char *name, int name_len, unsigned int *addr, unsigned char *byte, unsigned char *enabled)
{
    if (idx < 0 || idx >= (int)Cheat.group.size())
    {
        if (name && name_len > 0) name[0] = 0;
        if (addr) *addr = 0;
        if (byte) *byte = 0;
        if (enabled) *enabled = 0;
        return;
    }
    const SCheatGroup &g = Cheat.group[idx];
    if (name && name_len > 0)
    {
        std::strncpy(name, g.name.c_str(), name_len - 1);
        name[name_len - 1] = 0;
    }
    if (addr) *addr = g.cheat.empty() ? 0 : g.cheat[0].address;
    if (byte) *byte = g.cheat.empty() ? 0 : g.cheat[0].byte;
    if (enabled) *enabled = g.enabled ? 1 : 0;
}

int psp_cheat_add(const char *name, const char *code)
{
    S9xCheatsEnable();
    int idx = S9xAddCheatGroup(name ? name : "cht", code ? code : "");
    if (idx >= 0)
    {
        S9xEnableCheatGroup((uint32_t)idx);
        return 0;
    }
    return -1;
}

void psp_cheat_enable(int idx)
{
    S9xCheatsEnable();
    if (idx >= 0 && idx < (int)Cheat.group.size())
        S9xEnableCheatGroup((uint32_t)idx);
}

void psp_cheat_disable(int idx)
{
    if (idx >= 0 && idx < (int)Cheat.group.size())
        S9xDisableCheatGroup((uint32_t)idx);
}

void psp_cheat_delete(int idx)
{
    if (idx >= 0 && idx < (int)Cheat.group.size())
        S9xDeleteCheatGroup((uint32_t)idx);
}

void psp_cheat_delete_all(void)
{
    S9xDeleteCheats();
}

void psp_set_ignore_patch_checksum(int on)
{
    Settings.IgnorePatchChecksum = on ? TRUE : FALSE;
}
}
