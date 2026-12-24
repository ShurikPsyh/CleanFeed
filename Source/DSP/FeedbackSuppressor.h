/*
 * CleanFeed — Feedback Suppression Core
 *
 * Three processing modes:
 *   Notch     — narrow parametric notches only (transparent)
 *   Broadband — automatic gain reduction of the whole signal (bullet-proof)
 *   Hybrid    — notches + half-depth broadband safety net
 *
 * Self-maintaining notch bank:
 *   • Q is estimated from the measured width of each peak and biased narrow
 *   • active notches keep re-centring on the strongest nearby peak
 *   • a notch that is no longer needed slowly fades its depth and is freed,
 *     so "Clear" is rarely required
 *
 * The audio path is purely causal IIR → zero latency. No allocation while
 * processing.
 */

#pragma once

#include <cmath>
#include <algorithm>
#include <mutex>
#include <cstdint>

// MSVC does not define M_PI without _USE_MATH_DEFINES; keep the DSP file
// self-contained and portable.
#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#include <algorithm>
#include <cmath>
#include <complex>
#include <vector>
#include <cstring>

namespace dsp
{

// ===========================================================================
// In-place radix-2 real FFT
// ===========================================================================
class RealFFT
{
public:

    void prepare (int order)
    {
        order_ = order;
        n_ = 1 << order;
        cos_.resize ((size_t) n_ / 2);
        sin_.resize ((size_t) n_ / 2);
        for (int i = 0; i < n_ / 2; ++i)
        {
            const double a = 2.0 * M_PI * i / n_;
            cos_[(size_t) i] = (float) std::cos (a);
            sin_[(size_t) i] = (float) std::sin (a);
        }
        rev_.resize ((size_t) n_);
        for (int i = 0; i < n_; ++i)
        {
            int r = 0, x = i;
            for (int b = 0; b < order_; ++b) { r = (r << 1) | (x & 1); x >>= 1; }
            rev_[(size_t) i] = r;
        }
        buf_.assign ((size_t) n_, std::complex<float> (0.0f, 0.0f));
    }

    int size() const noexcept { return n_; }

    void magnitude (const float* in, float* magOut)
    {
        for (int i = 0; i < n_; ++i)
            buf_[(size_t) i] = std::complex<float> (in[i], 0.0f);

        for (int i = 0; i < n_; ++i)
        {
            const int j = rev_[(size_t) i];
            if (j > i) std::swap (buf_[(size_t) i], buf_[(size_t) j]);
        }

        for (int len = 2; len <= n_; len <<= 1)
        {
            const int half = len >> 1;
            const int step = n_ / len;
            for (int i = 0; i < n_; i += len)
            {
                for (int j = 0; j < half; ++j)
                {
                    const std::complex<float> w (cos_[(size_t) (j * step)],
                                                -sin_[(size_t) (j * step)]);
                    const auto u = buf_[(size_t) (i + j)];
                    const auto v = buf_[(size_t) (i + j + half)] * w;
                    buf_[(size_t) (i + j)]        = u + v;
                    buf_[(size_t) (i + j + half)] = u - v;
                }
            }
        }

        for (int k = 0; k <= n_ / 2; ++k)
            magOut[k] = std::abs (buf_[(size_t) k]);
    }

private:

    int order_ = 0, n_ = 0;
    std::vector<float> cos_, sin_;
    std::vector<int>   rev_;
    std::vector<std::complex<float>> buf_;
};

// ===========================================================================
// Biquad peaking EQ
// ===========================================================================
struct BiquadCoeffs
{
    double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0;
};

inline BiquadCoeffs makePeaking (double sampleRate, double f0, double q, double gainDb)
{
    BiquadCoeffs c;
    f0 = std::min (f0, sampleRate * 0.45);
    f0 = std::max (f0, 20.0);
    q  = std::max (q, 0.1);

    const double A     = std::pow (10.0, gainDb / 40.0);
    const double w0    = 2.0 * M_PI * f0 / sampleRate;
    const double cw    = std::cos (w0);
    const double alpha = std::sin (w0) / (2.0 * q);

    const double a0 = 1.0 + alpha / A;
    const double b0 = 1.0 + alpha * A;
    const double b1 = -2.0 * cw;
    const double b2 = 1.0 - alpha * A;
    const double a1 = -2.0 * cw;
    const double a2 = 1.0 - alpha / A;

    const double inv = 1.0 / a0;
    c.b0 = b0 * inv; c.b1 = b1 * inv; c.b2 = b2 * inv;
    c.a1 = a1 * inv; c.a2 = a2 * inv;
    return c;
}

// True notch (zero at f0). Its width depends only on Q — unlike a peaking
// cut, which becomes very wide when the cut is deep.
inline BiquadCoeffs makeNotch (double sampleRate, double f0, double q)
{
    BiquadCoeffs c;
    f0 = std::min (f0, sampleRate * 0.45);
    f0 = std::max (f0, 20.0);
    q  = std::max (q, 0.1);

    const double w0    = 2.0 * M_PI * f0 / sampleRate;
    const double cw    = std::cos (w0);
    const double alpha = std::sin (w0) / (2.0 * q);

    const double a0 = 1.0 + alpha;
    const double inv = 1.0 / a0;
    c.b0 = inv; c.b1 = -2.0 * cw * inv; c.b2 = inv;
    c.a1 = -2.0 * cw * inv; c.a2 = (1.0 - alpha) * inv;
    return c;
}

struct BiquadState
{
    double z1 = 0.0, z2 = 0.0;
    void reset() noexcept { z1 = z2 = 0.0; }
    inline float process (float xIn, const BiquadCoeffs& c) noexcept
    {
        const double x = (double) xIn;
        const double y = c.b0 * x + z1;
        z1 = c.b1 * x - c.a1 * y + z2;
        z2 = c.b2 * x - c.a2 * y;
        return (float) y;
    }
};

// ===========================================================================
// Feedback suppressor
// ===========================================================================
class FeedbackSuppressor
{
public:
    enum Mode { Notch = 0, Broadband = 1, Hybrid = 2 };

    // -----------------------------------------------------------------
    // UI-facing notch list
    // -----------------------------------------------------------------
    struct NotchInfo
    {
        int   id     = 0;
        int   type   = 0;      // 0 = hard, 1 = static, 2 = soft
        int   slot   = 0;      // 0..11 hard, 12..23 static, 24..31 soft
        float freq    = 0.0f;
        bool  locked  = false;
        bool  manual  = false;
        float q       = 8.0f;      // current width
        float depthDb = 0.0f;      // effective cut at the centre (negative dB)
        bool  enabled = true;      // per-notch on/off
    };

    // Snapshot, sorted hard → static → soft, each by frequency.
    int copyNotchList (NotchInfo* out, int max) const
    {
        std::lock_guard<std::mutex> lk (snapMutex_);
        const int cap = (int) (sizeof (snap_) / sizeof (snap_[0]));
        const int n = std::min (std::min (max, snapCount_), cap);
        for (int i = 0; i < n; ++i) out[i] = snap_[i];
        return n;
    }


    static constexpr int kMaxNotches  = 24;
    static constexpr int kSoftNotches = 8;
    static constexpr int kFastNotches = 6;   // fast narrow resonances in Live
    static constexpr int kFftOrder    = 12;          // 4096
    static constexpr int kFftSize     = 1 << kFftOrder;
    static constexpr int kHop         = 64;          // 1.3 ms @ 48k
    static constexpr int kMaxChannels = 8;
    static constexpr int kNumBins     = kFftSize / 2 + 1;
    static constexpr int kMaintainEvery = 16;
    static constexpr int kHardThresholdFrames = 4;    // soft→hard cascade
    static constexpr float kMinNotchHz = 95.0f;       // ignore sub-bass
    static constexpr float kIsolationDb = 15.0f;      // a howl stands this far above its neighbours
    static constexpr int kHardSlots   = 12;           // slots 0..11  → hard notches
    static constexpr int kStaticSlots = 12;           // slots 12..23 → static notches
    static constexpr int kSpecBins = 64;              // display spectrum
    static constexpr float kStaticDepthFactor = 0.65f; // gentler than a hard notch        // ≈ 43 ms

    // ---------------------------------------------------------------------
    void prepare (double sampleRate, int /*maxBlockSize*/, int numChannels)
    {
        // Hosts re-prepare on buffer-size changes. Keep the notch bank unless
        // the sample rate really changed (then everything must be rebuilt).
        const bool fsChanged = (std::abs (sampleRate - fs_) > 0.5) || (fs_ <= 0.0);
        fs_ = sampleRate;
        numChannels_ = std::min (numChannels, kMaxChannels);
        binHz_ = (float) (fs_ / kFftSize);

        fft_.prepare (kFftOrder);

        ring_.assign (kFftSize, 0.0f);
        writeIdx_ = 0;
        hopCount_ = 0;

        window_.resize (kFftSize);
        double sum = 0.0;
        for (int i = 0; i < kFftSize; ++i)
        {
            const double w = 0.5 - 0.5 * std::cos (2.0 * M_PI * i / (kFftSize - 1));
            window_[(size_t) i] = (float) w;
            sum += w;
        }
        windowNorm_ = (float) (2.0 / sum);

        frame_.assign (kFftSize, 0.0f);
        mag_.assign (kNumBins, 0.0f);
        prevMag_.assign (kNumBins, 0.0f);
        smooth_.assign (kNumBins, 0.0f);
        slowMag_.assign (kNumBins, 0.0f);
        slowestMag_.assign (kNumBins, 0.0f);
        medianBuf_.assign ((size_t) (kNumBins / 4 + 1), 0.0f);
        peakAge_.assign (kNumBins, 0);
        riseAge_.assign (kNumBins, 0);

        if (fsChanged)
        {
            for (auto& n : notches_) n = NotchFilter {};
            for (auto& n : soft_)    n = SoftNotch {};
            for (auto& n : fast_)    n = FastNotch {};
            frameCount_ = 0;
            lastFeedbackFrame_ = -1000000;
            lonePeakFrame_ = -1000000;
            breakStart_ = -1;
            programDb_ = -60.0f;
            programReady_ = false;
            peakHistCount_ = 0;
            peakHistPos_ = 0;
            instantDb_ = -60.0f;
        }

        channelState_.assign ((size_t) kMaxChannels * (kMaxNotches + kSoftNotches + kFastNotches + 3), BiquadState {});
        limiterState_.assign ((size_t) kMaxChannels, LimiterState {});

        activity_ = 0.0f;
        recomputeNotchCoeffs();
        recomputeSoftCoeffs();
        recomputeFastCoeffs();
        recomputeHum();
        recomputeHighPass();
    }

    // Clears runtime state (filters, buffers) but KEEPS the notch bank.
    // Called by the host on buffer-size changes.
    void clearStates()
    {
        std::fill (ring_.begin(), ring_.end(), 0.0f);
        writeIdx_ = 0;
        hopCount_ = 0;
        for (auto& s : channelState_) s.reset();
        for (auto& l : limiterState_) l = LimiterState {};
        std::fill (prevMag_.begin(), prevMag_.end(), 0.0f);
        std::fill (peakAge_.begin(), peakAge_.end(), 0);
        std::fill (riseAge_.begin(), riseAge_.end(), 0);
        for (int b = 0; b < kHumpBands; ++b) { humpEnergy_[b] = 0.0f; humpAge_[b] = 0; }
        activity_ = 0.0f;
        lastFeedbackFrame_ = -1000000;
        blendSm_ = blend_;
        recomputeNotchCoeffs();
        recomputeSoftCoeffs();
        recomputeFastCoeffs();
    }

    void reset()
    {
        std::fill (ring_.begin(), ring_.end(), 0.0f);
        writeIdx_ = 0;
        hopCount_ = 0;
        for (auto& n : notches_) n = NotchFilter {};
        for (auto& sn : soft_) sn = SoftNotch {};
        for (auto& s : channelState_) s.reset();
        for (auto& l : limiterState_) l = LimiterState {};
        std::fill (prevMag_.begin(), prevMag_.end(), 0.0f);
        std::fill (peakAge_.begin(), peakAge_.end(), 0);
        std::fill (riseAge_.begin(), riseAge_.end(), 0);
        for (int b = 0; b < kHumpBands; ++b) { humpEnergy_[b] = 0.0f; humpAge_[b] = 0; }
        activeCount_ = 0;
        activity_ = 0.0f;
        lastFeedbackFrame_ = -1000000;
    }

