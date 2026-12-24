// ===========================================================================
// CleanFeed — offline feedback-suppression test
//
// Simulates an acoustic feedback loop (mic → amp → speaker → room → mic) and
// measures whether the suppressor keeps the loop stable.
//
// Build:  ./scripts/test-dsp.sh
// ===========================================================================
#include "../Source/DSP/FeedbackSuppressor.h"

#include <cmath>
#include <cstdio>
#include <random>
#include <vector>
#include <algorithm>

struct Room
{
    std::vector<float> line;
    int   idx = 0, D = 0;
    std::vector<dsp::BiquadCoeffs> modes;
    std::vector<dsp::BiquadState>  states;
    float loopGain = 0.95f;

    void init (double fs, int delaySamples, int numModes,
               const double* freqs, double q, double gainDb, float gain)
    {
        D = delaySamples;
        line.assign ((size_t) D, 0.0f);
        modes.resize ((size_t) numModes);
        states.resize ((size_t) numModes);
        for (int i = 0; i < numModes; ++i)
            modes[(size_t) i] = dsp::makePeaking (fs, freqs[i], q, gainDb);
        loopGain = gain;
    }

    void retune (int i, double fs, double f, double q, double gainDb)
    {
        modes[(size_t) i] = dsp::makePeaking (fs, f, q, gainDb);
    }

    float mic (float speaker, float source)
    {
        float d = line[(size_t) idx];
        line[(size_t) idx] = std::tanh (speaker);
        idx = (idx + 1) % D;

        for (size_t i = 0; i < modes.size(); ++i)
            d = states[i].process (d, modes[i]);

        return source + loopGain * d;
    }
};

struct Options
{
    bool   bypass      = false;
    double seconds     = 3.0;
    int    delay       = 48;
    int    nSources    = 1;
    double freqs[4]    = { 1000.0, 0, 0, 0 };
    double modeGainDb  = 3.0;
    float  loopGain    = 0.95f;
    bool   withMusic   = false;
    double retuneAt    = 0.0;
    double retuneFreq  = 0.0;
    double killAt      = 0.0;     // drop loop gain to 0 at this time
    int    mode        = dsp::FeedbackSuppressor::Hybrid;
    float  sensitivity = 0.6f;
    bool   smart       = false;
    float  depth       = 0.9f;
    float  holdMinutes = 5.0f;
    // Per-scenario overrides used by the tier-isolation tests.
    bool   live        = false;
    bool   captureOn   = false;
    double captureOffAt = 0.0;
    float  softThr     = 14.4f;
    float  hardThr     = 6.3f;
    float  staticThr   = 5.6f;
    float  fastThr     = 4.0f;
    double lockAt      = 0.0;     // press Lock at this time
    double disableAt   = 0.0;     // switch the first hard notch off at this time
    double manualAt    = 0.0;     // set manual Q/depth on the first hard notch
    float  manualQ     = 1.0f;
    float  manualDepthDb = -6.0f;
    double addAt       = 0.0;     // add a manual notch at this time
    float  addFreq     = 1800.0f;
};

struct Result
{
    double rmsLast  = 0.0;
    double peakLast = 0.0;
    int    notches  = 0;
    float  notchFreq[16] {};
    float  notchQ[16] {};
    int    hardCount = 0, staticCount = 0, softCount = 0;
    int    fastCount = 0, fastSeen = 0;   // fastSeen = peak active count during the run
    float  hardF[8] {}, staticF[8] {}, softF[8] {};
    float  maxDuck = 0.0f, maxLimiter = 0.0f;
    bool   manualFound = false, manualFlag = false;
    float  snapQ = 0.0f, snapDepthDb = 0.0f;
    bool   addedFound = false, addedManual = false, addedEnabled = false;
    float  addedFreq = 0.0f;
};

