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

void TalkerAudioProcessor::Biquad::setHighpass (double fs, double f, double q)
{
    const double w0 = 2.0 * kPi * f / fs, c = std::cos (w0), al = std::sin (w0) / (2.0 * q);
    set ((1.0 + c) * 0.5, -(1.0 + c), (1.0 + c) * 0.5, 1.0 + al, -2.0 * c, 1.0 - al);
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
    pForm  = apvts.getRawParameterValue ("form");
    pVuv   = apvts.getRawParameterValue ("vuv");
    pNoise = apvts.getRawParameterValue ("noise");
    pGate  = apvts.getRawParameterValue ("gate");
    pDrive = apvts.getRawParameterValue ("drive");
    pSib   = apvts.getRawParameterValue ("sib");
    pDry   = apvts.getRawParameterValue ("dry");
    pWidth = apvts.getRawParameterValue ("width");
    pHw    = apvts.getRawParameterValue ("hw");
    pOut   = apvts.getRawParameterValue ("out");
}

juce::AudioProcessorValueTreeState::ParameterLayout TalkerAudioProcessor::createLayout()
{
    using juce::ParameterID;
    juce::AudioProcessorValueTreeState::ParameterLayout l;

    l.add (std::make_unique<juce::AudioParameterChoice> (ParameterID { "mode", 1 }, "Mode",
                                                         juce::StringArray { "TalkBox", "NuVo", "Vocoder" }, 0));
    l.add (std::make_unique<juce::AudioParameterInt> (ParameterID { "order", 1 }, "LPC Order", 6, 16, 12));
    l.add (std::make_unique<juce::AudioParameterFloat> (ParameterID { "form", 1 }, "Formant Shift",
                                                        juce::NormalisableRange<float> (-1.f, 1.f, 0.01f), 0.f));
    l.add (std::make_unique<juce::AudioParameterFloat> (ParameterID { "vuv", 1 }, "Unvoiced Sens",
                                                        juce::NormalisableRange<float> (0.f, 1.f, 0.01f), 0.5f));
    l.add (std::make_unique<juce::AudioParameterFloat> (ParameterID { "noise", 1 }, "Noise Level",
                                                        juce::NormalisableRange<float> (0.f, 2.f, 0.01f), 1.0f));
    l.add (std::make_unique<juce::AudioParameterFloat> (ParameterID { "gate", 1 }, "Voice Gate (dB)",
                                                        juce::NormalisableRange<float> (-80.f, -20.f, 0.1f), -60.f));
    l.add (std::make_unique<juce::AudioParameterFloat> (ParameterID { "drive", 1 }, "Saturation",
                                                        juce::NormalisableRange<float> (0.f, 1.f, 0.01f), 0.f));
    l.add (std::make_unique<juce::AudioParameterFloat> (ParameterID { "sib", 1 }, "Sibilance Recovery",
                                                        juce::NormalisableRange<float> (0.f, 1.f, 0.01f), 0.35f));
    l.add (std::make_unique<juce::AudioParameterFloat> (ParameterID { "dry", 1 }, "Dry Blend",
                                                        juce::NormalisableRange<float> (0.f, 1.f, 0.01f), 0.f));
    l.add (std::make_unique<juce::AudioParameterFloat> (ParameterID { "width", 1 }, "Stereo Width",
                                                        juce::NormalisableRange<float> (0.f, 1.f, 0.01f), 0.5f));
    l.add (std::make_unique<juce::AudioParameterBool> (ParameterID { "hw", 1 }, "16-Bit Hardware", false));
    l.add (std::make_unique<juce::AudioParameterFloat> (ParameterID { "out", 1 }, "Output (dB)",
                                                        juce::NormalisableRange<float> (-24.f, 12.f, 0.1f), 0.f));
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
    gAtk    = (float) (1.0 - std::exp (-1.0 / (0.005 * intSr)));
    gRel    = (float) (1.0 - std::exp (-1.0 / (0.060 * intSr)));
    gateCur = gateTgt = 0.f;

    // anti-alias filters around the internal Nyquist (4th order Butterworth)
    const double fc = juce::jmin (7000.0, 0.45 * intSr);
    lpV[0].setLowpass (hostSr, fc, 0.5412);
    lpV[1].setLowpass (hostSr, fc, 1.3066);
    lpV[0].reset();
    lpV[1].reset();

    // anti-image filter after upsampling: 6th order Butterworth (steeper, clearer top end)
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

    // sibilance recovery: 4-8 kHz band of the voice, parallel HF excitation from the carrier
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

    // pitch detection: ~32 ms window, lags for 55..400 Hz
    pMinLag = juce::jmax (8, (int) std::lround (intSr / 400.0));
    pMaxLag = juce::jmax (pMinLag + 8, (int) std::lround (intSr / 55.0));
    pWinLen = juce::jmax (pMaxLag + 64, (int) std::lround (0.032 * intSr));
    pWpos   = 0;
    pRing.assign ((size_t) pWinLen + pMaxLag + 16, 0.f);
    pBuf.assign ((size_t) pWinLen + pMaxLag + 16, 0.f);
    pCum.assign ((size_t) pWinLen + pMaxLag + 2, 0.0);
    pAcf.assign ((size_t) pMaxLag + 2, 0.f);
    pFade.resize (64);
    for (int i = 0; i < 64; ++i)
        pFade[(size_t) i] = 0.5f - 0.5f * (float) std::cos (kPi * (double) i / 63.0);
    pitchHzSm = 0.f;
    pitchHz.store (0.f);
    vRms = 0.f;
    cRms = 0.f;
    vRmsCoef = (float) (1.0 - std::exp (-1.0 / (0.150 * hostSr)));
    vRms = 0.f;
    vRmsCoef = (float) (1.0 - std::exp (-1.0 / (0.150 * hostSr)));

    // Pascal's triangle for the formant-shift warping
    for (int n = 0; n <= kMaxOrder; ++n)
    {
        pascal[n][0] = 1.0;
        for (int k = 1; k <= n; ++k)
            pascal[n][k] = pascal[n - 1][k - 1] + (k <= n - 1 ? pascal[n - 1][k] : 0.0);
    }
    // vocoder band filterbank: 16 log-spaced bands, 80 Hz .. 7.2 kHz (internal rate)
    bandEdge[0] = 80.0f;
    for (int i = 1; i <= kNumBands; ++i)
        bandEdge[i] = 80.0f * (float) std::pow (7.2e3 / 80.0, (double) i / (double) kNumBands);
    for (int i = 0; i < kNumBands; ++i)
    {
        vBand[i].hp.setHighpass (intSr, bandEdge[i], 0.7071);
        vBand[i].lp.setLowpass (intSr, bandEdge[i + 1], 0.7071);
        vBand[i].hp.reset(); vBand[i].lp.reset(); vBand[i].env = 0.f;
        for (int ci = 0; ci < 2; ++ci)
        {
            ch[ci].cBand[i].hp.setHighpass (intSr, bandEdge[i], 0.7071);
            ch[ci].cBand[i].lp.setLowpass (intSr, bandEdge[i + 1], 0.7071);
            ch[ci].cBand[i].hp.reset(); ch[ci].cBand[i].lp.reset(); ch[ci].cBand[i].env = 0.f;
        }
    }
    bandAtk = (float) (1.0 - std::exp (-1.0 / (0.003 * intSr)));
    bandRel = (float) (1.0 - std::exp (-1.0 / (0.030 * intSr)));
    modeW = 0.f;
    curMode = (int) pMode->load();

    for (int ci = 0; ci < 2; ++ci)
    {
        peak[ci].reset();
        shelf[ci].reset();
        std::fill (std::begin (ch[ci].bState),  std::end (ch[ci].bState),  0.f);
        std::fill (std::begin (ch[ci].fwState), std::end (ch[ci].fwState), 0.f);
        ch[ci].envC = ch[ci].deemPrev = ch[ci].fwLam = 0.f;
    }
    std::fill (std::begin (kCur), std::end (kCur), 0.f);
    std::fill (std::begin (kTgt), std::end (kTgt), 0.f);
    gainCur = gainTgt = uCur = uTgt = 0.f;
    voicePrev = 0.f;

    lastMode = -1;
    applyMode ((int) pMode->load());

    // start in the target state (no transition artifacts on load)
    preEmphCur  = preEmphTgt;
    peakGainCur = peakGainTgt;
    shelfGainCur = shelfGainTgt;
    for (int ci = 0; ci < 2; ++ci)
    {
        peak[ci].setPeak (intSr, 1100.0, 0.9, peakGainTgt);
        shelf[ci].setHighShelf (intSr, 3500.0, 0.7, shelfGainTgt);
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

    // pitch confidence is the primary voiced/unvoiced cue (only when audible)
    const float conf  = (dB > gateDb - 18.0f) ? detectPitch() : 0.f;
    const float thr   = 0.9f - 0.6f * sens;
    const float confV = ramp (conf, thr - 0.10f, thr + 0.10f);
    uTgt = juce::jlimit (0.0f, 1.0f, 0.35f * score + 0.65f * (1.0f - confV));

    gateTgt = ramp (dB, gateDb - 6.f, gateDb);

    // vocoder mode: LPC analysis is not needed
    if (curMode == Vocoder)
    {
        std::fill (std::begin (kTgt), std::end (kTgt), 0.f);
        gainTgt = 0.f;
        uTgt = 0.f;
        return;
    }

    // --- autocorrelation of the pre-emphasised, windowed frame ---------------
    double R[kMaxOrder + 1] = {};
    for (int lag = 0; lag <= order; ++lag)
    {
        double s = 0.0;
        for (int i = lag; i < N; ++i)
            s += (double) xw[(size_t) i] * (double) xw[(size_t) (i - lag)];
        R[lag] = s * lagWin[lag];
    }
    R[0] = R[0] * (1.0 + wn) + 1e-9;

    if (R[0] < 1e-8)
    {
        std::fill (std::begin (kTgt), std::end (kTgt), 0.f);
        gainTgt = 0.f;
        gateTgt = 0.f;
        return;
    }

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

    // --- formant shift: all-pass warping of the spectral envelope ---------------
    // A'(u) = sum_i a_i (u+lam)^i (1+lam u)^(p-i); the exact warped synthesis
    // filter is (1+lam u)^p / A'(u), so the FIR in step() undoes the tilt.
    if (std::abs (formShift) > 0.001f)
    {
        const double lam = 0.20 * (double) formShift;
        double pw[kMaxOrder + 1] = {};
        pw[0] = 1.0;
        for (int m = 1; m <= order; ++m) pw[m] = pw[m - 1] * lam;

        double aw[kMaxOrder + 1] = {};
        for (int i = 0; i <= order; ++i)
        {
            const double ai = a[i];
            for (int m = 0; m <= i; ++m)
            {
                const double c1 = pascal[i][m] * pw[i - m];
                for (int n = 0; n <= order - i; ++n)
                    aw[m + n] += ai * c1 * pascal[order - i][n] * pw[n];
            }
        }

        const double a0 = aw[0];
        if (a0 > 1e-12)
        {
            double aa[kMaxOrder + 1] = {};
            for (int m = 0; m <= order; ++m) aa[m] = aw[m] / a0;

            // step-down: polynomial -> reflection coefficients (temp copy: an
            // in-place update would corrupt aa[i-j] for j > i-j)
            for (int i = order; i >= 1; --i)
            {
                const double ki = juce::jlimit (-0.995, 0.995, aa[i]);
                const double inv = 1.0 / juce::jmax (1.0 - ki * ki, 1e-6);
                double bb[kMaxOrder + 1] = {};
                for (int j = 1; j < i; ++j)
                    bb[j] = (aa[j] - ki * aa[i - j]) * inv;
                for (int j = 1; j < i; ++j)
                    aa[j] = bb[j];
                kk[i] = ki;
            }
        }
    }

    for (int i = 1; i <= kMaxOrder; ++i)
        kTgt[i] = (i <= order) ? (float) kk[i] : 0.f;

    // residual power per sample = excitation gain^2 (gate applied in step())
    gainTgt = std::sqrt ((float) juce::jmax (E, 0.0) / winEnergy);
}

//==============================================================================
// Pitch detection: normalised autocorrelation (NCCF) over a ~32 ms window.
// Returns the confidence (0..1, 1 = strongly periodic) and stores the
// smoothed pitch in Hz for the GUI.
//==============================================================================
float TalkerAudioProcessor::detectPitch()
{
    const int N = pWinLen;
    const int total = N + pMaxLag;
    const int ringSize = (int) pRing.size();

    // most recent `total` samples, oldest first, with short edge fades
    for (int i = 0; i < total; ++i)
    {
        const int idx = (pWpos - total + i + ringSize) % ringSize;
        float x = pRing[(size_t) idx];
        if (i < 64)          x *= pFade[(size_t) i];
        if (i >= total - 64) x *= pFade[(size_t) (total - 1 - i)];
        pBuf[(size_t) i] = x;
    }

    // cumulative energy for the normalisation
    pCum[0] = 0.0;
    for (int i = 0; i < total; ++i)
        pCum[(size_t) (i + 1)] = pCum[(size_t) i] + (double) pBuf[(size_t) i] * pBuf[(size_t) i];

    float bestR = 0.f;
    int bestLag = pMinLag;
    for (int lag = pMinLag; lag <= pMaxLag; ++lag)
    {
        const int M = N - lag;
        double s = 0.0;
        for (int i = 0; i < M; ++i)
            s += (double) pBuf[(size_t) i] * pBuf[(size_t) (i + lag)];
        const double e0 = pCum[(size_t) M];
        const double e1 = pCum[(size_t) N] - pCum[(size_t) lag];
        const float r = (float) (s / std::sqrt (e0 * e1 + 1e-12));
        pAcf[(size_t) lag] = r;
        if (r > bestR) { bestR = r; bestLag = lag; }
    }

    // octave-down fix: prefer the shorter period if it is nearly as strong
    if (bestLag >= 2 * pMinLag && pAcf[(size_t) (bestLag / 2)] >= 0.85f * bestR)
    {
        bestLag /= 2;
        bestR = pAcf[(size_t) bestLag];
    }

    // parabolic refinement
    float lagF = (float) bestLag;
    if (bestLag > pMinLag && bestLag < pMaxLag)
    {
        const float ym = pAcf[(size_t) (bestLag - 1)];
        const float y0 = pAcf[(size_t) bestLag];
        const float yp = pAcf[(size_t) (bestLag + 1)];
        const float den = ym - 2.0f * y0 + yp;
        if (den < -1e-6f)
            lagF = (float) bestLag + 0.5f * (ym - yp) / den;
    }

    const float f0 = (float) (intSr / juce::jmax (4.0f, lagF));
    pitchHzSm += (f0 - pitchHzSm) * 0.1f;
    pitchHz.store (bestR > 0.4f ? pitchHzSm : 0.f);
    return bestR;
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

    pRing[(size_t) pWpos] = voice;
    pWpos = (pWpos + 1) % (int) pRing.size();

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
            peak[ci].setPeak (intSr, 1100.0, 0.9, peakGainCur);
    }
    if (std::abs (shelfGainTgt - shelfGainCur) > 0.01f)
    {
        shelfGainCur += (shelfGainTgt - shelfGainCur) * 0.001f;
        for (int ci = 0; ci < 2; ++ci)
            shelf[ci].setHighShelf (intSr, 3500.0, 0.7, shelfGainCur);
    }

    // vocoder crossfade (click-free mode switching)
    modeW += ((curMode == Vocoder ? 1.0f : 0.0f) - modeW) * 0.002f;
    if (modeW > 0.0005f)
    {
        // voice bands run once per internal sample (shared envelope)
        for (int i = 0; i < kNumBands; ++i)
        {
            const float vb = vBand[i].lp.process (vBand[i].hp.process (voice));
            const float av = std::abs (vb);
            vBand[i].env += (av - vBand[i].env) * (av > vBand[i].env ? bandAtk : bandRel);
        }
    }

    // carrier -> roughly unit variance (per channel, floor keeps silence silent)
    ch[0].envC += envCoef * (cL * cL - ch[0].envC);
    ch[1].envC += envCoef * (cR * cR - ch[1].envC);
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

        // formant-shift pre-filter: (1 + lam z^-1)^order  (undoes the warping tilt)
        if (std::abs (formShift) > 0.001f)
        {
            S.fwLam += (0.20f * formShift - S.fwLam) * 0.002f;
            for (int i = 0; i < order; ++i)
            {
                const float y = f + S.fwLam * S.fwState[i];
                S.fwState[i] = f;
                f = y;
            }
        }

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

        // vocoder mode: carrier bands of this channel, envelope from the shared voice
        if (modeW > 0.0005f)
        {
            float yv = 0.f;
            for (int i = 0; i < kNumBands; ++i)
            {
                const float cb = S.cBand[i].lp.process (S.cBand[i].hp.process (ci == 0 ? cL : cR));
                yv += cb * vBand[i].env;
            }
            y = modeW * yv + (1.0f - modeW) * y;
        }

        // mode colouring
        y = peak[ci].process (y);
        y = shelf[ci].process (y);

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
void TalkerAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    // refresh parameters
    const int mode = (int) pMode->load();
    if (mode != lastMode) applyMode (mode);
    curMode = mode;

    order     = juce::jlimit (6, kMaxOrder, (int) pOrder->load());
    formShift = pForm->load();
    sens      = pVuv->load();
    noiseGain = pNoise->load();
    gateDb    = pGate->load();
    driveAmt  = pDrive->load();
    sibAmt    = pSib->load();
    dryAmt    = pDry->load();
    widthAmt  = pWidth->load();
    hardware  = pHw->load() > 0.5f;
    outGain.setTargetValue (juce::Decibels::decibelsToGain (pOut->load()));

    const int numSamples = buffer.getNumSamples();
    const int numSamples = buffer.getNumSamples();
    float vSum = 0.f, cSum = 0.f;
    float vSum = 0.f;

    // inputs
    auto carrierBus = getBusBuffer (buffer, true, 0);
    const float* cL = carrierBus.getReadPointer (0);
    const float* cR = carrierBus.getNumChannels() > 1 ? carrierBus.getReadPointer (1) : cL;

    const float* vL = nullptr;
    const float* vR = nullptr;
    if (auto* vb = getBus (true, 1); vb != nullptr && vb->isEnabled())
    {
        auto voiceBus = getBusBuffer (buffer, true, 1);
        vL = voiceBus.getReadPointer (0);
        vR = voiceBus.getNumChannels() > 1 ? voiceBus.getReadPointer (1) : vL;
    }

    // outputs (in-place: every input sample is read before the output sample is written)
    auto outBus = getBusBuffer (buffer, false, 0);
    const int numOut = outBus.getNumChannels();

    for (int s = 0; s < numSamples; ++s)
    {
        const float c0 = cL[s];
        const float c1 = cR[s];
        const float v  = vL != nullptr ? 0.5f * (vL[s] + vR[s]) : 0.f;
        vSum += v * v;
        cSum += c0 * c0 + c1 * c1;
        const float v  = vL != nullptr ? 0.5f * (vL[s] + vR[s]) : 0.f;
        vSum += v * v;

        const float vf = lpV[1].process (lpV[0].process (v));

        // per-channel carrier anti-alias (around the internal Nyquist)
        const float cfL = ch[0].lpC[1].process (ch[0].lpC[0].process (c0));
        const float cfR = ch[1].lpC[1].process (ch[1].lpC[0].process (c1));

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
            y += sib * (ci == 0 ? xCdL : xCdR);   // parallel sibilance path (above the anti-image filter)
            y = dryAmt * (ci == 0 ? c0 : c1) + (1.0f - dryAmt) * y;   // dry blend (raw carrier)
            y *= g;
            yOut[ci] = y;
        }

        const float o0 = numOut > 1 ? yOut[0] : 0.5f * (yOut[0] + yOut[1]);
        outBus.getWritePointer (0)[s] = o0;
    // voice level meter for the GUI
    vRms += (std::sqrt (vSum / (float) juce::jmax (1, numSamples)) - vRms) * vRmsCoef;
    voiceLevel.store (20.0f * std::log10 (juce::jmax (vRms, 1e-6f)));

    // carrier level meter for the GUI
    cRms += (std::sqrt (cSum / (float) juce::jmax (1, 2 * numSamples)) - cRms) * vRmsCoef;
    carrierLevel.store (20.0f * std::log10 (juce::jmax (cRms, 1e-6f)));

    // band envelopes for the GUI spectrum (both channels read the same atomics)
    for (int i = 0; i < kNumBands; ++i)
    {
        bandEnv[i].store (juce::jlimit (0.0f, 4.0f, vBand[i].env));
        cBandEnv[i].store (juce::jlimit (0.0f, 4.0f, ch[0].cBand[i].env));
    }
        if (numOut > 1)
            outBus.getWritePointer (1)[s] = yOut[1];
    }

    // voice level meter for the GUI
    vRms += (std::sqrt (vSum / (float) juce::jmax (1, numSamples)) - vRms) * vRmsCoef;
    voiceLevel.store (20.0f * std::log10 (juce::jmax (vRms, 1e-6f)));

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

//==============================================================================
juce::AudioProcessorEditor* TalkerAudioProcessor::createEditor()
{
    return new TalkerAudioProcessorEditor (*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new TalkerAudioProcessor();
}
