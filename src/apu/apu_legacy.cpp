#include "../snes9x.h"
#include "../apu.h"
#include "../spc700.h"
#include "../soundux.h"

bool8 S9xLegacyInitAPU (void)
{
    return S9xInitAPU ();
}

void S9xLegacyDeinitAPU (void)
{
    S9xDeinitAPU ();
}

void S9xLegacyResetAPU (void)
{
    S9xResetAPU ();
}

uint8 S9xLegacyAPUReadPort (int port)
{
    return IAPU.RAM[0xf4 + (port & 3)];
}

void S9xLegacyAPUWritePort (int port, uint8 byte)
{
    APUPack.APU.OutPorts[port & 3] = byte;
}

void S9xLegacyAPUExecute (void)
{
    APU_EXECUTE2 ();
}

bool8 S9xLegacyInitSound (int buffer_ms)
{
    return S9xInitSound (Settings.SoundPlaybackRate, Settings.Stereo, buffer_ms);
}

void S9xLegacySetSoundControl (uint8 byte)
{
    S9xSetAPUControl (byte);
}

void S9xLegacySetSoundMute (bool8 mute)
{
    S9xSetSoundMute (mute);
}

void S9xLegacyMixSamples (uint8 *buffer, int sample_count)
{
    S9xMixSamples (buffer, sample_count);
}
