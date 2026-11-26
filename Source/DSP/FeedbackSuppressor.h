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

    static constexpr int kMaxNotches  = 24;
    static constexpr int kSoftNotches = 8;
    static constexpr int kFftOrder    = 11;          // 2048
    static constexpr int kFftSize     = 1 << kFftOrder;
    static constexpr int kHop         = 64;          // 1.3 ms @ 48k
    static constexpr int kMaxChannels = 8;
    static constexpr int kNumBins     = kFftSize / 2 + 1;
    static constexpr int kMaintainEvery = 16;
    static constexpr int kHardThresholdFrames = 4;    // soft→hard cascade
    static constexpr float kMinNotchHz = 95.0f;       // ignore sub-bass
    static constexpr int kHardSlots   = 12;           // slots 0..11  → hard notches
    static constexpr int kStaticSlots = 12;           // slots 12..23 → static notches
    static constexpr int kSpecBins = 64;              // display spectrum
    static constexpr float kStaticDepthFactor = 0.65f; // gentler than a hard notch        // ≈ 43 ms

    // ---------------------------------------------------------------------
    void prepare (double sampleRate, int /*maxBlockSize*/, int numChannels)
    {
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
        peakAge_.assign (kNumBins, 0);

        for (auto& n : notches_) n = NotchFilter {};

        channelState_.assign ((size_t) kMaxChannels * (kMaxNotches + kSoftNotches + 3), BiquadState {});
        limiterState_.assign ((size_t) kMaxChannels, LimiterState {});

        frameCount_ = 0;
        activity_ = 0.0f;
        lastFeedbackFrame_ = -1000000;
        bbTarget_ = 1.0f;
        recomputeNotchCoeffs();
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
        activeCount_ = 0;
        activity_ = 0.0f;
        lastFeedbackFrame_ = -1000000;
        bbTarget_ = 1.0f;
    }

    // --- parameters -------------------------------------------------------
    void setSensitivitySoft   (float v) { softSens_   = clamp01 (v); }
    void setSensitivityHard   (float v) { hardSens_   = clamp01 (v); }
    void setSensitivityStatic (float v) { staticSens_ = clamp01 (v); }
    void setDepth       (float v) { depth_ = clamp01 (v); }
    void setMode        (int   v) { mode_ = (v < 0) ? 0 : (v > 2 ? 2 : v); }
    void setBypass      (bool  v) { bypass_ = v; }
    void setFixedQ      (float q) { fixedQ_ = q; }   // 0 = automatic
    void setHoldMinutes (float m) { holdMinutes_ = std::max (0.1f, m); }
    void setOutputTrimDb (float db) { trimDb_ = db; }
    void setHum50 (bool on) { hum50_ = on; }
    void setLocked (bool on) { locked_ = on; }
    void setHighPass (bool on) { hpOn_ = on; }
    float getAutoGainDb() const noexcept { return autoGainDb_; }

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
        bbTarget_ = 1.0f;
        autoGainDb_ = 0.0f;
        autoTargetDb_ = 0.0f;
        recomputeNotchCoeffs();
    }

    // --- processing -------------------------------------------------------
    void process (float* const* channels, int numChannels, int numSamples)
    {
        if (numChannels <= 0 || numSamples <= 0 || channels == nullptr) return;

        pushAnalysis (channels, numChannels, numSamples);

        if (bypass_)
            return;

        updateBroadbandTarget();

        const bool useNotches = (mode_ != Broadband);
        // In Hybrid the duck is a fallback: it must not suppress the loop
        // before the notch tier has a chance to lock on.
        const bool useBroadband = (mode_ == Broadband)
                               || (mode_ == Hybrid && (activeCount_ == 0
                                                       || activity_ > 0.5f));
        const int nch = std::min (numChannels, kMaxChannels);

        // Input level of this block (level proxy for the compensation).
        double inSum = 0.0;
        for (int ch = 0; ch < nch; ++ch)
        {
            const float* d = channels[ch];
            if (d == nullptr) continue;
            for (int i = 0; i < numSamples; ++i)
                inSum += (double) d[i] * d[i];
        }
        const double inRms = std::sqrt (inSum / (double) std::max (1, nch * numSamples));

        const float makeup = std::pow (10.0f, (autoGainDb_ + trimDb_) / 20.0f);
        double outSum = 0.0;

        for (int ch = 0; ch < nch; ++ch)
        {
            float* d = channels[ch];
            if (d == nullptr) continue;

            const int stride = kMaxNotches + kSoftNotches + 3;
            BiquadState* st  = &channelState_[(size_t) ch * stride];
            BiquadState* sst = st + kMaxNotches;
            BiquadState* hst = st + kMaxNotches + kSoftNotches;
            BiquadState* hpf = hst + 1;   // two stages for 24 dB/oct
            LimiterState& lim = limiterState_[(size_t) ch];

            for (int i = 0; i < numSamples; ++i)
            {
                float x = d[i];

                if (hpOn_)
                    x = hpf[1].process (hpf[0].process (x, hpCoeffs_[0]), hpCoeffs_[1]);

                if (hum50_ && ! hpOn_ && humMix_ > 0.0f)
                {
                    const float yn = hst->process (x, humCoeffs_);
                    x += humMix_ * (yn - x);
                }

                for (int n = 0; n < kSoftNotches; ++n)
                    if (soft_[n].active && soft_[n].depth > 0.001f)
                    {
                        const float yn = sst[n].process (x, softCoeffs_[n]);
                        x += softMix_[n] * (yn - x);
                    }

                if (useNotches)
                    for (int n = 0; n < kMaxNotches; ++n)
                        if (notches_[n].active)
                        {
                            const float yn = st[n].process (x, coeffs_[n]);
                            x += mix_[n] * (yn - x);
                        }

                if (useBroadband)
                {
                    const float coef = (bbTarget_ < lim.bbGain) ? 0.0030f : 0.00003f;
                    lim.bbGain += coef * (bbTarget_ - lim.bbGain);
                    x *= lim.bbGain;
                }

                x *= makeup;
                x = processLimiter (ch, x);
                d[i] = x;
                outSum += (double) x * x;
            }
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
    };

    struct LimiterState
    {
        float env    = 0.0f;
        float gain   = 1.0f;
        float bbGain = 1.0f;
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
    };

    static float clamp01 (float v) { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }

    // --- configuration ----------------------------------------------------
    double fs_ = 48000.0;
    float  binHz_ = 48000.0f / kFftSize;
    int    numChannels_ = 2;

    float  softSens_    = 0.35f;   // less sensitive by default
    float  hardSens_    = 0.75f;
    float  staticSens_  = 0.80f;
    float  depth_       = 0.9f;
    int    mode_        = Hybrid;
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
    bool   hum50_       = false;
    bool   locked_      = false;
    bool   hpOn_        = false;
    BiquadCoeffs hpCoeffs_[2] {};
    BiquadCoeffs humCoeffs_ {};
    float  humMix_      = 0.0f;
    float  autoGainDb_  = 0.0f;   // automatic loudness compensation
    float  autoTargetDb_ = 0.0f;
    float  levelGate_   = 0.001f;       // ≈ −60 dBFS

    // --- analysis ---------------------------------------------------------
    RealFFT fft_;
    std::vector<float> ring_, window_, frame_, mag_, prevMag_, smooth_;
    std::vector<unsigned short> peakAge_;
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

    NotchFilter notches_[kMaxNotches];
    BiquadCoeffs coeffs_[kMaxNotches];
    float        mix_[kMaxNotches] {};
    int   activeCount_ = 0;

    std::vector<BiquadState>  channelState_;
    std::vector<LimiterState> limiterState_;

    float spec_[kSpecBins] {};
    float activity_ = 0.0f;
    float bbTarget_ = 1.0f;

    // ---------------------------------------------------------------------

    // Per-tier thresholds: higher sensitivity → lower prominence needed.
    float softThresholdDb() const   { return 20.0f - 16.0f * softSens_;   }

    // The 2–18 kHz region is where feedback is most annoying, so it gets a
    // 30 % lower (i.e. more sensitive) threshold than the rest of the spectrum.
    static bool isHighBand (float f) noexcept { return f >= 2000.0f && f <= 18000.0f; }
    static float bandScale (float f) noexcept { return isHighBand (f) ? 0.70f : 1.0f; }

    float thresholdFor (float freq, float baseDb) const
    {
        return baseDb * bandScale (freq);
    }

    // Candidates are collected with the most permissive enabled tier: a low
    // SOFT setting must not hide peaks from the hard tier.
    float detectThresholdDb() const
    {
        float t = hardThresholdDb();
        if (softSens_ > 0.02f) t = std::min (t, softThresholdDb());
        return t;
    }
    float hardThresholdDb() const   { return 16.0f - 13.0f * hardSens_;   }
    float staticThresholdDb() const { return 16.0f - 13.0f * staticSens_; }

    float softDepthDb() const
    {
        return -2.5f * depth_;      // gentle: never deeper than 2.5 dB
    }

    float depthGainDb() const
    {
        return -(10.0f + 50.0f * depth_);
    }

    // How much broadband gain reduction this mode/depth asks for, in dB.
    float broadbandAmountDb() const
    {
        const float full = 6.0f + 10.0f * depth_;
        return (mode_ == Hybrid) ? full * 0.35f : full;
    }

    void updateBroadbandTarget()
    {
        if (mode_ == Notch) { bbTarget_ = 1.0f; return; }

        const long holdFrames = (long) (0.9 * fs_ / kHop);
        const bool present = (frameCount_ - lastFeedbackFrame_) < holdFrames;

        const float dB = present ? broadbandAmountDb() : 0.0f;
        bbTarget_ = std::pow (10.0f, -dB / 20.0f);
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
                const float tgt = std::max (0.0f, std::min (1.0f, (db + 80.0f) / 80.0f));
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

        const float floorMag = 3.0e-5f;
        for (int k = 2; k < kNumBins - 2; ++k)
        {
            const float m = mag_[(size_t) k];
            bool isPeak = (m >= floorMag && m >= levelGate_)
                       && m > mag_[(size_t) (k - 1)] && m > mag_[(size_t) (k + 1)];

            if (isPeak)
            {
                const float base = std::max (smooth_[(size_t) k], 1.0e-9f);
                if (20.0f * std::log10 (m / base) >= thresholdFor ((float) k * binHz_, detectThresholdDb()))
                    peakAge_[(size_t) k] = (unsigned short) std::min (60000, (int) peakAge_[(size_t) k] + 1);
                else
                    peakAge_[(size_t) k] = 0;
            }
            else
            {
                peakAge_[(size_t) k] = 0;
            }
        }

        constexpr int kMaxCandidates = 16;
        Candidate cand[kMaxCandidates];
        int numCand = 0;

        for (int k = 2; k < kNumBins - 2; ++k)
        {
            const float m = mag_[(size_t) k];
            if (m < floorMag || m < levelGate_) continue;

            if (! (m > mag_[(size_t) (k - 1)] && m > mag_[(size_t) (k + 1)]))
                continue;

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
            cand[pos] = Candidate { freq, prominence, growth, m,
                                    estimateQ (k), (int) peakAge_[(size_t) k], k };
            numCand = std::min (numCand + 1, kMaxCandidates);
        }

        // Soft first tier: always-on, shallow, instant attack.
        updateSoftNotches (cand, numCand);

        // Third tier is disabled: it never outlived the hard tier and
        // sometimes mis-classified harmonic content.

        // Remember musical fundamentals so their overtones are protected too.
        for (int i = 0; i < numCand; ++i)
        {
            if (! hasHarmonics (cand[i].freq)) continue;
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
            if (m.used && (frameCount_ - m.lastSeen) > (long) (4.0 * fs_ / kHop)) m.used = false;

        auto explainedByMusical = [this] (float freq)
        {
            for (const auto& m : musical_)
            {
                if (! m.used) continue;
                const float ratio = freq / std::max (m.freq, 1.0f);
                const int k = (int) std::lround (ratio);
                if (k >= 1 && k <= 8 && std::abs (ratio / (float) k - 1.0f) < 0.03f)
                    return true;
            }
            return false;
        };

        // Feedback confirmation
        Candidate confirmed[kMaxCandidates];
        int numConfirmed = 0;
        for (int i = 0; i < numCand; ++i)
        {
            if (explainedByMusical (cand[i].freq)) continue;
            const bool musical = hasHarmonics (cand[i].freq);
            const bool growing    = ! musical && cand[i].growth > 1.5f && cand[i].age >= 24;
            const bool veryLoud   = ! musical && cand[i].level > 0.25f && cand[i].age >= 2;
            const bool urgent     = ! musical && cand[i].level > 0.50f && cand[i].age >= 1;
            // Independent of the soft tier: a peak that simply stays there.
            const bool sustained  = ! musical
                                 && cand[i].age >= (int) (0.05 * fs_ / kHop);
            const bool persistent = isSeenBefore (cand[i].freq);
            // Soft notches are holding it down but the peak is still loud:
            // escalate to a hard notch. Music (quiet peaks) never gets here.
            const int softIdx = softOverflowIndex (cand[i].freq);
            // Escalate only after the soft notch has survived a moment:
            // steady musical peaks are evicted from the soft tier long before.
            const bool cascade = (softIdx >= 0)
                              && (soft_[softIdx].lock >= (int) softCascadeFrames())
                              && (cand[i].prominence >= thresholdFor (cand[i].freq, hardThresholdDb()))
                              && (cand[i].level > 0.005f)
                              && ! musical;

            cand[i].escalated = growing || veryLoud || urgent || cascade;

            if (cascade)
            {
                cand[i].cascade = true;
                // The soft stage has been tracking this peak for several frames,
                // so its frequency is more accurate than a single-frame estimate.
                cand[i].armFreq = soft_[softIdx].freq;
            }
            if (growing || veryLoud || urgent || sustained || persistent || cascade)
                confirmed[numConfirmed++] = cand[i];
        }

        if (numConfirmed > 0)
            lastFeedbackFrame_ = frameCount_;

        // ---- notch allocation --------------------------------------------
        bool matched[kMaxNotches] = {};
        float maxProm = 0.0f;
        int newAllocations = 0;

        for (int i = 0; i < numConfirmed; ++i)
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
                        notches_[freeHard].depthLimit = 1.0f;
                        notches_[freeHard].depthFactor = std::min (1.0f, notches_[freeHard].depthFactor + 0.3f);
                        notches_[best] = NotchFilter {};
                        best = freeHard;
                        matched[best] = true;
                    }
                }

                NotchFilter& nb = notches_[best];

                // Locked: the notch is frozen, no refresh and no deepening.
                if (locked_)
                {
                    matched[best] = true;
                    continue;
                }

                // The peak is back at a frequency we already cut: deepen that
                // notch by 6 dB, at most twice.
                if (nb.boostCount < 2
                    && (frameCount_ - nb.lastBoost) > (long) (1.0 * fs_ / kHop)
                    && nb.depthScale > 0.9f
                    && confirmed[i].level > levelGate_ * 2.0f)
                {
                    nb.extraDb   -= 6.0f;
                    ++nb.boostCount;
                    nb.lastBoost  = frameCount_;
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
            if (best >= 0 && bestDist < 0.12f)
            {
                // Only a peak right next to the notch may widen it. The centre
                // never moves: a placed notch is fixed.
                NotchFilter& nt = notches_[best];
                nt.qTarget    = std::max (6.0f, std::min (12.0f, nt.qTarget) * 0.85f);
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
                if (locked_) continue;   // locked: never steal an existing notch
                {
                    int weakest = 0;
                    for (int n = 1; n < kHardSlots; ++n)
                        if (notches_[n].prominence < notches_[weakest].prominence)
                            weakest = n;

                    if (confirmed[i].prominence < notches_[weakest].prominence + 6.0f)
                        continue;
                    slot = weakest;
                }
            }

            const float fNew = (confirmed[i].cascade && confirmed[i].armFreq > 0.0f)
                                 ? confirmed[i].armFreq : confirmed[i].freq;

            NotchFilter& nt = notches_[slot];
            nt.isStatic   = (slot >= kHardSlots);
            nt.active     = true;
            nt.freq       = fNew;
            nt.target     = fNew;
            nt.q          = defaultQ (fNew);
            nt.qTarget    = nt.q;
            nt.lock         = 0;
            nt.refMag       = confirmed[i].level;
            nt.peakMax      = confirmed[i].level;
            nt.firstSeen    = frameCount_;
            nt.fromFeedback = (confirmed[i].level > 0.25f)
                           || (confirmed[i].growth > 1.5f && confirmed[i].age >= 24);
            nt.depthLimit   = nt.isStatic ? kStaticDepthFactor : 1.0f;
            nt.depthFactor  = nt.depthLimit * 0.45f;   // start shallow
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
    void maintainNotches()
    {
        if (locked_) return;
        for (int n = 0; n < kMaxNotches; ++n)
        {
            NotchFilter& nt = notches_[n];
            if (! nt.active) continue;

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
                if (bestM > levelGate_ * 2.0f)
                {
                    if (nt.depthFactor < nt.depthLimit - 1.0e-3f)
                        nt.depthFactor = std::min (nt.depthLimit, nt.depthFactor + 0.04f);
                    else if (fixedQ_ <= 0.0f)
                        nt.qTarget = std::max (4.0f, nt.qTarget * 0.90f);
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
                if (sameTier && d < 0.06f)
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
        recomputeHum();
        recomputeHighPass();
        updateActiveCount();
    }

    // First tier: up to six shallow, always-moving notches. Cheap and fast
    // (instant attack, 100 ms hold, 250 ms release) so a growing peak is
    // taken down a few dB before the hard stage has to act.
    void updateSoftNotches (const Candidate* cand, int n)
    {
        if (softSens_ <= 0.02f)      // SOFT = 0 → the soft tier is disabled
        {
            for (auto& sn : soft_) sn = SoftNotch {};
            return;
        }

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

            // A musical tone (voice, instrument) is never notched by the soft
            // tier either — this is what keeps a sustained note intact.
            if (hasHarmonics (cand[i].freq))
            {
                used[best] = false;
                continue;
            }

            if (isNew)
            {
                sn = SoftNotch {};
                sn.active = true;
                sn.q = 5.0f;

                // If the same hum returns after the soft notch released, carry
                // its accumulated persistence over instead of restarting.
                for (auto& m : softMem_)
                    if (m.used && std::abs (std::log2 (cand[i].freq / std::max (m.freq, 1.0f))) < 0.10f)
                    { sn.lock = m.lock; m.used = false; break; }
            }

            sn.target   = cand[i].freq;
            sn.lastSeen = frameCount_;
            sn.level    = cand[i].level;
            sn.depth    = 1.0f;                        // 0 ms attack
            sn.lock     = std::min (sn.lock + 1, 100000);
            ++assigned;

            // Hand-over: soft has been holding this peak for 1.5 s, so it is a
            // resonance rather than a note (the soft tier only engages when the
            // peak is not a steady musical tone).
            // (soft -> static hand-over disabled together with the third tier)

        }

        const long  holdFrames = (long) (0.10 * fs_ / kHop);
        const float relInc     = (float) kHop / (float) (fs_ * 0.25);   // 250 ms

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
            if (used[s2]) continue;

            sn.lock = 0;
            if ((frameCount_ - sn.lastSeen) <= holdFrames) continue;

            sn.depth -= relInc;
            if (sn.depth <= 0.002f)
            {
                // Was this same frequency caught before, recently?
                bool repeat = false;
                for (const auto& e : softEvents_)
                    if (e.used
                        && (frameCount_ - e.frame) < (long) (3.0 * fs_ / kHop)
                        && std::abs (std::log2 (sn.freq / std::max (e.freq, 1.0f))) < 0.09f)
                    { repeat = true; break; }

                if (repeat && ! sn.promoted)
                {
                    sn.promoted = true;
                    placeStaticNotch (sn.freq, sn.level);
                }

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
        nt.freq         = freq;
        nt.target       = freq;
        nt.q            = defaultQ (freq);
        nt.qTarget      = nt.q;
        nt.depthLimit   = kStaticDepthFactor;         // gentler than a hard notch
        nt.depthFactor  = nt.depthLimit * 0.45f;      // start shallow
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

            nt.freq += 0.35f * (nt.target - nt.freq);
            nt.q    += 0.30f * (nt.qTarget - nt.q);
            nt.q     = std::max (4.0f, std::min (20.0f, nt.q));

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

            const float g   = gDb * nt.depthFactor * std::max (0.0f, std::min (1.0f, nt.depthScale))
                            + nt.extraDb;
            const float amp = std::pow (10.0f, g / 20.0f);      // residual at centre
            coeffs_[n] = makeNotch (fs_, (double) nt.freq, (double) nt.q);
            mix_[n]    = std::max (0.0f, std::min (0.99999f, 1.0f - amp));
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

        const float g   = depthGainDb() * 0.8f;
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

            sn.freq += 0.5f * (sn.target - sn.freq);
            softCoeffs_[n] = makeNotch (fs_, (double) sn.freq, (double) sn.q);

            const float g   = gDb * std::max (0.0f, std::min (1.0f, sn.depth));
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