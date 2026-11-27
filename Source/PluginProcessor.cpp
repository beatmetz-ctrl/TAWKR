#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <cmath>
#include <algorithm>

namespace
{
    constexpr double kPi = 3.14159265358979323846;

    // smooth 0..1 ramp between lo and hi
    inline float ramp (float x, float lo, float hi) noexcept
    {
        const float t = juce::jlimit (0.0f, 1.0f, (x - lo) / (hi - lo));
        return t * t * (3.0f - 2.0f * t);
    }

    // PolyBLEP residual for band-limited saw edges (t = phase 0..1, dt = phase increment)
    inline double polyBlep (double t, double dt) noexcept
    {
        if (t < dt)       { t /= dt;               return t + t - t * t - 1.0; }
        if (t > 1.0 - dt) { t = (t - 1.0) / dt;    return t * t + t + t + 1.0; }
        return 0.0;
    }
}

//==============================================================================
// Biquads (RBJ cookbook) - no allocation, safe to retune on the audio thread
//==============================================================================
void TalkerAudioProcessor::Biquad::set (double B0, double B1, double B2, double A0, double A1, double A2)
{
    b0 = (float) (B0 / A0);
    b1 = (float) (B1 / A0);
    b2 = (float) (B2 / A0);
    a1 = (float) (A1 / A0);
    a2 = (float) (A2 / A0);
}

void TalkerAudioProcessor::Biquad::setLowpass (double fs, double f, double q)
{
    const double w0 = 2.0 * kPi * f / fs, c = std::cos (w0), al = std::sin (w0) / (2.0 * q);
    set ((1.0 - c) * 0.5, 1.0 - c, (1.0 - c) * 0.5, 1.0 + al, -2.0 * c, 1.0 - al);
}

void TalkerAudioProcessor::Biquad::setBandpass (double fs, double f, double q)
{
    const double w0 = 2.0 * kPi * f / fs, c = std::cos (w0), al = std::sin (w0) / (2.0 * q);
    set (al, 0.0, -al, 1.0 + al, -2.0 * c, 1.0 - al);
}

void TalkerAudioProcessor::Biquad::setPeak (double fs, double f, double q, double gainDb)
{
    const double A = std::pow (10.0, gainDb / 40.0);
    const double w0 = 2.0 * kPi * f / fs, c = std::cos (w0), al = std::sin (w0) / (2.0 * q);
    set (1.0 + al * A, -2.0 * c, 1.0 - al * A, 1.0 + al / A, -2.0 * c, 1.0 - al / A);
}

void TalkerAudioProcessor::Biquad::setHighShelf (double fs, double f, double q, double gainDb)
{
    const double A = std::pow (10.0, gainDb / 40.0);
    const double w0 = 2.0 * kPi * f / fs, c = std::cos (w0), al = std::sin (w0) / (2.0 * q);
    const double t = 2.0 * std::sqrt (A) * al;
    set (A * ((A + 1.0) + (A - 1.0) * c + t),
         -2.0 * A * ((A - 1.0) + (A + 1.0) * c),
         A * ((A + 1.0) + (A - 1.0) * c - t),
         (A + 1.0) - (A - 1.0) * c + t,
         2.0 * ((A - 1.0) - (A + 1.0) * c),
         (A + 1.0) - (A - 1.0) * c - t);
}

