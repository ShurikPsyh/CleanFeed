// Probe the original De-Feedback AU: what does it actually do to a signal?
// Build: clang++ -std=c++17 -O2 probe_defeedback.cpp -o /tmp/probe \
//          -framework AudioToolbox -framework AudioUnit -framework CoreAudio
#include <AudioToolbox/AudioToolbox.h>
#include <cmath>
#include <cstdio>
#include <vector>
#include <algorithm>
#include <string>

static std::vector<float> gIn;
static size_t gPos = 0;

static OSStatus renderCB (void*, AudioUnitRenderActionFlags*,
                          const AudioTimeStamp*, UInt32, UInt32 nframes,
                          AudioBufferList* io)
{
    float* d = (float*) io->mBuffers[0].mData;
    for (UInt32 i = 0; i < nframes; ++i)
        d[i] = (gPos < gIn.size()) ? gIn[gPos++] : 0.0f;
    return noErr;
}

static double goertzel (const std::vector<float>& x, double f, double fs)
{
    const double w = 2.0 * M_PI * f / fs;
    const double c = 2.0 * std::cos (w);
    double s0 = 0, s1 = 0, s2 = 0;
    for (float v : x) { s0 = v + c * s1 - s2; s2 = s1; s1 = s0; }
    const double re = s1 - s2 * std::cos (w);
    const double im = s2 * std::sin (w);
    return 2.0 * std::sqrt (re * re + im * im) / (double) x.size();
}

static double rms (const std::vector<float>& x)
{
    double s = 0; for (float v : x) s += (double) v * v;
    return std::sqrt (s / std::max<size_t> (1, x.size()));
}