    // --- parameters -------------------------------------------------------
    void setSoftThresholdDb   (float db) { softThrDb_   = std::max (0.0f, std::min (72.0f, db)); }
    void setHardThresholdDb   (float db) { hardThrDb_   = std::max (0.0f, std::min (72.0f, db)); }
    void setStaticThresholdDb (float db) { staticThrDb_ = std::max (0.0f, std::min (72.0f, db)); }
    void setFastThresholdDb   (float db) { fastThrDb_   = std::max (0.0f, std::min (72.0f, db)); }
    float getSoftThresholdDb()   const noexcept { return softThrDb_; }
    float getHardThresholdDb()   const noexcept { return hardThrDb_; }
    float getStaticThresholdDb() const noexcept { return staticThrDb_; }
    float getFastThresholdDb()   const noexcept { return fastThrDb_; }
    void setDepth       (float v) { depth_ = clamp01 (v); }
    void setMode        (int   v) { mode_ = (v < 0) ? 0 : (v > 2 ? 2 : v); }
    void setBypass      (bool  v) { bypass_ = v; }
    void setFixedQ      (float q) { fixedQ_ = q; }   // 0 = automatic
    void setHoldMinutes (float m) { holdMinutes_ = std::max (0.1f, m); }
    void setOutputTrimDb (float db) { trimDb_ = db; }
    void setDuckThresholdDb (float db) { duckThrDb_   = std::max (-60.0f, std::min (0.0f, db)); }
    void setDuckDepthDb     (float db) { duckDepthDb_ = std::max (0.0f,   std::min (18.0f, db)); }
    float getDuckReductionDb()    const noexcept { return duckReductionDb_; }
    float getLimiterReductionDb() const noexcept { return limiterReductionDb_; }
    void setMix (float v) { blend_ = std::max (0.0f, std::min (1.0f, v)); }
    void setBroadbandThrDb   (float db) { bbThrDb_     = std::max (-24.0f, std::min (0.0f, db)); }
    void setBroadbandAttack  (float ms) { bbAttackMs_  = std::max (0.0f, std::min (100.0f, ms)); recomputeBbCoefs(); }
    void setBroadbandRelease (float ms) { bbReleaseMs_ = std::max (40.0f, std::min (1000.0f, ms)); recomputeBbCoefs(); }
    float getBroadbandThrDb() const noexcept { return bbThrDb_; }
    float getBroadbandAttack() const noexcept { return bbAttackMs_; }
    float getBroadbandRelease() const noexcept { return bbReleaseMs_; }
    void setHum50 (bool on) { hum50_ = on; }
    void setLocked (bool on) { pushUi (UiCmd { CmdLockAll, 0, 0.0f, on ? 1 : 0 }); }
    void setNotchFreq   (int id, float f) { pushUi (UiCmd { CmdSetFreq, id, f, 0 }); }
    void setNotchLocked (int id, bool l)  { pushUi (UiCmd { CmdSetLock, id, 0.0f, l ? 1 : 0 }); }
    void setNotchManual (int id, bool m)  { pushUi (UiCmd { CmdSetManual, id, 0.0f, m ? 1 : 0 }); }
    void setNotchEnabled (int id, bool e) { pushUi (UiCmd { CmdSetEnabled, id, 0.0f, e ? 1 : 0 }); }
    void setNotchQ       (int id, float q) { pushUi (UiCmd { CmdSetQ, id, q, 0 }); }
    void setNotchDepth   (int id, float db) { pushUi (UiCmd { CmdSetDepth, id, db, 0 }); }
    void addManualNotch  (float freq) { pushUi (UiCmd { CmdAddManual, 0, freq, 0 }); }
    void setHighPass (bool on) { hpOn_ = on; }
    void setLiveMode (bool on) { live_ = on; }
    void setSmartDetector (bool on) { smart_ = on; }
    void setCapture (bool on)
    {
        if (on == capturing_) return;
        capturing_ = on;
        if (on) { capturedCount_ = 0; capturedOnce_ = true; }
        else
        {
            for (auto& n : notches_) if (n.active) n.locked = true;
            // soft notches stay dynamic on purpose
        }
    }
    int getCapturedCount() const noexcept { return capturedCount_; }
    float getAutoGainDb() const noexcept { return autoGainDb_; }
    float getProgramLevelDb() const noexcept { return programDb_; }
    float getBroadbandReductionDb() const noexcept { return bbReductionDb_; }
    float getVeryLoudGateDb() const noexcept { return 20.0f * std::log10 (std::max (vLoudLin_, 1.0e-9f)); }

    int   getActiveNotches() const noexcept { return activeCount_; }

    float getNotchDepthDb (int i) const noexcept
    {
        if (i < 0 || i >= kMaxNotches || ! notches_[i].active) return 0.0f;
        return depthGainDb() * notches_[i].depthFactor * notches_[i].depthScale;
    }


    int getHardNotchCount() const noexcept
    {
        int c = 0;
        for (int n = 0; n < kHardSlots; ++n) if (notches_[n].active) ++c;
        return c;
    }

    int getHardNotchFreqs (float* out, int maxCount) const
    {
        int c = 0;
        for (int n = 0; n < kHardSlots && c < maxCount; ++n)
            if (notches_[n].active) out[c++] = notches_[n].freq;
        return c;
    }

    int getStaticNotchFreqs (float* out, int maxCount) const
    {
        int c = 0;
        for (int n = kHardSlots; n < kMaxNotches && c < maxCount; ++n)
            if (notches_[n].active) out[c++] = notches_[n].freq;
        return c;
    }

    int getStaticNotchCount() const noexcept
    {
        int c = 0;
        for (int n = kHardSlots; n < kMaxNotches; ++n) if (notches_[n].active) ++c;
        return c;
    }

    int getSoftNotchFreqs (float* out, int maxCount) const
    {
        int c = 0;
        for (int n = 0; n < kSoftNotches && c < maxCount; ++n)
            if (soft_[n].active && soft_[n].depth > 0.05f) out[c++] = soft_[n].freq;
        return c;
    }

    int getFastNotchCount() const noexcept
    {
        int c = 0;
        for (auto& f : fast_) if (f.active && f.depth > 0.05f) ++c;
        return c;
    }

    int getFastNotchFreqs (float* out, int maxCount) const
    {
        int n = 0;
        for (auto& f : fast_)
            if (f.active && f.depth > 0.05f && n < maxCount) out[n++] = f.freq;
        return n;
    }

    int getSoftNotchCount() const noexcept
    {
        int c = 0;
        for (const auto& sn : soft_)
            if (sn.active && sn.depth > 0.05f) ++c;
        return c;
    }
    float getActivity()      const noexcept { return activity_; }

    void copySpectrum (float* out) const
    {
        for (int i = 0; i < kSpecBins; ++i) out[i] = spec_[i];
    }
    int   getMode()          const noexcept { return mode_; }

    int getNotchFrequencies (float* out, int maxCount) const
    {
        int c = 0;
        for (int n = 0; n < kMaxNotches && c < maxCount; ++n)
            if (notches_[n].active) out[c++] = notches_[n].freq;
        return c;
    }

    int getNotchQs (float* out, int maxCount) const
    {
        int c = 0;
        for (int n = 0; n < kMaxNotches && c < maxCount; ++n)
            if (notches_[n].active) out[c++] = notches_[n].q;
        return c;
    }

    void clearHard()
    {
        for (int n = 0; n < kHardSlots; ++n) notches_[n] = NotchFilter {};
        recomputeNotchCoeffs();
        updateActiveCount();
    }

    void clearStatic()
    {
        for (int n = kHardSlots; n < kMaxNotches; ++n) notches_[n] = NotchFilter {};
        recomputeNotchCoeffs();
        updateActiveCount();
    }

    void clearNotches()
    {
        for (auto& n : notches_) n = NotchFilter {};
        for (auto& sn : soft_) sn = SoftNotch {};
        std::fill (channelState_.begin(), channelState_.end(), BiquadState {});
        for (auto& l : limiterState_) l.bbGain = 1.0f;
        activeCount_ = 0;
        activity_ = 0.0f;
        lastFeedbackFrame_ = -1000000;
        autoGainDb_ = 0.0f;
        autoTargetDb_ = 0.0f;
        recomputeNotchCoeffs();
    }

    // --- processing -------------------------------------------------------
    void process (float* const* channels, int numChannels, int numSamples)
    {
        if (numChannels <= 0 || numSamples <= 0 || channels == nullptr) return;

        applyUiCommands();
        pushAnalysis (channels, numChannels, numSamples);
        updateBBDuckTarget();

        if (bypass_)
            return;

        // CAPTURE is a ring-out: only hard notches run, no soft/fast/static,
        // no duck and no user limiter (the safety limiter stays).
        const bool useNotches = capturing_ || (mode_ != Broadband);
        // In Hybrid the duck is a fallback: it must not suppress the loop
        // before the notch tier has a chance to lock on.
        const bool useBroadband = (mode_ != Notch) && ! capturing_;
        const int nch = std::min (numChannels, kMaxChannels);

        // Input level of this block (level proxy for the compensation).
        double inSum = 0.0;
        float  inPeak = 0.0f;
        for (int ch = 0; ch < nch; ++ch)
        {
            const float* d = channels[ch];
            if (d == nullptr) continue;
            for (int i = 0; i < numSamples; ++i)
            {
                inSum += (double) d[i] * d[i];
                inPeak = std::max (inPeak, std::abs (d[i]));
            }
        }
        const double inRms = std::sqrt (inSum / (double) std::max (1, nch * numSamples));
        updateProgramLevel (20.0f * std::log10 (std::max (inPeak, 1.0e-6f)), numSamples);

        const float makeup = std::pow (10.0f, (autoGainDb_ + trimDb_) / 20.0f);
        double outSum = 0.0;

        for (int ch = 0; ch < nch; ++ch)
        {
            float* d = channels[ch];
            if (d == nullptr) continue;

            const int stride = kMaxNotches + kSoftNotches + kFastNotches + 3;
            BiquadState* st  = &channelState_[(size_t) ch * stride];
            BiquadState* sst = st + kMaxNotches;
            BiquadState* fst = st + kMaxNotches + kSoftNotches;
            BiquadState* hst = fst + kFastNotches;
            BiquadState* hpf = hst + 1;   // two stages for 24 dB/oct
            LimiterState& lim = limiterState_[(size_t) ch];

            for (int i = 0; i < numSamples; ++i)
            {
                const float dry = d[i];
                float x = dry;

                if (hpOn_)
                    x = hpf[1].process (hpf[0].process (x, hpCoeffs_[0]), hpCoeffs_[1]);

                if (hum50_ && ! hpOn_ && humMix_ > 0.0f)
                {
                    const float yn = hst->process (x, humCoeffs_);
                    x += humMix_ * (yn - x);
                }

                if (! capturing_)
                    for (int n = 0; n < kSoftNotches; ++n)
                        if (soft_[n].active && soft_[n].enabled && soft_[n].depth > 0.001f)
                        {
                            const float yn = sst[n].process (x, softCoeffs_[n]);
                            x += softMix_[n] * (yn - x);
                        }

                if (! capturing_)
                    for (int n = 0; n < kFastNotches; ++n)
                        if (fast_[n].active && fast_[n].enabled && fast_[n].depth > 0.001f)
                        {
                            const float yn = fst[n].process (x, fastCoeffs_[n]);
                            x += fastMix_[n] * (yn - x);
                        }

                if (useNotches)
                    for (int n = 0; n < kMaxNotches; ++n)
                        if (notches_[n].active && notches_[n].enabled
                            && (! capturing_ || n < kHardSlots))
                        {
                            const float yn = st[n].process (x, coeffs_[n]);
                            x += mix_[n] * (yn - x);
                        }

                lim.makeupSm += 0.001f * (makeup - lim.makeupSm);
                x *= lim.makeupSm;

                if (useBroadband)
                {
                    const float lvl   = std::abs (x) + 1.0e-9f;
                    const float lvlDb = 20.0f * std::log10 (lvl);
                    const float tgtDb = std::min (0.0f, bbThrDb_ - lvlDb);
                    const float coef  = (tgtDb < lim.bbGainDb) ? bbAttackCoef_ : bbReleaseCoef_;
                    lim.bbGainDb += coef * (tgtDb - lim.bbGainDb);

                    const float dcoef = (bbDuckTargetDb_ < lim.bbDuckDb) ? bbAttackCoef_
                                                                        : bbReleaseCoef_;
                    lim.bbDuckDb += dcoef * (bbDuckTargetDb_ - lim.bbDuckDb);

                    x *= std::pow (10.0f, (lim.bbGainDb + lim.bbDuckDb) / 20.0f);
                }
                blendSm_ += 0.0005f * (blend_ - blendSm_);
                if (blendSm_ < 0.9999f)
                    x = dry + blendSm_ * (x - dry);

                x = processLimiter (ch, x);
                d[i] = x;
                outSum += (double) x * x;
            }
        }

        {
            float worstGain = 0.0f, worstDuck = 0.0f;
            for (int ch = 0; ch < nch; ++ch)
            {
                worstGain = std::min (worstGain, limiterState_[(size_t) ch].bbGainDb);
                worstDuck = std::min (worstDuck, limiterState_[(size_t) ch].bbDuckDb);
            }
            limiterReductionDb_ = -worstGain;
            duckReductionDb_    = -worstDuck;
            bbReductionDb_      = -std::min (worstGain, worstDuck);
        }

        // Update the compensation once per block from the level ratio.
        // It is frozen while a howl is actually being detected, so the makeup
        // gain cannot feed the loop back into instability.
        const double outRms = std::sqrt (outSum / (double) std::max (1, nch * numSamples));
        bool collapsing = false;

        // Never compensate while the processor is actually notching: the
        // level drop then comes from the notches themselves (hum, drones) and
        // boosting it back would undo the cleanup.
        const bool quietForAWhile =
               (frameCount_ - lastFeedbackFrame_) > (long) (5.0 * fs_ / kHop)
            && activeCount_ == 0
            && getSoftNotchCount() == 0
            && ! hum50_;

        if (! quietForAWhile)
        {
            // A howl is present: any makeup gain would feed the loop, so drop
            // it immediately and keep it off.
            autoTargetDb_ = 0.0f;
            collapsing = true;
        }
        else if (inRms > 3.0e-4 && outRms > 3.0e-4)
        {
            const double preRms = outRms / (double) std::max (1.0e-6f, makeup);
            const float lostDb = (float) (20.0 * std::log10 (inRms / std::max (1.0e-9, preRms)));
            autoTargetDb_ = std::max (0.0f, std::min (6.0f, lostDb));
        }

        const float coef = collapsing ? 0.10f
                        : (autoTargetDb_ > autoGainDb_ ? 0.008f : 0.0020f);
        autoGainDb_ += coef * (autoTargetDb_ - autoGainDb_);

        activity_ *= 0.995f;
    }

private:
    // ---------------------------------------------------------------------

