#include "../snes9x.h"
#include "../apu.h"
#include "../spc700.h"
#include "../soundux.h"

extern int os9x_apu_ratio;
extern int os9x_showfps;
extern uint32 g_prof_apu_us;
extern "C" unsigned int sceKernelGetSystemTimeLow(void);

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
#ifdef SPC700_SHUTDOWN
    (IAPU_APUExecuting) = Settings.APUEnabled;
    (IAPU.WaitCounter)++;
#endif
    if (Settings.APUEnabled)
    {
        uint32 t0 = os9x_showfps ? sceKernelGetSystemTimeLow() : 0;
        APU_EXECUTE2 ();
        if (os9x_showfps) g_prof_apu_us += sceKernelGetSystemTimeLow() - t0;
        return ((Uncache_APU_OutPorts) [port & 3]);
    }
    return (0);
}

void S9xLegacyAPUWritePort (int port, uint8 byte)
{
    int apu_ram_write_pos;
    uint32 t0 = os9x_showfps ? sceKernelGetSystemTimeLow() : 0;
    APU_EXECUTE2 ();
    if (os9x_showfps) g_prof_apu_us += sceKernelGetSystemTimeLow() - t0;
#ifdef ME_SOUND
    apu_ram_write_pos = apu_ram_write_cpt2_main++;
    apu_ram_write_log[(apu_ram_write_pos) & 0xFFFF] = ((port & 3) << 8) | byte;
    (apu_ram_write_cpt2) = apu_ram_write_cpt2_main;
#else
    apu_ram_write_pos = apu_ram_write_cpt2;
    apu_ram_write_log[(apu_ram_write_pos) & 0xFFFF] = ((port & 3) << 8) | byte;
    (apu_ram_write_cpt2) = apu_ram_write_pos + 1;
#endif
#ifdef SPC700_SHUTDOWN
    (IAPU_APUExecuting) = Settings.APUEnabled;
    (IAPU.WaitCounter)++;
#endif
}

void S9xLegacyAPUExecute (void)
{
    APU_EXECUTE2 ();
}

void S9xLegacyAPUEndScanline (void)
{
#ifdef ME_SOUND
    cpu_glob_cycles += Timings.H_Max;
    {
        uint32 EventVal = (os9x_apu_ratio != 256) ? (cpu_glob_cycles * os9x_apu_ratio / 256) : cpu_glob_cycles;
        if (CPU.V_Counter & 1)
            EventVal |= 0x80000000;
        int pos = apu_event1_cpt2_main++;
        apu_event1[pos & APU_EVENT_MASK] = EventVal;
        apu_event1_cpt2 = apu_event1_cpt2_main;
    }
    apu_glob_cycles_Main = cpu_glob_cycles;
    if (cpu_glob_cycles >= 0x00700000)
    {
        APU_EXECUTE2 ();
    }
    else
    {
        FLUSH_APU ();
    }
#else
    APU_EXECUTE2 ();
#endif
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
