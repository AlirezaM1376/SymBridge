#include "crashwatch.h"
#include <f32file.h>

struct TWatchArg
    {
    TThreadId iMain;
    TFileName iPath;
    };
static TWatchArg gWatchArg;

TInt gLogLevel = 1;
struct TCrumb
    {
    TUint32 iTick, iTag, iA, iB, iLr;
    };
static TCrumb gCrumbs[128];
static volatile TUint32 gCrumbNext = 0;

static TCrumb gLastByTag[32];

void CrashCrumb(TUint32 aTag, TUint32 aA, TUint32 aB, TUint32 aLr)
    {
	TCrumb& last = gLastByTag[aTag & 31]; // tags must stay below 32.
    if (last.iTag == aTag && last.iA == aA && last.iB == aB && last.iLr == aLr)
        {
        return;                                     // same call again (the sound mixer repeats one every 50 ms): don't flood the ring
        }
    last.iTag = aTag;
    last.iA = aA;
    last.iB = aB;
    last.iLr = aLr;
    TCrumb& c = gCrumbs[(gCrumbNext++) & 127];  
	c.iTick = (gLogLevel >= 2) ? User::NTickCount() : 0;
    c.iTag  = aTag | ((gLogLevel >= 2) ? ((TUint32)RThread().Id() << 8) : 0); // low byte tag, rest = thread id
    c.iA = aA;
    c.iB = aB;
    c.iLr = aLr;
    }

static void AppendLine(RFs& aFs, const TDesC& aPath, const TDesC8& aLine)
    {
    RFile f;
    TInt err = f.Open(aFs, aPath, EFileWrite | EFileShareAny);
    if (err != KErrNone)
        {
        // the log may be opened exclusively: write to a side file instead
        TFileName alt(aPath);
        alt.Append(_L(".crash"));
        err = f.Replace(aFs, alt, EFileWrite | EFileShareAny);
        }
    if (err == KErrNone)
        {
        TInt pos = 0;
        f.Seek(ESeekEnd, pos);
        f.Write(aLine);
        f.Flush();
        f.Close();
        }
    }

static TUint32 gPcRing[256][3];                     // pc, lr, sp of the UI thread
// static TUint32 gPcNext = 0; // for del
static volatile TUint32 gPcNext = 0;
static TInt gPcErr = 0;
static TUint32 gLastRegs[24];
static TUint32 gLastStack[128];                     // 512 bytes at the UI thread's sp

static TInt SampleFn(TAny*)
    {
    RThread main;
    if (main.Open(gWatchArg.iMain) != KErrNone)
        {
        return KErrNotFound;
        }
    for (;;)
        {
		main.Suspend();
        TUint32 r[24];
        Mem::FillZ(r, sizeof(r));
        TPtr8 p((TUint8*)r, 0, sizeof(r));
        main.Context(p);
        main.Resume();                              // never leave the UI thread suspended
        if (main.ExitType() != EExitPending)
            {
            return KErrDied;
            }
        if (p.Length() == 0)
            {
            gPcErr = 1;
            return KErrNotSupported;
            }
        if (r[13] > 0x10000)
            {
            Mem::Copy(gLastRegs, r, sizeof(r));
            Mem::Copy(gLastStack, (const TAny*)r[13], sizeof(gLastStack));
            }
        const TUint32 i = gPcNext++ & 255;
		
        gPcRing[i][0] = r[15];
        gPcRing[i][1] = r[14];
        gPcRing[i][2] = r[13];
        User::AfterHighRes(TTimeIntervalMicroSeconds32(1000));
        }
    }

void StartPcSampler()
    {
    RThread s;
    if (s.Create(_L("PcSample"), SampleFn, 0x4000, NULL, NULL) == KErrNone)
        {
        s.Resume();
        s.Close();
        }
    }
	