//==============================================================================
TalkerAudioProcessor::TalkerAudioProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Carrier", juce::AudioChannelSet::stereo(), true)
                          .withInput  ("Voice",   juce::AudioChannelSet::mono(),   true)
                          .withOutput ("Output",  juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMS", createLayout())
{
    pMode  = apvts.getRawParameterValue ("mode");
    pOrder = apvts.getRawParameterValue ("order");
    pVuv   = apvts.getRawParameterValue ("vuv");
    pNoise = apvts.getRawParameterValue ("noise");
    pGate  = apvts.getRawParameterValue ("gate");
    pDrive = apvts.getRawParameterValue ("drive");
    pSib   = apvts.getRawParameterValue ("sib");
    pDry   = apvts.getRawParameterValue ("dry");
    pWidth = apvts.getRawParameterValue ("width");
    pHw    = apvts.getRawParameterValue ("hw");
    pOut   = apvts.getRawParameterValue ("out");
    pFormant = apvts.getRawParameterValue ("formant");
    pSaw     = apvts.getRawParameterValue ("saw");
    pGlide   = apvts.getRawParameterValue ("glide");
    pDetune  = apvts.getRawParameterValue ("detune");
}

juce::AudioProcessorValueTreeState::ParameterLayout TalkerAudioProcessor::createLayout()
{
    using juce::ParameterID;
    using Attr = juce::AudioParameterFloatAttributes;
    juce::AudioProcessorValueTreeState::ParameterLayout l;

    l.add (std::make_unique<juce::AudioParameterChoice> (ParameterID { "mode", 1 }, "Mode",
                                                         juce::StringArray { "TalkBox", "NuVo", "Vocoder" }, 0));
    l.add (std::make_unique<juce::AudioParameterBool> (ParameterID { "saw", 1 }, "Internal Saw", false));
    l.add (std::make_unique<juce::AudioParameterBool> (ParameterID { "hw", 1 }, "16-Bit Hardware", false));

    l.add (std::make_unique<juce::AudioParameterFloat> (ParameterID { "formant", 1 }, "Formant",
               juce::NormalisableRange<float> (-7.f, 7.f, 0.1f), 0.f, Attr().withLabel (" st")));
    l.add (std::make_unique<juce::AudioParameterInt> (ParameterID { "order", 1 }, "LPC Order", 6, 16, 12));
    l.add (std::make_unique<juce::AudioParameterFloat> (ParameterID { "vuv", 1 }, "Unvoiced Sens",
               juce::NormalisableRange<float> (0.f, 1.f, 0.01f), 0.5f));
    l.add (std::make_unique<juce::AudioParameterFloat> (ParameterID { "noise", 1 }, "Noise Level",
               juce::NormalisableRange<float> (0.f, 2.f, 0.01f), 1.0f));
    l.add (std::make_unique<juce::AudioParameterFloat> (ParameterID { "gate", 1 }, "Voice Gate",
               juce::NormalisableRange<float> (-80.f, -20.f, 0.1f), -60.f, Attr().withLabel (" dB")));
    l.add (std::make_unique<juce::AudioParameterFloat> (ParameterID { "drive", 1 }, "Saturation",
               juce::NormalisableRange<float> (0.f, 1.f, 0.01f), 0.f));
    l.add (std::make_unique<juce::AudioParameterFloat> (ParameterID { "sib", 1 }, "Sibilance Recovery",
               juce::NormalisableRange<float> (0.f, 1.f, 0.01f), 0.35f));
    l.add (std::make_unique<juce::AudioParameterFloat> (ParameterID { "dry", 1 }, "Dry Blend",
               juce::NormalisableRange<float> (0.f, 1.f, 0.01f), 0.f));
    l.add (std::make_unique<juce::AudioParameterFloat> (ParameterID { "width", 1 }, "Stereo Width",
               juce::NormalisableRange<float> (0.f, 1.f, 0.01f), 0.5f));
    l.add (std::make_unique<juce::AudioParameterFloat> (ParameterID { "glide", 1 }, "Glide",
               juce::NormalisableRange<float> (0.f, 1000.f, 1.f, 0.4f), 0.f, Attr().withLabel (" ms")));
    l.add (std::make_unique<juce::AudioParameterFloat> (ParameterID { "detune", 1 }, "Detune",
               juce::NormalisableRange<float> (0.f, 50.f, 0.1f), 0.f, Attr().withLabel (" ct")));
    l.add (std::make_unique<juce::AudioParameterFloat> (ParameterID { "out", 1 }, "Output",
               juce::NormalisableRange<float> (-24.f, 12.f, 0.1f), 0.f, Attr().withLabel (" dB")));
    return l;
}

bool TalkerAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto& out = layouts.getMainOutputChannelSet();
    const auto& in  = layouts.getMainInputChannelSet();
    const auto& sc  = layouts.getChannelSet (true, 1);

    const bool outOk = (out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo());
    const bool inOk  = (in  == juce::AudioChannelSet::mono() || in  == juce::AudioChannelSet::stereo());
    const bool scOk  = sc.isDisabled() || sc == juce::AudioChannelSet::mono() || sc == juce::AudioChannelSet::stereo();
    return outOk && inOk && scOk;
}