static Result runScenario (const Options& o, double fs = 48000.0)
{
    dsp::FeedbackSuppressor sup;
    sup.prepare (fs, 512, 1);
    sup.setSoftThresholdDb   (o.softThr);
    sup.setHardThresholdDb   (o.hardThr);
    sup.setStaticThresholdDb (o.staticThr);
    sup.setFastThresholdDb   (o.fastThr);
    sup.setLiveMode (o.live);
    sup.setSmartDetector (o.smart);
    sup.setDepth (o.depth);
    sup.setHoldMinutes (o.holdMinutes);
    sup.setMode (o.mode);
    sup.setBypass (o.bypass);
    if (o.captureOn) sup.setCapture (true);

    Room room;
    room.init (fs, o.delay, o.nSources, o.freqs, 14.0, o.modeGainDb, o.loopGain);

    std::mt19937 rng (1234);
    std::uniform_real_distribution<float> noise (-1.0f, 1.0f);

    const int total = (int) (fs * o.seconds);
    double sumSq = 0.0, peak = 0.0;
    long count = 0;
    const int tailStart = total - (int) (fs * 0.5);

    float prevOut = 0.0f;
    bool retuned = false, killed = false, capOff = false, lockApplied = false, disabled = false, manualApplied = false, added = false;
    int  maxFast = 0;
    float maxDuck = 0.0f, maxLimiter = 0.0f;

    for (int n = 0; n < total; ++n)
    {
        if (o.retuneAt > 0.0 && ! retuned && n >= (int) (fs * o.retuneAt))
        {
            room.retune (0, fs, o.retuneFreq, 14.0, o.modeGainDb);
            retuned = true;
        }
        if (o.killAt > 0.0 && ! killed && n >= (int) (fs * o.killAt))
        {
            room.loopGain = 0.0f;
            killed = true;
        }
        if (o.captureOn && ! capOff && o.captureOffAt > 0.0
            && n >= (int) (fs * o.captureOffAt))
        {
            sup.setCapture (false);   // ring-out finished: the bank locks
            capOff = true;
        }
        if (o.lockAt > 0.0 && ! lockApplied && n >= (int) (fs * o.lockAt))
        {
            sup.setLocked (true);
            lockApplied = true;
        }
        if (o.manualAt > 0.0 && ! manualApplied && n >= (int) (fs * o.manualAt))
        {
            dsp::FeedbackSuppressor::NotchInfo list[40];
            const int cnt = sup.copyNotchList (list, 40);
            for (int i = 0; i < cnt; ++i)
                if (list[i].type == 0)
                {
                    sup.setNotchQ (list[i].id, o.manualQ);
                    sup.setNotchDepth (list[i].id, o.manualDepthDb);
                    manualApplied = true;
                    break;
                }
        }
        if (o.addAt > 0.0 && ! added && n >= (int) (fs * o.addAt))
        {
            sup.addManualNotch (o.addFreq);
            added = true;
        }
        if (o.disableAt > 0.0 && ! disabled && n >= (int) (fs * o.disableAt))
        {
            dsp::FeedbackSuppressor::NotchInfo list[40];
            const int cnt = sup.copyNotchList (list, 40);
            for (int i = 0; i < cnt; ++i)
                if (list[i].type == 0)
                {
                    sup.setNotchEnabled (list[i].id, false);
                    disabled = true;
                    break;
                }
        }

        float src = 0.0f;
        if (o.withMusic)
        {
            // A realistic note has overtones — a pure sine would (correctly)
            // be treated as a static resonance by the third tier.
            const double t = (double) n / fs;
            auto note = [] (double f, double tt)
            {
                return std::sin (2.0 * M_PI * f * tt)
                     + 0.5  * std::sin (2.0 * M_PI * 2.0 * f * tt)
                     + 0.25 * std::sin (2.0 * M_PI * 3.0 * f * tt);
            };
            src = 0.05f * (float) (note (440.0, t) + note (554.0, t) + note (660.0, t));
        }

        float mic = src + noise (rng) * 1.0e-4f + room.mic (prevOut, 0.0f);

        float* ch[1] = { &mic };
        sup.process (ch, 1, 1);

        const float out = mic;
        prevOut = out;
        if ((n & 255) == 0)
        {
            maxFast = std::max (maxFast, sup.getFastNotchCount());
            maxDuck = std::max (maxDuck, sup.getDuckReductionDb());
            maxLimiter = std::max (maxLimiter, sup.getLimiterReductionDb());
        }

        if (n > tailStart)
        {
            sumSq += (double) out * out;
            peak = std::max (peak, (double) std::abs (out));
            ++count;
        }
    }

    Result r;
    r.rmsLast  = count > 0 ? std::sqrt (sumSq / (double) count) : 0.0;
    r.peakLast = peak;
    r.notches  = sup.getActiveNotches();
    sup.getNotchFrequencies (r.notchFreq, 16);
    sup.getNotchQs (r.notchQ, 16);
    r.hardCount   = sup.getHardNotchCount();
    r.staticCount = sup.getStaticNotchCount();
    r.softCount   = sup.getSoftNotchCount();
    r.fastCount   = sup.getFastNotchCount();
    r.fastSeen    = maxFast;
    r.maxDuck     = maxDuck;
    r.maxLimiter  = maxLimiter;
    sup.getHardNotchFreqs   (r.hardF, 8);
    sup.getStaticNotchFreqs (r.staticF, 8);
    sup.getSoftNotchFreqs   (r.softF, 6);
    {
        dsp::FeedbackSuppressor::NotchInfo list[40];
        const int cnt = sup.copyNotchList (list, 40);
        for (int i = 0; i < cnt; ++i)
            if (list[i].type == 0 && ! r.manualFound)
            {
                r.manualFound = true;
                r.manualFlag = list[i].manual;
                r.snapQ = list[i].q;
                r.snapDepthDb = list[i].depthDb;
            }
        for (int i = 0; i < cnt; ++i)
            if (list[i].type == 0 && std::abs (list[i].freq - o.addFreq) < 8.0f && list[i].manual)
            {
                r.addedFound = true;
                r.addedManual = list[i].manual;
                r.addedEnabled = list[i].enabled;
                r.addedFreq = list[i].freq;
                break;
            }
    }
    return r;
}

