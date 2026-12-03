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
// Hidden voice compressor: radio-announcer style - 10:1 with fast attack,
// sitting directly on the voice input so the LPC analysis and the gate see an
// even, dense vocal signal. No UI - always on. Digital silence stays silent.
//==============================================================================
class VoiceComp
{
public:
    void prepare (double sampleRate)
    {
        atk  = coefFor (0.002, sampleRate);
        rel  = coefFor (0.080, sampleRate);
        gAtk = coefFor (0.003, sampleRate);
        gRel = coefFor (0.060, sampleRate);
        look = (int) std::lround (0.004 * sampleRate);
        buf.assign ((size_t) std::max (1, look), 0.f); pos = 0;
        env = redCur = 0.f;
    }
    int lookahead() const noexcept { return look; }

    float process (float x) noexcept
    {
        float xd = x;
        if (look > 0) { xd = buf[(size_t) pos]; buf[(size_t) pos] = x; pos = pos + 1 == look ? 0 : pos + 1; }
        const float a = std::fabs (x);
        env += (a - env) * (a > env ? atk : rel);

        const float edB  = 20.0f * std::log10 (env + 1e-9f);
        const float over = edB - thrDb;
        const float knee = ramp (over, -3.f, 3.f);
        const float red  = knee * std::max (0.f, over) * (1.f - 1.f / ratio);
        redCur += (red - redCur) * (red > redCur ? gAtk : gRel);

        return xd * (makeup * std::pow (10.0f, -redCur / 20.0f));
    }

private:
    float atk = 0.01f, rel = 0.001f, gAtk = 0.01f, gRel = 0.001f;
    float env = 0.f, redCur = 0.f;
    std::vector<float> buf; int pos = 0, look = 0;
    static constexpr float thrDb = -38.0f, ratio = 4.0f, makeup = 2.51189f;
};

//==============================================================================
// Hidden voice gate: sits after the compressor and mutes the noise floor the
// compressor raises between words (broadcast chain: EQ -> comp -> gate).
// Instant attack, ~80 ms hold, ~120 ms release. The threshold follows a slow
// minimum follower (the noise floor) plus offset, so it adapts to the room
// but never mutes real speech. Digital silence stays silent.
//==============================================================================
class VoiceGate
{
public:
    void prepare (double sampleRate)
    {
        aEnv = coefFor (0.020, sampleRate);   // tracks the mean, not the spikes
        rEnv = coefFor (0.050, sampleRate);
        floorUp = 0.5f / (float) sampleRate;    // floor climbs ~0.5 dB/s at most
        floorDn = 0.002f;
        rel     = coefFor (0.120, sampleRate);
        holdN   = (int) std::lround (0.080 * sampleRate);
        env = gate = 0.f;
        floorDb = -60.f;
        holdCnt = 0;
    }

    // RMS-domain envelope: speech sits far above the noise floor here, so a
    // fixed offset above the tracked floor separates talk from pause reliably
    float process (float x) noexcept
    {
        const float a = x * x;
        env += (a - env) * (a > env ? aEnv : rEnv);
        const float dB = 10.0f * std::log10 (env + 1e-12f);
        if (dB < floorDb) floorDb += (dB - floorDb) * floorDn;
        else              floorDb += floorUp;
        floorDb = std::min (-40.f, std::max (-90.f, floorDb));
        const float thr  = std::min (-25.f, std::max (-50.f, floorDb + 15.f));
        const float open = ramp (dB, thr - 2.f, thr + 4.f);
        if (open > 0.999f) holdCnt = holdN;
        else if (holdCnt > 0) --holdCnt;
        const float tgt = holdCnt > 0 ? 1.0f : open;
        gate += (tgt - gate) * (tgt > gate ? 1.0f : rel);
        return x * gate;
    }

private:
    float aEnv = 0.01f, rEnv = 0.001f, floorUp = 1e-5f, floorDn = 0.002f, rel = 0.001f;
    float env = 0.f, gate = 0.f, floorDb = -60.f;
    int holdN = 0, holdCnt = 0;
};

//==============================================================================
class Core
{
public:
    static constexpr int kMaxOrder = 16;
    static constexpr int kMaxLag = 28;

    // carrier alignment delay (see process()): measured voice-analysis lag
    // (harness "LPC staleness" test: 13.5 ms with the 14 ms window / 5 ms hop)
    static constexpr float kAlignSec = 0.0135f;

