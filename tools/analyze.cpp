/*
 * Offline material analyser: runs a WAV file through the suppressor and
 * reports how many notches it created (on music/voice every notch is a false
 * positive), plus the resulting spectral coloration.
 *
 * Usage: CleanFeedAnalyze file.wav
 */
#include "DSP/FeedbackSuppressor.h"
#include <vector>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <string>
#include <cstdlib>

static bool readWav16Mono (const char* path, std::vector<float>& out, double& fs)
{
    FILE* f = std::fopen (path, "rb");
    if (!f) return false;

    char tag[4];
    std::uint32_t size = 0;
    if (std::fread (tag, 1, 4, f) != 4 || std::memcmp (tag, "RIFF", 4) != 0) { std::fclose (f); return false; }
    std::fread (&size, 4, 1, f);
    if (std::fread (tag, 1, 4, f) != 4 || std::memcmp (tag, "WAVE", 4) != 0) { std::fclose (f); return false; }

    int channels = 1, bits = 16;
    std::uint32_t sr = 48000;
    std::vector<std::int16_t> raw;

    while (std::fread (tag, 1, 4, f) == 4)
    {
        std::uint32_t len = 0;
        if (std::fread (&len, 4, 1, f) != 1) break;
        if (std::memcmp (tag, "fmt ", 4) == 0)
        {
            std::uint16_t fmt = 0, ch = 0, b = 0;
            std::fread (&fmt, 2, 1, f);
            std::fread (&ch, 2, 1, f);
            std::fread (&sr, 4, 1, f);
            std::fseek (f, 6, SEEK_CUR);
            std::fread (&b, 2, 1, f);
            channels = ch; bits = b;
            std::fseek (f, (long) len - 16, SEEK_CUR);
        }
        else if (std::memcmp (tag, "data", 4) == 0)
        {
            raw.resize ((size_t) len / 2);
            std::fread (raw.data(), 1, (size_t) len, f);
            break;
        }
        else
        {
            std::fseek (f, (long) len + (len & 1), SEEK_CUR);
        }
    }
    std::fclose (f);
    if (raw.empty() || bits != 16 || channels < 1) return false;

    fs = (double) sr;
    out.resize (raw.size() / (size_t) channels);
    for (size_t i = 0; i < out.size(); ++i)
        out[i] = (float) raw[i * (size_t) channels] / 32768.0f;
    return true;
}

// --- tiny radix-2 FFT for the colouration metric ---------------------------
static void fft (std::vector<double>& re, std::vector<double>& im)
{
    const size_t n = re.size();
    for (size_t i = 1, j = 0; i < n; ++i)
    {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) { std::swap (re[i], re[j]); std::swap (im[i], im[j]); }
    }
    for (size_t len = 2; len <= n; len <<= 1)
    {
        const double ang = -2.0 * M_PI / (double) len;
        for (size_t i = 0; i < n; i += len)
            for (size_t k = 0; k < len / 2; ++k)
            {
                const double wr = std::cos (ang * (double) k), wi = std::sin (ang * (double) k);
                const double ur = re[i + k], ui = im[i + k];
                const double vr = re[i + k + len / 2] * wr - im[i + k + len / 2] * wi;
                const double vi = re[i + k + len / 2] * wi + im[i + k + len / 2] * wr;
                re[i + k] = ur + vr; im[i + k] = ui + vi;
                re[i + k + len / 2] = ur - vr; im[i + k + len / 2] = ui - vi;
            }
    }
}

