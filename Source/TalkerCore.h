#pragma once

// JUCE-free DSP for the Talker emulation (so it can be tested offline).
//   Core    : LPC vocoder (analysis on the voice, all-pole lattice on the carrier)
//   PolySaw : small polyphonic detuned-saw synth used as the default carrier

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace talker
{
constexpr double kPi = 3.14159265358979323846;

inline float ramp (float x, float lo, float hi) noexcept
{
    const float t = std::min (1.0f, std::max (0.0f, (x - lo) / (hi - lo)));
    return t * t * (3.0f - 2.0f * t);
}

inline double polyBlep (double t, double dt) noexcept
{
    if (t < dt)       { t /= dt;            return t + t - t * t - 1.0; }
    if (t > 1.0 - dt) { t = (t - 1.0) / dt; return t * t + t + t + 1.0; }
    return 0.0;
}

inline float coefFor (double seconds, double sr) noexcept
{
    return (float) (1.0 - std::exp (-1.0 / (seconds * sr)));
}

//==============================================================================
struct Biquad
{
    float b0 = 1.f, b1 = 0.f, b2 = 0.f, a1 = 0.f, a2 = 0.f, z1 = 0.f, z2 = 0.f;

    float process (float x) noexcept
    {
        const float y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }
    void reset() noexcept { z1 = z2 = 0.f; }

    void lowpass (double fs, double f, double q)
    {
        const double w = 2.0 * kPi * f / fs, c = std::cos (w), al = std::sin (w) / (2.0 * q);
        set ((1 - c) * 0.5, 1 - c, (1 - c) * 0.5, 1 + al, -2 * c, 1 - al);
    }
    void highpass (double fs, double f, double q)
    {
        const double w = 2.0 * kPi * f / fs, c = std::cos (w), al = std::sin (w) / (2.0 * q);
        set ((1 + c) * 0.5, -(1 + c), (1 + c) * 0.5, 1 + al, -2 * c, 1 - al);
    }
    void bandpass (double fs, double f, double q)
    {
        const double w = 2.0 * kPi * f / fs, c = std::cos (w), al = std::sin (w) / (2.0 * q);
        set (al, 0.0, -al, 1 + al, -2 * c, 1 - al);
    }
    void peak (double fs, double f, double q, double gainDb)
    {
        const double A = std::pow (10.0, gainDb / 40.0);
        const double w = 2.0 * kPi * f / fs, c = std::cos (w), al = std::sin (w) / (2.0 * q);
        set (1 + al * A, -2 * c, 1 - al * A, 1 + al / A, -2 * c, 1 - al / A);
    }
    void highShelf (double fs, double f, double q, double gainDb)
    {
        const double A = std::pow (10.0, gainDb / 40.0);
        const double w = 2.0 * kPi * f / fs, c = std::cos (w), al = std::sin (w) / (2.0 * q);
        const double t = 2.0 * std::sqrt (A) * al;
        set (A * ((A + 1) + (A - 1) * c + t), -2 * A * ((A - 1) + (A + 1) * c), A * ((A + 1) + (A - 1) * c - t),
             (A + 1) - (A - 1) * c + t, 2 * ((A - 1) - (A + 1) * c), (A + 1) - (A - 1) * c - t);
    }

private:
    void set (double B0, double B1, double B2, double A0, double A1, double A2)
    {
        b0 = (float) (B0 / A0); b1 = (float) (B1 / A0); b2 = (float) (B2 / A0);
        a1 = (float) (A1 / A0); a2 = (float) (A2 / A0);
    }
};

//==============================================================================
// 15-band filterbank vocoder in the style of Paul Kellett's mdaVocoder.
// The voice band envelopes scale the band-passed carrier; a sibilance HF band
// adds "hi thru" (voice HF) and "hi band" (carrier HF). Runs at host rate, the
// bank at half rate. CONSONANTS drives the HF amounts, FORMANT shifts the bank.
//==============================================================================
class Vocoder
{
public:
    static constexpr int kNumBands = 15;

    void prepare (double sampleRate)
    {
        sr = sampleRate;
        for (auto& b : bands) b = Band();
        hfEnv = prevV = prevCL = prevCR = vz0 = vz1 = cz0L = cz1L = cz0R = cz1R = 0.f;
        kval = ooL = ooR = 0.f;
        ht = hh = 0.f;
        cGate = 0.f;
        cAtk = coefFor (0.002, sampleRate);
        cRel = coefFor (0.080, sampleRate);
        lastFormant = 1e9f;
        setFormant (0.f);
    }

    void setAmounts (float consonants)
    {
        ht = 0.5f * consonants;
        hh = 2.0f * consonants * consonants;
    }

    void setFormant (float st)
    {
        if (st == lastFormant) return;
        lastFormant = st;

        static const float bandHz[kNumBands] =
            { 95.f, 195.f, 350.f, 540.f, 750.f, 1000.f, 1250.f, 1500.f,
              1750.f, 2000.f, 2300.f, 2750.f, 3250.f, 4000.f, 5000.f };

        const double tpofs = 2.0 * kPi / sr;
        const double rr = 1.0 - std::pow (10.0, -1.66);   // mda default filter q
        const float sh = std::exp2 (st / 12.0f);

        const float baseSpd = 0.0073f;                    // mda default envelope speed
        const double relR = 0.022 / (double) kNumBands;

        for (int i = 0; i < kNumBands; ++i)
        {
            Band& B = bands[(size_t) i];
            const double f = (double) bandHz[i] * sh;
            const double th1 = std::acos (std::min (1.0, std::max (-1.0,
                                   (2.0 * rr * std::cos (tpofs * f)) / (1.0 + rr * rr))));
            const double f2 = f * 0.96;   // 2nd stage slightly detuned: no resonance peaks
            const double th2 = std::acos (std::min (1.0, std::max (-1.0,
                                    (2.0 * rr * std::cos (tpofs * f2)) / (1.0 + rr * rr))));

            B.voice.a0 = B.car[0].a0 = B.car[1].a0 = (float) (2.0 * rr * std::cos (th1));
            B.voice.a1 = B.car[0].a1 = B.car[1].a1 = (float) (-rr * rr);
            B.voice.a2 = B.car[0].a2 = B.car[1].a2 = (float) (2.0 * rr * std::cos (th2));

            B.rel = std::max ((float) (0.025 - relR * (double) (kNumBands - i)), baseSpd);
        }
        hfRel = 0.5f * baseSpd;
        gain = 0.009f;
    }

    // optional output low-pass (reference Nu Vo is hard-limited to ~5.3 kHz)
    void setOutLp (float hz, double sampleRate)
    {
        if (hz == outLpHz && sampleRate == lpSr) return;
        outLpHz = hz;
        lpSr = sampleRate;
        if (hz < 19000.0f)
        {
            olp[0].lowpass (sampleRate, hz, 0.9);
            olp[1].lowpass (sampleRate, hz, 0.9);
        }
    }

    void process (float voice, float cL, float cR, float& yL, float& yR) noexcept
    {
        const float dV = voice - prevV;                 // first difference
        prevV = voice;
        const float ax = std::fabs (dV);
        hfEnv -= hfRel * (hfEnv - ax);                  // sibilance envelope (full rate)

        const float dCL = cL - prevCL, dCR = cR - prevCR;
        prevCL = cL; prevCR = cR;
        float oL = hfEnv * (ht * dV + hh * dCL);        // hi thru + hi band (L)
        float oR = hfEnv * (ht * dV + hh * dCR);

        kval += 1.f;
        if (kval >= 2.f)                                // bank runs at half rate
        {
            kval -= 2.f;
            // pre-emphasis zeros applied once instead of in every resonator
            const float aa = dV + vz1 - vz0 - vz0;
            vz1 = vz0; vz0 = dV;
            const float bbL = cL + cz1L - cz0L - cz0L;
            cz1L = cz0L; cz0L = cL;
            const float bbR = cR + cz1R - cz0R - cz0R;
            cz1R = cz0R; cz0R = cR;

            float sumL = 0.f, sumR = 0.f;
            for (int i = 0; i < kNumBands; ++i)
            {
                Band& B = bands[(size_t) i];
                const float vb = B.voice.process (aa);
                B.env -= B.rel * (B.env - std::fabs (vb));
                sumL += B.car[0].process (bbL) * B.env;
                sumR += B.car[1].process (bbR) * B.env;
            }
            ooL = sumL; ooR = sumR;
        }
        oL += gain * ooL;
        oR += gain * ooR;

        // Talker behaviour: with no source signal the output is silent
        // (this also stops the "hi thru" voice-HF leak on an empty carrier)
        const float ca = std::max (std::fabs (cL), std::fabs (cR));
        cGate += (ca - cGate) * (ca > cGate ? cAtk : cRel);
        const float cg = ramp (cGate, 0.002f, 0.020f);

        yL = oL * cg; yR = oR * cg;
        if (outLpHz < 19000.0f) { yL = olp[0].process (yL); yR = olp[1].process (yR); }
    }

private:
    struct Stage
    {
        float a0 = 0.f, a1 = 0.f, a2 = 0.f;
        float s1 = 0.f, s2 = 0.f, s3 = 0.f, s4 = 0.f;
        float process (float x) noexcept
        {
            const float t = a0 * s1 + a1 * s2 + x;
            s2 = s1; s1 = t;
            const float y = t + a2 * s3 + a1 * s4;
            s4 = s3; s3 = y;
            return y;
        }
        void reset() noexcept { s1 = s2 = s3 = s4 = 0.f; }
    };
    struct Band { Stage voice, car[2]; float env = 0.f, rel = 0.f; };

    Band bands[kNumBands];
    Biquad olp[2];
    float outLpHz = 20000.f;
    double lpSr = 0.0;
    float hfEnv = 0.f, hfRel = 0.003f, gain = 0.009f;
    float prevV = 0.f, prevCL = 0.f, prevCR = 0.f;
    float vz0 = 0.f, vz1 = 0.f, cz0L = 0.f, cz1L = 0.f, cz0R = 0.f, cz1R = 0.f;
    float kval = 0.f, ooL = 0.f, ooR = 0.f, ht = 0.f, hh = 0.f;
    float cGate = 0.f, cAtk = 0.01f, cRel = 0.001f;
    double sr = 44100.0;
    float lastFormant = 1e9f;
};

//==============================================================================
// Wha Nu (v1): the voice envelope sweeps a resonant wah on the source.
//==============================================================================
class WhaWah
{
public:
    void prepare (double sampleRate)
    {
        sr = sampleRate;
        envAtk = coefFor (0.001, sampleRate);
        envRel = coefFor (0.060, sampleRate);
        swCoef = coefFor (0.010, sampleRate);
        for (auto& b : bp) b.reset();
        env = sweep = 0.f;
        setCenter (250.0);
        lastF = 250.f;
    }

    void process (float voice, float cL, float cR, float& yL, float& yR) noexcept
    {
        // voice envelope: fast attack, medium release (syllable rate)
        const float a = std::fabs (voice);
        env += (a - env) * (a > env ? envAtk : envRel);

        // envelope -> sweep position (speech peaks reach the full range)
        const float t = std::min (1.f, std::max (0.f, env * 6.f));
        sweep += (t - sweep) * swCoef;

        const float f = 250.f * std::pow (2200.f / 250.f, sweep);
        if (std::fabs (f - lastF) > 0.5f) { setCenter (f); lastF = f; }

        const float wl = bp[0].process (bp[1].process (cL));
        const float wr = bp[2].process (bp[3].process (cR));
        yL = 0.85f * wl + 0.15f * cL;      // wah character with a little body
        yR = 0.85f * wr + 0.15f * cR;
    }

private:
    void setCenter (double f)
    {
        bp[0].bandpass (sr, f, 2.2); bp[1].bandpass (sr, f, 2.2);
        bp[2].bandpass (sr, f, 2.2); bp[3].bandpass (sr, f, 2.2);
    }

    Biquad bp[4];
    float env = 0.f, sweep = 0.f, lastF = 250.f;
    float envAtk = 0.01f, envRel = 0.001f, swCoef = 0.001f;
    double sr = 44100.0;
};

//==============================================================================
class Core
{
public:
    static constexpr int kMaxOrder = 16;
    static constexpr int kMaxLag = 28;

    void prepare (double sampleRate)
    {
        hostSr = sampleRate;
        decim  = std::max (1, (int) std::lround (sampleRate / 16000.0));
        intSr  = sampleRate / (double) decim;
        phase  = 0;

        winLen  = std::max (32, (int) std::lround (0.020 * intSr));
        hopSize = std::max (8,  (int) std::lround (0.010 * intSr));
        hopCount = 0;
        wpos = 0;

        ring.assign ((size_t) winLen, 0.f);
        rawRing.assign ((size_t) winLen, 0.f);
        xw.assign ((size_t) winLen, 0.f);
        window.assign ((size_t) winLen, 0.f);

        double e = 0.0;
        for (int i = 0; i < winLen; ++i)
        {
            const double w = 0.5 * (1.0 - std::cos (2.0 * kPi * i / (winLen - 1)));
            window[(size_t) i] = (float) w;
            e += w * w;
        }
        winEnergy = (float) e;

        kSm = coefFor (0.006, intSr);
        gSm = coefFor (0.004, intSr);
        uSm = coefFor (0.004, intSr);
        envCoef = coefFor (0.030, intSr);
        envAtk  = coefFor (0.0003, intSr);
        gAtk = coefFor (0.005, intSr);
        gRel = coefFor (0.120, intSr);
        powCoef  = coefFor (0.030, intSr);
        corrUp   = coefFor (0.080, intSr);
        corrDown = coefFor (0.015, intSr);
        sibAtk = coefFor (0.0015, hostSr);
        sibRel = coefFor (0.045, hostSr);

        const double fc = std::min (7000.0, 0.45 * intSr);
        lpV[0].lowpass (hostSr, fc, 0.5412);
        lpV[1].lowpass (hostSr, fc, 1.3066);
        lpV[0].reset(); lpV[1].reset();

        const double q6[3] = { 0.5176, 0.7071, 1.9319 };
        for (auto& c : ch)
        {
            c.lpC[0].lowpass (hostSr, fc, 0.5412);
            c.lpC[1].lowpass (hostSr, fc, 1.3066);
            for (int i = 0; i < 3; ++i) c.lpO[i].lowpass (hostSr, fc, q6[i]);
            c.sibHp.highpass (hostSr, 6000.0, 0.7);
            c.sibLp.lowpass (hostSr, 8500.0, 1.0);
            c.lpC[0].reset(); c.lpC[1].reset(); c.sibHp.reset(); c.sibLp.reset();
            for (auto& f : c.lpO) f.reset();
            std::fill (std::begin (c.b), std::end (c.b), 0.f);
            std::fill (std::begin (c.hist), std::end (c.hist), 0.f);
            c.envC = c.deem = 0.f;
        }
        sibVbp.bandpass (hostSr, 5600.0, 0.7);
        sibVbp.reset();
        sibEnv = 0.f;

        std::fill (std::begin (kCur), std::end (kCur), 0.f);
        std::fill (std::begin (kTgt), std::end (kTgt), 0.f);
        gainCur = gainTgt = uCur = uTgt = gateCur = gateTgt = 0.f;
        voicePrev = 0.f;
        floorDb = -60.f;
        vPow = vPowTgt = oPow = 0.f;
        corrCur = 1.f;

        modeSet = false;
        applyMode (nuvo);
        modeSet = true;

        voc.prepare (sampleRate);
        voc.setAmounts (sens);
        wha.prepare (sampleRate);

        cAtk = coefFor (0.002, hostSr);
        cRel = coefFor (0.060, hostSr);
        cGateCur = cGateTgt = 0.f;
        outLp[0].reset();
        outLp[1].reset();
    }

    // mode 0 = TalkBox (LPC), 1 = NuVo (LPC), 2 = bank vocoder,
    // 3 = Wha Nu (voice-controlled wah); consonants 0..1, formant in
    // semitones, drive 0..1
    void setParams (int newMode, float consonants, float formant, float drive)
    {
        consonants = std::min (1.f, std::max (0.f, consonants));
        sens      = consonants;
        noiseGain = 0.5f + consonants;
        sibAmt    = consonants;   // ref Talk Box air is prominent: full-strength sibilance path
        formantSt = formant;
        driveAmt  = drive;
        if (newMode == 2)
        {
            voc.setAmounts (consonants);
            voc.setFormant (formant);
        }
        if (! modeSet || newMode != mode)
        {
            mode = newMode;
            applyMode (newMode != 0);   // NuVo voicing for the LPC modes
        }
    }

    // optional output low-pass for the LPC path (Talk Box reference is dark above ~5 kHz)
    void setOutLp (float hz)
    {
        if (hz == outLpHz && outLpSr == hostSr) return;
        outLpHz = hz;
        outLpSr = hostSr;
        voc.setOutLp (hz, hostSr);   // bank vocoder path honours the same ceiling
        if (hz < 19000.0f)
        {
            outLp[0].lowpass (hostSr, hz, 0.9);
            outLp[1].lowpass (hostSr, hz, 0.9);
        }
    }

    int getLatencySamples() const noexcept { return 2 * decim; }

    // meters (updated every analysis hop)
    float meterLevel() const noexcept    { return mLevel; }
    float meterVoiced() const noexcept   { return mVoiced; }
    float meterUnvoiced() const noexcept { return mUnvoiced; }

    // one host-rate sample in, one stereo sample out
    void process (float voice, float cL, float cR, float& outL, float& outR) noexcept
    {
        if (mode == 3)   // Wha Nu: voice envelope sweeps a wah on the source
        {
            wha.process (voice, cL, cR, outL, outR);
            // keep the voice meter alive so the editor hint stays correct
            vPowTgt = voice * voice;
            vPow += (vPowTgt - vPow) * powCoef;
            const float dB = 10.0f * std::log10 (vPow + 1e-12f);
            mLevel = std::min (1.f, std::max (0.f, (dB + 80.f) / 80.f));
            mVoiced = mUnvoiced = 0.f;
            return;
        }

        if (mode == 2)   // Vocoder: host-rate filterbank, no decimation
        {
            voc.process (voice, cL, cR, outL, outR);
            if (driveAmt > 0.001f)
            {
                const float g = 1.0f + 8.0f * driveAmt;
                outL = std::tanh (outL * g) / std::sqrt (g);
                outR = std::tanh (outR * g) / std::sqrt (g);
            }
            // keep the voice meter alive so the editor hint stays correct
            vPowTgt = voice * voice;
            vPow += (vPowTgt - vPow) * powCoef;
            const float dB = 10.0f * std::log10 (vPow + 1e-12f);
            mLevel = std::min (1.f, std::max (0.f, (dB + 80.f) / 80.f));
            mVoiced = mUnvoiced = 0.f;
            return;
        }

        const float vf  = lpV[1].process (lpV[0].process (voice));
        const float cfL = ch[0].lpC[1].process (ch[0].lpC[0].process (cL));
        const float cfR = ch[1].lpC[1].process (ch[1].lpC[0].process (cR));

        // HF envelope of the voice for the sibilance ("air") path
        const float axV = std::fabs (sibVbp.process (voice));
        sibEnv += (axV - sibEnv) * (axV > sibEnv ? sibAtk : sibRel);

        if (++phase >= decim)
        {
            phase = 0;
            float y0 = 0.f, y1 = 0.f;
            step (vf, cfL, cfR, y0, y1);
            for (int ci = 0; ci < 2; ++ci)
            {
                float* h = ch[ci].hist;
                h[3] = h[2]; h[2] = h[1]; h[1] = h[0];
                h[0] = ci == 0 ? y0 : y1;
            }
        }

        // Catmull-Rom between the two middle points of 4 chronological samples
        const float t = (float) phase / (float) decim;
        const float sibLevel = sibAmt * 1.5f * sibEnv * uCur * gateCur;
        float y[2];
        for (int ci = 0; ci < 2; ++ci)
        {
            auto& c = ch[ci];
            const float p0 = c.hist[3], p1 = c.hist[2], p2 = c.hist[1], p3 = c.hist[0];
            float v = 0.5f * ((2.0f * p1) + t * ((p2 - p0)
                    + t * ((2.0f * p0 - 5.0f * p1 + 4.0f * p2 - p3)
                    + t * (3.0f * (p1 - p2) + (p3 - p0)))));
            v = c.lpO[2].process (c.lpO[1].process (c.lpO[0].process (v)));
            if (outLpHz < 19000.0f) v = outLp[ci].process (v);
            // sibilance sits above the output ceiling in the reference, add it after
            v += sibLevel * c.sibLp.process (c.sibHp.process (noise()));
            y[ci] = v;
        }
        outL = y[0];
        outR = y[1];
    }

private:
    struct Chan
    {
        Biquad lpC[2], lpO[3], peak, shelf, sibHp, sibLp;
        float b[kMaxOrder + 1] = {};
        float hist[4] = {};
        float envC = 0.f, deem = 0.f;
    };

    float noise() noexcept   // unit variance
    {
        rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5;
        return (float) (int32_t) rng * (1.7320508f / 2147483648.0f);
    }

    void applyMode (bool nuvoMode)
    {
        nuvo     = nuvoMode;
        order    = nuvo ? 14 : 10;
        preEmph  = nuvo ? 0.97f : 0.90f;
        wn       = nuvo ? 3e-5f : 2e-4f;
        const double lagHz = nuvo ? 40.0 : 100.0;
        for (int i = 0; i <= kMaxOrder; ++i)
        {
            const double x = 2.0 * kPi * lagHz * i / intSr;
            lagWin[i] = (float) std::exp (-0.5 * x * x);
        }
        for (auto& c : ch)
        {
            c.peak.peak (intSr, 1100.0, 0.9, nuvo ? 0.0 : 2.0);
            c.shelf.highShelf (intSr, 3500.0, 0.7, nuvo ? 4.0 : 3.0);
        }
    }

    // LPC analysis every hop: autocorrelation (with formant-scaled lags) ->
    // Levinson-Durbin -> reflection coefficients, voiced/unvoiced decision, gate.
    void analyse()
    {
        const int N = winLen;
        double r0 = 0.0, r1 = 0.0;
        int zc = 0;
        float prev = 0.f;
        for (int i = 0; i < N; ++i)
        {
            const int idx = (wpos + i) % N;
            xw[(size_t) i] = ring[(size_t) idx] * window[(size_t) i];
            const float xr = rawRing[(size_t) idx];
            r0 += (double) xr * xr;
            if (i > 0)
            {
                r1 += (double) xr * prev;
                if ((xr >= 0.f) != (prev >= 0.f)) ++zc;
            }
            prev = xr;
        }

        vPowTgt = (float) (r0 / N);
        const float dB  = 10.0f * std::log10 (vPowTgt + 1e-12f);
        const float zcr = (float) zc / (float) (N - 1);
        const float r1n = r0 > 1e-9 ? (float) (r1 / r0) : 0.f;

        const float uZ = ramp (zcr, 0.18f, 0.38f);
        const float uR = ramp (0.7f - r1n, 0.0f, 0.5f);
        const float score = 0.5f * (uZ + uR);
        const float thr = 0.9f - 0.6f * sens;
        uTgt = ramp (score, thr - 0.15f, thr + 0.15f);

        // automatic gate: follow the noise floor, open ~8 dB above it
        if (dB < floorDb) floorDb += (dB - floorDb) * 0.3f; else floorDb += 0.01f;
        floorDb = std::min (-40.f, std::max (-90.f, floorDb));
        const float gthr = std::min (-42.f, std::max (-70.f, floorDb + 8.f));
        gateTgt = ramp (dB, gthr - 4.f, gthr + 2.f);

        mLevel = std::min (1.f, std::max (0.f, (dB + 80.f) / 80.f));
        mVoiced = (1.f - uTgt) * gateTgt;
        mUnvoiced = uTgt * gateTgt;

        const float beta = std::exp2 (formantSt / 12.0f);
        const int needLag = std::min ({ kMaxLag, N - 2, (int) std::ceil ((float) order * beta) + 2 });

        double Rf[kMaxLag + 1] = {};
        for (int lag = 0; lag <= needLag; ++lag)
        {
            double s = 0.0;
            for (int i = lag; i < N; ++i) s += (double) xw[(size_t) i] * (double) xw[(size_t) (i - lag)];
            Rf[lag] = s;
        }
        if (Rf[0] < 1e-8)
        {
            std::fill (std::begin (kTgt), std::end (kTgt), 0.f);
            gainTgt = 0.f;
            gateTgt = 0.f;
            return;
        }

        auto at = [&] (int k) { k = std::abs (k); return k <= needLag ? Rf[k] : 0.0; };
        double R[kMaxOrder + 1] = {};
        R[0] = Rf[0];
        for (int i = 1; i <= order; ++i)
        {
            const double pos = (double) beta * i;
            const int i0 = (int) std::floor (pos);
            const double t = pos - i0;
            const double p0 = at (i0 - 1), p1 = at (i0), p2 = at (i0 + 1), p3 = at (i0 + 2);
            R[i] = (p1 + 0.5 * t * (p2 - p0 + t * (2 * p0 - 5 * p1 + 4 * p2 - p3
                                                  + t * (3 * (p1 - p2) + p3 - p0)))) * lagWin[i];
        }
        // shifting formants down empties the top of the spectrum: raise the noise floor
        const double wnEff = (double) wn + 0.012 * std::max (0.0, 1.0 - (double) beta);
        R[0] = R[0] * (1.0 + wnEff) + 1e-9;

        double a[kMaxOrder + 1] = { 1.0 }, tmp[kMaxOrder + 1] = {}, kk[kMaxOrder + 1] = {};
        double E = R[0];
        for (int i = 1; i <= order; ++i)
        {
            double acc = R[i];
            for (int j = 1; j < i; ++j) acc += a[j] * R[i - j];
            double k = std::min (0.995, std::max (-0.995, -acc / E));
            kk[i] = k;
            for (int j = 0; j <= i; ++j) tmp[j] = a[j];
            for (int j = 1; j < i; ++j) a[j] = tmp[j] + k * tmp[i - j];
            a[i] = k;
            E *= (1.0 - k * k);
        }
        for (int i = 1; i <= kMaxOrder; ++i) kTgt[i] = i <= order ? (float) kk[i] : 0.f;
        gainTgt = std::sqrt ((float) std::max (E, 0.0) / winEnergy);
    }

    // one sample at the internal (~16 kHz) rate
    void step (float voice, float cL, float cR, float& yL, float& yR) noexcept
    {
        const float pre = voice - preEmph * voicePrev;
        voicePrev = voice;
        ring[(size_t) wpos] = pre;
        rawRing[(size_t) wpos] = voice;
        wpos = (wpos + 1) % winLen;
        if (++hopCount >= hopSize) { hopCount = 0; analyse(); }

        for (int i = 1; i <= kMaxOrder; ++i) kCur[i] += (kTgt[i] - kCur[i]) * kSm;
        gateCur += (gateTgt - gateCur) * (gateTgt > gateCur ? gAtk : gRel);
        gainCur += (gainTgt * gateCur - gainCur) * gSm;
        uCur    += (uTgt - uCur) * uSm;

        // Talker behaviour: no source signal -> silence (no noise fallback)
        const float cAbs = std::max (std::fabs (cL), std::fabs (cR));
        cGateTgt = ramp (cAbs, 0.0015f, 0.020f);
        cGateCur += (cGateTgt - cGateCur) * (cGateTgt > cGateCur ? cAtk : cRel);

        const float cIn[2] = { cL, cR };
        float yc[2];
        for (int ci = 0; ci < 2; ++ci)
        {
            Chan& S = ch[ci];
            const float c2 = cIn[ci] * cIn[ci];
            S.envC += (c2 > S.envC ? envAtk : envCoef) * (c2 - S.envC);
            const float cN = cIn[ci] / std::sqrt (S.envC + 1e-4f);

            float f = ((1.0f - uCur) * cN + uCur * noiseGain * noise()) * gainCur * cGateCur;
            for (int i = kMaxOrder; i >= 1; --i)
            {
                f -= kCur[i] * S.b[i - 1];
                S.b[i] = S.b[i - 1] + kCur[i] * f;
            }
            S.b[0] = f;
            if (! std::isfinite (f))
            {
                std::fill (std::begin (S.b), std::end (S.b), 0.f);
                f = 0.f;
            }

            float y = f + preEmph * S.deem;
            S.deem = y;
            yc[ci] = S.shelf.process (S.peak.process (y));
        }

        // level matching: a harmonic carrier excites the vocal-tract filter differently
        // than the voice does, so output power is steered to the analysed voice power
        vPow += (vPowTgt - vPow) * powCoef;
        oPow += (0.5f * (yc[0] * yc[0] + yc[1] * yc[1]) - oPow) * powCoef;
        float cT = vPow > 1e-10f ? std::sqrt (vPow / (oPow + 1e-12f)) : 1.0f;
        cT = std::min (3.0f, std::max (0.3f, cT));
        corrCur += (cT - corrCur) * (cT > corrCur ? corrUp : corrDown);

        for (int ci = 0; ci < 2; ++ci)
        {
            float y = yc[ci] * corrCur;
            if (driveAmt > 0.001f)
            {
                const float g = 1.0f + 8.0f * driveAmt;
                y = std::tanh (y * g) / std::sqrt (g);
            }
            (ci == 0 ? yL : yR) = y;
        }
    }

    Vocoder voc;
    WhaWah wha;
    int mode = 0;

    double hostSr = 44100.0, intSr = 16000.0;
    int decim = 3, phase = 0;
    Biquad lpV[2], sibVbp;
    Chan ch[2];

    int winLen = 320, hopSize = 160, hopCount = 0, wpos = 0;
    std::vector<float> ring, rawRing, window, xw;
    float winEnergy = 1.f, lagWin[kMaxOrder + 1] = {};
    float wn = 3e-5f, preEmph = 0.97f, voicePrev = 0.f;
    int order = 14;
    bool nuvo = true, modeSet = false;

    float kCur[kMaxOrder + 1] = {}, kTgt[kMaxOrder + 1] = {};
    float gainCur = 0.f, gainTgt = 0.f, uCur = 0.f, uTgt = 0.f, gateCur = 0.f, gateTgt = 0.f;
    float kSm = 0.01f, gSm = 0.01f, uSm = 0.01f, envCoef = 0.001f, envAtk = 0.2f, gAtk = 0.01f, gRel = 0.001f;
    float sibAtk = 0.01f, sibRel = 0.001f, sibEnv = 0.f;
    float floorDb = -60.f;
    float vPow = 0.f, vPowTgt = 0.f, oPow = 0.f, corrCur = 1.f, powCoef = 0.01f, corrUp = 0.001f, corrDown = 0.01f;

    Biquad outLp[2];
    float outLpHz = 20000.f;
    double outLpSr = 0.0;
    float sens = 0.6f, noiseGain = 1.1f, sibAmt = 0.36f, formantSt = 0.f, driveAmt = 0.2f;
    float cGateCur = 0.f, cGateTgt = 0.f, cAtk = 0.01f, cRel = 0.001f;
    float mLevel = 0.f, mVoiced = 0.f, mUnvoiced = 0.f;
    uint32_t rng = 22222u;
};

//==============================================================================
// 6-voice polyphonic detuned saw (stereo). Default carrier.
//==============================================================================
class PolySaw
{
public:
    void prepare (double sampleRate)
    {
        sr = sampleRate;
        atk = coefFor (0.003, sr);
        rel = coefFor (0.060, sr);
        for (auto& v : voices) v = Voice();
        bend = 0.f;
        clock = 0;
    }

    void noteOn (int note)
    {
        Voice* t = nullptr;
        for (auto& v : voices) if (v.note == note) { t = &v; break; }
        if (t == nullptr) for (auto& v : voices) if (! v.held && v.env < 0.001f) { t = &v; break; }
        if (t == nullptr)
        {
            t = &voices[0];
            for (auto& v : voices) if (v.age < t->age) t = &v;   // steal the oldest
        }
        t->note = note; t->held = true; t->age = ++clock;
        t->p1 = t->p2 = 0.0;
        if (t->env < 0.001f) t->env = 0.f;
    }

    void noteOff (int note)
    {
        for (auto& v : voices) if (v.note == note) v.held = false;
    }

    void allOff() { for (auto& v : voices) v.held = false; }
    void setBend (float semitones) { bend = semitones; }

    void next (float& l, float& r) noexcept
    {
        double sl = 0.0, sr_ = 0.0;
        for (auto& v : voices)
        {
            v.env += ((v.held ? 1.f : 0.f) - v.env) * (v.held ? atk : rel);
            if (v.env < 1e-5f && ! v.held) { v.env = 0.f; v.note = -1; continue; }

            const double f1 = 440.0 * std::exp2 (((double) v.note + (double) bend - 69.0) / 12.0);
            const double f2 = f1 * 1.004;                       // ~7 cent detune
            const double d1 = std::min (0.45, f1 / sr), d2 = std::min (0.45, f2 / sr);
            v.p1 += d1; if (v.p1 >= 1.0) v.p1 -= 1.0;
            v.p2 += d2; if (v.p2 >= 1.0) v.p2 -= 1.0;
            const double a = 2.0 * v.p1 - 1.0 - polyBlep (v.p1, d1);
            const double b = 2.0 * v.p2 - 1.0 - polyBlep (v.p2, d2);
            sl  += (0.65 * a + 0.35 * b) * v.env;
            sr_ += (0.35 * a + 0.65 * b) * v.env;
        }
        l = (float) (0.3 * sl);
        r = (float) (0.3 * sr_);
    }

    bool anyActive() const noexcept
    {
        for (auto& v : voices) if (v.held || v.env > 1e-4f) return true;
        return false;
    }

private:
    struct Voice { int note = -1; bool held = false; double p1 = 0, p2 = 0; float env = 0.f; uint32_t age = 0; };
    Voice voices[6];
    double sr = 44100.0;
    float atk = 0.01f, rel = 0.001f, bend = 0.f;
    uint32_t clock = 0;
};

} // namespace talker