    // --- UI commands: message thread → audio thread ----------------------
    enum UiCmdKind : int { CmdSetFreq, CmdSetQ, CmdSetDepth, CmdSetLock, CmdSetManual, CmdLockAll, CmdSetEnabled, CmdAddManual };
    struct UiCmd { int kind = 0; int id = 0; float f = 0.0f; int flag = 0; };

    static constexpr int kUiCmdMax = 64;
    UiCmd      uiCmds_[kUiCmdMax];
    int        uiCmdCount_ = 0;
    std::mutex uiMutex_;

    void pushUi (const UiCmd& c)
    {
        std::lock_guard<std::mutex> lk (uiMutex_);
        if (uiCmdCount_ < kUiCmdMax) uiCmds_[uiCmdCount_++] = c;
    }

    void applyUiCommands()
    {
        std::unique_lock<std::mutex> lk (uiMutex_, std::try_to_lock);
        if (! lk.owns_lock()) return;
        for (int i = 0; i < uiCmdCount_; ++i) applyUiCmd (uiCmds_[i]);
        uiCmdCount_ = 0;
    }

    void applyUiCmd (const UiCmd& c)
    {
        NotchFilter* nt = nullptr;
        SoftNotch*   sn = nullptr;
        FastNotch*   fn = nullptr;
        for (auto& n : notches_) if (n.active && n.id == c.id) { nt = &n; break; }
        for (auto& n : soft_)    if (n.active && n.id == c.id) { sn = &n; break; }
        for (auto& n : fast_)    if (n.active && n.id == c.id) { fn = &n; break; }

        auto freezeNotch = [this] (NotchFilter& n)
        {
            if (! n.depthManual)
            {
                n.manualDepthDb = (depthGainDb() * n.depthFactor + n.extraDb * depth_)
                                * std::max (0.0f, std::min (1.0f, n.depthScale));
                n.depthManual = true;
                n.depthScale = 1.0f;
                n.depthTarget = 1.0f;
            }
            n.manual = true;
            n.locked = false;
        };
        auto freezeSoft = [this] (SoftNotch& s)
        {
            if (! s.depthManual)
            {
                s.manualDepthDb = softDepthDb() * std::max (0.0f, std::min (1.0f, s.depth));
                s.depthManual = true;
                s.depth = 1.0f;
            }
            s.manual = true;
            s.locked = false;
        };

        if (c.kind == CmdLockAll)
        {
            // Only the permanent Hard/Static bank can be locked. Soft and Fast
            // are dynamic by design: Lock must never freeze them.
            for (auto& n : notches_) if (n.active) n.locked = (c.flag != 0);
            for (auto& s : soft_) s.locked = false;
            return;
        }

        const float f = std::max (100.0f, std::min (20000.0f, c.f));

        if (c.kind == CmdSetFreq)
        {
            if (nt != nullptr) { nt->freq = f; nt->target = f; freezeNotch (*nt); }
            if (sn != nullptr) { sn->freq = f; sn->target = f; freezeSoft (*sn); }
            recomputeNotchCoeffs();
            recomputeSoftCoeffs();
        }
        else if (c.kind == CmdSetQ)
        {
            const float q = std::max (0.5f, std::min (90.0f, c.f));
            if (nt != nullptr) { freezeNotch (*nt); nt->qTarget = q; }
            if (sn != nullptr) { freezeSoft (*sn); sn->q = q; }
            if (fn != nullptr) fn->q = q;
            recomputeNotchCoeffs();
            recomputeSoftCoeffs();
            recomputeFastCoeffs();
        }
        else if (c.kind == CmdSetDepth)
        {
            const float db = std::max (-36.0f, std::min (0.0f, c.f));
            if (nt != nullptr)
            {
                freezeNotch (*nt);
                nt->manualDepthDb = db;
                nt->depthManual = true;
                nt->depthScale = 1.0f;
                nt->depthTarget = 1.0f;
            }
            if (sn != nullptr)
            {
                freezeSoft (*sn);
                sn->manualDepthDb = db;
                sn->depthManual = true;
                sn->depth = 1.0f;
            }
            recomputeNotchCoeffs();
            recomputeSoftCoeffs();
        }
        else if (c.kind == CmdSetLock)
        {
            // Soft and Fast rows cannot be locked individually either.
            if (nt != nullptr) nt->locked = (c.flag != 0);
            if (sn != nullptr) sn->locked = false;
        }
        else if (c.kind == CmdSetManual)
        {
            const bool on = c.flag != 0;
            if (nt != nullptr)
            {
                if (on) freezeNotch (*nt);
                else { nt->manual = false; nt->depthManual = false; }
            }
            if (sn != nullptr)
            {
                if (on) freezeSoft (*sn);
                else { sn->manual = false; sn->depthManual = false; }
            }
            recomputeNotchCoeffs();
            recomputeSoftCoeffs();
        }
        else if (c.kind == CmdSetEnabled)
        {
            if (nt != nullptr) nt->enabled = (c.flag != 0);
            if (sn != nullptr) sn->enabled = (c.flag != 0);
            if (fn != nullptr) fn->enabled = (c.flag != 0);
        }
        else if (c.kind == CmdAddManual)
        {
            // Hand-placed notch: a Hard slot, user-owned, current hard depth.
            int slot = -1;
            for (int n = 0; n < kHardSlots; ++n) if (! notches_[n].active) { slot = n; break; }
            if (slot < 0) return;
            NotchFilter& nt = notches_[slot];
            nt = NotchFilter {};
            nt.active       = true;
            nt.isStatic     = false;
            nt.id           = nextId_++;
            nt.freq         = nt.target = f;
            nt.q            = nt.qTarget = defaultQ (f);
            nt.depthLimit   = 1.0f;
            nt.depthFactor  = 1.0f;
            nt.depthScale   = 1.0f;
            nt.depthTarget  = 1.0f;
            nt.manual       = true;
            nt.depthManual  = true;
            nt.manualDepthDb = depthGainDb();
            nt.locked       = false;
            nt.enabled      = true;
            nt.fromFeedback = false;
            nt.firstSeen    = frameCount_;
            nt.lastSeen     = frameCount_;
            nt.prominence   = 0.0f;
            nt.refMag       = 0.0f;
            nt.peakMax      = 0.0f;
            recomputeNotchCoeffs();
            updateActiveCount();
            publishSnapshot();
            return;
        }
    }

    NotchInfo snap_[kMaxNotches + kSoftNotches + kFastNotches];
    int       snapCount_ = 0;
    mutable std::mutex snapMutex_;

    void publishSnapshot()
    {
        NotchInfo tmp[kMaxNotches + kSoftNotches + kFastNotches];
        int n = 0;
        const float gDb = depthGainDb();
        for (int i = 0; i < kMaxNotches && n < 38; ++i)
            if (notches_[i].active)
            {
                const auto& nt = notches_[i];
                const float g = nt.depthManual
                              ? nt.manualDepthDb * std::max (0.0f, std::min (1.0f, nt.depthScale))
                              : (gDb * nt.depthFactor + nt.extraDb * depth_)
                              * std::max (0.0f, std::min (1.0f, nt.depthScale));
                tmp[n++] = NotchInfo { nt.id, nt.isStatic ? 1 : 0, i, nt.freq,
                                       nt.locked, nt.manual, nt.q, g, nt.enabled };
            }
        for (int i = 0; i < kSoftNotches && n < 38; ++i)
            if (soft_[i].active)
            {
                const auto& sn = soft_[i];
                const float d = sn.depthManual
                              ? sn.manualDepthDb
                              : softDepthDb() * sn.depth;
                tmp[n++] = NotchInfo { sn.id, 2, kMaxNotches + i, sn.freq,
                                       sn.locked, sn.manual, sn.q, d, sn.enabled };
            }
        for (int i = 0; i < kFastNotches && n < (int) (sizeof (tmp) / sizeof (tmp[0])); ++i)
            if (fast_[i].active && fast_[i].depth > 0.05f)
            {
                const auto& f = fast_[i];
                tmp[n++] = NotchInfo { f.id, 3, kMaxNotches + kSoftNotches + i, f.freq,
                                       false, false, f.q, gDb * f.depth, f.enabled };
            }

        std::unique_lock<std::mutex> lk (snapMutex_, std::try_to_lock);
        if (! lk.owns_lock()) return;
        for (int i = 0; i < n; ++i) snap_[i] = tmp[i];
        snapCount_ = n;
    }

    struct SoftNotch
    {
        bool  active   = false;
        float freq     = 1000.0f;
        float target   = 1000.0f;
        float q        = 5.0f;
        float depth    = 0.0f;      // 0…1 of the ±2.5 dB range
        float level    = 0.0f;
        long  lastSeen = -1000000;
        int   lock     = 0;
        bool  promoted = false;     // already handed over to the static tier
        int   id       = 0;         // stable identity for the UI
        bool  locked   = false;     // frozen: no release, no auto move
        bool  manual   = false;     // user-owned: freq, Q and depth
        bool  enabled  = true;      // per-notch on/off
        bool  depthManual = false;  // manual absolute depth
        float manualDepthDb = 0.0f; // effective cut at centre (negative dB)
        bool  wasIsolated = false;  // the peak that created it was a lone howl
        float prominence  = 0.0f;   // peak strength when it was tracked
        int   strain      = 0;      // frames held at full depth with the peak still up
    };

    struct FastNotch
    {
        bool  active   = false;
        float freq     = 1000.0f;
        float q        = 30.0f;
        float depth    = 0.0f;      // 0…1, quick attack / 1 s release
        float target   = 1.0f;
        long  lastSeen = -1000000;
        int   id       = 0;
        bool  enabled  = true;      // per-notch on/off
    };

    struct NotchFilter
    {
        bool  active     = false;
        float freq       = 1000.0f;
        float target     = 1000.0f;
        float q          = 35.0f;
        float qTarget    = 35.0f;
        float extraDb     = 0.0f;  // extra cut from repeated detections
        int   boostCount  = 0;
        long  lastBoost   = -1000000;
        float depthLimit  = 1.0f;  // ceiling for this notch
        float depthFactor = 1.0f;  // current depth factor (grows on demand)
        float depthScale = 0.0f;   // current depth (ramped)
        float depthTarget = 0.0f;  // where the ramp is heading
        bool  release    = false;  // fading out
        float refMag     = 0.0f;   // reference peak level for the width servo
        float peakMax    = 0.0f;   // loudest this peak has ever been
        bool  fromFeedback = false; // created on real evidence of feedback
        long  firstSeen  = 0;
        int   lock       = 0;      // frames locked on the same frequency
        long  lastSeen   = -1000000;
        bool  isStatic   = false;
        float prominence = 0.0f;
        int   id         = 0;         // stable identity for the UI
        bool  locked     = false;     // frozen: no refresh, release or deepening
        bool  manual     = false;     // user-owned: freq, Q and depth
        bool  enabled    = true;      // per-notch on/off
        bool  depthManual = false;    // manual absolute depth
        float manualDepthDb = 0.0f;   // effective cut at centre (negative dB)
    };

    struct LimiterState
    {
        float env    = 0.0f;
        float gain   = 1.0f;
        float bbGain = 1.0f;
        float bbGainDb = 0.0f;
        float makeupSm = 1.0f;
        float bbDuckDb = 0.0f;
    };

    struct Candidate
    {
        float freq;
        float prominence;
        float growth;
        float level;
        float qEst;
        int   age;
        int   bin;
        float armFreq = 0.0f;   // frequency prepared by the soft stage
        bool  cascade = false;
        bool  escalated = false; // real evidence (grow/loud/cascade), not just persistence
        float g1 = 0.0f;         // dB above the ~80 ms history
        float g2 = 0.0f;         // dB above the ~300 ms history
        float accel = 0.0f;      // g1 - g2: acceleration of the rise
        float dominance = 0.0f;  // dB above the spectral median
        int   riseAge   = 0;     // frames of sustained rise
        float isolation = 0.0f;  // dB above the nearest *other peak* (one octave)
        bool  isolated = false;  // a howl sits alone; musical partials do not
        bool  musical  = false;  // SMART harmonic gate (set once, early)
    };

    static float clamp01 (float v) { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }

    // --- configuration ----------------------------------------------------
    double fs_ = 48000.0;
    float  binHz_ = 48000.0f / kFftSize;
    int    numChannels_ = 2;

    float  softThrDb_   = 14.4f;   // prominence needed, dB above the floor
    float  hardThrDb_   = 6.3f;
    float  staticThrDb_ = 5.6f;
    float  fastThrDb_   = 4.0f;
    float  depth_       = 0.9f;
    int    mode_        = Hybrid;
    int    nextId_      = 1;
    bool   bypass_      = false;
    float  fixedQ_      = 0.0f;
    float  holdMinutes_ = 5.0f;

    struct MusicalRef { float freq = 0.0f; long lastSeen = -1000000; bool used = false; };
    MusicalRef musical_[6] {};

    // Every time a soft notch releases we remember where it was; if the same
    // frequency is caught twice within a few seconds it is a real resonance.
    struct SoftEvent { float freq = 0.0f; long frame = -1000000; bool used = false; };
    SoftEvent softEvents_[8] {};
    float  trimDb_      = 0.0f;
    float  blend_       = 1.0f;   // processed / dry blend
    float  blendSm_     = 1.0f;   // smoothed, avoids clicks on knob moves
    bool   hum50_       = false;
    bool   hpOn_        = false;
    bool   live_        = false;   // Live profile: fast, fixing, with safety duck