//==============================================================================
void TalkerAudioProcessor::prepareToPlay (double sampleRate, int)
{
    hostSr = sampleRate;

    // internal rate: host rate divided by an integer, as close to 16 kHz as possible
    decim = juce::jmax (1, (int) std::lround (sampleRate / 16000.0));
    intSr = sampleRate / (double) decim;
    phase = 0;

    // analysis: 20 ms window, 10 ms hop (coefficients are refreshed every 10 ms)
    winLen  = juce::jmax (32, (int) std::lround (0.020 * intSr));
    hopSize = juce::jmax (8,  (int) std::lround (0.010 * intSr));
    hopCount = 0;
    wpos = 0;

    ring.assign ((size_t) winLen, 0.f);
    rawRing.assign ((size_t) winLen, 0.f);
    xw.assign ((size_t) winLen, 0.f);
    window.resize ((size_t) winLen);

    double e = 0.0;
    for (int i = 0; i < winLen; ++i)
    {
        const double w = 0.5 * (1.0 - std::cos (2.0 * kPi * i / (winLen - 1)));
        window[(size_t) i] = (float) w;
        e += w * w;
    }
    winEnergy = (float) e;

    // smoothing constants (internal rate)
    kSm     = (float) (1.0 - std::exp (-1.0 / (0.006 * intSr)));
    gSm     = (float) (1.0 - std::exp (-1.0 / (0.004 * intSr)));
    uSm     = (float) (1.0 - std::exp (-1.0 / (0.004 * intSr)));
    envCoef = (float) (1.0 - std::exp (-1.0 / (0.030 * intSr)));
    envAtk  = (float) (1.0 - std::exp (-1.0 / (0.0003 * intSr)));
    gAtk    = (float) (1.0 - std::exp (-1.0 / (0.005 * intSr)));
    gRel    = (float) (1.0 - std::exp (-1.0 / (0.250 * intSr)));
    gateCur = gateTgt = 0.f;

    // anti-alias filters around the internal Nyquist (4th order Butterworth)
    const double fc = juce::jmin (7000.0, 0.45 * intSr);
    lpV[0].setLowpass (hostSr, fc, 0.5412);
    lpV[1].setLowpass (hostSr, fc, 1.3066);
    lpV[0].reset();
    lpV[1].reset();

    // per-channel carrier anti-alias + output anti-image filters
    const double q6[3] = { 0.5176, 0.7071, 1.9319 };
    for (int ci = 0; ci < 2; ++ci)
    {
        ch[ci].lpC[0].setLowpass (hostSr, fc, 0.5412);
        ch[ci].lpC[1].setLowpass (hostSr, fc, 1.3066);
        ch[ci].lpC[0].reset();
        ch[ci].lpC[1].reset();
        for (int i = 0; i < 3; ++i)
        {
            ch[ci].lpO[i].setLowpass (hostSr, fc, q6[i]);
            ch[ci].lpO[i].reset();
        }
        std::fill (std::begin (ch[ci].outHist), std::end (ch[ci].outHist), 0.f);
    }

    // sibilance recovery: 4-8 kHz band of the voice, parallel HF excitation
    sibVbp.setBandpass (hostSr, 5600.0, 0.7);
    sibVbp.reset();
    sibEnv = sibRms = 0.f;
    sibAtk  = (float) (1.0 - std::exp (-1.0 / (0.0015 * hostSr)));
    sibRel  = (float) (1.0 - std::exp (-1.0 / (0.045 * hostSr)));
    sibSlow = (float) (1.0 - std::exp (-1.0 / (0.080 * hostSr)));
    sibDlen = juce::jlimit (0, 63, decim);
    for (int ci = 0; ci < 2; ++ci)
    {
        ch[ci].sibCbp.setBandpass (hostSr, 5200.0, 0.6);
        ch[ci].sibCbp.reset();
        std::fill (std::begin (ch[ci].sibDelay), std::end (ch[ci].sibDelay), 0.f);
        ch[ci].sibDpos = 0;
    }

    for (int ci = 0; ci < 2; ++ci)
    {
        ch[ci].peak.reset();
        ch[ci].shelf.reset();
        std::fill (std::begin (ch[ci].bState), std::end (ch[ci].bState), 0.f);
        ch[ci].envC = ch[ci].deemPrev = 0.f;
    }
    std::fill (std::begin (kCur), std::end (kCur), 0.f);
    std::fill (std::begin (kTgt), std::end (kTgt), 0.f);
    gainCur = gainTgt = uCur = uTgt = 0.f;
    voicePrev = 0.f;
    noteCount = 0; sawEnv = 0.f; bendSemis = 0.f; oscPhase1 = oscPhase2 = 0.0;

    // vocoder bandbank (host rate)
    formantSt = pFormant->load();
    sens      = pVuv->load();
    sibAmt    = pSib->load();
    widthAmt  = pWidth->load();
    for (int i = 0; i < kNumVocBands; ++i)
    {
        VocBand& B = vocBand[(size_t) i];
        B.voice.reset();
        B.carrier[0].reset();
        B.carrier[1].reset();
        B.env = B.rel = 0.f;
    }
    vocHF = vocOoL = vocOoR = vocPrev = vocCPrevL = vocCPrevR = 0.f;
    vocVz0 = vocVz1 = vocCz0L = vocCz1L = vocCz0R = vocCz1R = 0.f;
    vocKval = vocRms = vocCRms = 0.f;
    setupVocoder();

    lastMode = -1;
    applyMode ((int) pMode->load());

    // start in the target state (no transition artifacts on load)
    preEmphCur  = preEmphTgt;
    peakGainCur = peakGainTgt;
    shelfGainCur = shelfGainTgt;
    for (int ci = 0; ci < 2; ++ci)
    {
        ch[ci].peak.setPeak (intSr, 1100.0, 0.9, peakGainTgt);
        ch[ci].shelf.setHighShelf (intSr, 3500.0, 0.7, shelfGainTgt);
    }

    outGain.reset (hostSr, 0.02);
    outGain.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (pOut->load()));

    setLatencySamples (decim);
}

// Mode-dependent constants. TalkBox: warmer, nasal mid push, softer analysis.
// NuVo: stronger pre-emphasis (spectral tilt), sharper formants (less smoothing), bright top end.
void TalkerAudioProcessor::applyMode (int mode)
{
    lastMode = mode;
    const double lagHz = (mode == NuVo) ? 40.0 : 100.0;

    // targets only - step() ramps them for click-free transitions
    preEmphTgt   = (mode == NuVo) ? 0.97f : 0.90f;
    wn           = (mode == NuVo) ? 3e-5f : 2e-4f;
    peakGainTgt  = (mode == TalkBox) ? 4.0f : 0.0f;
    shelfGainTgt = (mode == NuVo) ? 4.0f : 0.0f;

    for (int i = 0; i <= kMaxOrder; ++i)
    {
        const double x = 2.0 * kPi * lagHz * i / intSr;
        lagWin[i] = (float) std::exp (-0.5 * x * x);
    }
}

