// Platform capabilities, decided once at start-up. Every platform-specific fix reads its flag from gCaps.
#ifndef HOSTCAPS_H
#define HOSTCAPS_H
#include <e32std.h>
#include "hostlog.h"

struct THostCaps
    {
    TBool iSymbian3Plus;     // Z:\system\install\Series60v5.2.sis exists: Symbian^3, Anna or Belle
    TBool iOsPaletteIsOld;   // the OS's EColor256 palette already equals the one old games were drawn for
    TBool iUseOldPalette;    // convert 8-bit bitmaps with KOldPalette256 instead of the OS palette
    TInt  iOverride;         // profile belle_fixes: -1 auto, 0 off, 1 force on
    };

extern THostCaps gCaps;

// aOverride: -1 = decide automatically, 0 = behave like a pre-S^3 phone, 1 = behave like Symbian^3+.
void HostCaps_Init(THostLog* aLog, TInt aOverride);

#endif