    // Adaptive thresholds: typical programme level over the last seconds.
    float  programDb_   = -60.0f;
    bool   programReady_ = false;  // false while the programme level is unknown
    float  vLoudLin_    = 0.05f;
    float  urgentLin_   = 0.12f;
    long   breakStart_  = -1;
    long   lonePeakFrame_ = -1000000;

    // Robust instantaneous level: median of block peaks over ~0.7 s, so a
    // single transient (mic drop, drum hit) cannot move the reference.
    static constexpr int kPeakHist = 512;
    float  peakHist_[kPeakHist] {};
    float  medianScratch_[kPeakHist] {};
    int    peakHistCount_ = 0;
    int    peakHistPos_ = 0;
    float  instantDb_ = -60.0f;
    int    medianTick_ = 0;
    bool   smart_       = false;   // experimental isolation/comb detector
    bool   capturing_   = false;   // ring-out phase: acquire and fix every mode
    bool   capturedOnce_ = false;  // fast tier is armed only after a ring-out
    int    capturedCount_ = 0;

    // broad-hump detector: 1/6-octave bands, 95 Hz … 8 kHz
    static constexpr int kHumpBands = 37;
    float  humpEnergy_[kHumpBands] {};
    unsigned short humpAge_[kHumpBands] {};
    BiquadCoeffs hpCoeffs_[2] {};
    BiquadCoeffs humCoeffs_ {};
    float  humMix_      = 0.0f;
    float  autoGainDb_  = 0.0f;   // automatic loudness compensation
    float  autoTargetDb_ = 0.0f;
    float  levelGate_   = 0.001f;       // ≈ −60 dBFS

    // --- analysis ---------------------------------------------------------
    RealFFT fft_;
    std::vector<float> ring_, window_, frame_, mag_, prevMag_, smooth_, slowMag_, slowestMag_, medianBuf_;
    std::vector<unsigned short> peakAge_;
    std::vector<unsigned short> riseAge_;
    int writeIdx_ = 0;
    int hopCount_ = 0;
    float windowNorm_ = 1.0f;
    long frameCount_ = 0;
    long lastFeedbackFrame_ = -1000000;

    // --- synthesis --------------------------------------------------------

    struct SoftMemory { float freq = 0.0f; int lock = 0; long lastSeen = -1000000; bool used = false; };
    SoftMemory softMem_[kSoftNotches] {};

    SoftNotch  soft_[kSoftNotches];
    BiquadCoeffs softCoeffs_[kSoftNotches];
    float        softMix_[kSoftNotches] {};

    FastNotch    fast_[kFastNotches];
    BiquadCoeffs fastCoeffs_[kFastNotches];
    float        fastMix_[kFastNotches] {};

    NotchFilter notches_[kMaxNotches];
    BiquadCoeffs coeffs_[kMaxNotches];
    float        mix_[kMaxNotches] {};
    int   activeCount_ = 0;

    std::vector<BiquadState>  channelState_;
    std::vector<LimiterState> limiterState_;

    float spec_[kSpecBins] {};
    float activity_ = 0.0f;
    float bbThrDb_     = -12.0f;
    float bbAttackMs_  = 10.0f;
    float bbReleaseMs_ = 200.0f;
    float bbDuckTargetDb_ = 0.0f;
    float bbReductionDb_ = 0.0f;
    float duckThrDb_   = -40.0f;
    float duckDepthDb_ = 12.0f;
    float lastFeedbackLevel_ = 0.0f;
    float duckReductionDb_ = 0.0f;
    float limiterReductionDb_ = 0.0f;
    float bbAttackCoef_  = 0.5f;
    float bbReleaseCoef_ = 0.001f;

    // ---------------------------------------------------------------------

    // Per-tier thresholds in dB of prominence above the local floor.
    float softThresholdDb()   const { return softThrDb_;   }
    float hardThresholdDb()   const { return hardThrDb_;   }
    float staticThresholdDb() const { return staticThrDb_; }
    static constexpr float kThresholdOff = 72.0f;   // 0% = OFF
    bool  softEnabled()   const { return softThrDb_   < kThresholdOff; }
    bool  hardEnabled()   const { return hardThrDb_   < kThresholdOff; }
    bool  staticEnabled() const { return staticThrDb_ < kThresholdOff; }
    bool  fastEnabled()   const { return fastThrDb_   < kThresholdOff; }

    // 95–500 Hz: 25 % less sensitive (mud/rumble), 2–18 kHz: 30 % more.
    float bandScale (float f) const noexcept
    {
        // Live monitors live on low room modes, so LIVE must not be deaf there.
        if (live_)
        {
            if (f >= 95.0f && f < 500.0f) return 0.90f;
            return 1.0f;
        }
        if (f >= 95.0f && f < 500.0f)      return 1.25f;
        if (f >= 2000.0f && f <= 18000.0f) return 0.70f;
        return 1.0f;
    }

    float thresholdFor (float freq, float baseDb) const
    {
        return baseDb * bandScale (freq);
    }

    // Candidates are collected with the most permissive enabled tier: a low
    // SOFT setting must not hide peaks from the hard tier.
    float detectThresholdDb() const
    {
        float t = hardThresholdDb();
        if (softEnabled()) t = std::min (t, softThresholdDb());
        return t;
    }
    float softDepthDb() const
    {
        return -2.5f * depth_;      // gentle: never deeper than 2.5 dB
    }

    // Notch depth at the centre. 0 % = no cut at all, 100 % = −18 dB for a
    // hard or fast notch. The static tier applies kStaticDepthFactor (×0.65),
    // and every repeat detection adds another −6 dB, at most twice.
    float depthGainDb() const
    {
        return -18.0f * depth_;
    }

    // Extra feedback-driven reduction on top of the limiter ceiling.
    float broadbandAmountDb() const { return duckDepthDb_; }

    // Fast attack / slow decay level reference. A break in the programme
    // (announcement, talking between songs) holds the reference instead of
    // dragging the thresholds down; a very long break resets it.
    void updateProgramLevel (float levelDb, int blockSamples)
    {
        const float dt = (float) blockSamples / (float) fs_;

        // --- robust instantaneous level: median over ~0.7 s ----------------
        peakHist_[peakHistPos_] = levelDb;
        peakHistPos_ = (peakHistPos_ + 1) % kPeakHist;
        peakHistCount_ = std::min (peakHistCount_ + 1, kPeakHist);

        if ((++medianTick_ % 16) == 0 || peakHistCount_ < 16)
        {
            const int win = std::max (4, std::min (kPeakHist,
                         (int) (0.7 * fs_ / (double) std::max (1, blockSamples))));
            const int n = std::min (peakHistCount_, win);
            for (int i = 0; i < n; ++i)
            {
                const int idx = (peakHistPos_ - n + i + kPeakHist * 2) % kPeakHist;
                medianScratch_[i] = peakHist_[idx];
            }
            std::nth_element (medianScratch_, medianScratch_ + n / 2, medianScratch_ + n);
            instantDb_ = medianScratch_[n / 2];
        }

        // Freeze while feedback is being confirmed: the howl must not raise
        // its own detection threshold.
        if ((frameCount_ - lastFeedbackFrame_) < (long) (0.5 * fs_ / kHop)
            || (frameCount_ - lonePeakFrame_) < (long) (0.5 * fs_ / kHop))
            return;

        // The level gates below are only meaningful once the programme level
        // has been measured. At start-up (and after a long break) the reference
        // is unknown; treating every sound above -55 dBFS as "urgent" would
        // hard-notch the first notes of the set. Until a short median of recent
        // peaks is available, level evidence stays off and the detector relies
        // on isolation / growth / soft-cascade instead.
        if (! programReady_)
        {
            const int need = std::max (4, (int) (0.25 * fs_ / (double) std::max (1, blockSamples)));
            if (peakHistCount_ >= need)
            {
                const int n = std::min (peakHistCount_, need);
                for (int i = 0; i < n; ++i)
                {
                    const int idx = (peakHistPos_ - n + i + kPeakHist * 2) % kPeakHist;
                    medianScratch_[i] = peakHist_[idx];
                }
                std::nth_element (medianScratch_, medianScratch_ + n / 2, medianScratch_ + n);
                const float recent = medianScratch_[n / 2];
                if (recent > -55.0f)
                {
                    programDb_ = std::max (-60.0f, std::min (0.0f, recent));
                    programReady_ = true;
                    breakStart_ = -1;
                }
            }
        }

        if (programReady_)
        {
            levelDb = instantDb_;

            const bool inBreak = (levelDb < programDb_ - 12.0f) || (levelDb < -55.0f);
            if (inBreak)
            {
                if (breakStart_ < 0) breakStart_ = frameCount_;
                if ((frameCount_ - breakStart_) > (long) (300.0 * fs_ / kHop))
                {
                    // Between sets: forget the old reference and warm up again
                    // when the next set starts.
                    programDb_ = -60.0f;
                    programReady_ = false;
                }
            }
            else
            {
                breakStart_ = -1;
                const float tau  = (levelDb > programDb_) ? 0.15f : 25.0f;
                const float coef = 1.0f - std::exp (-dt / std::max (tau, 1.0e-4f));
                float step = coef * (levelDb - programDb_);
                if (step > 0.0f) step = std::min (step, 24.0f * dt);   // ≤24 dB/s rise
                programDb_ += step;
                programDb_ = std::max (-60.0f, std::min (0.0f, programDb_));
            }
        }

        // Relative gates: a howl must at least match the programme, and a
        // runaway must clearly exceed it.
        const float vLoudDb  = capturing_ ? -55.0f
                                          : std::min (-0.1f, std::max (-55.0f, programDb_ + 3.0f));
        const float urgentDb = capturing_ ? -55.0f
                                          : std::min (-0.1f, std::max (-55.0f, programDb_ + 6.0f));
        vLoudLin_  = std::pow (10.0f, vLoudDb  / 20.0f);
        urgentLin_ = std::pow (10.0f, urgentDb / 20.0f);
    }

    void updateBBDuckTarget()
    {
        const bool duckAllowed = ! capturing_ && ((mode_ == Broadband) || live_);
        if (mode_ == Notch || ! duckAllowed) { bbDuckTargetDb_ = 0.0f; return; }
        const long holdFrames = (long) (0.9 * fs_ / kHop);
        const bool present = (frameCount_ - lastFeedbackFrame_) < holdFrames;
        const bool loudEnough = lastFeedbackLevel_ > std::pow (10.0f, duckThrDb_ / 20.0f);
        bbDuckTargetDb_ = (present && loudEnough) ? -duckDepthDb_ : 0.0f;
    }

    void recomputeBbCoefs()
    {
        const auto coef = [] (float ms, double fs)
        {
            if (ms <= 0.05f) return 1.0f;
            const double tau = (double) ms * 0.001;
            return (float) (1.0 - std::exp (-1.0 / (tau * fs)));
        };
        bbAttackCoef_  = coef (bbAttackMs_,  fs_);
        bbReleaseCoef_ = coef (bbReleaseMs_, fs_);
    }

    // --- isolation / harmonic comb ---------------------------------------
    float peakLevelNear (float freq, float relTol) const
    {
        const int k0 = (int) std::lround (freq / binHz_);
        const int span = std::max (1, (int) std::lround ((float) k0 * relTol));
        float best = 0.0f;
        for (int k = std::max (2, k0 - span); k <= std::min (kNumBins - 3, k0 + span); ++k)
            if (mag_[(size_t) k] > mag_[(size_t) (k - 1)]
                && mag_[(size_t) k] >= mag_[(size_t) (k + 1)])
                best = std::max (best, mag_[(size_t) k]);
        return best;
    }

    bool hasPeakNear (float freq, float relTol, float refMag, float minRel) const
    {
        const int k0 = (int) std::lround (freq / binHz_);
        const int span = std::max (1, (int) std::lround ((float) k0 * relTol));
        for (int k = std::max (2, k0 - span); k <= std::min (kNumBins - 3, k0 + span); ++k)
            if (mag_[(size_t) k] >= refMag * minRel
                && mag_[(size_t) k] > mag_[(size_t) (k - 1)]
                && mag_[(size_t) k] >= mag_[(size_t) (k + 1)])
                return true;
        return false;
    }

    // How far a peak stands above the nearest *other peak* within a third of
    // an octave. A feedback mode is alone; a musical partial has neighbours.
    float isolationDb (float freq, float m) const
    {
        const int k0 = (int) std::lround (freq / binHz_);
        // One octave either way: harmonics of a musical note live here, a
        // feedback mode has nothing but the noise floor around it.
        const int lo = std::max (2, k0 / 2);
        const int hi = std::min (kNumBins - 3, k0 * 2);
        float neigh = 0.0f;
        for (int k = lo; k <= hi; ++k)
        {
            if (std::abs (k - k0) <= 2) continue;
            if (mag_[(size_t) k] > mag_[(size_t) (k - 1)]
                && mag_[(size_t) k] >= mag_[(size_t) (k + 1)])
                neigh = std::max (neigh, mag_[(size_t) k]);
        }
        return 20.0f * std::log10 (std::max (m, 1.0e-9f) / std::max (neigh, 1.0e-9f));
    }

    // Does this peak belong to a harmonic series (upward or as an overtone of
    // a lower fundamental)? Three or more members count as musical content.
    bool harmonicSeries (float freq, float m, int& members) const
    {
        members = 1;
        for (int h = 2; h <= 12; ++h)
        {
            const float fh = freq * (float) h;
            if (fh > 16000.0f) break;
            if (hasPeakNear (fh, 0.02f, m, 0.06f)) ++members;
        }
        if (members >= 3) return true;

        for (int d = 2; d <= 4; ++d)
        {
            const float fd = freq / (float) d;
            if (fd < 60.0f) break;
            const float md = peakLevelNear (fd, 0.02f);
            if (md < m * 0.5f) continue;

            int sub = 0;
            for (int h = 1; h <= 12; ++h)
            {
                const float fh = fd * (float) h;
                if (fh > 16000.0f) break;
                if (hasPeakNear (fh, 0.02f, md, 0.25f)) ++sub;
            }
            if (sub >= 3) return true;
        }
        return false;
    }