static TInt WatchFn(TAny*)
    {
    RThread main;
    if (main.Open(gWatchArg.iMain) != KErrNone)
        {
        return KErrNotFound;
        }
    TRequestStatus st;
    main.Logon(st);
    User::WaitForRequest(st);               // returns when the UI thread has died
    RFs fs;
    if (fs.Connect() != KErrNone)
        {
        return KErrGeneral;
        }
    TExitCategoryName cat = main.ExitCategory();
    TBuf8<32> cat8;
    cat8.Copy(cat);
    gHostExitKind.Copy(_L8("panic"));
    TBuf8<256> line;
    line.Format(_L8("CRASHWATCH: UI thread exit type=%d (0=kill 1=terminate 2=panic) category=%S reason=%d\r\n"),
                (TInt)main.ExitType(), &cat8, main.ExitReason());
    AppendLine(fs, gWatchArg.iPath, line);
	 
	const TUint32 total = (gLogLevel > 0) ? gCrumbNext : 0;
    const TUint32 first = total > 128 ? total - 128 : 0;
    for (TUint32 n = first; n < total; n++)
        {
        const TCrumb& c = gCrumbs[n & 127];
        line.Format(_L8("CRUMB %u: tick %u tag %u thread %x a=%08x b=%08x lr=%08x\r\n"),
                    n, c.iTick, c.iTag & 0xFF, c.iTag >> 8, c.iA, c.iB, c.iLr);
		AppendLine(fs, gWatchArg.iPath, line);
        }

	if (gLogLevel >= 2 && gPcNext > 0) {
		line.Format(_L8("PCSAMPLE: err=%d samples=%u (game code = pc - 01800000)\r\n"), gPcErr, gPcNext);
		AppendLine(fs, gWatchArg.iPath, line);
		const TUint32 pt = gPcNext;
		for (TUint32 n = (pt > 40 ? pt - 40 : 0); n < pt; n++)
			{
			line.Format(_L8("PC %u: pc=%08x lr=%08x sp=%08x\r\n"), n, gPcRing[n & 255][0], gPcRing[n & 255][1], gPcRing[n & 255][2]);
			AppendLine(fs, gWatchArg.iPath, line);
			}
			
		for (TInt k = 0; k < 128; k += 8)
			{
			line.Format(_L8("STK +%03x: %08x %08x %08x %08x %08x %08x %08x %08x\r\n"), k * 4,
				gLastStack[k], gLastStack[k+1], gLastStack[k+2], gLastStack[k+3],
				gLastStack[k+4], gLastStack[k+5], gLastStack[k+6], gLastStack[k+7]);
			AppendLine(fs, gWatchArg.iPath, line);
			}
			
		if (cat8.Compare(_L8("KERN-EXEC")) == 0 && main.ExitReason() == 3)   // hardware fault: the record is valid
		{
			if ((gLastStack[5] & 0x1f) == 0x10)  // only if the saved CPSR is user mode, i.e. a real record
			{
				line.Format(_L8("EXC: pc=%08x lr=%08x sp=%08x cpsr=%08x fault=%08x fsr=%x\r\n"),
				gLastStack[21], gLastStack[20], gLastStack[19], gLastStack[5], gLastStack[3], gLastStack[4]);
				AppendLine(fs, gWatchArg.iPath, line);
				line.Format(_L8("EXC: r0=%08x r1=%08x r2=%08x r3=%08x r4=%08x r5=%08x r6=%08x r7=%08x r8=%08x r9=%08x r10=%08x r11=%08x r12=%08x\r\n"),
				gLastStack[6], gLastStack[7], gLastStack[8], gLastStack[9], gLastStack[10], gLastStack[11], gLastStack[12],
				gLastStack[13], gLastStack[14], gLastStack[15], gLastStack[16], gLastStack[17], gLastStack[18]);
				AppendLine(fs, gWatchArg.iPath, line);
			}
		}
	}
		
    fs.Close();
    // The UI thread is gone: end the whole process, or the game and audio threads
    // keep it alive in the background.
    RProcess().Kill(main.ExitReason());
    return KErrNone;
    }

TInt StartCrashWatch(const TDesC& aLogPath)
    {
    gWatchArg.iMain = RThread().Id();
    gWatchArg.iPath = aLogPath;
    RThread t;
    TInt err = t.Create(_L("CrashWatch"), WatchFn, 0x10000, NULL, &gWatchArg);
    if (err == KErrNone)
        {
        t.Resume();
        t.Close();
        }
		
    // The main thread is process-permanent by default, so the process would die with it
    // before the watcher can write. Try to lift that.
    User::SetCritical(User::ENotCritical);
    return err;
    }

// ---------------------------------------------------------------------------
// Exit watchdog
// ---------------------------------------------------------------------------
static TInt gWatchdogMillis = 0;

static TInt WatchdogFn(TAny*)
    {
    User::After(gWatchdogMillis * 1000);
    RFs fs;
    if (fs.Connect() == KErrNone)
        {
        gHostExitKind.Copy(_L8("watchdog"));
        TBuf8<128> line;
        line.Format(_L8("EXITWATCHDOG: teardown did not finish within %d ms, killing the process\r\n"), gWatchdogMillis);
        AppendLine(fs, gWatchArg.iPath, line);
        fs.Close();
        }
    RProcess().Kill(KErrTimedOut);
    return KErrNone;
    }

void StartExitWatchdog(TInt aMillis)
    {
    if (gWatchdogMillis != 0)
        {
        return;                                 // already armed
        }
    gWatchdogMillis = aMillis;
    RThread t;
    if (t.Create(_L("ExitWatchdog"), WatchdogFn, 0x10000, NULL, &gWatchArg) == KErrNone)
        {
        t.Resume();
        t.Close();
        }
    }