    void prepare (double sampleRate)
    {
        hostSr = sampleRate;
        decim  = std::max (1, (int) std::lround (sampleRate / 16000.0));
        intSr  = sampleRate / (double) decim;
        phase  = 0;

        cdLen = std::max (1, (int) std::lround ((kAlignSec + 0.004) * sampleRate));
        cdBuf[0].assign ((size_t) cdLen, 0.f);
        cdBuf[1].assign ((size_t) cdLen, 0.f);
        cdPos = 0;

        // short window + hop: crisper formant transitions, better intelligibility
        winLen  = std::max (32, (int) std::lround (0.014 * intSr));
        hopSize = std::max (8,  (int) std::lround (0.005 * intSr));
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

        kSm = coefFor (0.004, intSr);
        gSm = coefFor (0.004, intSr);
        gSmUp = coefFor (0.004, intSr);
        uSm = coefFor (0.006, intSr);   // voicing decision needs stability, not speed
        envCoef = coefFor (0.030, intSr);
        envAtk  = coefFor (0.0003, intSr);
        gAtk = coefFor (0.005, intSr);
        gRel = coefFor (0.120, intSr);
        powCoef  = coefFor (0.030, intSr);
        corrUp   = coefFor (0.080, intSr);
        corrDown = coefFor (0.015, intSr);
        corrRelax = coefFor (0.150, intSr);
        limCoef = coefFor (0.008, intSr); limAtk = coefFor (0.0015, intSr); limRel = coefFor (0.040, intSr); pFast = 0.f; limG = 1.f;
        oHp[0].highpass (intSr, 300.0, 0.7071); oHp[1].highpass (intSr, 300.0, 0.7071);
        oHp[0].reset(); oHp[1].reset();
        sibAtk = coefFor (0.0015, hostSr);
        sibRel = coefFor (0.045, hostSr);

        const double fc = std::min (7300.0, 0.45 * intSr);   // keep vowel air (NuVo ref has HF to 8 kHz)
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
        sibEnv = vBroad = sibOpen = 0.f;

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

        vcomp.prepare (sampleRate);
        vgate.prepare (sampleRate);

        // broadcast EQ on the modulation signal: everything below 300 Hz and
        // above 10 kHz out of the voice, before the compressor
        vHP.highpass (hostSr, 300.0, 0.7071);
        vLP.lowpass  (hostSr, 10000.0, 0.7071);
        vHP.reset(); vLP.reset();

        cAtk = coefFor (0.002, hostSr);
        cRel = coefFor (0.060, hostSr);
        cGateCur = cGateTgt = 0.f;
        outLp[0].reset();
        outLp[1].reset();

        // v0.8.4: Matching-Ziel vom ROHEN Voice messen (>300 Hz, vor Comp/Gate),
        // damit der VOICE-Regler wie ein linearer Lautstaerke-Regler wirkt und
        // der versteckte Kompressor nur noch fuer Analyse/Gate zustaendig ist.
        tHp.highpass (hostSr, 300.0, 0.7071);
        tHp.reset();
        rawHpPow = 0.f;
        rawPowCoef = coefFor (0.050, hostSr);

        // v0.8.4: Shaper-Zustand ruecksetzen
        shapePrev[0] = shapePrev[1] = 0.f;
        cAbsIn = 0.f;
    }

    // mode 0 = TalkBox (LPC), 1 = NuVo (LPC); consonants 0..1, formant in
    // semitones, drive 0..1. Any other mode value falls back to NuVo.
    void setParams (int newMode, float consonants, float formant, float drive)
    {
        consonants = std::min (1.f, std::max (0.f, consonants));
        sens      = consonants;
        noiseGain = (0.30f + 0.60f * consonants) * 1.0f;   // less noise splatter on half-voiced frames
        sibAmt    = consonants;
        formantSt = formant;
        driveAmt  = drive;
        newMode = newMode != 0 ? 1 : 0;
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
        if (hz < 19000.0f)
        {
            outLp[0].lowpass (hostSr, hz, 0.8);
            outLp[1].lowpass (hostSr, hz, 0.8);
        }
    }

