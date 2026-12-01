// measure: speech spectral measurements for WAV files.
//   measure in.wav [in2.wav ...]
// Methodology ported from CHIMERA (MIT), crates/chimera-cli/src/diagnose.rs:
//   long-term average spectrum (LTASS) in octave bands, referenced to 500 Hz.
//   Frames with rms < 1 % of the file peak are skipped, 2048-sample Hann window,
//   50 % overlap, 48 kHz. Reference octave profile of natural male speech
//   (Byrne et al. 1994, octave-averaged): -2, 0, -6, -11, -16, -20 dB.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

static bool readWavMono (const char* path, std::vector<float>& mono, double& srOut)
{
    FILE* f = fopen (path, "rb");
    if (f == nullptr) { fprintf (stderr, "cannot open %s\n", path); return false; }

    char id[4];
    if (fread (id, 1, 4, f) != 4 || std::memcmp (id, "RIFF", 4) != 0) { fclose (f); return false; }
    uint32_t sz = 0;
    if (fread (&sz, 4, 1, f) != 1) { fclose (f); return false; }
    if (fread (id, 1, 4, f) != 4 || std::memcmp (id, "WAVE", 4) != 0) { fclose (f); return false; }

    uint16_t fmt = 0, chans = 0, bits = 0;
    uint32_t srate = 48000;
    bool have = false;
    std::vector<uint8_t> data;

    while (fread (id, 1, 4, f) == 4)
    {
        uint32_t csz = 0;
        if (fread (&csz, 4, 1, f) != 1) break;
        if (std::memcmp (id, "fmt ", 4) == 0)
        {
            uint8_t fb[40];
            const size_t want = csz < sizeof (fb) ? csz : sizeof (fb);
            size_t rd = fread (fb, 1, want, f);
            if (csz > want) fseek (f, (long) (csz - want), SEEK_CUR);
            if (rd < 16) break;
            std::memcpy (&fmt,   fb + 0, 2);
            std::memcpy (&chans, fb + 2, 2);
            std::memcpy (&srate, fb + 4, 4);
            std::memcpy (&bits,  fb + 14, 2);
            have = true;
        }
        else if (std::memcmp (id, "data", 4) == 0)
        {
            data.resize (csz);
            size_t rd = fread (data.data(), 1, csz, f);
            data.resize (rd);
        }
        else
        {
            fseek (f, (long) csz, SEEK_CUR);
        }
    }
    fclose (f);

    if (! have || data.empty()) return false;
    if (fmt != 1 && fmt != 3) return false;      // PCM or float
    if (bits != 16 && bits != 24 && bits != 32) return false;

    const int bytesPer = bits / 8;
    const int frames = (int) (data.size() / ((size_t) bytesPer * (size_t) chans));
    mono.assign ((size_t) frames, 0.f);
    for (int i = 0; i < frames; ++i)
    {
        double acc = 0.0;
        for (int c = 0; c < chans; ++c)
        {
            const uint8_t* p = data.data() + ((size_t) i * chans + c) * bytesPer;
            double v = 0.0;
            if (bits == 16) { int16_t s; std::memcpy (&s, p, 2); v = s / 32768.0; }
            else if (bits == 24)
            {
                int32_t s = (int32_t) ((uint32_t) p[0] | ((uint32_t) p[1] << 8) | ((uint32_t) p[2] << 16));
                if (s & 0x800000) s |= 0xFF000000;
                v = s / 8388608.0;
            }
            else { float fv; std::memcpy (&fv, p, 4); v = fv; }
            acc += v;
        }
        mono[(size_t) i] = (float) (acc / chans);
    }
    srOut = srate;
    return true;
}