//==============================================================================
// Vocoder band bank (mdaVocoder design, Paul Kellett): 15 fixed bands from
// 95 Hz to 5 kHz, each band a pair of 2-pole resonators. The formant control
// shifts the whole bank; the resonance radius comes from the sens knob
// (filter Q in vocoder mode). Deep bands get slower envelope speeds to stop
// low-band roughness, top bands stay fast for consonants.
//==============================================================================
void TalkerAudioProcessor::setupVocoder()
{
    vocFormant = formantSt;
    vocSens    = sens;

    static const float bandHz[kNumVocBands] =
        { 95.f, 195.f, 350.f, 540.f, 750.f, 1000.f, 1250.f, 1500.f,
          1750.f, 2000.f, 2300.f, 2750.f, 3250.f, 4000.f, 5000.f };

    const double tpofs = 2.0 * kPi / hostSr;
    const double rr = 1.0 - std::pow (10.0, -1.0 - 1.2 * (double) juce::jlimit (0.f, 1.f, sens));
    vocRR = (float) rr;
    const float sh = std::exp2 (formantSt / 12.0f);   // band range shift = formant

    const float baseSpd = 0.0073f;                    // mda default envelope speed
    const double relR = 0.022 / (double) kNumVocBands;

    for (int i = 0; i < kNumVocBands; ++i)
    {
        VocBand& B = vocBand[(size_t) i];
        const double f = (double) bandHz[i] * sh;

        const double th1 = std::acos (juce::jlimit (-1.0, 1.0,
                               (2.0 * rr * std::cos (tpofs * f)) / (1.0 + rr * rr)));
        const double f2 = f * 0.96;   // 2nd stage slightly detuned: no resonance peaks
        const double th2 = std::acos (juce::jlimit (-1.0, 1.0,
                                (2.0 * rr * std::cos (tpofs * f2)) / (1.0 + rr * rr)));

        B.voice.a0 = B.carrier[0].a0 = B.carrier[1].a0 = (float) (2.0 * rr * std::cos (th1));
        B.voice.a1 = B.carrier[0].a1 = B.carrier[1].a1 = (float) (-rr * rr);
        B.voice.a2 = B.carrier[0].a2 = B.carrier[1].a2 = (float) (2.0 * rr * std::cos (th2));

        B.rel = juce::jmax ((float) (0.025 - relR * (double) (kNumVocBands - i)), baseSpd);
    }

    vocHFRel = 0.5f * baseSpd;   // sibilance band runs at full rate: half the speed
}

float TalkerAudioProcessor::rand01() noexcept
{
    rngD ^= rngD << 13;
    rngD ^= rngD >> 17;
    rngD ^= rngD << 5;
    return (float) (rngD >> 8) * (1.0f / 16777216.0f);
}

//==============================================================================
// LPC analysis: autocorrelation -> Levinson-Durbin -> reflection coefficients,
// plus voiced/unvoiced decision (zero-crossing rate + first autocorrelation coeff).
//==============================================================================
void TalkerAudioProcessor::analyse()
{
    const int N = winLen;

    double r0raw = 0.0, r1raw = 0.0;
    int zc = 0;
    float prevRaw = 0.f;

    for (int i = 0; i < N; ++i)
    {
        const int idx = (wpos + i) % N;          // wpos = oldest sample
        xw[(size_t) i] = ring[(size_t) idx] * window[(size_t) i];

        const float xr = rawRing[(size_t) idx];
        r0raw += (double) xr * xr;
        if (i > 0)
        {
            r1raw += (double) xr * prevRaw;
            if ((xr >= 0.f) != (prevRaw >= 0.f)) ++zc;
        }
        prevRaw = xr;
    }

    // --- voiced / unvoiced ---------------------------------------------------
    const float dB   = 10.0f * std::log10 ((float) (r0raw / N) + 1e-12f);
    const float zcr  = (float) zc / (float) (N - 1);
    const float r1n  = r0raw > 1e-9 ? (float) (r1raw / r0raw) : 0.f;

    const float uZ   = ramp (zcr, 0.18f, 0.38f);          // many zero crossings -> noisy
    const float uR   = ramp (0.7f - r1n, 0.0f, 0.5f);     // low lag-1 correlation -> noisy
    const float score = 0.5f * (uZ + uR);
    const float thr  = 0.9f - 0.6f * sens;
    uTgt = ramp (score, thr - 0.15f, thr + 0.15f);

    gateTgt = ramp (dB, gateDb - 6.f, gateDb);

    // meters for the editor
    meterLevel.store    (juce::jlimit (0.f, 1.f, (dB + 80.f) / 80.f), std::memory_order_relaxed);
    meterVoiced.store   ((1.f - uTgt) * gateTgt, std::memory_order_relaxed);
    meterUnvoiced.store (uTgt * gateTgt,         std::memory_order_relaxed);

    // --- autocorrelation of the pre-emphasised, windowed frame ---------------
    // Formant shift: a spectrum S(w/beta) has autocorrelation R'(t) = R(beta*t),
    // so we sample R at fractional lags (cubic interpolation) before Levinson-Durbin.
    const float beta = std::exp2 (formantSt / 12.0f);
    const int needLag = juce::jmin (kMaxLag, N - 2, (int) std::ceil ((float) order * beta) + 2);

    double Rf[kMaxLag + 1] = {};
    for (int lag = 0; lag <= needLag; ++lag)
    {
        double s = 0.0;
        for (int i = lag; i < N; ++i)
            s += (double) xw[(size_t) i] * (double) xw[(size_t) (i - lag)];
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
        R[i] = (p1 + 0.5 * t * (p2 - p0 + t * (2.0 * p0 - 5.0 * p1 + 4.0 * p2 - p3
                                               + t * (3.0 * (p1 - p2) + p3 - p0)))) * lagWin[i];
    }
    R[0] = R[0] * (1.0 + wn) + 1e-9;

    // --- Levinson-Durbin ------------------------------------------------------
    double a[kMaxOrder + 1] = { 1.0 }, tmp[kMaxOrder + 1] = {}, kk[kMaxOrder + 1] = {};
    double E = R[0];

    for (int i = 1; i <= order; ++i)
    {
        double acc = R[i];
        for (int j = 1; j < i; ++j) acc += a[j] * R[i - j];

        double k = -acc / E;
        k = juce::jlimit (-0.995, 0.995, k);          // keep the lattice safely stable
        kk[i] = k;

        for (int j = 0; j <= i; ++j) tmp[j] = a[j];
        for (int j = 1; j < i; ++j) a[j] = tmp[j] + k * tmp[i - j];
        a[i] = k;

        E *= (1.0 - k * k);
    }

    for (int i = 1; i <= kMaxOrder; ++i)
        kTgt[i] = (i <= order) ? (float) kk[i] : 0.f;

    // residual power per sample = excitation gain^2 (gate applied in step())
    gainTgt = std::sqrt ((float) juce::jmax (E, 0.0) / winEnergy);
}