int main (int argc, char** argv)
{
    const double fs = 48000.0;
    const double f0 = 1000.0;

    AudioComponentDescription desc {};
    desc.componentType         = kAudioUnitType_Effect;
    desc.componentSubType      = 'FbTI';
    desc.componentManufacturer = 'jDSP';

    AudioComponent comp = AudioComponentFindNext (nullptr, &desc);
    if (!comp) { printf ("AU not found\n"); return 1; }

    AudioComponentInstance au = nullptr;
    OSStatus ist = AudioComponentInstanceNew (comp, &au);
    if (ist != noErr || au == nullptr)
    { printf ("cannot instantiate (status %d)\n", (int) ist); return 1; }

    AudioStreamBasicDescription fmt {};
    fmt.mSampleRate       = fs;
    fmt.mFormatID         = kAudioFormatLinearPCM;
    fmt.mFormatFlags      = kAudioFormatFlagsNativeFloatPacked;
    fmt.mFramesPerPacket  = 1;
    fmt.mChannelsPerFrame = 1;
    fmt.mBitsPerChannel   = 32;
    fmt.mBytesPerFrame    = 4;
    fmt.mBytesPerPacket   = 4;

    UInt32 one = 1;
    const AudioUnitElement inElem = (argc > 1 && argv[1][0] == '1') ? 1 : 0;

    AudioUnitSetProperty (au, kAudioUnitProperty_StreamFormat,
                          kAudioUnitScope_Input,  inElem, &fmt, sizeof fmt);
    AudioUnitSetProperty (au, kAudioUnitProperty_StreamFormat,
                          kAudioUnitScope_Output, 0,      &fmt, sizeof fmt);
    AudioUnitSetProperty (au, kAudioUnitProperty_ElementCount,
                          kAudioUnitScope_Input,  inElem, &one, sizeof one);

    AURenderCallbackStruct cb { renderCB, nullptr };
    AudioUnitSetProperty (au, kAudioUnitProperty_SetRenderCallback,
                          kAudioUnitScope_Input, inElem, &cb, sizeof cb);

    UInt32 maxFrames = 512;
    AudioUnitSetProperty (au, kAudioUnitProperty_MaximumFramesPerSlice,
                          kAudioUnitScope_Global, 0, &maxFrames, sizeof maxFrames);

    // --- report / set parameters -----------------------------------------
    UInt32 nParams = 0; UInt32 sz = sizeof nParams;
    AudioUnitGetProperty (au, kAudioUnitProperty_ParameterList,
                          kAudioUnitScope_Global, 0, &nParams, &sz);
    std::vector<AudioUnitParameterID> ids (nParams);
    AudioUnitGetProperty (au, kAudioUnitProperty_ParameterList,
                          kAudioUnitScope_Global, 0, ids.data(), &sz);

    printf ("parameters: %u\n", nParams);
    for (auto id : ids)
    {
        AudioUnitParameterInfo info {}; UInt32 isz = sizeof info;
        if (AudioUnitGetProperty (au, kAudioUnitProperty_ParameterInfo,
                                  kAudioUnitScope_Global, id, &info, &isz) == noErr)
            printf ("   id=%-10u %-14s min=%.2f max=%.2f default=%.2f\n",
                    id, info.name, info.minValue, info.maxValue, info.defaultValue);
    }

    if (AudioUnitInitialize (au) != noErr) { printf ("init failed\n"); return 1; }

    // crank Strength to max so the effect is visible
    for (auto id : ids)
    {
        AudioUnitParameterInfo info {}; UInt32 isz = sizeof info;
        AudioUnitGetProperty (au, kAudioUnitProperty_ParameterInfo,
                              kAudioUnitScope_Global, id, &info, &isz);
        if (std::string (info.name).find ("Strength") != std::string::npos)
        {
            AudioUnitSetParameter (au, id, kAudioUnitScope_Global, 0,
                                   info.maxValue, 0);
            printf ("set %s = %.2f\n", info.name, info.maxValue);
        }
    }

    // --- test signals -----------------------------------------------------
    // A: steady 1 kHz sine (looks like a sustained tone)
    // B: exponentially growing 1 kHz sine (looks like feedback)
    const int total = (int) (fs * 3.0);

    auto runTest = [&] (bool growing, std::vector<float>& out)
    {
        gIn.assign ((size_t) total, 0.0f);
        for (int i = 0; i < total; ++i)
        {
            const double t = i / fs;
            double amp = 0.30;
            if (growing)
                amp = 0.0015 * std::exp (std::min (5.0, t * 4.0));   // ×148 in 1.25 s
            gIn[(size_t) i] = (float) (amp * std::sin (2.0 * M_PI * f0 * t));
        }
        gPos = 0;
        out.assign ((size_t) total, 0.0f);

        const int block = 256;
        for (int n = 0; n < total; n += block)
        {
            const int m = std::min (block, total - n);
            AudioBufferList* bl = (AudioBufferList*) std::malloc (sizeof (AudioBufferList)
                                                                  + sizeof (AudioBuffer));
            bl->mNumberBuffers = 1;
            bl->mBuffers[0].mNumberChannels = 1;
            bl->mBuffers[0].mDataByteSize   = (UInt32) (m * sizeof (float));
            bl->mBuffers[0].mData           = out.data() + n;

            AudioTimeStamp ts {};
            ts.mSampleTime = n;
            ts.mFlags = kAudioTimeStampSampleTimeValid;
            AudioUnitRenderActionFlags fl = 0;
            OSStatus st = AudioUnitRender (au, &fl, &ts, 0, (UInt32) m, bl);
            std::free (bl);
            if (st != noErr) { printf ("render failed: %d\n", (int) st); break; }
        }
    };

    for (int pass = 0; pass < 2; ++pass)
    {
        std::vector<float> out;
        runTest (pass == 1, out);

        // analyse last 0.7 s
        const size_t tail = (size_t) (fs * 0.7);
        std::vector<float> inTail (gIn.end() - (long) tail, gIn.end());
        std::vector<float> outTail (out.end() - (long) tail, out.end());

        const double inR  = rms (inTail),  outR  = rms (outTail);
        const double in1k = goertzel (inTail, f0, fs),  out1k = goertzel (outTail, f0, fs);
        const double in2k = goertzel (inTail, 2000.0, fs), out2k = goertzel (outTail, 2000.0, fs);
        const double in500= goertzel (inTail, 500.0, fs),  out500= goertzel (outTail, 500.0, fs);

        printf ("\n--- %s 1 kHz signal ---\n", pass == 0 ? "steady" : "growing");
        printf ("  RMS        in %.4f   out %.4f   (%+.1f dB)\n",
                inR, outR, 20 * std::log10 ((outR + 1e-12) / (inR + 1e-12)));
        printf ("  @1000 Hz   in %.4f   out %.4f   (%+.1f dB)\n",
                in1k, out1k, 20 * std::log10 ((out1k + 1e-12) / (in1k + 1e-12)));
        printf ("  @2000 Hz   in %.4f   out %.4f   (%+.1f dB)\n",
                in2k, out2k, 20 * std::log10 ((out2k + 1e-12) / (in2k + 1e-12)));
        printf ("  @500 Hz    in %.4f   out %.4f   (%+.1f dB)\n",
                in500, out500, 20 * std::log10 ((out500 + 1e-12) / (in500 + 1e-12)));
        printf ("  attack ratio out1k/outR = %.2f  (=== 1.41 for pure sine)\n",
                out1k / std::max (1e-9, outR));
    }

    // --- latency estimate via cross-correlation ---------------------------
    {
        std::vector<float> out;
        gIn.assign ((size_t) total, 0.0f);
        // impulse train to measure delay
        for (int i = 0; i < total; i += 4800) gIn[(size_t) i] = 0.5f;
        gPos = 0; out.assign ((size_t) total, 0.0f);
        const int block = 256;
        for (int n = 0; n < total; n += block)
        {
            const int m = std::min (block, total - n);
            AudioBufferList* bl = (AudioBufferList*) std::malloc (sizeof (AudioBufferList)
                                                                  + sizeof (AudioBuffer));
            bl->mNumberBuffers = 1;
            bl->mBuffers[0].mNumberChannels = 1;
            bl->mBuffers[0].mDataByteSize   = (UInt32) (m * sizeof (float));
            bl->mBuffers[0].mData           = out.data() + n;
            AudioTimeStamp ts {}; ts.mSampleTime = n; ts.mFlags = kAudioTimeStampSampleTimeValid;
            AudioUnitRenderActionFlags fl = 0;
            AudioUnitRender (au, &fl, &ts, 0, (UInt32) m, bl);
            std::free (bl);
        }
        int best = -1; double bestE = -1;
        for (int lag = 0; lag < 4096; ++lag)
        {
            double e = 0; int cnt = 0;
            for (int i = 0; i < total; i += 4800)
            {
                const int j = i + lag;
                if (j < total) { e += std::abs (out[(size_t) j]); ++cnt; }
            }
            if (cnt > 0 && e > bestE) { bestE = e; best = lag; }
        }
        printf ("\n--- latency ---\n  impulse peaks at output offset %d samples (%.2f ms)\n",
                best, best * 1000.0 / fs);
    }

    AudioUnitUninitialize (au);
    AudioComponentInstanceDispose (au);
    return 0;
}