    // --- peak helpers -----------------------------------------------------
    float estimateQ (int k) const
    {
        if (k < 2 || k >= kNumBins - 2) return 35.0f;

        const float half = mag_[(size_t) k] * 0.7071f;
        int lo = k, hi = k;
        while (lo > 2 && (k - lo) < 60 && mag_[(size_t) (lo - 1)] > half) --lo;
        while (hi < kNumBins - 3 && (hi - k) < 60 && mag_[(size_t) (hi + 1)] > half) ++hi;

        const float bw = std::max (1.0f, (float) (hi - lo)) * binHz_;
        const float f  = (float) k * binHz_;
        float q = f / bw;
        return std::min (90.0f, std::max (12.0f, q));
    }

    // Narrow by default; never narrower than ~12 Hz of bandwidth.
    float defaultQ (float freq) const
    {
        if (fixedQ_ > 0.0f) return fixedQ_;
        // ≈1/13 octave, but never narrower than 10 Hz of bandwidth.
        return std::min (13.0f, std::max (6.0f, freq / 10.0f));
    }

    // ---------------------------------------------------------------------
    void pushAnalysis (float* const* channels, int numChannels, int numSamples)
    {
        const int nch = std::min (numChannels, kMaxChannels);
        const float inv = 1.0f / (float) std::max (1, nch);

        for (int i = 0; i < numSamples; ++i)
        {
            float mono = 0.0f;
            for (int ch = 0; ch < nch; ++ch)
                if (channels[ch] != nullptr)
                    mono += channels[ch][i];
            mono *= inv;

            ring_[(size_t) writeIdx_] = mono;
            writeIdx_ = (writeIdx_ + 1) % kFftSize;

            if (++hopCount_ >= kHop)
            {
                hopCount_ = 0;
                analyse();

                if (frameCount_ % kMaintainEvery == 0)
                    maintainNotches();

                if (frameCount_ % 8 == 0)
                    publishSnapshot();
            }
        }
    }

    void analyse()
    {
        int r = writeIdx_;
        for (int i = 0; i < kFftSize; ++i)
        {
            const int idx = (r - kFftSize + i + kFftSize * 2) % kFftSize;
            frame_[(size_t) i] = ring_[(size_t) idx] * window_[(size_t) i];
        }

        fft_.magnitude (frame_.data(), mag_.data());
        for (int k = 0; k < kNumBins; ++k)
            mag_[(size_t) k] *= windowNorm_;

        // ---- display spectrum (log, 40 Hz … 16 kHz) ----------------------
        {
            const float fMin = 40.0f, fMax = 16000.0f;
            const float ratio = fMax / fMin;
            for (int b = 0; b < kSpecBins; ++b)
            {
                const float f0 = fMin * std::pow (ratio, (float) b / (float) (kSpecBins - 1));
                const float f1 = fMin * std::pow (ratio, (float) (b + 1) / (float) (kSpecBins - 1));
                int k0 = (int) std::lround (f0 / binHz_);
                int k1 = (int) std::lround (f1 / binHz_);
                k0 = std::max (1, std::min (kNumBins - 1, k0));
                k1 = std::max (k0 + 1, std::min (kNumBins - 1, k1));

                float m = 0.0f;
                for (int k = k0; k <= k1; ++k) m = std::max (m, mag_[(size_t) k]);

                const float db  = 20.0f * std::log10 (std::max (m, 1.0e-6f));
                const float tgt = std::max (0.0f, std::min (1.0f, (db + 50.0f) / 50.0f));
                const float k   = (tgt > spec_[b]) ? 0.05f : 0.01f;   // calm display
                spec_[b] += k * (tgt - spec_[b]);
            }
        }

        const int half = 8;
        for (int k = 0; k < kNumBins; ++k)
        {
            const int lo = std::max (0, k - half);
            const int hi = std::min (kNumBins - 1, k + half);
            // Local minimum, not mean: neighbouring tones must not raise the
            // baseline and hide a peak that sits close to them.
            float mn = mag_[(size_t) lo];
            for (int j = lo + 1; j <= hi; ++j) mn = std::min (mn, mag_[(size_t) j]);
            smooth_[(size_t) k] = mn;
        }

        // Long memory of each bin (~120 ms): a feedback mode rises far above
        // its own recent past, while a musical note is steady after its attack.
        for (int k = 0; k < kNumBins; ++k)
        {
            slowMag_[(size_t) k]    += 0.0080f * (mag_[(size_t) k] - slowMag_[(size_t) k]);   // ~80 ms
            slowestMag_[(size_t) k] += 0.0044f * (mag_[(size_t) k] - slowestMag_[(size_t) k]); // ~300 ms
        }

        // Median of the spectrum: how much this peak dominates the whole mix.
        int nb = 0;
        for (int k = 2; k < kNumBins - 2; k += 4) medianBuf_[(size_t) nb++] = mag_[(size_t) k];
        float medianMag = 1.0e-6f;
        if (nb > 8)
        {
            std::nth_element (medianBuf_.begin(), medianBuf_.begin() + nb / 2, medianBuf_.begin() + nb);
            medianMag = std::max (medianBuf_[(size_t) (nb / 2)], 1.0e-9f);
        }

        // A single tone that dwarfs everything else is a howl, not a programme:
        // measure the strongest bin against the strongest bin outside its lobe.
        {
            int   k1 = 0;
            float m1 = 0.0f;
            for (int k = 2; k < kNumBins - 2; ++k)
                if (mag_[(size_t) k] > m1) { m1 = mag_[(size_t) k]; k1 = k; }

            float m2 = 0.0f;
            for (int k = 2; k < kNumBins - 2; ++k)
                if (std::abs (k - k1) > 3) m2 = std::max (m2, mag_[(size_t) k]);

            if (m1 > std::max (m2, 1.0e-9f) * 3.98f)      // +12 dB over the rest
                lonePeakFrame_ = frameCount_;
        }

        const float floorMag = 3.0e-5f;
        for (int k = 2; k < kNumBins - 2; ++k)
        {
            const float m = mag_[(size_t) k];
            const bool strictPeak = m > mag_[(size_t) (k - 1)] && m > mag_[(size_t) (k + 1)];
            const bool plateau    = capturing_
                                 && m >= mag_[(size_t) (k - 1)] && m >= mag_[(size_t) (k + 1)]
                                 && (m > mag_[(size_t) (k - 1)] || m > mag_[(size_t) (k + 1)]);
            bool isPeak = (m >= floorMag && m >= levelGate_) && (strictPeak || plateau);

            if (isPeak)
            {
                const float base = std::max (smooth_[(size_t) k], 1.0e-9f);
                if (20.0f * std::log10 (m / base) >= thresholdFor ((float) k * binHz_, detectThresholdDb()))
                    peakAge_[(size_t) k] = (unsigned short) std::min (60000, (int) peakAge_[(size_t) k] + 1);
                else
                    peakAge_[(size_t) k] = 0;

                const float slowDb = 20.0f * std::log10 (std::max (m, 1.0e-9f)
                                                         / std::max (slowMag_[(size_t) k], 1.0e-9f));
                riseAge_[(size_t) k] = (slowDb > 10.0f)
                    ? (unsigned short) std::min (60000, (int) riseAge_[(size_t) k] + 1) : 0;

            }
            else
            {
                peakAge_[(size_t) k] = 0;
                riseAge_[(size_t) k] = 0;
            }
        }

        constexpr int kMaxCandidates = 16;
        Candidate cand[kMaxCandidates];
        int numCand = 0;

        for (int k = 2; k < kNumBins - 2; ++k)
        {
            const float m = mag_[(size_t) k];
            if (m < floorMag || m < levelGate_) continue;

            const bool strictPeak = m > mag_[(size_t) (k - 1)] && m > mag_[(size_t) (k + 1)];
            const bool plateau    = capturing_
                                 && m >= mag_[(size_t) (k - 1)] && m >= mag_[(size_t) (k + 1)]
                                 && (m > mag_[(size_t) (k - 1)] || m > mag_[(size_t) (k + 1)]);
            if (! strictPeak && ! plateau) continue;

            const float base = std::max (smooth_[(size_t) k], 1.0e-9f);
            const float prominence = 20.0f * std::log10 (m / base);
            const float freqNow = ((float) k) * binHz_;
            if (prominence < thresholdFor (freqNow, detectThresholdDb())) continue;

            const float pm = std::max (prevMag_[(size_t) k], 1.0e-9f);
            const float growth = 20.0f * std::log10 (m / pm);

            const float a = std::log (std::max (mag_[(size_t) (k - 1)], 1.0e-12f));
            const float b = std::log (std::max (m,                        1.0e-12f));
            const float c = std::log (std::max (mag_[(size_t) (k + 1)], 1.0e-12f));
            const float denom = (a - 2.0f * b + c);
            float p = 0.0f;
            if (std::abs (denom) > 1.0e-9f)
                p = 0.5f * (a - c) / denom;
            p = std::max (-0.5f, std::min (0.5f, p));

            const float freq = ((float) k + p) * binHz_;
            if (freq < kMinNotchHz || freq > (float) fs_ * 0.45f) continue;

            int pos = numCand;
            while (pos > 0 && cand[pos - 1].prominence < prominence) --pos;
            if (pos >= kMaxCandidates) continue;
            for (int j = std::min (numCand, kMaxCandidates - 1); j > pos; --j)
                cand[j] = cand[j - 1];
            Candidate cc { freq, prominence, growth, m,
                           estimateQ (k), (int) peakAge_[(size_t) k], k };
            cc.isolation  = isolationDb (freq, m);
            cc.isolated   = cc.isolation >= kIsolationDb;
            const float fastAvg = std::max (slowMag_[(size_t) k],    1.0e-9f);
            const float slowAvg = std::max (slowestMag_[(size_t) k], 1.0e-9f);
            cc.riseAge = riseAge_[(size_t) k];
            cc.g1 = 20.0f * std::log10 (std::max (m, 1.0e-9f) / fastAvg);
            cc.g2 = 20.0f * std::log10 (fastAvg / slowAvg);
            cc.accel = cc.g1 - cc.g2;
            cc.dominance = 20.0f * std::log10 (std::max (m, 1.0e-9f) / medianMag);
            cand[pos] = cc;
            numCand = std::min (numCand + 1, kMaxCandidates);
        }

        // Remember musical fundamentals so their overtones are protected too.
        // With Smart on, the explicit harmonic/isolation checks already shield
        // music, so the reference net is kept high-confidence: only a stable
        // candidate may become a reference. An attack transient can land on
        // any frequency, and remembering it would shadow a real howl sitting
        // within 2.5 % of it for seconds. With Smart off this net is the main
        // music protection, so it stays as sensitive as before.
        const int musicalMinAge = (int) (0.04 * fs_ / kHop);   // ≈ 40 ms
        for (int i = 0; i < numCand && ! capturing_ && smart_; ++i)
        {
            if (cand[i].age < musicalMinAge) continue;
            int cm = 0;
            if (! hasHarmonics (cand[i].freq)
                && ! harmonicSeries (cand[i].freq, cand[i].level, cm)) continue;
            int slot = -1;
            for (int m = 0; m < 6; ++m)
                if (musical_[m].used
                    && std::abs (std::log2 (cand[i].freq / musical_[m].freq)) < 0.03f)
                { slot = m; break; }
            if (slot < 0)
                for (int m = 0; m < 6; ++m) if (! musical_[m].used) { slot = m; break; }
            if (slot >= 0) musical_[slot] = MusicalRef { cand[i].freq, frameCount_, true };
        }
        for (auto& m : musical_)
            if (m.used && (frameCount_ - m.lastSeen) > (long) (1.0 * fs_ / kHop)) m.used = false;

        auto explainedByMusical = [this] (float freq)
        {
            for (const auto& m : musical_)
            {
                if (! m.used) continue;
                const float ratio = freq / std::max (m.freq, 1.0f);
                const int k = (int) std::lround (ratio);
                if (k >= 1 && k <= 24 && std::abs (ratio / (float) k - 1.0f) < 0.025f)
                    return true;
            }
            return false;
        };

        // SMART harmonic gate: the one and only music check, applied first to
        // every candidate and therefore to every tier (soft, fast, hard,
        // static). The SMART switch turns it on/off; CAPTURE bypasses it. It
        // combines the current harmonic series with the remembered fundamentals.
        if (smart_ && ! capturing_)
        {
            for (int i = 0; i < numCand; ++i)
            {
                int cm = 0;
                cand[i].musical = hasHarmonics (cand[i].freq)
                               || harmonicSeries (cand[i].freq, cand[i].level, cm)
                               || explainedByMusical (cand[i].freq);
            }
        }

        // Soft first tier: always-on, shallow, instant attack.
        updateSoftNotches (cand, numCand);
        updateFastNotches (cand, numCand);

        // Third tier is disabled: it never outlived the hard tier and
        // sometimes mis-classified harmonic content.

        // Feedback confirmation
        Candidate confirmed[kMaxCandidates];
        int numConfirmed = 0;
        for (int i = 0; i < numCand; ++i)
        {
            // The one and only harmonic gate was applied at the top of the frame.
            if (cand[i].musical) continue;
            const bool smartActive = smart_ && ! capturing_;
            // The HARD threshold is a real gate for every hard path: a peak
            // must exceed it to become a hard notch. The SOFT threshold only
            // admits candidates; it does not make them hard.
            const bool hardPass = cand[i].prominence
                               >= thresholdFor (cand[i].freq, hardThresholdDb());

            // Level-based evidence is only valid once the programme level is
            // known (see updateProgramLevel). CAPTURE always keeps it open.
            const bool levelOk = capturing_ || programReady_;
            // "Very loud" must also be loud in absolute terms: speech pauses
            // can drive the adaptive programme estimate low and make quiet
            // peaks look urgent.
            const float vLoudFloor  = capturing_ ? 0.0f : 0.020f;   // ≈ −34 dBFS
            const float urgentFloor = capturing_ ? 0.0f : 0.0316f;  // ≈ −30 dBFS
            const float isoNeed = kIsolationDb;   // 15 dB, also in LIVE
            const bool  isoOk     = cand[i].isolation >= isoNeed;

            // A peak climbing fast above its own history is a howl, but a note
            // attack can look the same; without isolation it is not accepted.
            // ~80 ms of sustained climb above the peak's own history.
            const bool expGrow    = hardPass
                                 && isoOk
                                 && cand[i].riseAge >= 60
                                 && cand[i].prominence > 12.0f;

            // A lone, growing peak is the real signature of a feedback mode.
            // Strong evidence (loud/growing) keeps its old sensitivity: SMART
            // adds isolation and music checks to it; with SMART off it stays
            // as responsive as before.
            const bool  isolated  = ! smartActive || isoOk;
            const bool  lone      = isolated;
            // The steady path (sustained/cascade) is the one that used to turn
            // every held musical partial into a hard notch. It requires the
            // peak to be isolated in its octave, unless it is loud in absolute
            // terms too. A masked howl is still caught by the loud/growing
            // paths above.
            const bool  steadyOk  = hardPass
                                 && (isoOk || (levelOk && cand[i].level > vLoudLin_
                                               && cand[i].level > vLoudFloor));
            const bool growing    = hardPass && (isoOk || levelOk) && lone
                                 && cand[i].growth > 1.5f && cand[i].age >= 24;
            const bool veryLoud   = hardPass && lone && levelOk
                                 && cand[i].level > vLoudLin_ && cand[i].level > vLoudFloor
                                 && cand[i].age >= 2;
            const bool urgent     = hardPass && lone && levelOk
                                 && cand[i].level > urgentLin_ && cand[i].level > urgentFloor
                                 && cand[i].age >= 1;
            // Independent of the soft tier: a peak that simply stays there.
            const int sustainedFrames = live_ ? (int) (0.03 * fs_ / kHop)
                                              : (int) (0.10 * fs_ / kHop);
            const bool sustained  = steadyOk && cand[i].age >= sustainedFrames;
            // Soft notches are holding it down but the peak is still loud:
            // escalate to a hard notch. Music (quiet peaks) never gets here.
            const int softIdx = softOverflowIndex (cand[i].freq);
            // Escalate only after the soft notch has survived a moment:
            // steady musical peaks are evicted from the soft tier long before.
            const bool cascade = (softIdx >= 0)
                              && (soft_[softIdx].lock >= (int) softCascadeFrames())
                              && hardPass
                              && (cand[i].level > 0.005f)
                              && steadyOk;

            cand[i].escalated = growing || veryLoud || urgent || cascade;

            if (cascade)
            {
                cand[i].cascade = true;
                // The soft stage has been tracking this peak for several frames,
                // so its frequency is more accurate than a single-frame estimate.
                cand[i].armFreq = soft_[softIdx].freq;
            }
            if (growing || veryLoud || urgent || sustained || cascade || expGrow)
                confirmed[numConfirmed++] = cand[i];
        }

        if (numConfirmed > 0)
        {
            lastFeedbackFrame_ = frameCount_;
            float lv = 0.0f;
            for (int i = 0; i < numConfirmed; ++i) lv = std::max (lv, confirmed[i].level);
            lastFeedbackLevel_ = lv;
        }

        if (capturing_)
            detectBroadHumps();

        // ---- notch allocation --------------------------------------------
        bool matched[kMaxNotches] = {};
        float maxProm = 0.0f;
        int newAllocations = 0;

        for (int i = 0; i < numConfirmed && hardEnabled(); ++i)
        {
            maxProm = std::max (maxProm, confirmed[i].prominence);

            int best = -1;
            float bestDist = 1.0e9f;
            for (int n = 0; n < kMaxNotches; ++n)
            {
                if (! notches_[n].active) continue;
                const float dist = std::abs (std::log2 (confirmed[i].freq
                                                        / std::max (notches_[n].freq, 1.0f)));
                if (dist < bestDist) { bestDist = dist; best = n; }
            }

            if (best >= 0 && bestDist < 0.10f)
            {
                // If the frequency is held by a static (third-tier) notch the
                // peak has escalated — move it into a hard slot at full depth.
                if (best >= kHardSlots && confirmed[i].escalated)
                {
                    int freeHard = -1;
                    for (int n = 0; n < kHardSlots; ++n)
                        if (! notches_[n].active) { freeHard = n; break; }

                    if (freeHard >= 0)
                    {
                        notches_[freeHard] = notches_[best];
                        notches_[freeHard].isStatic = false;   // it lives in a hard slot now
                        notches_[freeHard].depthLimit = 1.0f;
                        notches_[freeHard].depthFactor = std::min (1.0f, notches_[freeHard].depthFactor + 0.3f);
                        notches_[best] = NotchFilter {};
                        best = freeHard;
                        matched[best] = true;
                    }
                }

                NotchFilter& nb = notches_[best];

                // Locked: the notch is frozen, no refresh and no deepening.
                if (nb.locked || nb.manual)
                {
                    // Locked or user-owned: no refresh, no boost, no release.
                    matched[best] = true;
                    continue;
                }

                // The peak is back at a frequency we already cut: deepen that
                // notch by 6 dB, at most twice.
                if (nb.boostCount < 2
                    && nb.enabled
                    && (frameCount_ - nb.lastBoost) > (long) (1.0 * fs_ / kHop)
                    && nb.depthScale > 0.9f
                    && confirmed[i].level > levelGate_ * 2.0f)
                {
                    nb.extraDb   -= 6.0f;
                    ++nb.boostCount;
                    nb.lastBoost  = frameCount_;
                    // Third time the same mode comes back: also widen the bell,
                    // so the loop cannot slip past the notch skirts.
                    if (nb.boostCount >= 2 && ! nb.manual)
                        nb.qTarget = std::max (4.0f, nb.qTarget * 0.70f);
                }

                nb.lastSeen   = frameCount_;
                nb.prominence = confirmed[i].prominence;
                nb.depthTarget = 1.0f;
                nb.release     = false;
                matched[best] = true;
                continue;
            }

            // A peak just outside an existing notch is the loop escaping through
            // the notch skirt. Grow that notch to cover both instead of adding a
            // second one — otherwise the two would chase each other forever.
            if (best >= 0 && bestDist < 0.15f && ! notches_[best].manual)
            {
                // A peak next to the notch (same mode, slightly shifted) widens
                // the bell. The centre never moves: a placed notch is fixed.
                NotchFilter& nt = notches_[best];
                nt.qTarget    = std::max (capturing_ ? 4.0f : 8.0f,
                                          std::min (12.0f, nt.qTarget) * 0.85f);
                nt.lastSeen   = frameCount_;
                nt.prominence = std::max (nt.prominence, confirmed[i].prominence);
                nt.depthTarget = 1.0f;
                nt.release     = false;
                matched[best] = true;
                continue;
            }

            if (newAllocations >= 2) continue;
            if (isHarmonicOfCandidate (confirmed[i].freq, confirmed, numConfirmed))
                continue;

            int slot = -1;
            for (int n = 0; n < kHardSlots; ++n)
                if (! notches_[n].active) { slot = n; break; }

            if (slot < 0)
            {
                // Overflow only in Live, or when the hard bank is frozen — a
                // fully fixed bank still needs room for something new, while
                // Studio must not pile notches into the static slots.
                bool frozen = false;
                for (int n = 0; n < kHardSlots; ++n)
                    if (notches_[n].active && notches_[n].locked) { frozen = true; break; }

                if (! capturing_ && (live_ || frozen))
                    for (int n = kHardSlots; n < kMaxNotches; ++n)
                        if (! notches_[n].active) { slot = n; break; }
            }

            if (slot < 0)
            {
                // Steal the weakest *unlocked* hard notch; frozen ones are safe.
                int weakest = -1;
                for (int n = 0; n < kHardSlots; ++n)
                {
                    if (notches_[n].locked || notches_[n].manual) continue;
                    if (weakest < 0 || notches_[n].prominence < notches_[weakest].prominence)
                        weakest = n;
                }
                if (weakest < 0) continue;
                if (confirmed[i].prominence < notches_[weakest].prominence + 6.0f)
                    continue;
                slot = weakest;
            }

            const float fNew = (confirmed[i].cascade && confirmed[i].armFreq > 0.0f)
                                 ? confirmed[i].armFreq : confirmed[i].freq;

            NotchFilter& nt = notches_[slot];
            nt.isStatic   = (slot >= kHardSlots);
            nt.active     = true;
            if (nt.id == 0) nt.id = nextId_++;
            nt.locked     = false;          // movable while capturing, locked on exit
            nt.manual     = false;
            nt.freq       = fNew;
            nt.target     = fNew;
            nt.q          = capturing_ ? std::min (10.0f, defaultQ (fNew)) : defaultQ (fNew);
            nt.qTarget    = nt.q;
            nt.lock         = 0;
            nt.refMag       = confirmed[i].level;
            nt.peakMax      = confirmed[i].level;
            nt.firstSeen    = frameCount_;
            nt.fromFeedback = true;   // it passed the evidence gate
            nt.depthLimit   = nt.isStatic ? kStaticDepthFactor : 1.0f;
            nt.depthFactor  = nt.depthLimit;           // Depth is the real depth
            nt.depthScale   = 0.0f;      // ramp in over ~50 ms
            nt.depthTarget  = 1.0f;
            nt.release      = false;
            nt.lastSeen     = frameCount_;
            nt.prominence = confirmed[i].prominence;
            matched[slot] = true;
            ++newAllocations;
        }

        // Stale notches are handled by maintainNotches() (graceful fade).
        recomputeNotchCoeffs();
        recomputeSoftCoeffs();
        recomputeFastCoeffs();
        recomputeHum();
        recomputeHighPass();
        updateActiveCount();

        const float target = std::min (1.0f, maxProm / 30.0f);
        activity_ += 0.25f * (target - activity_);

        std::copy (mag_.begin(), mag_.end(), prevMag_.begin());
        ++frameCount_;
    }

