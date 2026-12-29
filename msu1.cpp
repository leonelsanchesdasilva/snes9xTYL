/* Temporary Phase 2 MSU-1 stub; full upstream msu1.cpp will be enabled in Phase 3/4. */
#include "snes9x.h"
#include "msu1.h"

void S9xResetMSU (void) {}
void S9xMSU1Init (void) {}
void S9xMSU1Deinit (void) {}
void S9xMSU1GenerateSamples (int32, int16 *) {}
void S9xMSU1PostLoadState (void) {}
uint8 S9xMSU1ReadPort (uint8) { return 0; }
void S9xMSU1WritePort (uint8, uint8) {}
bool S9xMSU1ROMExists (void) { return false; }