    // carrier shaping: drive (hard distortion) then saturation (gentle), same
    // stage for the sidechain input and the internal synth. 0 = neutral,
    // range 0..1.35 (1.0 = altes Maximum, darueber zusaetzliche Obertoene).
    // v0.8.4: die Kurven-Konstanten werden einmalig vorgerechnet, die Formung
    // laeuft 4x oversampled in shapeCarrier().
    void setCarrierShape (float drive, float sat)
    {
        cDrive = std::min (1.35f, std::max (0.f, drive));
        cSat   = std::min (1.35f, std::max (0.f, sat));
        driveG    = 1.0f + 15.0f * cDrive;
        driveComp = std::pow (driveG, 0.35f);   // weichere RMS-Kompensation: heisser, mehr Obertoene
        satG      = 2.0f + 4.0f * cSat;
        satDen    = std::tanh (satG);
        satWet    = std::min (1.f, cSat);       // Range > 1 verlaengert die Kurve, nicht den Mix
    }

    // v0.8.4: Carrier-Formung -- wie bisher Drive -> Saturation, aber
    //   a) 8x oversampled (linear hochgetaktet, Sub-Samples gemittelt): der
    //      Drive erzeugt harmonische Obertoene statt Aliasing (das stoerende
    //      "unharmonische" der 0.8.3),
    //   b) festes Input-Trim: der tanh-Knee liegt damit mitten im SOURCE-
    //      Bereich -- SOURCE wirkt ueber den ganzen Reglerweg statt nur
    //      unterhalb ~0.15, der Drive-Charakter bei Default bleibt heiss.
    static constexpr float kShapeTrim = 0.10f;

    void shapeCarrier (float& l, float& r) noexcept
    {
        if (cDrive <= 0.001f && cSat <= 0.001f)
        {
            shapePrev[0] = l;
            shapePrev[1] = r;
            return;
        }
        for (int ci = 0; ci < 2; ++ci)
        {
            float& x = ci == 0 ? l : r;
            const float p = shapePrev[ci];
            shapePrev[ci] = x;
            float acc = 0.f;
            for (int k = 0; k < 8; ++k)
                acc += shapeSample ((p + (float) (k + 1) * 0.125f * (x - p)) * kShapeTrim);
            x = 0.125f * acc;
        }
    }

    // eine Sub-Sample-Formung: Drive (Pre-Gain + RMS-Kompensation, wie 0.8.1)
    // dann Saturation; der Input ist vom Aufrufer bereits mit kShapeTrim skaliert
    float shapeSample (float x) const noexcept
    {
        if (cDrive > 0.001f)
            x = std::tanh (x * driveG) / driveComp;
        if (cSat > 0.001f)
            x = x * (1.0f - satWet) + satWet * (std::tanh (x * satG) / satDen);
        return x;
    }

    int getLatencySamples() const noexcept { return 2 * decim + cdLen; }

    // Real high band of the voice: everything above fc is taken from the DRY microphone signal
    // (delayed to line up with the vocoded body). s/k/t then keep their natural top end instead of
    // the synthetic noise ("paper rustling"). keepSynthSib scales the synthetic sibilance noise.
    void setHfPass (float fc, float amount, float keepSynthSib)
    {
        hfAmt = amount; sibKeep = keepSynthSib;
        if (fc != hfFc || hfSr != hostSr)
        {
            hfFc = fc; hfSr = hostSr;
            dHp[0].highpass (hostSr, fc, 0.5412); dHp[1].highpass (hostSr, fc, 1.3066);
        }
        // dry high band delayed so it lands exactly on top of the vocoded body
        const int n = std::max (1, getLatencySamples() + 1);
        if ((int) dBuf.size() != n) { dBuf.assign ((size_t) n, 0.f); dPos = 0; }
        // versteckte Sibilance-Dynamik: schneller Crest-Follower hebt /s/-Spitzen,
        // stehender Vokal-HF-Anteil liegt etwas tiefer (kein UI)
        hfFastA = coefFor (0.0005, hostSr); hfFastR = coefFor (0.030, hostSr);
        hfSlowA = coefFor (0.020, hostSr);  hfSlowR = coefFor (0.150, hostSr);
    }


    // Sibilanten-Kanal: vowel = Grundpegel des trockenen Oberbands bei Vokalen/Nasalen (0..0.67),
    // attack/sustain = Transient-Shaper, jeweils -1..+1 (0 = neutral)
    void setSibShape (float vowel, float attack, float sustain)
    {
        sibVowel = std::min (0.67f, std::max (0.f, vowel));
        shAtt = std::min (1.f, std::max (-1.f, attack));
        shSus = std::min (1.f, std::max (-1.f, sustain));
    }

