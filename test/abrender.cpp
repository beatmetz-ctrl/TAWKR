// offline A/B renderer: renders one program's engine over a voice WAV file.
//   abrender in.wav out.wav mode cons form drive lpf [note [cdrive [csat]]]
#include "../Source/TalkerCore.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <vector>
using namespace talker;

static bool readWav (const char* path, std::vector<float>& mono, double& sr)
{
    FILE* f = fopen (path, "rb");
    if (f == nullptr) return false;
    char id[4];
    if (fread (id, 1, 4, f) != 4 || std::memcmp (id, "RIFF", 4) != 0) { fclose (f); return false; }
    uint32_t sz; if (fread (&sz, 4, 1, f) != 1) { fclose (f); return false; }
    if (fread (id, 1, 4, f) != 4 || std::memcmp (id, "WAVE", 4) != 0) { fclose (f); return false; }

    uint16_t fmt = 0, chans = 0, bits = 0;
    uint32_t srate = 48000;
    bool have = false;
    std::vector<uint8_t> data;

    while (fread (id, 1, 4, f) == 4)
    {
        uint32_t csz;
        if (fread (&csz, 4, 1, f) != 1) break;
        if (std::memcmp (id, "fmt ", 4) == 0)
        {
            uint8_t fb[16];
            size_t rd = fread (fb, 1, 16, f);
            if (rd < 16) break;
            if (csz > 16) fseek (f, (long) (csz - 16), SEEK_CUR);
            std::memcpy (&fmt, fb + 0, 2);
            std::memcpy (&chans, fb + 2, 2);
            std::memcpy (&srate, fb + 4, 4);
            std::memcpy (&bits, fb + 14, 2);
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
        if ((csz & 1) != 0) fseek (f, 1, SEEK_CUR);   // pad byte
    }
    fclose (f);
    if (! have || data.empty() || chans == 0 || bits == 0) return false;

    sr = (double) srate;
    const size_t bytesPer = (size_t) chans * (bits / 8);
    const size_t frames = data.size() / bytesPer;
    mono.assign (frames, 0.f);

    if (fmt == 1 && bits == 16)
    {
        for (size_t i = 0; i < frames; ++i)
        {
            float s = 0.f;
            for (uint32_t c = 0; c < chans; ++c)
            {
                int16_t v; std::memcpy (&v, &data[(i * chans + c) * 2], 2);
                s += v / 32768.0f;
            }
            mono[i] = s / (float) chans;
        }
    }
    else if (fmt == 3 && bits == 32)
    {
        for (size_t i = 0; i < frames; ++i)
        {
            float s = 0.f;
            for (uint32_t c = 0; c < chans; ++c)
            {
                float v; std::memcpy (&v, &data[(i * chans + c) * 4], 4);
                s += v;
            }
            mono[i] = s / (float) chans;
        }
    }
    else return false;
    return true;
}

static bool writeWav (const char* path, const std::vector<float>& L, const std::vector<float>& R, double sr)
{
    FILE* f = fopen (path, "wb");
    if (f == nullptr) return false;
    const size_t n = L.size();
    const uint32_t dataSz = (uint32_t) (n * 4);
    const uint32_t riffSz = 36 + dataSz;
    const uint32_t srate = (uint32_t) sr;
    const uint32_t byteRate = srate * 4;
    const uint16_t chans = 2, bits = 16, fmt = 1, align = 4;

    fwrite ("RIFF", 1, 4, f); fwrite (&riffSz, 4, 1, f); fwrite ("WAVE", 1, 4, f);
    fwrite ("fmt ", 1, 4, f); uint32_t fsz = 16; fwrite (&fsz, 4, 1, f);
    fwrite (&fmt, 2, 1, f); fwrite (&chans, 2, 1, f); fwrite (&srate, 4, 1, f);
    fwrite (&byteRate, 4, 1, f); fwrite (&align, 2, 1, f); fwrite (&bits, 2, 1, f);
    fwrite ("data", 1, 4, f); fwrite (&dataSz, 4, 1, f);

    for (size_t i = 0; i < n; ++i)
        for (int c = 0; c < 2; ++c)
        {
            float v = (c == 0 ? L[i] : R[i]);
            v = std::max (-1.0f, std::min (1.0f, v));
            int16_t iv = (int16_t) std::lround (v * 32767.0f);
            fwrite (&iv, 2, 1, f);
        }
    fclose (f);
    return true;
}

int main (int argc, char** argv)
{
    if (argc < 8) { printf ("usage: abrender in.wav out.wav mode cons form drive lpf [note]\n"); return 1; }

    std::vector<float> voice;
    double sr = 48000.0;
    if (! readWav (argv[1], voice, sr)) { printf ("ERROR: cannot read %s\n", argv[1]); return 1; }

    const int mode = atoi (argv[3]);
    const float cons = (float) atof (argv[4]);
    const float form = (float) atof (argv[5]);
    const float drv  = (float) atof (argv[6]);
    const float lpf  = (float) atof (argv[7]);
    const int note = argc > 8 ? atoi (argv[8]) : 57;
    const float cdrv = argc > 9 ? (float) atof (argv[9]) : 0.f;
    const float csat = argc > 10 ? (float) atof (argv[10]) : 0.f;

    // optional melody: argv[11] = comma list of MIDI notes, argv[12] = ms per note (default 250)
    std::vector<int> melody;
    double noteDur = 0.25;
    if (argc > 11 && argv[11][0] != 0)
    {
        const char* p = argv[11];
        while (*p)
        {
            const int n = atoi (p);
            if (n >= 1 && n <= 127) melody.push_back (n);   // ignore garbage, clamp MIDI range
            while (*p && *p != ',') ++p;
            while (*p == ',') ++p;
        }
        if (argc > 12) noteDur = atof (argv[12]) / 1000.0;
        if (noteDur < 0.02) noteDur = 0.02;
    }

    Core core;
    core.prepare (sr);
    core.setParams (mode, cons, form, drv);
    core.setOutLp (lpf);
    core.setCarrierShape (cdrv, csat);

    PolySaw saw;
    saw.prepare (sr);
    saw.noteOn (note);

    const bool melodyOn = ! melody.empty();
    const size_t noteLen = (size_t) std::lround (noteDur * sr);
    int curNote = note;
    size_t notePos = 0;
    if (melodyOn) { curNote = melody[0]; saw.noteOn (curNote); }

    std::vector<float> L (voice.size(), 0.f), R (voice.size(), 0.f);
    for (size_t i = 0; i < voice.size(); ++i)
    {
        if (melodyOn && i >= noteLen * (notePos + 1))
        {
            saw.noteOff (curNote);
            ++notePos;
            if (notePos < melody.size()) { curNote = melody[notePos]; saw.noteOn (curNote); }
        }
        float cl, cr, yl, yr;
        saw.next (cl, cr);
        core.process (voice[i], cl, cr, yl, yr);
        L[i] = yl; R[i] = yr;
    }

    if (! writeWav (argv[2], L, R, sr)) { printf ("ERROR: cannot write %s\n", argv[2]); return 1; }
    printf ("OK %zu frames sr %.0f\n", voice.size(), sr);
    return 0;
}