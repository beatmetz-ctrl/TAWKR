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
                                                         juce::StringArray { "TalkBox", "NuVo" }, 0));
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
    std::fill (std::begin (outHist), std::end (outHist), 0.f);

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
    gRel    = (float) (1.0 - std::exp (-1.0 / (0.060 * intSr)));
    gateCur = gateTgt = 0.f;

    // anti-alias filters around the internal Nyquist (4th order Butterworth)
    const double fc = juce::jmin (7000.0, 0.45 * intSr);
    for (auto* arr : { lpV, lpC })
    {
        arr[0].setLowpass (hostSr, fc, 0.5412);
        arr[1].setLowpass (hostSr, fc, 1.3066);
        arr[0].reset();
        arr[1].reset();
    }

    // anti-image filter after upsampling: 6th order Butterworth (clearer top end)
    const double q6[3] = { 0.5176, 0.7071, 1.9319 };
    for (int i = 0; i < 3; ++i)
    {
        lpO[i].setLowpass (hostSr, fc, q6[i]);
        lpO[i].reset();
    }

    // sibilance recovery: 4-8 kHz band of the voice, parallel HF excitation
    sibVbp.setBandpass (hostSr, 5600.0, 0.7);
    sibCbp.setBandpass (hostSr, 5200.0, 0.6);
    sibVbp.reset();
    sibCbp.reset();
    sibEnv = sibRms = 0.f;
    sibAtk  = (float) (1.0 - std::exp (-1.0 / (0.0015 * hostSr)));
    sibRel  = (float) (1.0 - std::exp (-1.0 / (0.045 * hostSr)));
    sibSlow = (float) (1.0 - std::exp (-1.0 / (0.080 * hostSr)));
    std::fill (std::begin (sibDelay), std::end (sibDelay), 0.f);
    sibDpos = 0;
    sibDlen = juce::jlimit (0, 63, decim);

    peak.reset();
    shelf.reset();

    std::fill (std::begin (kCur),   std::end (kCur),   0.f);
    std::fill (std::begin (kTgt),   std::end (kTgt),   0.f);
    std::fill (std::begin (bState), std::end (bState), 0.f);
    gainCur = gainTgt = uCur = uTgt = envC = 0.f;
    voicePrev = deemPrev = 0.f;
    noteCount = 0; sawEnv = 0.f; bendSemis = 0.f; oscPhase1 = oscPhase2 = 0.0;

    lastMode = -1;
    applyMode ((int) pMode->load());

    // start in the target state (no transition artifacts on load)
    preEmphCur  = preEmphTgt;
    peakGainCur = peakGainTgt;
    shelfGainCur = shelfGainTgt;
    peak.setPeak (intSr, 1100.0, 0.9, peakGainTgt);
    shelf.setHighShelf (intSr, 3500.0, 0.7, shelfGainTgt);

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
// One sample at the internal rate
//==============================================================================
float TalkerAudioProcessor::step (float voice, float carrier)
{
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
        peak.setPeak (intSr, 1100.0, 0.9, peakGainCur);
    }
    if (std::abs (shelfGainTgt - shelfGainCur) > 0.01f)
    {
        shelfGainCur += (shelfGainTgt - shelfGainCur) * 0.001f;
        shelf.setHighShelf (intSr, 3500.0, 0.7, shelfGainCur);
    }

    // carrier -> roughly unit variance (with a floor so silence stays silent)
    const float c2 = carrier * carrier;
    envC += (c2 > envC ? envAtk : envCoef) * (c2 - envC);   // fast attack, slow release
    const float cNorm = carrier / std::sqrt (envC + 1e-4f);

    // white noise, unit variance
    rngN ^= rngN << 13;
    rngN ^= rngN >> 17;
    rngN ^= rngN << 5;
    const float nz = (float) (int32_t) rngN * (1.7320508f / 2147483648.0f);

    // voiced: carrier, unvoiced: noise
    const float exc = ((1.0f - uCur) * cNorm + uCur * noiseGain * nz) * gainCur;

    // all-pole lattice synthesis filter 1/A(z)
    float f = exc;
    for (int i = kMaxOrder; i >= 1; --i)
    {
        f -= kCur[i] * bState[i - 1];
        bState[i] = bState[i - 1] + kCur[i] * f;
    }
    bState[0] = f;

    if (! std::isfinite (f))
    {
        std::fill (std::begin (bState), std::end (bState), 0.f);
        f = 0.f;
    }

    // de-emphasis
    float y = f + preEmphCur * deemPrev;
    deemPrev = y;

    // mode colouring
    y = peak.process (y);
    y = shelf.process (y);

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

    return y;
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
    hardware  = pHw->load() > 0.5f;
    formantSt = pFormant->load();
    useSaw    = pSaw->load() > 0.5f;
    glideMs   = pGlide->load();
    detuneCt  = pDetune->load();
    outGain.setTargetValue (juce::Decibels::decibelsToGain (pOut->load()));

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

    for (int s = 0; s < numSamples; ++s)
    {
        while (midiIt != midi.end() && (*midiIt).samplePosition <= s)
        {
            handleMidi ((*midiIt).getMessage());
            ++midiIt;
        }

        float c = 0.f;
        if (useSaw)            c = nextSaw (glideCoef, sawAtk, sawRel);
        else if (cL != nullptr) c = 0.5f * (cL[s] + cR[s]);

        const float v = vL != nullptr ? 0.5f * (vL[s] + vR[s]) : 0.f;

        // sibilance recovery: fast HF envelope of the voice gates a parallel
        // HF band of the carrier (delayed by the engine latency to stay aligned)
        const float xV = sibVbp.process (v);
        const float xC = sibCbp.process (c);
        const float axV = std::abs (xV);
        sibEnv += (axV - sibEnv) * (axV > sibEnv ? sibAtk : sibRel);
        sibRms += (xV * xV - sibRms) * sibSlow;
        const float sib = juce::jlimit (0.0f, 1.0f, sibAmt * sibEnv / std::sqrt (sibRms + 1e-8f));
        sibDelay[(size_t) sibDpos] = xC;
        const float xCd = sibDelay[(size_t) ((sibDpos - sibDlen + 64) & 63)];
        sibDpos = (sibDpos + 1) & 63;

        const float cf = lpC[1].process (lpC[0].process (c));
        const float vf = lpV[1].process (lpV[0].process (v));

        if (++phase >= decim)
        {
            phase = 0;
            outHist[3] = outHist[2];
            outHist[2] = outHist[1];
            outHist[1] = outHist[0];
            outHist[0] = step (vf, cf);
        }

        // Catmull-Rom (cubic) interpolation back to the host rate + image filter
        const float t = (float) phase / (float) decim;
        const float p0 = outHist[2], p1 = outHist[1], p2 = outHist[0], p3 = outHist[3];
        float y = 0.5f * ((2.0f * p1)
                + t * ((p2 - p0)
                    + t * ((2.0f * p0 - 5.0f * p1 + 4.0f * p2 - p3)
                        + t * ((3.0f * (p1 - p2)) + (p3 - p0)))));
        y = lpO[2].process (lpO[1].process (lpO[0].process (y)));
        y += sib * xCd;   // parallel sibilance path, above the anti-image filter
        y = dryAmt * c + (1.0f - dryAmt) * y;   // dry blend (raw carrier)
        y *= outGain.getNextValue();

        for (int ch = 0; ch < numOut; ++ch)
            outBus.getWritePointer (ch)[s] = y;
    }

    for (int ch = getTotalNumOutputChannels(); ch < buffer.getNumChannels(); ++ch)
        buffer.clear (ch, 0, numSamples);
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