//==============================================================================
// One sample at the internal rate. The LPC analysis runs once on the (mono)
// voice; the synthesis runs twice - once per output channel - each with its
// own excitation, lattice and output filters.
//==============================================================================
void TalkerAudioProcessor::step (float voice, float cL, float cR, float& yL, float& yR)
{
    // ---- analysis (mono, shared) ---------------------------------------------
    // pre-emphasis feeds the analysis only
    const float pre = voice - preEmphCur * voicePrev;
    voicePrev = voice;

    ring[(size_t) wpos]    = pre;
    rawRing[(size_t) wpos] = voice;
    wpos = (wpos + 1) % winLen;

    if (++hopCount >= hopSize)
    {
        hopCount = 0;
        analyse();
    }

    // smooth reflection coefficients (interpolating k keeps the lattice stable)
    for (int i = 1; i <= kMaxOrder; ++i)
        kCur[i] += (kTgt[i] - kCur[i]) * kSm;

    // gate with attack/release, click-free mode transitions
    gateCur += (gateTgt - gateCur) * (gateTgt > gateCur ? gAtk : gRel);
    gainCur += (gainTgt * gateCur - gainCur) * gSm;
    uCur    += (uTgt    - uCur)    * uSm;

    preEmphCur += (preEmphTgt - preEmphCur) * 0.0015f;
    if (std::abs (peakGainTgt - peakGainCur) > 0.01f)
    {
        peakGainCur += (peakGainTgt - peakGainCur) * 0.001f;
        for (int ci = 0; ci < 2; ++ci)
            ch[ci].peak.setPeak (intSr, 1100.0, 0.9, peakGainCur);
    }
    if (std::abs (shelfGainTgt - shelfGainCur) > 0.01f)
    {
        shelfGainCur += (shelfGainTgt - shelfGainCur) * 0.001f;
        for (int ci = 0; ci < 2; ++ci)
            ch[ci].shelf.setHighShelf (intSr, 3500.0, 0.7, shelfGainCur);
    }

    // carrier -> roughly unit variance (per channel, fast attack / slow release)
    ch[0].envC += (cL * cL > ch[0].envC ? envAtk : envCoef) * (cL * cL - ch[0].envC);
    ch[1].envC += (cR * cR > ch[1].envC ? envAtk : envCoef) * (cR * cR - ch[1].envC);
    const float cNL = cL / std::sqrt (ch[0].envC + 1e-4f);
    const float cNR = cR / std::sqrt (ch[1].envC + 1e-4f);
    const float cNM = 0.5f * (cNL + cNR);

    // white noise, unit variance, decorrelated per channel
    rngN ^= rngN << 13;
    rngN ^= rngN >> 17;
    rngN ^= rngN << 5;
    const float nzL = (float) (int32_t) rngN * (1.7320508f / 2147483648.0f);
    rngN ^= rngN << 13;
    rngN ^= rngN >> 17;
    rngN ^= rngN << 5;
    const float nzR = (float) (int32_t) rngN * (1.7320508f / 2147483648.0f);

    // voiced: carrier, unvoiced: noise. Width blends the normalised carrier
    // between the own channel (width = 1) and the mono sum (width = 0).
    const float excL = ((1.0f - uCur) * (widthAmt * cNL + (1.0f - widthAmt) * cNM)
                        + uCur * noiseGain * nzL) * gainCur;
    const float excR = ((1.0f - uCur) * (widthAmt * cNR + (1.0f - widthAmt) * cNM)
                        + uCur * noiseGain * nzR) * gainCur;

    // ---- synthesis per channel -----------------------------------------------
    for (int ci = 0; ci < 2; ++ci)
    {
        Synth& S = ch[ci];
        float f = (ci == 0) ? excL : excR;

        // all-pole lattice synthesis filter 1/A(z)
        for (int i = kMaxOrder; i >= 1; --i)
        {
            f -= kCur[i] * S.bState[i - 1];
            S.bState[i] = S.bState[i - 1] + kCur[i] * f;
        }
        S.bState[0] = f;

        if (! std::isfinite (f))
        {
            std::fill (std::begin (S.bState), std::end (S.bState), 0.f);
            f = 0.f;
        }

        // de-emphasis
        float y = f + preEmphCur * S.deemPrev;
        S.deemPrev = y;

        // mode colouring
        y = S.peak.process (y);
        y = S.shelf.process (y);

        // output saturation
        if (driveAmt > 0.001f)
        {
            const float g = 1.0f + 8.0f * driveAmt;
            y = std::tanh (y * g) / std::sqrt (g);
        }

        // 16-bit converter with TPDF dither
        if (hardware)
        {
            constexpr float q = 1.0f / 32768.0f;
            const float d = (rand01() - rand01()) * q;
            y = std::round ((y + d) / q) * q;
        }

        if (ci == 0) yL = y; else yR = y;
    }
}