    // Re-centre active notches on the strongest nearby peak, tighten Q, and
    // fade notches that are no longer needed.
    // Broad room humps: bands that sit above their neighbours for a while.
    // Used only while capturing, where a wrong notch costs nothing.
    void detectBroadHumps()
    {
        auto bandHz = [] (int b) { return 95.0f * std::pow (2.0f, (float) b / 6.0f); };

        for (int b = 0; b < kHumpBands; ++b)
        {
            const int k0 = (int) std::lround (bandHz (b) / binHz_);
            const int k1 = (int) std::lround (bandHz (b + 1) / binHz_);
            float sum = 0.0f; int cnt = 0;
            for (int k = std::max (2, k0); k <= std::min (kNumBins - 3, k1); ++k) { sum += mag_[(size_t) k]; ++cnt; }
            const float e = cnt > 0 ? sum / (float) cnt : 0.0f;
            humpEnergy_[b] += 0.05f * (e - humpEnergy_[b]);
        }

        for (int b = 0; b < kHumpBands; ++b)
        {
            float nb = 0.0f; int n = 0;
            for (int j = b - 7; j <= b + 7; ++j)
            {
                if (j < 0 || j >= kHumpBands || std::abs (j - b) <= 2) continue;
                nb += humpEnergy_[j]; ++n;
            }
            if (n == 0) continue;
            nb /= (float) n;
            const float excess = 20.0f * std::log10 (std::max (humpEnergy_[b], 1.0e-9f)
                                                     / std::max (nb, 1.0e-9f));
            const bool hot = excess > 9.0f && humpEnergy_[b] > levelGate_ * 4.0f;
            humpAge_[b] = hot ? (unsigned short) std::min (60000, (int) humpAge_[b] + 1) : 0;
        }

        const int need = (int) (1.5 * fs_ / kHop);
        for (int b = 0; b < kHumpBands; ++b)
        {
            if (humpAge_[b] < need) continue;

            const float f = 95.0f * std::pow (2.0f, ((float) b + 0.5f) / 6.0f);
            if (f < kMinNotchHz || f > 8000.0f) continue;

            bool covered = false;
            for (auto& n : notches_)
                if (n.active && std::abs (std::log2 (f / std::max (n.freq, 1.0f))) < 0.06f)
                { covered = true; break; }
            if (covered) continue;

            int slot = -1;
            for (int n = 0; n < kHardSlots; ++n) if (! notches_[n].active) { slot = n; break; }
            if (slot < 0) continue;

            NotchFilter& nt = notches_[slot];
            nt = NotchFilter {};
            nt.active       = true;
            nt.id           = nextId_++;
            nt.freq         = nt.target = f;
            nt.q            = nt.qTarget = 4.5f;   // broad hump → broad notch
            nt.depthLimit   = 1.0f;
            nt.depthFactor  = 0.9f;
            nt.depthTarget  = 1.0f;
            nt.fromFeedback = true;
            nt.firstSeen    = frameCount_;
            nt.locked       = false;
            ++capturedCount_;
            humpAge_[b] = 0;
        }
    }

