/* Temporary Phase 2 bridge between upstream 1.63 core and legacy TYL APU/soundux.
 * Will be replaced in Phase 4 (bapu / ME_SOUND integration). */
#include "apu.h"

bool8 S9xLegacyInitAPU (void);
void  S9xLegacyDeinitAPU (void);
void  S9xLegacyResetAPU (void);
uint8 S9xLegacyAPUReadPort (int port);
void  S9xLegacyAPUWritePort (int port, uint8 byte);
void  S9xLegacyAPUExecute (void);
void  S9xLegacyAPUEndScanline (void);
bool8 S9xLegacyInitSound (int buffer_ms);
void  S9xLegacySetSoundControl (uint8 byte);
void  S9xLegacySetSoundMute (bool8 mute);
void  S9xLegacyMixSamples (uint8 *buffer, int sample_count);

bool8 S9xInitAPU (void) { return S9xLegacyInitAPU (); }
void  S9xDeinitAPU (void) { S9xLegacyDeinitAPU (); }
void  S9xResetAPU (void) { S9xLegacyResetAPU (); }
void  S9xSoftResetAPU (void) { S9xLegacyResetAPU (); }
uint8 S9xAPUReadPort (int port) { return S9xLegacyAPUReadPort (port); }
void  S9xAPUWritePort (int port, uint8 byte) { S9xLegacyAPUWritePort (port, byte); }
void  S9xAPUExecute (void) { S9xLegacyAPUExecute (); }
void  S9xAPUEndScanline (void) { S9xLegacyAPUEndScanline (); }
void  S9xAPUSetReferenceTime (int32) {}
void  S9xAPUTimingSetSpeedup (int) {}
void  S9xAPULoadState (uint8 *) {}
void  S9xAPULoadBlarggState (uint8 *) {}
void  S9xAPUSaveState (uint8 *) {}
void  S9xDumpSPCSnapshot (void) {}
bool8 S9xInitSound (int buffer_ms) { return S9xLegacyInitSound (buffer_ms); }
bool8 S9xSyncSound (void) { return TRUE; }
int   S9xGetSampleCount (void) { return 0; }
void  S9xSetSoundControl (uint8 byte) { S9xLegacySetSoundControl (byte); }
void  S9xLandSamples (void) {}
void  S9xClearSamples (void) {}
bool8 S9xMixSamples (uint8 *buffer, int sample_count) { S9xLegacyMixSamples (buffer, sample_count); return TRUE; }
void  S9xSetSamplesAvailableCallback (apu_callback, void *) {}
void  S9xUpdateDynamicRate (int, int) {}