    // meters (updated every analysis hop)
    float meterLevel() const noexcept    { return mLevel; }
    float meterVoiced() const noexcept   { return mVoiced; }
    float meterUnvoiced() const noexcept { return mUnvoiced; }

    // one host-rate sample in, one stereo sample out
    void process (float voice, float cL, float cR, float& outL, float& outR) noexcept
    {
        const float rawVoice = voice;   // untouched microphone signal for the dry high band
        // v0.8.4: Pegel des ROHEN Voice (>300 Hz, vor Comp/Gate) als Ziel fuer
        // das Ausgangs-Level-Matching -- der VOICE-Regler wirkt damit linear.
        const float rvh = tHp.process (rawVoice);
        rawHpPow += (rvh * rvh - rawHpPow) * rawPowCoef;
        // broadcast voice chain: EQ 300 Hz..10 kHz -> hard compression -> gate
        voice = vHP.process (voice);
        voice = vLP.process (voice);
        voice = vcomp.process (voice);
        voice = vgate.process (voice);

        // carrier shaping (sidechain or onboard synth): drive -> saturation.
        // v0.8.4: 8x oversampled (shapeCarrier); das Carrier-Gate misst die
        // Anwesenheit VOR der Formung (der Shaper schiebt leise Signale hoch).
        cAbsIn = std::max (std::fabs (cL), std::fabs (cR));
        shapeCarrier (cL, cR);

        // align the carrier with the LPC analysis: the voice estimate lags by
        // ~kAlignSec (window + hop + smoothing), so the carrier is delayed by
        // the same amount and the total latency is reported to the host.
        // Without this the formants and the carrier smear apart ("phasey" sound).
        const float dL = cdBuf[0][(size_t) cdPos], dR = cdBuf[1][(size_t) cdPos];
        cdBuf[0][(size_t) cdPos] = cL;
        cdBuf[1][(size_t) cdPos] = cR;
        cdPos = cdPos + 1 == cdLen ? 0 : cdPos + 1;
        cL = dL; cR = dR;

        const float vf  = lpV[1].process (lpV[0].process (voice));
        const float cfL = ch[0].lpC[1].process (ch[0].lpC[0].process (cL));
        const float cfR = ch[1].lpC[1].process (ch[1].lpC[0].process (cR));

        // sibilance ("air") path: HF envelope of the voice, but the noise only
        // passes when HF dominates the spectrum (real /s/-like consonants).
        // Vowels carry almost no energy up there, so comparing the HF band
        // against the broadband envelope keeps the noise path closed otherwise.
        const float axV = std::fabs (sibVbp.process (voice));
        sibEnv += (axV - sibEnv) * (axV > sibEnv ? sibAtk : sibRel);
        const float axB = std::fabs (voice);
        vBroad += (axB - vBroad) * (axB > vBroad ? sibAtk : sibRel);
        const float hfRatio = sibEnv / (vBroad + 1e-6f);
        const float sibTgt  = ramp (hfRatio, 0.10f, 0.35f);
        sibOpen += (sibTgt - sibOpen) * (sibTgt > sibOpen ? sibAtk : sibRel);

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
        const float sibLevel = sibKeep * sibAmt * 0.55f * sibEnv * sibOpen * uCur * gateCur;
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
        if (hfAmt > 0.f && ! dBuf.empty())
        {
            const float hf = dHp[1].process (dHp[0].process (rawVoice));
            const float d = dBuf[(size_t) dPos];
            dBuf[(size_t) dPos] = hf;
            dPos = dPos + 1 == (int) dBuf.size() ? 0 : dPos + 1;
            // Crest-Dynamik: /s/-Spitzen bis +5.5 dB, stehende Vokale ca. -3.5 dB
            const float a = std::fabs (hf);
            hfFast += (a - hfFast) * (a > hfFast ? hfFastA : hfFastR);
            hfSlow += (a - hfSlow) * (a > hfSlow ? hfSlowA : hfSlowR);
            const float liftT = ramp (hfFast / (hfSlow + 1e-9f), 1.3f, 3.5f);
            hfLift += (liftT - hfLift) * (liftT > hfLift ? 0.03f : 0.010f);
            // Sibilanten-Kanal (v0.9): Gain = Vokal-Grundpegel (VOWEL-Regler) + Anteil fuer Reibelaute
            // (sibOpen: HF dominiert das Spektrum) + Zuschlag fuer Plosiv-Spitzen (hfLift).
            // vorher (0.8.5): 0.67 + 1.21 * hfLift  (Vokale -3.5 dB, Spitzen +5.5 dB)
            constexpr float kSibFric  = 0.80f;   // anhaltendes s/sch   (-2 dB)
            constexpr float kSibPlos  = 2.00f;   // t/k/p-Spitze        (bis ca. +6.5 dB)
            float hg = sibVowel + (kSibFric - sibVowel) * sibOpen + kSibPlos * hfLift;

            // Transient-Shaper (v0.9): Differenz schnelle/langsame Huellkurve des Oberbands.
            // r > 0 dB = Anschlag (ATTACK-Regler), r < 0 dB = Ausklingen (SUSTAIN-Regler); +-12 dB.
            const float rDb = 20.0f * std::log10 ((hfFast + 1e-9f) / (hfSlow + 1e-9f));
            const float gDb = shAtt * 12.0f * ramp (rDb, 1.0f, 8.0f) + shSus * 12.0f * ramp (-rDb, 1.0f, 8.0f);
            const float gT  = std::pow (10.0f, gDb / 20.0f);
            shG += (gT - shG) * (gT > shG ? 0.05f : 0.01f);
            hg *= shG;
            y[0] += hfAmt * hg * d;
            y[1] += hfAmt * hg * d;
        }
        outL = y[0];
        outR = y[1];
    }

private:
    Biquad dHp[2];
    std::vector<float> dBuf;
    int dPos = 0;
    float hfAmt = 0.f, sibKeep = 1.f, hfFc = 0.f;
    double hfSr = 0.0;
    // sibilance dynamics state (dry high band, hidden)
    float hfFast = 0.f, hfSlow = 0.f, hfLift = 0.f;
    float sibVowel = 0.20f, shAtt = 0.f, shSus = 0.f, shG = 1.f;
    float hfFastA = 0.041f, hfFastR = 6.9e-4f, hfSlowA = 1.04e-3f, hfSlowR = 1.4e-4f;
    struct Chan
    {
        Biquad lpC[2], lpO[3], peak, midPeak, shelf, sibHp, sibLp;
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
        order    = nuvo ? 16 : 10;   // NuVo: more poles = sharper formants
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
            c.peak.peak (intSr, 1100.0, 0.9, 4.0);
            c.midPeak.peak (intSr, 2100.0, 0.9, 9.0);   // Talker mid heat: 1-2 kHz sits hot in the reference
            c.shelf.highShelf (intSr, 3500.0, 0.7, nuvo ? 4.0 : 3.0);
            // ref NuVo sibilance shoulder fades after ~6.4 kHz, TalkBox keeps air to 8 kHz
            c.sibLp.lowpass (hostSr, nuvo ? 6500.0 : 7800.0, 1.0);
            c.sibLp.reset();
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
        const float thr = 0.9f - 0.6f * sens + 0.0f;
        uTgt = ramp (score, thr - 0.10f, thr + 0.10f);   // steeper: noise only when truly unvoiced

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
        { const float gt = gainTgt * gateCur; gainCur += (gt - gainCur) * (gt > gainCur ? gSmUp : gSm); }
        uCur    += (uTgt - uCur) * uSm;