    void maintainNotches()
    {
        for (int n = 0; n < kMaxNotches; ++n)
        {
            NotchFilter& nt = notches_[n];
            if (! nt.active || nt.locked || nt.manual || ! nt.enabled) continue;

            const int lo = std::max (2, (int) (nt.freq * 0.94f / binHz_));
            const int hi = std::min (kNumBins - 3, (int) (nt.freq * 1.06f / binHz_));

            const int k0 = std::max (2, std::min (kNumBins - 3, (int) std::lround (nt.freq / binHz_)));
            const float m0 = mag_[(size_t) k0];

            int bestK = -1;
            float bestM = 0.0f;
            for (int k = lo; k <= hi; ++k)
                if (mag_[(size_t) k] > bestM) { bestM = mag_[(size_t) k]; bestK = k; }

            // Do not chase a weaker neighbouring sidelobe.
            if (bestK >= 0 && bestM < m0 * 0.95f) { bestK = k0; bestM = m0; }

            float prominence = 0.0f;
            if (bestK >= 0)
            {
                const float base = std::max (smooth_[(size_t) bestK], 1.0e-9f);
                prominence = 20.0f * std::log10 (std::max (bestM, 1.0e-9f) / base);
            }

            // A real peak: loud enough and clearly above its neighbourhood.
            const bool stillThere = (bestK > 0)
                                  && (bestM >= levelGate_ * 0.7f)
                                  && (prominence > 3.0f);

            if (stillThere)
            {
                const float a = std::log (std::max (mag_[(size_t) (bestK - 1)], 1.0e-12f));
                const float b = std::log (std::max (bestM,                       1.0e-12f));
                const float c = std::log (std::max (mag_[(size_t) (bestK + 1)], 1.0e-12f));
                const float denom = a - 2.0f * b + c;
                float p = 0.0f;
                if (std::abs (denom) > 1.0e-9f) p = 0.5f * (a - c) / denom;
                p = std::max (-0.5f, std::min (0.5f, p));

                // Do NOT chase the peak: suppressing the centre makes the loop
                // wander onto the notch skirts, and following them would walk
                // the notch away from the real howl. The centre stays put; a
                // genuinely new frequency is picked up by a new notch instead.
                nt.lastSeen    = frameCount_;
                nt.prominence  = prominence;
                nt.depthTarget = 1.0f;      // ramp handled in recomputeNotchCoeffs
                nt.release     = false;

                // Width servo. If the offending peak is still clearly above
                // the level gate the notch is too narrow → widen. Once the
                // peak is far down, tighten a little at a time.
                // Still not suppressed → deepen first, widen only after the
                // depth ceiling is reached.
                if (bestM > levelGate_ * 4.0f)
                {
                    if (nt.depthFactor < nt.depthLimit - 1.0e-3f)
                        nt.depthFactor = std::min (nt.depthLimit, nt.depthFactor + 0.04f);
                    else if (fixedQ_ <= 0.0f)
                        nt.qTarget = std::max (capturing_ ? 4.0f : 8.0f,
                                               nt.qTarget * 0.90f);
                }
                else if (bestM < levelGate_ * 0.5f)
                {
                    nt.qTarget = std::min (16.0f, nt.qTarget * 1.008f);
                }

                nt.refMag  = bestM;
                nt.peakMax = std::max (nt.peakMax, bestM);


                // A notch that was never backed by loud/growing evidence and
                // has stayed quiet for a long time is holding a musical tone,
                // not feedback → release it (independent of the Hold time).
                if (! nt.fromFeedback
                    && (frameCount_ - nt.firstSeen) > (long) (20.0 * fs_ / kHop)
                    && nt.peakMax < 0.10f)
                {
                    nt.depthTarget = 0.0f;
                    nt.release     = true;
                }
            }
            else
            {
                // Keep the notch for the user-selected hold time before it
                // starts to fade, so a stabilised loop does not re-ignite.
                const long holdFrames = (long) (holdMinutes_ * 60.0 * fs_ / kHop);
                if ((frameCount_ - nt.lastSeen) > holdFrames)
                {
                    nt.depthTarget = 0.0f;
                    nt.release     = true;
                }
            }
        }

        // Merge notches that converged onto the same frequency — a stack of
        // deep notches at one spot only adds phase shift and can destabilise
        // the loop.
        for (int i = 0; i < kMaxNotches; ++i)
        {
            if (! notches_[i].active) continue;
            for (int j = i + 1; j < kMaxNotches; ++j)
            {
                if (! notches_[j].active) continue;
                const float d = std::abs (std::log2 (notches_[i].freq
                                                     / std::max (notches_[j].freq, 1.0f)));
                const bool sameTier = (i < kHardSlots) == (j < kHardSlots);
                const bool pinned   = notches_[i].manual || notches_[j].manual
                                   || notches_[i].locked || notches_[j].locked;
                // Manual notches must stack, not disappear into each other.
                if (sameTier && ! pinned && d < 0.06f)
                {
                    if (notches_[i].prominence >= notches_[j].prominence)
                        notches_[j] = NotchFilter {};
                    else
                    {
                        notches_[i] = notches_[j];
                        notches_[j] = NotchFilter {};
                    }
                }
            }
        }

        recomputeNotchCoeffs();
        recomputeSoftCoeffs();
        recomputeFastCoeffs();
        recomputeHum();
        recomputeHighPass();
        updateActiveCount();
    }

    // First tier: up to six shallow, always-moving notches. Cheap and fast
    // (instant attack, 100 ms hold, 250 ms release) so a growing peak is
    // taken down a few dB before the hard stage has to act.
    void updateSoftNotches (const Candidate* cand, int n)
    {
        if (capturing_) return;      // ring-out: hard notches only
        if (! softEnabled())         // threshold at max → no new soft notches
            return;

        bool used[kSoftNotches] = {};
        int assigned = 0;

        for (int i = 0; i < n && assigned < kSoftNotches; ++i)
        {
            // Already handled by a hard notch → skip.
            bool covered = false;
            for (int h = 0; h < kMaxNotches; ++h)
                if (notches_[h].active
                    && std::abs (std::log2 (cand[i].freq / notches_[h].freq)) < 0.10f)
                { covered = true; break; }
            if (covered) continue;

            int best = -1;
            float bestDist = 1.0e9f;
            for (int s2 = 0; s2 < kSoftNotches; ++s2)
            {
                if (! soft_[s2].active || used[s2]) continue;
                const float d = std::abs (std::log2 (cand[i].freq / soft_[s2].freq));
                if (d < 0.12f && d < bestDist) { bestDist = d; best = s2; }
            }

            if (best < 0)
                for (int s2 = 0; s2 < kSoftNotches; ++s2)
                    if (! soft_[s2].active && ! used[s2]) { best = s2; break; }

            if (best < 0)
            {
                long oldest = -1; int idx = -1;
                for (int s2 = 0; s2 < kSoftNotches; ++s2)
                    if (! used[s2] && (idx < 0 || soft_[s2].lastSeen < oldest))
                    { oldest = soft_[s2].lastSeen; idx = s2; }
                if (idx < 0) continue;
                best = idx;
            }

            used[best] = true;
            SoftNotch& sn = soft_[best];
            const bool isNew = ! sn.active;
            if (! sn.enabled) continue;

            // The harmonic gate has already marked musical candidates above;
            // isolation is a base requirement for the soft tier too, so a
            // musical partial never fills the eight soft slots (or feeds static
            // promotions). CAPTURE may take anything.
            const float isoNeed = kIsolationDb;   // 15 dB, also in LIVE
            if (cand[i].musical
                || (! capturing_ && cand[i].isolation < isoNeed)
                || cand[i].age < 8                       // ignore transients
                || cand[i].prominence < thresholdFor (cand[i].freq, softThresholdDb()))
            {
                used[best] = false;
                continue;
            }

            if (isNew)
            {
                sn = SoftNotch {};
                sn.active = true;
                sn.q = 5.0f;
                sn.freq = cand[i].freq;      // start on target, never sweep
                sn.target = cand[i].freq;
                sn.id = nextId_++;
                sn.wasIsolated = cand[i].isolated;
                sn.prominence  = cand[i].prominence;

                // If the same hum returns after the soft notch released, carry
                // its accumulated persistence over instead of restarting.
                for (auto& m : softMem_)
                    if (m.used && std::abs (std::log2 (cand[i].freq / std::max (m.freq, 1.0f))) < 0.10f)
                    { sn.lock = m.lock; m.used = false; break; }
            }

            if (! sn.locked && ! sn.manual)
                sn.target += 0.10f * (cand[i].freq - sn.target);   // steady tracking
            sn.prominence = cand[i].prominence;

            const bool strained = sn.depth >= 0.99f
                && cand[i].prominence >= thresholdFor (cand[i].freq, staticThresholdDb());
            sn.strain = strained ? std::min (sn.strain + 1, 100000) : 0;
            if (live_ && staticEnabled() && ! sn.promoted && ! sn.manual
                && sn.strain >= (int) (0.8 * fs_ / kHop))
            {
                sn.promoted = true;
                placeStaticNotch (cand[i].freq, cand[i].level);
            }
            sn.lastSeen = frameCount_;
            sn.level    = cand[i].level;
            {
                const float up = (float) kHop / (float) (fs_ * 0.010);   // 10 ms
                sn.depth = std::min (1.0f, sn.depth + up);
            }

            // "Caught → released → caught again" within 3 s: this frequency
            // keeps coming back, so give it a static notch immediately.
            if (live_ && staticEnabled() && ! sn.promoted && ! sn.manual)
            {
                for (const auto& e : softEvents_)
                    if (e.used
                        && (frameCount_ - e.frame) < (long) (3.0 * fs_ / kHop)
                        && std::abs (std::log2 (cand[i].freq / std::max (e.freq, 1.0f))) < 0.09f)
                    {
                        sn.promoted = true;
                        placeStaticNotch (cand[i].freq, cand[i].level);
                        break;
                    }
            }
            sn.lock     = std::min (sn.lock + 1, 100000);
            ++assigned;

            // Hand-over: soft has been holding this peak for 1.5 s, so it is a
            // resonance rather than a note (the soft tier only engages when the
            // peak is not a steady musical tone).
            // (soft -> static hand-over disabled together with the third tier)

        }

        const long  holdFrames = (long) (0.10 * fs_ / kHop);
        const float relInc     = (float) kHop / (float) (fs_ * 0.60);   // 600 ms

        for (auto& m : softMem_)
            if (m.used && (frameCount_ - m.lastSeen) > (long) (5.0 * fs_ / kHop))
                m.used = false;

        for (auto& e : softEvents_)
            if (e.used && (frameCount_ - e.frame) > (long) (6.0 * fs_ / kHop))
                e.used = false;

        for (int s2 = 0; s2 < kSoftNotches; ++s2)
        {
            SoftNotch& sn = soft_[s2];
            if (! sn.active) continue;
            if (sn.locked) continue;       // frozen by the user
            if (sn.manual) continue;       // user-owned: stays until cleared
            if (! sn.enabled) continue;    // switched off by the user
            if (used[s2]) continue;

            sn.lock = 0;
            if ((frameCount_ - sn.lastSeen) <= holdFrames) continue;

            sn.depth -= relInc;
            if (sn.depth <= 0.002f)
            {
                for (auto& e : softEvents_)
                    if (! e.used) { e = SoftEvent { sn.freq, frameCount_, true }; break; }

                for (auto& m : softMem_)
                    if (! m.used)
                    { m = SoftMemory { sn.freq, sn.lock, frameCount_, true }; break; }
                sn = SoftNotch {};
            }
        }
    }

    // ---- third tier ------------------------------------------------------
    long softCascadeFrames() const
    {
        return (long) (0.04 * fs_ / kHop);         // soft must survive this long
    }

    long softToStaticFrames() const
    {
        return (long) (1.0 * fs_ / kHop);          // soft → static
    }

    long staticToHardFrames() const
    {
        return (long) (1.0 * fs_ / kHop);          // static → hard
    }

    long staticFrames() const
    {
        return (long) (1.5 * fs_ / kHop);          // 1.5 s
    }

    // A musical note has overtones; a howling mode does not.
    bool isMusicalTone (float freq) const
    {
        const float binF = freq / binHz_;
        const int   k0   = (int) std::lround (binF);
        if (k0 < 2 || k0 >= kNumBins - 2) return false;

        auto localMax = [this] (int k) -> bool
        {
            if (k < 2 || k >= kNumBins - 2) return false;
            const float m = mag_[(size_t) k];
            return m >= mag_[(size_t) (k - 1)] && m >= mag_[(size_t) (k + 1)]
                && m >= mag_[(size_t) (k - 2)] && m >= mag_[(size_t) (k + 2)];
        };

        float F = 0.0f;
        for (int j = k0 - 1; j <= k0 + 1; ++j) F = std::max (F, mag_[(size_t) j]);
        if (F < levelGate_) return false;

        int strong = 0;
        for (int h = 2; h <= 6; ++h)
        {
            const int k = (int) std::lround (binF * (float) h);
            if (k < 2 || k >= kNumBins - 2) break;
            if (! localMax (k)) continue;              // skirts of other tones don't count
            float m = 0.0f;
            for (int j = k - 1; j <= k + 1; ++j) m = std::max (m, mag_[(size_t) j]);
            if (m > F * 0.15f && m > levelGate_) ++strong;
        }

        // The peak may itself be an overtone of a lower note.
        for (int d = 2; d <= 3; ++d)
        {
            const int k = (int) std::lround (binF / (float) d);
            if (k < 2 || k >= kNumBins - 2) continue;
            if (! localMax (k)) continue;
            float m = 0.0f;
            for (int j = k - 1; j <= k + 1; ++j) m = std::max (m, mag_[(size_t) j]);
            if (m > F * 0.5f) return true;
        }

        return strong >= 3;
    }

