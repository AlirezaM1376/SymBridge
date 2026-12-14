#include <f32file.h>
#include <gdi.h>
#include "hostcaps.h"
#include "palette256_old.h"

THostCaps gCaps = { EFalse, ETrue, EFalse, -1 };

static TBool MarkerPresent()
    {
    RFs fs;
    if (fs.Connect() != KErrNone)
        {
        return EFalse;
        }
    TEntry e;
    const TBool found = (fs.Entry(_L("Z:\\system\\install\\Series60v5.2.sis"), e) == KErrNone);
    fs.Close();
    return found;
    }

static TBool OsPaletteIsOld()
    {
    for (TInt i = 0; i < 256; ++i)
        {
        const TRgb c = TRgb::Color256(i);
        const TUint32 v = ((TUint32)c.Red() << 16) | ((TUint32)c.Green() << 8) | (TUint32)c.Blue();
        if (v != KOldPalette256[i])
            {
            return EFalse;
            }
        }
    return ETrue;
    }

void HostCaps_Init(THostLog* aLog, TInt aOverride)
    {
    gCaps.iOverride = aOverride;
    const TBool marker = MarkerPresent();
    gCaps.iSymbian3Plus = (aOverride < 0) ? marker : (aOverride != 0);
    gCaps.iOsPaletteIsOld = OsPaletteIsOld();
    // Auto: map whenever the OS palette differs (which is what the marker predicts for S^3+). Forced on: always map,
    // so you can prove on an S60v3 phone that the table gives the same picture. Forced off: never map.
    gCaps.iUseOldPalette = (aOverride == 1) ? ETrue : (aOverride == 0) ? EFalse : !gCaps.iOsPaletteIsOld;
    if (aLog)
        {
        aLog->Logf(_L8("caps: marker=%d Symbian3Plus=%d osPaletteOld=%d useOldPalette=%d override=%d"),
                   marker, gCaps.iSymbian3Plus, gCaps.iOsPaletteIsOld, gCaps.iUseOldPalette, aOverride);
        if (aOverride < 0 && marker != !gCaps.iOsPaletteIsOld)
            {
            aLog->Logf(_L8("caps: NOTE marker and palette probe disagree (palette probe wins for the palette fix)"));
            }
        }
    }