        // Talker behaviour: no source signal -> silence (no noise fallback).
        // v0.8.4: gemessen am Carrier VOR der Formung (cAbsIn) -- der Shaper
        // wuerde sonst leise Carriern hochschieben und das Gate offen halten.
        cGateTgt = ramp (cAbsIn, 0.0015f, 0.020f);
        cGateCur += (cGateTgt - cGateCur) * (cGateTgt > cGateCur ? cAtk : cRel);

        const float cIn[2] = { cL, cR };
        float yc[2];
        for (int ci = 0; ci < 2; ++ci)
        {
            Chan& S = ch[ci];
            const float c2 = cIn[ci] * cIn[ci];
            S.envC += (c2 > S.envC ? envAtk : envCoef) * (c2 - S.envC);
            // carrier excitation: partially normalized so the instrument's own
            // dynamics (attacks, picking) survive — full RMS normalization made
            // every render sound identically levelled and lifeless. The gain
            // match (corrCur) absorbs the residual level.
            const float envN = std::pow (std::max (S.envC, 1e-4f), 0.30f);
            const float cN = cIn[ci] / envN;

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
            yc[ci] = y;   // raw lattice output; the output EQ runs after the gain match
        }

        // level matching: a harmonic carrier excites the vocal-tract filter differently
        // than the voice does, so output power is steered to the analysed voice power.
        // v0.8.4: das Ziel ist die Leistung des ROHEN Voice (vor Comp/Gate),
        // kalibriert mit kMatchTarget auf die alte Default-Lautstaerke -- der
        // VOICE-Regler steuert damit die Ausgangslautstaerke nahezu linear,
        // der Kompressor bleibt nur fuer Analyse/Gate zustaendig.
        vPow += (kMatchTarget * rawHpPow - vPow) * powCoef;
        // measure the output level the same way the voice is measured (above 300 Hz).
        // With a low carrier the fundamental + de-emphasis put most of the broadband power
        // below 150 Hz, so the old broadband measure turned the gain DOWN (corr ~0.35)
        // and squashed the formant region that carries the speech.
        const float h0 = oHp[0].process (yc[0]), h1 = oHp[1].process (yc[1]);
        oPow += (0.5f * (h0 * h0 + h1 * h1) - oPow) * powCoef;
        // learn the correction only while voice AND carrier are sounding; relax to 1 in pauses
        // (otherwise it winds up and the next syllable overshoots)
        const bool learn = gateCur * cGateCur > 0.5f && oPow > 1e-9f && vPow > 1e-8f;
        if (learn)
        {
            float cT = std::sqrt (vPow / (oPow + 1e-12f));
            cT = std::min (kCorrMax, std::max (0.3f, cT));   // low carriers need far more than 3x in the speech band
            corrCur += (cT - corrCur) * (cT > corrCur ? corrUp : corrDown);
        }
        else corrCur += (1.0f - corrCur) * corrRelax;