//==============================================================================
// One sample at the host rate (vocoder mode). 15-band filterbank vocoder in
// the style of Paul Kellett's mdaVocoder: the voice band envelopes scale the
// band-passed carrier; a sibilance HF band adds "hi thru" (voice HF) and
// "hi band" (carrier HF). The bank runs at half the host rate.
//==============================================================================
void TalkerAudioProcessor::vocStep (float voice, float cL, float cR, float& yL, float& yR)
{
    // ---- voice pre-emphasis + sibilance HF band ---------------------------------
    const float dV = voice - vocPrev;               // first difference
    vocPrev = voice;

    const float axV = std::abs (dV);
    vocHF -= vocHFRel * (vocHF - axV);              // HF envelope (full rate)

    const float dCL = cL - vocCPrevL;
    const float dCR = cR - vocCPrevR;
    vocCPrevL = cL;
    vocCPrevR = cR;

    float oL = vocHF * (htAmt * dV + hhAmt * dCL);  // hi thru + hi band (L)
    float oR = vocHF * (htAmt * dV + hhAmt * dCR);  // hi thru + hi band (R)

    // ---- band bank at half rate --------------------------------------------------
    vocKval += 1.f;
    if (vocKval >= 2.f)
    {
        vocKval -= 2.f;

        // pre-emphasis zeros applied once here instead of in every resonator
        const float aa = dV + vocVz1 - vocVz0 - vocVz0;
        vocVz1 = vocVz0; vocVz0 = dV;

        const float mono = 0.5f * (cL + cR);
        const float cinL = mono + widthAmt * (cL - mono);
        const float cinR = mono + widthAmt * (cR - mono);
        const float bbL = cinL + vocCz1L - vocCz0L - vocCz0L;
        vocCz1L = vocCz0L; vocCz0L = cinL;
        const float bbR = cinR + vocCz1R - vocCz0R - vocCz0R;
        vocCz1R = vocCz0R; vocCz0R = cinR;

        float ooL = 0.f, ooR = 0.f;
        for (int i = 0; i < kNumVocBands; ++i)
        {
            VocBand& B = vocBand[(size_t) i];

            // modulator band -> envelope
            const float vb = B.voice.process (aa);
            const float ex = std::abs (vb);
            B.env -= B.rel * (B.env - ex);

            // carrier bands per channel, scaled by the voice envelope
            ooL += B.carrier[0].process (bbL) * B.env;
            ooR += B.carrier[1].process (bbR) * B.env;
        }
        vocOoL = ooL;
        vocOoR = ooR;
    }

    oL += vocGain * vocOoL;
    oR += vocGain * vocOoR;

    // level envelopes for gate/meter display
    vocRms  += (voice * voice - vocRms) * 0.003f;
    vocCRms += ((cL * cL + cR * cR) * 0.5f - vocCRms) * 0.003f;

    // ---- saturation + 16-bit, per channel ----------------------------------------
    for (int ci = 0; ci < 2; ++ci)
    {
        float y = (ci == 0) ? oL : oR;

        if (driveAmt > 0.001f)
        {
            const float g = 1.0f + 8.0f * driveAmt;
            y = std::tanh (y * g) / std::sqrt (g);
        }
        if (hardware)
        {
            constexpr float q = 1.0f / 32768.0f;
            const float d = (rand01() - rand01()) * q;
            y = std::round ((y + d) / q) * q;
        }
        if (ci == 0) yL = y; else yR = y;
    }

    if (std::abs (vocHF) < 1e-10f) vocHF = 0.f;   // catch envelope denormal
}

//==============================================================================
//==============================================================================
// Internal carrier: mono, last-note priority, two PolyBLEP saws (detunable)
//==============================================================================
void TalkerAudioProcessor::handleMidi (const juce::MidiMessage& m)
{
    auto removeNote = [this] (int n)
    {
        int j = 0;
        for (int i = 0; i < noteCount; ++i)
            if (noteStack[i] != n) noteStack[j++] = noteStack[i];
        noteCount = j;
    };

    if (m.isNoteOn())
    {
        const int n = m.getNoteNumber();
        removeNote (n);
        if (noteCount == 16)
        {
            for (int i = 0; i < 15; ++i) noteStack[i] = noteStack[i + 1];
            noteCount = 15;
        }
        const bool wasSilent = (noteCount == 0);
        noteStack[noteCount++] = n;
        noteTgt = (float) n;
        if (wasSilent && sawEnv < 0.01f) noteCur = noteTgt;   // no glide out of silence
    }
    else if (m.isNoteOff())
    {
        removeNote (m.getNoteNumber());
        if (noteCount > 0) noteTgt = (float) noteStack[noteCount - 1];
    }
    else if (m.isAllNotesOff() || m.isAllSoundOff())
    {
        noteCount = 0;
    }
    else if (m.isPitchWheel())
    {
        bendSemis = (float) (m.getPitchWheelValue() - 8192) / 8192.0f * 2.0f;   // +-2 semitones
    }
}