    bool hasHarmonics (float freq) const
    {
        const float binF = freq / binHz_;
        const int   k0   = (int) std::lround (binF);
        if (k0 < 2 || k0 >= kNumBins - 2) return false;

        float fMag = 0.0f;
        for (int j = k0 - 1; j <= k0 + 1; ++j) fMag = std::max (fMag, mag_[(size_t) j]);

        // A real overtone must be both prominent and not ridiculously weaker
        // than the fundamental; window leakage alone must not count.
        // Only a harmonic that is reasonably close in level makes this a
        // musical note; faint distortion products of a howl must not.
        const float floorMag = std::max (fMag * 0.15f, levelGate_ * 4.0f);

        // The overtone may sit between bins, so look for a local maximum
        // within a couple of bins of the exact multiple.
        auto isOvertone = [&] (int kHint) -> bool
        {
            for (int k = std::max (2, kHint - 2); k <= std::min (kNumBins - 3, kHint + 2); ++k)
            {
                const float c0 = mag_[(size_t) k];
                if (c0 < floorMag) continue;
                if (c0 >= mag_[(size_t) (k - 1)] && c0 >= mag_[(size_t) (k + 1)]
                    && c0 >= mag_[(size_t) (k - 2)] && c0 >= mag_[(size_t) (k + 2)])
                    return true;
            }
            return false;
        };

        // A musical note carries a *series* of overtones; a single coincidental
        // partial (two feedback tones at 1:2 / 1:3) must not qualify.
        int overtones = 0;
        for (int h = 2; h <= 8; ++h)
            if (isOvertone ((int) std::lround (binF * (float) h))) ++overtones;
        return overtones >= 2;
    }

    bool coveredByHard (float freq) const
    {
        for (int n = 0; n < kHardSlots; ++n)
            if (notches_[n].active
                && std::abs (std::log2 (freq / std::max (notches_[n].freq, 1.0f))) < 0.05f)
                return true;
        return false;
    }

    void placeStaticNotch (float freq, float level)
    {
        if (coveredByHard (freq)) return;

        int slot = -1;
        for (int n = kHardSlots; n < kMaxNotches; ++n)
            if (! notches_[n].active) { slot = n; break; }
        if (slot < 0) return;

        NotchFilter& nt = notches_[slot];
        nt.active       = true;
        if (nt.id == 0) nt.id = nextId_++;
        nt.locked       = false;
        nt.manual       = false;
        nt.freq         = freq;
        nt.target       = freq;
        nt.q            = defaultQ (freq);
        nt.qTarget      = nt.q;
        nt.depthLimit   = kStaticDepthFactor;         // gentler than a hard notch
        nt.depthFactor  = nt.depthLimit;              // Depth is the real depth
        nt.depthScale   = 0.0f;
        nt.depthTarget  = 1.0f;
        nt.release      = false;
        nt.fromFeedback = true;                       // keep for the full hold time
        nt.peakMax      = level;
        nt.firstSeen    = frameCount_;
        nt.lastSeen     = frameCount_;
        nt.prominence   = 20.0f;
        nt.isStatic     = true;
    }

    int softOverflowIndex (float freq) const
    {
        for (int s = 0; s < kSoftNotches; ++s)
        {
            const SoftNotch& sn = soft_[s];
            if (! sn.active || sn.depth < 0.95f || sn.lock < kHardThresholdFrames)
                continue;
            if (std::abs (std::log2 (freq / std::max (sn.freq, 1.0f))) < 0.10f)
                return s;
        }
        return -1;
    }

    bool isHarmonicOfCandidate (float freq, const Candidate* conf, int n) const
    {
        for (int i = 0; i < n; ++i)
        {
            const float f0 = conf[i].freq;
            if (f0 < 20.0f || f0 >= freq * 0.9f) continue;
            const float ratio = freq / f0;
            const int k = (int) std::lround (ratio);
            if (k < 2 || k > 16) continue;
            if (std::abs (ratio / (float) k - 1.0f) < 0.02f)
                return true;
        }
        return false;
    }

    bool isSeenBefore (float freq) const
    {
        for (int n = 0; n < kMaxNotches; ++n)
            if (notches_[n].active)
            {
                const float dist = std::abs (std::log2 (freq / std::max (notches_[n].freq, 1.0f)));
                if (dist < 0.03f) return true;
            }
        return false;
    }

    void recomputeNotchCoeffs()
    {
        const float gDb = depthGainDb();
        for (int n = 0; n < kMaxNotches; ++n)
        {
            NotchFilter& nt = notches_[n];
            if (! nt.active) continue;
            if (! nt.enabled) { mix_[n] = 0.0f; continue; }

            if (nt.locked || nt.manual)
            {
                nt.q += 0.30f * (nt.qTarget - nt.q);      // follow a widened Q
                nt.q  = std::max (1.0f, std::min (20.0f, nt.q));
            }
            else
            {
            nt.freq += 0.35f * (nt.target - nt.freq);
            nt.q    += 0.30f * (nt.qTarget - nt.q);
            nt.q     = std::max (1.0f, std::min (20.0f, nt.q));

            // Depth ramp: ~50 ms in, ~4 s out.
            const float upPerFrame   = (float) kHop / (float) (fs_ * 0.050);
            const float downPerFrame = (float) kHop / (float) (fs_ * 4.0);
            const float target = nt.release ? 0.0f : nt.depthTarget;

            if (nt.depthScale < target)
                nt.depthScale = std::min (target, nt.depthScale + upPerFrame);
            else if (nt.depthScale > target)
                nt.depthScale = std::max (target, nt.depthScale - downPerFrame);

            if (nt.release && nt.depthScale <= 0.001f)
            {
                nt = NotchFilter {};
                continue;
            }
            }

            const float g   = nt.depthManual
                            ? nt.manualDepthDb * std::max (0.0f, std::min (1.0f, nt.depthScale))
                            : (gDb * nt.depthFactor + nt.extraDb * depth_)
                            * std::max (0.0f, std::min (1.0f, nt.depthScale));
            const float amp = std::pow (10.0f, g / 20.0f);      // residual at centre
            coeffs_[n] = makeNotch (fs_, (double) nt.freq, (double) nt.q);
            mix_[n]    = std::max (0.0f, std::min (0.99999f, 1.0f - amp));
        }
    }

    void recomputeFastCoeffs()
    {
        const float gDb = depthGainDb();
        for (int i = 0; i < kFastNotches; ++i)
        {
            FastNotch& f = fast_[i];
            if (! f.active || f.depth < 0.001f || ! f.enabled)
            {
                fastMix_[i] = 0.0f;
                fastCoeffs_[i] = BiquadCoeffs {};
                continue;
            }
            const float g   = gDb * std::max (0.0f, std::min (1.0f, f.depth));
            const float amp = std::pow (10.0f, g / 20.0f);
            fastCoeffs_[i] = makeNotch (fs_, (double) f.freq, (double) f.q);
            fastMix_[i]    = std::max (0.0f, std::min (0.99999f, 1.0f - amp));
        }
    }

    // Fast narrow first line for Live: instant catch, 1 s release.
    void updateFastNotches (const Candidate* cand, int n)
    {
        if (capturing_) return;      // ring-out: hard notches only
        const float up   = (float) kHop / (float) (fs_ * 0.008);   // 8 ms attack
        const float down = (float) kHop / (float) (fs_ * 1.0);     // 1 s release

        for (auto& f : fast_)
        {
            if (! f.active) continue;
            if (! f.enabled)
            {
                f.depth = std::max (0.0f, f.depth - down);
                if (f.depth <= 0.001f) f = FastNotch {};
                continue;
            }
            if ((frameCount_ - f.lastSeen) > (long) (0.25 * fs_ / kHop))
                f.depth = std::max (0.0f, f.depth - down);
            else
                f.depth = std::min (1.0f, f.depth + up);
            if (f.depth <= 0.001f) f = FastNotch {};
        }

        if (! live_ || capturing_ || ! capturedOnce_ || ! fastEnabled()) return;

        for (int i = 0; i < n; ++i)
        {
            const float isoNeed = live_ ? 8.0f : kIsolationDb;
            if (cand[i].musical) continue;
            if (cand[i].isolation < isoNeed || cand[i].age < 8) continue;
            if (cand[i].prominence < thresholdFor (cand[i].freq, fastThrDb_)) continue;
            if (cand[i].dominance < 6.0f) continue;

            // already held by a fast notch?
            bool held = false;
            for (auto& f : fast_)
                if (f.active && f.enabled && std::abs (std::log2 (cand[i].freq / f.freq)) < 0.08f)
                {
                    // allow a small recentre while the resonance is still there
                    if (std::abs (std::log2 (cand[i].freq / f.freq)) < 0.05f)
                        f.freq += 0.30f * (cand[i].freq - f.freq);
                    f.lastSeen = frameCount_;
                    held = true;
                    break;
                }
            if (held) continue;

            // A permanent notch normally covers the frequency — but if the
            // peak is still strong the fixed notch is not enough, and the fast
            // tier is exactly the layer that may act on top of it.
            bool covered = false;
            for (auto& nt : notches_)
                if (nt.active && std::abs (std::log2 (cand[i].freq / nt.freq)) < 0.10f)
                { covered = true; break; }

            const bool strong = cand[i].level > vLoudLin_
                             || cand[i].prominence > thresholdFor (cand[i].freq, hardThresholdDb()) + 6.0f;
            if (covered && ! strong) continue;

            int slot = -1;
            for (int k = 0; k < kFastNotches; ++k) if (! fast_[k].active) { slot = k; break; }
            if (slot < 0)
            {
                // replace the one that has been idle longest
                long oldest = 0;
                for (int k = 1; k < kFastNotches; ++k)
                    if (fast_[k].lastSeen < fast_[oldest].lastSeen) oldest = k;
                slot = oldest;
            }

            FastNotch& f = fast_[slot];
            f = FastNotch {};
            f.active   = true;
            f.id       = nextId_++;
            f.freq     = cand[i].freq;
            // Narrow in the mids/highs, but never narrower than ~15 Hz below
            // ~600 Hz: at 180-200 Hz a Q=40 notch is 5-10 Hz, less than one
            // 4096-pt FFT bin (11.7 Hz), so it could miss a drifting mode.
            const float qLo = std::max (6.0f, std::min (20.0f, cand[i].freq / 20.0f));
            const float qHi = std::min (40.0f, std::max (qLo, cand[i].freq / 15.0f));
            f.q        = std::max (qLo, std::min (qHi, cand[i].qEst));
            f.depth    = 0.0f;
            f.lastSeen = frameCount_;
        }
    }

    void recomputeHighPass()
    {
        // 4th-order Butterworth high-pass at 100 Hz (two biquads, 24 dB/oct).
        const double w0 = 2.0 * M_PI * 100.0 / fs_;
        const double cw = std::cos (w0);
        const double qs[2] = { 0.541196100146197, 1.306562964876377 };

        for (int i = 0; i < 2; ++i)
        {
            const double alpha = std::sin (w0) / (2.0 * qs[i]);
            const double a0 = 1.0 + alpha;
            const double inv = 1.0 / a0;

            hpCoeffs_[i].b0 = (1.0 + cw) * 0.5 * inv;
            hpCoeffs_[i].b1 = -(1.0 + cw) * inv;
            hpCoeffs_[i].b2 = (1.0 + cw) * 0.5 * inv;
            hpCoeffs_[i].a1 = -2.0 * cw * inv;
            hpCoeffs_[i].a2 = (1.0 - alpha) * inv;
        }
    }

    void recomputeHum()
    {
        if (! hum50_) { humMix_ = 0.0f; return; }

        const float g   = -55.0f * 0.8f;   // 50 Hz notch: independent of Depth
        const float amp = std::pow (10.0f, g / 20.0f);
        humCoeffs_ = makeNotch (fs_, 50.0, 20.0);
        humMix_    = std::max (0.0f, std::min (0.9999f, 1.0f - amp));
    }

    void recomputeSoftCoeffs()
    {
        const float gDb = softDepthDb();
        for (int n = 0; n < kSoftNotches; ++n)
        {
            SoftNotch& sn = soft_[n];
            if (! sn.active) continue;
            if (! sn.enabled) { softMix_[n] = 0.0f; continue; }

            sn.freq += 0.5f * (sn.target - sn.freq);
            softCoeffs_[n] = makeNotch (fs_, (double) sn.freq, (double) sn.q);

            const float g   = sn.depthManual
                            ? sn.manualDepthDb
                            : gDb * std::max (0.0f, std::min (1.0f, sn.depth));
            const float amp = std::pow (10.0f, g / 20.0f);
            softMix_[n]     = std::max (0.0f, std::min (0.9999f, 1.0f - amp));
        }
    }

    void updateActiveCount()
    {
        int c = 0;
        for (int n = 0; n < kMaxNotches; ++n)
            if (notches_[n].active) ++c;
        activeCount_ = c;
    }

    inline float processLimiter (int ch, float x) noexcept
    {
        LimiterState& st = limiterState_[(size_t) std::min (ch, kMaxChannels - 1)];

        const float absX = std::abs (x);
        const float attack  = 0.60f;
        const float release = 0.0008f;
        const float coef = (absX > st.env) ? attack : release;
        st.env += coef * (absX - st.env);

        constexpr float threshold = 0.891f;
        float g = 1.0f;
        if (st.env > threshold) g = threshold / st.env;

        if (g < st.gain) st.gain = g;
        else             st.gain += 0.002f * (g - st.gain);

        return x * st.gain;
    }
};

} // namespace dsp