        for (int ci = 0; ci < 2; ++ci)
        {
            Chan& S = ch[ci];
            // speech band (>300 Hz) gets the full level correction; the low end (carrier
            // fundamental, bass thump) is capped so a deep carrier does not boom
            const float hf = ci == 0 ? h0 : h1;
            float y = hf * corrCur + (yc[ci] - hf) * std::min (corrCur, 0.5f);
            y *= 1.0f - 1.0f * uCur;
            if (driveAmt > 0.001f)
            {
                const float g = 1.0f + 8.0f * driveAmt;
                y = std::tanh (y * g) / std::sqrt (g);
            }
            y = S.shelf.process (S.midPeak.process (S.peak.process (y)));
            yE[ci] = y;
        }
        // onset limiter: the burst of a consonant must not exceed the analysed voice power
        // (the slow level match learns from the previous vowel and lets the first 20 ms through)
        pFast += (0.5f * (yE[0] * yE[0] + yE[1] * yE[1]) - pFast) * limCoef;
        const float pMax = 1.5f * vPow + 1e-10f;
        const float gT = pFast > pMax ? std::sqrt (pMax / pFast) : 1.0f;
        limG += (gT - limG) * (gT < limG ? limAtk : limRel);
        yL = yE[0] * limG; yR = yE[1] * limG;
    }
    float yE[2] = { 0.f, 0.f }, pFast = 0.f, limG = 1.f, limCoef = 0.05f, limAtk = 0.3f, limRel = 0.01f;

    VoiceComp vcomp;
    VoiceGate vgate;
    Biquad vHP, vLP;
    float cDrive = 0.f, cSat = 0.f;
    // v0.8.4: vorberechnete Shaper-Konstanten + 8x-Oversampling-Zustand
    float driveG = 1.f, driveComp = 1.f, satG = 6.f, satDen = 1.f, satWet = 0.f;
    float shapePrev[2] = { 0.f, 0.f };
    // v0.8.4: Pegel des rohen Voice als Matching-Ziel + Carrier-Anwesenheit vor der Formung
    Biquad tHp;
    float rawHpPow = 0.f, rawPowCoef = 0.001f, cAbsIn = 0.f;
    static constexpr float kMatchTarget = 0.25f;   // Kalibrierung auf die 0.8.3-Lautstaerke
    int mode = 0;