float TalkerAudioProcessor::nextSaw (float glideCoef, float atk, float rel) noexcept
{
    const float target = noteCount > 0 ? 1.f : 0.f;
    sawEnv += (target - sawEnv) * (target > sawEnv ? atk : rel);

    if (noteCount == 0 && sawEnv < 1e-5f)
    {
        sawEnv = 0.f;
        return 0.f;
    }

    noteCur += (noteTgt - noteCur) * glideCoef;

    const double semis = (double) noteCur + (double) bendSemis;
    const double f1 = 440.0 * std::exp2 ((semis - 69.0) / 12.0);
    const double f2 = f1 * std::exp2 ((double) detuneCt / 1200.0);
    const double dt1 = juce::jmin (0.45, f1 / hostSr);
    const double dt2 = juce::jmin (0.45, f2 / hostSr);

    oscPhase1 += dt1; if (oscPhase1 >= 1.0) oscPhase1 -= 1.0;
    oscPhase2 += dt2; if (oscPhase2 >= 1.0) oscPhase2 -= 1.0;

    const double s1 = 2.0 * oscPhase1 - 1.0 - polyBlep (oscPhase1, dt1);
    const double s2 = 2.0 * oscPhase2 - 1.0 - polyBlep (oscPhase2, dt2);

    return (float) (0.25 * (s1 + s2)) * sawEnv;
}

juce::AudioProcessorEditor* TalkerAudioProcessor::createEditor()
{
    return new TalkerEditor (*this);
}