static void fft2048 (double* re, double* im)   // in-place radix-2, N = 2048
{
    const int n = 2048;
    for (int i = 1, j = 0; i < n; ++i)
    {
        int bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) { std::swap (re[i], re[j]); std::swap (im[i], im[j]); }
    }
    for (int len = 2; len <= n; len <<= 1)
    {
        const double ang = -2.0 * 3.14159265358979323846 / len;
        const double wr = std::cos (ang), wi = std::sin (ang);
        for (int i = 0; i < n; i += len)
        {
            double cr = 1.0, ci = 0.0;
            for (int k = 0; k < len / 2; ++k)
            {
                const int a = i + k, b = i + k + len / 2;
                const double vr = re[b] * cr - im[b] * ci;
                const double vi = re[b] * ci + im[b] * cr;
                re[b] = re[a] - vr; im[b] = im[a] - vi;
                re[a] += vr;        im[a] += vi;
                const double ncr = cr * wr - ci * wi;
                ci = cr * wi + ci * wr;
                cr = ncr;
            }
        }
    }
}

int main (int argc, char** argv)
{
    if (argc < 2)
    {
        fprintf (stderr, "usage: measure in.wav [in2.wav ...]\n");
        return 1;
    }

    constexpr int N = 2048;
    std::vector<double> win ((size_t) N);
    for (int i = 0; i < N; ++i)
        win[(size_t) i] = 0.5 - 0.5 * std::cos (2.0 * 3.14159265358979323846 * (double) i / (double) (N - 1));

    const double bands[6] = { 250.0, 500.0, 1000.0, 2000.0, 4000.0, 8000.0 };
    const double ltass[6] = { -2.0, 0.0, -6.0, -11.0, -16.0, -20.0 };
    const char* names[6]  = { "250", "500", "1k", "2k", "4k", "8k" };

    for (int a = 1; a < argc; ++a)
    {
        std::vector<float> x;
        double sr = 0.0;
        if (! readWavMono (argv[a], x, sr)) continue;
        if (x.size() < (size_t) N) { fprintf (stderr, "%s: too short\n", argv[a]); continue; }

        float peakV = 0.f;
        for (float v : x) peakV = std::max (peakV, std::fabs (v));

        std::vector<double> bandE (6, 0.0);
        size_t frames = 0;

        for (size_t off = 0; off + (size_t) N <= x.size(); off += (size_t) (N / 2))
        {
            double rms2 = 0.0;
            for (int i = 0; i < N; ++i) { const double v = x[off + (size_t) i]; rms2 += v * v; }
            if (std::sqrt (rms2 / N) < peakV * 0.01) continue;

            std::vector<double> re ((size_t) N, 0.0), im ((size_t) N, 0.0);
            for (int i = 0; i < N; ++i) re[(size_t) i] = x[off + (size_t) i] * win[(size_t) i];
            fft2048 (re.data(), im.data());

            for (int bi = 0; bi < 6; ++bi)
            {
                const double f0 = bands[bi] / std::sqrt (2.0), f1 = bands[bi] * std::sqrt (2.0);
                const int k0 = std::max (1, (int) std::ceil (f0 * N / sr));
                const int k1 = std::min (N / 2 - 1, (int) std::floor (f1 * N / sr));
                for (int k = k0; k <= k1; ++k)
                    bandE[(size_t) bi] += re[(size_t) k] * re[(size_t) k] + im[(size_t) k] * im[(size_t) k];
            }
            ++frames;
        }

        if (frames == 0) { fprintf (stderr, "%s: no signal frames\n", argv[a]); continue; }

        const double ref = bandE[1];
        printf ("%s  (frames %zu, sr %.0f)\n", argv[a], frames, sr);
        printf ("  LTASS re 500 Hz:  ");
        for (int bi = 0; bi < 6; ++bi)
        {
            const double db = 10.0 * std::log10 (bandE[(size_t) bi] / (ref + 1e-30));
            printf ("%s%s: %+.1f (ref ~%+.0f)", bi ? "  " : "", names[bi], db, ltass[bi]);
        }
        printf ("\n\n");
    }
    return 0;
}