    std::vector<float> cdBuf[2];
    int cdLen = 0, cdPos = 0;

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
    float gSmUp = 0.01f, kSm = 0.01f, gSm = 0.01f, uSm = 0.01f, envCoef = 0.001f, envAtk = 0.2f, gAtk = 0.01f, gRel = 0.001f;
    float sibAtk = 0.01f, sibRel = 0.001f, sibEnv = 0.f, vBroad = 0.f, sibOpen = 0.f;
    float floorDb = -60.f;
    float vPow = 0.f, vPowTgt = 0.f, oPow = 0.f, corrCur = 1.f, powCoef = 0.01f, corrUp = 0.001f, corrDown = 0.01f;
    float corrRelax = 0.001f;
    static constexpr float kCorrMax = 4.0f;
    Biquad oHp[2];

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
        rel = coefFor (0.0012, sr);   // abrupt end: note-off stops immediately (no release tail)
        for (auto& v : voices) v = Voice();
        bend = 0.f;
        clock = 0;
    }

    // MONO: always the lowest held note sounds (lowest-note priority); higher
    // keys stay held and take over the moment the lower key is released.
    // OFF (default): 6-voice polyphony. processBlock calls this every callback,
    // so it must not reset any voices (silence bug 0.7.3).
    void setMono (bool m) { if (m == mono) return; mono = m; }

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
        t->pitch = (glide > 0.001f && haveLast) ? lastPitch : (double) note;   // glide from the previous note
        lastPitch = (double) note; haveLast = true;
        if (t->env < 0.001f) t->env = 0.f;
    }

    void noteOff (int note)
    {
        for (auto& v : voices) if (v.note == note) v.held = false;
    }

    void allOff() { for (auto& v : voices) v.held = false; }
    void setBend (float semitones) { bend = semitones; }

    // Release nach dem Loslassen (Sekunden); vorher fest 1.2 ms (abrupt)
    void setRelease (float seconds) { rel = coefFor (std::max (0.0005, (double) seconds), sr); }

    // GLIDE: 0 = aus | 0..0.5 Portamento (stufenlos, Zeit 0..0.5 s) | 0.5..1 Glissando
    // (Halbtonstufen, Zeit 0.05..0.5 s)
    void setGlide (float g)
    {
        glide = std::min (1.f, std::max (0.f, g));
        const double T = glide <= 0.5f ? (double) glide / 0.5 * 0.5 : 0.05 + ((double) glide - 0.5) / 0.5 * 0.45;
        glideCoef = glide <= 0.001f ? 1.0 : 1.0 - std::exp (-1.0 / std::max (1.0, T / 3.0 * sr));   // 95 % nach T
        gliss = glide > 0.5f;
    }

    void next (float& l, float& r) noexcept
    {
        double sl = 0.0, sr_ = 0.0;
        int low = 127;
        if (mono)
            for (auto& v : voices)
                if (v.held && v.note < low) low = v.note;
        if (mono && low < 127)
        {
            if (! monoInit) { monoPitch = (double) low; monoInit = true; }
            monoPitch += ((double) low - monoPitch) * glideCoef;
        }
        for (auto& v : voices)
        {
            const bool on = v.held && (! mono || v.note == low);
            v.env += ((on ? 1.f : 0.f) - v.env) * (on ? atk : rel);
            if (v.env < 1e-5f && ! v.held) { v.env = 0.f; v.note = -1; continue; }
            if (v.env < 1e-5f && ! on) { v.env = 0.f; continue; }   // mono: held, but a lower key wins

            // pitch with glide: poly = per voice (starts at the previous note), mono = one shared pitch
            v.pitch += ((double) v.note - v.pitch) * glideCoef;
            double pch = (mono && on) ? monoPitch : v.pitch;
            if (gliss) pch = std::round (pch);
            const double f1 = 440.0 * std::exp2 ((pch + (double) bend - 69.0) / 12.0);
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
    struct Voice { int note = -1; bool held = false; double p1 = 0, p2 = 0, pitch = 0; float env = 0.f; uint32_t age = 0; };
    Voice voices[6];
    bool mono = false;
    double sr = 44100.0;
    float atk = 0.01f, rel = 0.001f, bend = 0.f;
    uint32_t clock = 0;
    float glide = 0.f; double glideCoef = 1.0, lastPitch = 60.0, monoPitch = 60.0; bool haveLast = false, gliss = false, monoInit = false;
};

} // namespace talker