//==============================================================================
void TalkerAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;

    const int numSamples = buffer.getNumSamples();

    // notes played on the editor keyboard join the incoming MIDI
    keyboardState.processNextMidiBuffer (midi, 0, numSamples, true);

    // refresh parameters
    const int mode = (int) pMode->load();
    if (mode != lastMode) applyMode (mode);

    order     = juce::jlimit (6, kMaxOrder, (int) pOrder->load());
    sens      = pVuv->load();
    noiseGain = pNoise->load();
    gateDb    = pGate->load();
    driveAmt  = pDrive->load();
    sibAmt    = pSib->load();
    dryAmt    = pDry->load();
    widthAmt  = pWidth->load();
    hardware  = pHw->load() > 0.5f;
    formantSt = pFormant->load();
    useSaw    = pSaw->load() > 0.5f;
    glideMs   = pGlide->load();
    detuneCt  = pDetune->load();
    outGain.setTargetValue (juce::Decibels::decibelsToGain (pOut->load()));

    if (mode == Vocoder)
    {
        // light per-block gains (band coefficients refresh only when needed)
        htAmt  = 0.4f * sibAmt;
        hhAmt  = 2.0f * sibAmt * sibAmt;
        const float outMda = juce::jlimit (-0.1f, 0.8f, (pOut->load() + 20.f) / 40.f);
        vocGain = std::pow (10.0f, 2.0f * outMda - 3.0f * vocRR - 2.0f) * 4.0f;
        if (formantSt != vocFormant || sens != vocSens)
            setupVocoder();
    }

    const float glideCoef = glideMs < 1.f ? 1.f : (float) (1.0 - std::exp (-1.0 / ((double) glideMs * 0.001 * hostSr)));
    const float sawAtk = (float) (1.0 - std::exp (-1.0 / (0.003 * hostSr)));
    const float sawRel = (float) (1.0 - std::exp (-1.0 / (0.040 * hostSr)));

    // inputs
    auto carrierBus = getBusBuffer (buffer, true, 0);
    const float* cL = carrierBus.getNumChannels() > 0 ? carrierBus.getReadPointer (0) : nullptr;
    const float* cR = carrierBus.getNumChannels() > 1 ? carrierBus.getReadPointer (1) : cL;

    const float* vL = nullptr;
    const float* vR = nullptr;
    if (auto* vb = getBus (true, 1); vb != nullptr && vb->isEnabled())
    {
        auto voiceBus = getBusBuffer (buffer, true, 1);
        if (voiceBus.getNumChannels() > 0)
        {
            vL = voiceBus.getReadPointer (0);
            vR = voiceBus.getNumChannels() > 1 ? voiceBus.getReadPointer (1) : vL;
        }
    }

    // outputs (in-place: every input sample is read before the output sample is written)
    auto outBus = getBusBuffer (buffer, false, 0);
    const int numOut = outBus.getNumChannels();
    if (numOut == 0) return;

    auto midiIt = midi.begin();
    float cPk = 0.f;   // carrier peak for the meter

    for (int s = 0; s < numSamples; ++s)
    {
        while (midiIt != midi.end() && (*midiIt).samplePosition <= s)
        {
            handleMidi ((*midiIt).getMessage());
            ++midiIt;
        }

        // carrier per channel: shared saw (mono) or the raw L/R input
        float c0 = 0.f, c1 = 0.f;
        if (useSaw)
        {
            c0 = c1 = nextSaw (glideCoef, sawAtk, sawRel);
        }
        else if (cL != nullptr)
        {
            c0 = cL[s];
            c1 = cR[s];
        }

        const float v = vL != nullptr ? 0.5f * (vL[s] + vR[s]) : 0.f;
        cPk = juce::jmax (cPk, std::abs (c0), std::abs (c1));

        if (mode == Vocoder)
        {
            float y0 = 0.f, y1 = 0.f;
            vocStep (v, c0, c1, y0, y1);
            const float g = outGain.getNextValue();
            y0 = dryAmt * c0 + (1.f - dryAmt) * y0;
            y1 = dryAmt * c1 + (1.f - dryAmt) * y1;
            y0 *= g; y1 *= g;
            outBus.getWritePointer (0)[s] = y0;
            if (numOut > 1)
                outBus.getWritePointer (1)[s] = y1;
            else
                outBus.getWritePointer (0)[s] = 0.5f * (y0 + y1);
            continue;
        }

        // sibilance recovery: fast HF envelope of the voice gates a parallel
        // HF band of the carrier (delayed by the engine latency to stay aligned)
        const float xV = sibVbp.process (v);
        const float axV = std::abs (xV);
        sibEnv += (axV - sibEnv) * (axV > sibEnv ? sibAtk : sibRel);
        sibRms += (xV * xV - sibRms) * sibSlow;
        const float sib = juce::jlimit (0.0f, 1.0f, sibAmt * sibEnv / std::sqrt (sibRms + 1e-8f));

        float xCdL = 0.f, xCdR = 0.f;
        for (int ci = 0; ci < 2; ++ci)
        {
            Synth& S = ch[ci];
            const float xC = S.sibCbp.process (ci == 0 ? c0 : c1);
            S.sibDelay[(size_t) S.sibDpos] = xC;
            const float xCd = S.sibDelay[(size_t) ((S.sibDpos - sibDlen + 64) & 63)];
            S.sibDpos = (S.sibDpos + 1) & 63;
            if (ci == 0) xCdL = xCd; else xCdR = xCd;
        }

        // per-channel carrier anti-alias, mono voice anti-alias
        const float cfL = ch[0].lpC[1].process (ch[0].lpC[0].process (c0));
        const float cfR = ch[1].lpC[1].process (ch[1].lpC[0].process (c1));
        const float vf = lpV[1].process (lpV[0].process (v));

        if (++phase >= decim)
        {
            phase = 0;
            float y0 = 0.f, y1 = 0.f;
            step (vf, cfL, cfR, y0, y1);
            for (int ci = 0; ci < 2; ++ci)
            {
                float* h = ch[ci].outHist;
                h[3] = h[2]; h[2] = h[1]; h[1] = h[0];
                h[0] = (ci == 0) ? y0 : y1;
            }
        }

        // Catmull-Rom (cubic) interpolation back to the host rate + image filter
        const float t = (float) phase / (float) decim;
        const float g = outGain.getNextValue();
        float yOut[2];
        for (int ci = 0; ci < 2; ++ci)
        {
            const float* h = ch[ci].outHist;
            const float p0 = h[2], p1 = h[1], p2 = h[0], p3 = h[3];
            float y = 0.5f * ((2.0f * p1)
                    + t * ((p2 - p0)
                        + t * ((2.0f * p0 - 5.0f * p1 + 4.0f * p2 - p3)
                            + t * ((3.0f * (p1 - p2)) + (p3 - p0)))));
            y = ch[ci].lpO[2].process (ch[ci].lpO[1].process (ch[ci].lpO[0].process (y)));
            y += sib * (ci == 0 ? xCdL : xCdR);   // parallel sibilance path
            y = dryAmt * (ci == 0 ? c0 : c1) + (1.0f - dryAmt) * y;   // dry blend
            y *= g;
            yOut[ci] = y;
        }

        outBus.getWritePointer (0)[s] = yOut[0];
        if (numOut > 1)
            outBus.getWritePointer (1)[s] = yOut[1];
        else
            outBus.getWritePointer (0)[s] = 0.5f * (yOut[0] + yOut[1]);
    }

    // meters: carrier peak in both modes; voice from the RMS envelope in vocoder mode
    const float cpkDb = 10.0f * std::log10 (cPk * cPk + 1e-12f);
    meterCarrier.store (juce::jlimit (0.f, 1.f, (cpkDb + 80.f) / 80.f), std::memory_order_relaxed);
    if (mode == Vocoder)
    {
        const float vdB = 10.0f * std::log10 (vocRms + 1e-12f);
        meterLevel.store (juce::jlimit (0.f, 1.f, (vdB + 80.f) / 80.f), std::memory_order_relaxed);
        meterVoiced.store (0.f, std::memory_order_relaxed);
        meterUnvoiced.store (0.f, std::memory_order_relaxed);
    }

    for (int chn = getTotalNumOutputChannels(); chn < buffer.getNumChannels(); ++chn)
        buffer.clear (chn, 0, numSamples);
}

//==============================================================================
void TalkerAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (auto xml = apvts.copyState().createXml())
        copyXmlToBinary (*xml, destData);
}

void TalkerAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType()))
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new TalkerAudioProcessor();
}