int main (int argc, char** argv)
{
    if (argc < 2) { std::printf ("usage: analyze file.wav\n"); return 1; }

    std::vector<float> in;
    double fs = 48000.0;
    if (! readWav16Mono (argv[1], in, fs)) { std::printf ("cannot read %s\n", argv[1]); return 1; }
    if (std::abs (fs - 48000.0) > 1.0) { std::printf ("need 48 kHz, got %.0f\n", fs); return 1; }

    dsp::FeedbackSuppressor sup;
    sup.prepare (fs, 512, 1);
    float softT = 14.4f, hardT = 6.3f, statT = 5.6f;
    if (argc >= 5)
    {
        softT = (float) std::atof (argv[2]);
        hardT = (float) std::atof (argv[3]);
        statT = (float) std::atof (argv[4]);
    }
    sup.setSoftThresholdDb (softT);
    sup.setHardThresholdDb (hardT);
    sup.setStaticThresholdDb (statT);
    sup.setDepth (0.9f);
    sup.setHoldMinutes (30.0f);

    std::vector<float> out (in.size());
    int maxH = 0, maxS = 0, maxF = 0;
    long frames = 0, notchedFrames = 0;
    double inSq = 0.0, outSq = 0.0;

    const int block = 512;
    for (size_t pos = 0; pos < in.size(); pos += (size_t) block)
    {
        const int n = (int) std::min<size_t> (block, in.size() - pos);
        std::vector<float> buf (in.begin() + (long) pos, in.begin() + (long) pos + n);
        float* ch[1] = { buf.data() };
        sup.process (ch, 1, n);
        std::copy (buf.begin(), buf.end(), out.begin() + (long) pos);

        const int h = sup.getHardNotchCount();
        const int s = sup.getStaticNotchCount();
        const int f = sup.getSoftNotchCount();
        maxH = std::max (maxH, h); maxS = std::max (maxS, s); maxF = std::max (maxF, f);
        if ((pos / (size_t) block) % 9 == 0)      // ~every 100 ms
        {
            ++frames;
            if (h + s > 0) ++notchedFrames;
        }
        for (int i = 0; i < n; ++i)
        {
            inSq  += (double) in[(size_t) pos + (size_t) i] * in[(size_t) pos + (size_t) i];
            outSq += (double) buf[(size_t) i] * buf[(size_t) i];
        }
    }

    // third-octave colouration
    const int N = 4096;
    double bandsIn[31] = {}, bandsOut[31] = {};
    int framesUsed = 0;
    std::vector<double> re (N), im (N), win (N);
    for (int i = 0; i < N; ++i) win[(size_t) i] = 0.5 - 0.5 * std::cos (2.0 * M_PI * i / (N - 1));

    for (size_t pos = 0; pos + (size_t) N < in.size(); pos += (size_t) N)
    {
        auto band = [] (double f)
        {
            for (int b = 0; b < 31; ++b)
            {
                const double c = 1000.0 * std::pow (2.0, (b - 17) / 3.0);
                if (f >= c / std::pow (2.0, 1.0 / 6.0) && f < c * std::pow (2.0, 1.0 / 6.0)) return b;
            }
            return -1;
        };
        for (int pass = 0; pass < 2; ++pass)
        {
            const std::vector<float>& src = pass == 0 ? in : out;
            for (int i = 0; i < N; ++i) { re[(size_t) i] = src[(size_t) pos + (size_t) i] * win[(size_t) i]; im[(size_t) i] = 0.0; }
            fft (re, im);
            double* acc = pass == 0 ? bandsIn : bandsOut;
            for (int k = 1; k < N / 2; ++k)
            {
                const int b = band (k * fs / N);
                if (b >= 0) acc[b] += re[(size_t) k] * re[(size_t) k] + im[(size_t) k] * im[(size_t) k];
            }
        }
        ++framesUsed;
    }

    double maxColour = 0.0, meanColour = 0.0;
    int used = 0;
    for (int b = 0; b < 31; ++b)
    {
        if (bandsIn[b] < 1e-9) continue;
        const double d = 10.0 * std::log10 (std::max (bandsOut[b], 1e-12) / bandsIn[b]);
        maxColour = std::max (maxColour, std::abs (d));
        meanColour += std::abs (d);
        ++used;
    }
    if (used > 0) meanColour /= used;

    const double rmsDiff = 10.0 * std::log10 (std::max (outSq, 1e-12) / std::max (inSq, 1e-12));

    dsp::FeedbackSuppressor::NotchInfo list[32];
    const int nl = sup.copyNotchList (list, 32);

    std::printf ("\"%s\"\n", argv[1]);
    std::printf ("  dur %.1f s | max hard %d static %d soft %d | notched %.0f%% of time\n",
                 (double) in.size() / fs, maxH, maxS, maxF,
                 100.0 * (double) notchedFrames / (double) std::max (1L, frames));
    std::printf ("  rms %+.2f dB | colour mean %.2f dB max %.2f dB\n", rmsDiff, meanColour, maxColour);
    float qs[32] {};
    const int nq = sup.getNotchQs (qs, 32);
    std::printf ("  Q:");
    for (int i = 0; i < nq; ++i) std::printf (" %.0f", qs[i]);
    std::printf ("\n  notches (%d):", nl);
    for (int i = 0; i < nl; ++i)
        std::printf (" %s%.0f", list[i].type == 0 ? "H" : list[i].type == 1 ? "S" : "s", list[i].freq);
    std::printf ("\n");
    return 0;
}