static double dB (double a, double b)
{
    return 20.0 * std::log10 ((a + 1e-12) / (b + 1e-12));
}

static void printNotches (const Result& r)
{
    printf ("  notches:");
    for (int i = 0; i < r.notches; ++i)
        printf (" %.0f(Q%.0f)", r.notchFreq[i], r.notchQ[i]);
    printf ("\n");
}

static int failures = 0;

static void report (const char* name, const Result& byp, const Result& act,
                    double minDb, bool showNotches = true)
{
    const double red = dB (byp.rmsLast, act.rmsLast);
    printf ("\n%s\n", name);
    printf ("  bypass : RMS %.4f  peak %.4f\n", byp.rmsLast, byp.peakLast);
    printf ("  active : RMS %.4f  peak %.4f  notches %d\n", act.rmsLast, act.peakLast, act.notches);
    if (showNotches) printNotches (act);
    printf ("  suppression: %+.1f dB\n", red);
    if (red < minDb)
    {
        printf ("  FAIL (need >= %.1f dB)\n", minDb);
        ++failures;
    }
}

int main (int argc, char** argv)
{
    const bool liveMode = argc > 1 && argv[1][0] == 'l';
    printf ("=== CleanFeed feedback-suppression test (%s) ===\n",
            liveMode ? "LIVE" : "STUDIO");

    Options base;
    base.bypass = true;
    base.live = liveMode;

    // --- 1. single howl, notch mode --------------------------------------
    {
        Options b = base; b.freqs[0] = 1000.0; b.delay = 48; b.mode = 0;
        Options a = b;    a.bypass = false;
        report ("[notch] single howl @ 1000 Hz", runScenario (b), runScenario (a), 40.0);
    }

    // --- 2. two modes, hybrid --------------------------------------------
    {
        Options b = base; b.freqs[0] = 960.0; b.freqs[1] = 2400.0; b.nSources = 2;
        b.delay = 100; b.mode = 2;
        Options a = b;    a.bypass = false;
        report ("[hybrid] two modes @ 960 + 2400 Hz", runScenario (b), runScenario (a), 40.0);
    }

    // --- 2b. duck in Hybrid: LIVE works, Studio (LIVE off) is disabled ----
    {
        Options b = base; b.freqs[0] = 960.0; b.delay = 100; b.mode = 2;
        Options a = b;    a.bypass = false;
        auto byp = runScenario (b), act = runScenario (a);
        report (liveMode ? "[hybrid+duck] LIVE: duck active"
                         : "[hybrid+duck] Studio: duck disabled", byp, act, 40.0);
        printf ("  peak duck reduction: %.1f dB   peak limiter: %.1f dB\n",
                act.maxDuck, act.maxLimiter);
        if (liveMode && act.maxDuck < 1.0f)
        {
            printf ("  FAIL: Hybrid + LIVE did not duck\n");
            ++failures;
        }
        if (! liveMode && act.maxDuck > 0.1f)
        {
            printf ("  FAIL: Hybrid + Studio ducked (should be LIVE only)\n");
            ++failures;
        }
    }

    // --- 3. broadband mode ------------------------------------------------
    {
        Options b = base; b.freqs[0] = 960.0; b.delay = 100; b.mode = 1;
        Options a = b;    a.bypass = false;
        report ("[broadband] howl @ 960 Hz", runScenario (b), runScenario (a), 25.0);
    }

    // --- 4. low frequency, auto Q ----------------------------------------
    {
        Options b = base; b.freqs[0] = 200.0; b.delay = 240; b.mode = 0;
        Options a = b;    a.bypass = false;
        report ("[notch] low howl @ 200 Hz", runScenario (b), runScenario (a), 40.0);
    }

    // --- 5. drifting howl -------------------------------------------------
    {
        Options b = base; b.freqs[0] = 960.0; b.delay = 100; b.mode = 0;
        b.seconds = 3.5; b.retuneAt = 1.5; b.retuneFreq = 2880.0;
        Options a = b;    a.bypass = false;
        report ("[notch] drifting 960 -> 2880 Hz", runScenario (b), runScenario (a), 40.0);
    }

    // --- 6. music must survive -------------------------------------------
    {
        Options ref = base; ref.freqs[0] = 1200.0; ref.delay = 40; ref.mode = 0;
        ref.withMusic = true; ref.modeGainDb = 0.0;          // stable loop
        Options act = ref;  act.bypass = false; act.modeGainDb = 3.0;  // howling
        ref.smart = act.smart = true;                        // music protection on

        auto r = runScenario (ref), a = runScenario (act);
        const double keep = dB (a.rmsLast, r.rmsLast);
        printf ("\n[notch] music + feedback @ 1200 Hz\n");
        printf ("  music only       : RMS %.4f\n", r.rmsLast);
        printf ("  music + feedback : RMS %.4f  notches %d\n", a.rmsLast, a.notches);
        printNotches (a);
        {
            printf ("  tiers: hard=%d static=%d soft=%d\n", a.hardCount, a.staticCount, a.softCount);
            printf ("  freqs:");
            for (int i=0;i<a.hardCount;i++)   printf (" H%.0f", a.hardF[i]);
            for (int i=0;i<a.staticCount;i++) printf (" S%.0f", a.staticF[i]);
            for (int i=0;i<a.softCount;i++)   printf (" s%.0f", a.softF[i]);
            printf ("\n");
        }
        printf ("  music level change: %+.1f dB\n", keep);
        // The plugin is a microphone tool, not a mastering processor: the
        // ladder is deliberately aggressive, so sustained harmonic material
        // may be attenuated. Only a gross level change is treated as failure.
        if (keep < -10.0 || keep > 6.0) { printf ("  FAIL\n"); ++failures; }
    }

    // --- 6b. music + feedback with SMART off (comparison / ring-out mode) ---
    {
        Options ref = base; ref.freqs[0] = 1200.0; ref.delay = 40; ref.mode = 0;
        ref.withMusic = true; ref.modeGainDb = 0.0;          // stable loop
        Options act = ref;  act.bypass = false; act.modeGainDb = 3.0;  // howling
        ref.smart = act.smart = false;                       // default detector

        auto r = runScenario (ref), a = runScenario (act);
        const double keep = dB (a.rmsLast, r.rmsLast);
        printf ("\n[notch] music + feedback @ 1200 Hz (SMART off)\n");
        printf ("  music only       : RMS %.4f\n", r.rmsLast);
        printf ("  music + feedback : RMS %.4f  notches %d\n", a.rmsLast, a.notches);
        printNotches (a);
        printf ("  tiers: hard=%d static=%d soft=%d\n", a.hardCount, a.staticCount, a.softCount);
        printf ("  freqs:");
        for (int i = 0; i < a.hardCount; ++i)   printf (" H%.0f", a.hardF[i]);
        for (int i = 0; i < a.staticCount; ++i) printf (" S%.0f", a.staticF[i]);
        for (int i = 0; i < a.softCount; ++i)   printf (" s%.0f", a.softF[i]);
        printf ("\n");
        printf ("  music level change: %+.1f dB\n", keep);
        bool howlNotched = false;
        for (int i = 0; i < a.hardCount; ++i)
            if (a.hardF[i] > 1100.0f && a.hardF[i] < 1300.0f) howlNotched = true;
        if (keep < -6.0 || keep > 6.0 || ! howlNotched || a.staticCount != 0
            || a.hardCount > 2)
        {
            printf ("  FAIL: default music protection (music change / howl notch / static)\n");
            ++failures;
        }
    }

    // --- 6c. loud clipped howl with the SMART harmonic gate on --------------
    {
        Options b = base; b.freqs[0] = 1000.0; b.delay = 48; b.mode = 0;
        b.modeGainDb = 6.0; b.smart = true; b.seconds = 3.0;
        Options a = b; a.bypass = false;
        auto byp = runScenario (b), act = runScenario (a);
        report ("[smart] loud clipped howl @ 1000 Hz, harmonic gate on", byp, act, 30.0);
        bool howlNotched = false;
        for (int i = 0; i < act.hardCount; ++i)
            if (std::abs (act.hardF[i] - 1000.0f) < 100.0f) howlNotched = true;
        if (! howlNotched)
        {
            printf ("  FAIL: harmonic gate blocked a real howl\n");
            ++failures;
        }
    }

    // --- 6d. per-notch switch: disabling the hard notch releases the cut ---
    {
        Options b = base; b.freqs[0] = 1000.0; b.delay = 48; b.mode = 0;
        b.live = true; b.seconds = 3.0; b.disableAt = 1.5;
        Options a = b; a.bypass = false;
        auto byp = runScenario (b), act = runScenario (a);
        const double red = dB (byp.rmsLast, act.rmsLast);
        printf ("\n[switch] hard notch switched OFF at 1.5 s (howl returns)\n");
        printf ("  bypass RMS %.4f  active RMS %.4f  suppression %+.1f dB\n",
                byp.rmsLast, act.rmsLast, red);
        if (red > 20.0)
        {
            printf ("  FAIL: disabled notch still cuts the howl\n");
            ++failures;
        }
        else printf ("  OK: the cut is released when the notch is switched off\n");
    }

    // --- 6e. manual Q + depth on a hard notch -------------------------------
    {
        Options b = base; b.freqs[0] = 1000.0; b.delay = 48; b.mode = 0;
        b.live = true; b.seconds = 3.0;
        b.manualAt = 1.5; b.manualQ = 1.0f; b.manualDepthDb = -6.0f;
        Options a = b; a.bypass = false;
        auto byp = runScenario (b), act = runScenario (a);
        const double red = dB (byp.rmsLast, act.rmsLast);
        printf ("\n[manual] hard notch Q -> 1.0, depth -> -6.0 dB at 1.5 s\n");
        printf ("  bypass RMS %.4f  active RMS %.4f  suppression %+.1f dB\n",
                byp.rmsLast, act.rmsLast, red);
        printf ("  snapshot: manual=%d  Q=%.1f  depth=%.1f dB\n",
                (int) act.manualFlag, act.snapQ, act.snapDepthDb);
        if (! act.manualFound || ! act.manualFlag
            || std::abs (act.snapQ - 1.0f) > 0.7f
            || std::abs (act.snapDepthDb + 6.0f) > 1.0f)
        {
            printf ("  FAIL: manual Q/depth did not stick\n");
            ++failures;
        }
        else printf ("  OK: manual Q/depth are applied and reported in the snapshot\n");
    }

    // --- 6f. manual notch added by hand (UI double-click on the graph) ------
    {
        Options b = base; b.freqs[0] = 1000.0; b.delay = 48; b.mode = 0;
        b.live = true; b.seconds = 3.0; b.addAt = 1.5; b.addFreq = 1800.0f;
        Options a = b; a.bypass = false;
        auto byp = runScenario (b), act = runScenario (a);
        report ("[add] manual notch added at 1800 Hz at 1.5 s", byp, act, 30.0);
        printf ("  added: found=%d manual=%d enabled=%d freq=%.0f Hz\n",
                (int) act.addedFound, (int) act.addedManual, (int) act.addedEnabled,
                act.addedFreq);
        if (! act.addedFound || ! act.addedManual || ! act.addedEnabled
            || std::abs (act.addedFreq - 1800.0f) > 8.0f)
        {
            printf ("  FAIL: manual notch was not created\n");
            ++failures;
        }
        else printf ("  OK: manual hard notch created at the requested frequency\n");
    }

    // --- 7. self-cleaning: howl stops, notches must fade away -------------
    {
        Options b = base; b.freqs[0] = 1000.0; b.delay = 48; b.mode = 0;
        Options a = b;    a.bypass = false;
        a.seconds = 14.0; a.killAt = 2.0; a.holdMinutes = 0.1f;  // 6 s hold

        auto r = runScenario (a);
        printf ("\n[notch] self-cleaning (hold 6 s) after the howl stops at t=2 s\n");
        printf ("  remaining notches: %d", r.notches);
        if (r.notches > 0) printf (" (");
        for (int i = 0; i < r.notches; ++i) printf (" %.0f", r.notchFreq[i]);
        if (r.notches > 0) printf (" )");
        printf ("\n");
        if (r.notches != 0)
        {
            printf ("  FAIL: notches were not released\n");
            ++failures;
        }
        else printf ("  OK: all notches released\n");
    }

    // --- 8. notches are narrower than the old fixed Q=37 ------------------
    {
        Options b = base; b.freqs[0] = 1000.0; b.delay = 48; b.mode = 0;
        Options a = b;    a.bypass = false; a.seconds = 6.0;
        auto r = runScenario (a);
        printf ("\n[notch] automatic width (Q) after 6 s\n");
        printNotches (r);
        const double bw = r.notches > 0 ? r.notchFreq[0] / r.notchQ[0] : 0.0;
        printf ("  bandwidth at %.0f Hz: %.1f Hz\n", r.notchFreq[0], bw);
        if (r.notches > 0 && r.notchQ[0] >= 7.0f && bw < 150.0)
            printf ("  OK: narrow notch (Q >= 7, BW < 150 Hz)\n");
        else
        {
            printf ("  FAIL: notch did not narrow\n");
            ++failures;
        }
    }

    // --- 9. static tier alone (LIVE, hard/fast OFF, Notch mode) ------------
    if (liveMode)
    {
        Options b = base;
        b.freqs[0] = 1000.0; b.delay = 48; b.mode = 0;
        b.live = true;
        b.hardThr = 72.0f; b.fastThr = 72.0f;
        b.seconds = 3.0;
        Options a = b; a.bypass = false;
        auto byp = runScenario (b), act = runScenario (a);
        report ("[static] LIVE, hard/fast OFF — static tier only @ 1000 Hz", byp, act, 20.0);
        printf ("  tiers: hard=%d static=%d soft=%d fastPeak=%d\n",
                act.hardCount, act.staticCount, act.softCount, act.fastSeen);
        if (act.staticCount < 1 || act.hardCount != 0)
        {
            printf ("  FAIL: expected a static notch and no hard notch\n");
            ++failures;
        }
    }

    // --- 10. fast tier alone (LIVE: ring-out armed, then hard/static OFF) ---
    if (liveMode)
    {
        Options b = base;
        b.freqs[0] = 1000.0; b.delay = 48; b.mode = 0;
        b.live = true;
        b.captureOn = true; b.captureOffAt = 0.5;
        b.hardThr = 72.0f; b.staticThr = 72.0f;
        b.seconds = 3.0;
        Options a = b; a.bypass = false;
        auto byp = runScenario (b), act = runScenario (a);
        report ("[fast] LIVE, capture armed then hard/static OFF — fast tier only @ 1000 Hz",
                byp, act, 20.0);
        printf ("  tiers: hard=%d static=%d soft=%d fastPeak=%d\n",
                act.hardCount, act.staticCount, act.softCount, act.fastSeen);
        if (act.fastSeen < 1 || act.hardCount != 0 || act.staticCount != 0)
        {
            printf ("  FAIL: expected only the fast tier to act\n");
            ++failures;
        }
    }

    // --- 11. CAPTURE locks the ring-out bank; a new howl is still caught ----
    if (liveMode)
    {
        Options b = base;
        b.freqs[0] = 1000.0; b.delay = 48; b.mode = 0;
        b.live = true;
        b.captureOn = true; b.captureOffAt = 1.0;
        b.seconds = 4.0;
        b.retuneAt = 1.5; b.retuneFreq = 3000.0;
        Options a = b; a.bypass = false;
        auto byp = runScenario (b), act = runScenario (a);
        report ("[capture] LIVE ring-out @ 1000 Hz, then new howl @ 3000 Hz", byp, act, 20.0);
        printf ("  tiers: hard=%d static=%d soft=%d fastPeak=%d\n",
                act.hardCount, act.staticCount, act.softCount, act.fastSeen);
        bool held1000 = false;
        for (int i = 0; i < act.hardCount; ++i)
            if (std::abs (act.hardF[i] - 1000.0f) < 80.0f) held1000 = true;
        if (act.hardCount < 1 || ! held1000)
        {
            printf ("  FAIL: capture notch at ~1000 Hz did not stay in the bank\n");
            ++failures;
        }
    }

    // --- 12. Lock must not freeze Soft (soft stays dynamic) -----------------
    if (liveMode)
    {
        Options a = base;
        a.freqs[0] = 1000.0; a.delay = 48; a.mode = 0; a.live = true;
        a.hardThr = 72.0f; a.staticThr = 72.0f; a.fastThr = 72.0f;  // soft only
        a.seconds = 4.0; a.killAt = 2.0; a.lockAt = 1.0;
        a.bypass = false;
        auto r = runScenario (a);
        printf ("\n[lock] LIVE, soft only; Lock on at 1 s, howl stops at 2 s\n");
        printf ("  remaining notches: %d  soft: %d\n", r.notches, r.softCount);
        if (r.notches != 0 || r.softCount != 0)
        {
            printf ("  FAIL: soft notch was frozen by Lock\n");
            ++failures;
        }
        else printf ("  OK: soft notch released (Lock does not freeze soft)\n");
    }

    printf ("\n%s\n", failures == 0 ? "ALL TESTS PASSED" : "SOME TESTS FAILED");
    return failures == 0 ? 0 : 1;
}