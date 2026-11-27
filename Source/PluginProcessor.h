#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <atomic>
#include <cstdint>
#include <vector>

//==============================================================================
// LPC vocoder in the spirit of the DigiTech Talker.
//   Bus 0 "Carrier": synth / guitar (excitation)
//   Bus 1 "Voice"  : sidechain, the speech signal that gets analysed
//==============================================================================
class TalkerAudioProcessor : public juce::AudioProcessor
{
public:
    TalkerAudioProcessor();
    ~TalkerAudioProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using juce::AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override { return new juce::GenericAudioProcessorEditor (*this); }
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "TalkerLPC"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState apvts;

    // live read-outs for the GUI
    std::atomic<float> pitchHz { 0.f };      // detected pitch (Hz), 0 = unvoiced
    std::atomic<float> voiceLevel { 0.f };   // voice input level (dB)

private:
    static constexpr int kMaxOrder = 16;

    enum Mode { TalkBox = 0, NuVo = 1, Vocoder = 2 };

    //--------------------------------------------------------------------------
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

        void setLowpass (double fs, double f, double q);
        void setHighpass (double fs, double f, double q);
        void setBandpass (double fs, double f, double q);
        void setPeak (double fs, double f, double q, double gainDb);
        void setHighShelf (double fs, double f, double q, double gainDb);

    private:
        void set (double B0, double B1, double B2, double A0, double A1, double A2);
    };

    // one vocoder band: HP+LP pair (internal rate) + envelope follower
    struct Band
    {
        Biquad hp, lp;
        float env = 0.f;
    };

    //--------------------------------------------------------------------------
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

    void applyMode (int mode);
    void analyse();
    float detectPitch();                       // normalised ACF pitch confidence, 0..1
    float step (float voice, float carrier);   // runs at the internal (~16 kHz) rate
    float rand01() noexcept;

    // parameters
    std::atomic<float> *pMode = nullptr, *pOrder = nullptr, *pForm = nullptr, *pVuv = nullptr,
                       *pNoise = nullptr, *pGate = nullptr, *pDrive = nullptr, *pSib = nullptr,
                       *pDry = nullptr, *pHw = nullptr, *pOut = nullptr;

    // rates
    double hostSr = 44100.0, intSr = 16000.0;
    int decim = 3, phase = 0;
    float outHist[4] = {};   // recent internal outputs, newest at [0] (for cubic interpolation)

    // host-rate anti-alias / anti-image filters (Butterworth)
    Biquad lpV[2], lpC[2], lpO[3];

    // sibilance recovery (host rate)
    Biquad sibVbp, sibCbp;
    float sibEnv = 0.f, sibRms = 0.f, sibAtk = 0.f, sibRel = 0.f, sibSlow = 0.f;
    float sibDelay[64] = {};
    int sibDpos = 0, sibDlen = 0;

    // vocoder mode: 16 log-spaced bands (internal rate)
    static constexpr int kNumBands = 16;
    Band vBand[kNumBands], cBand[kNumBands];
    float bandEdge[kNumBands + 1] = {};
    float bandAtk = 0.f, bandRel = 0.f, modeW = 0.f;
    int curMode = 0;

    // internal-rate tone shaping
    Biquad peak, shelf;

    // analysis
    int winLen = 320, hopSize = 160, hopCount = 0, wpos = 0;
    std::vector<float> ring, rawRing, window, xw;
    float lagWin[kMaxOrder + 1] {};
    float winEnergy = 1.f;
    float wn = 1e-4f;
    float voicePrev = 0.f, deemPrev = 0.f;
    int lastMode = -1;

    // pitch detection (normalised autocorrelation over a longer window)
    int pWinLen = 480, pMaxLag = 267, pMinLag = 40, pWpos = 0;
    std::vector<float> pRing, pBuf, pAcf, pFade;
    std::vector<double> pCum;
    float pitchHzSm = 0.f;

    // formant shift (all-pass warping of the reflection coefficients)
    double pascal[kMaxOrder + 1][kMaxOrder + 1] = {};
    float fwState[kMaxOrder] = {};
    float fwLam = 0.f;

    // synthesis state
    float kCur[kMaxOrder + 1] {}, kTgt[kMaxOrder + 1] {}, bState[kMaxOrder + 1] {};
    float gainCur = 0.f, gainTgt = 0.f, uCur = 0.f, uTgt = 0.f, envC = 0.f;
    float kSm = 0.01f, gSm = 0.01f, uSm = 0.01f, envCoef = 0.001f;

    // gate with attack/release + click-free mode transitions
    float gateTgt = 0.f, gateCur = 0.f, gAtk = 0.f, gRel = 0.f;
    float preEmphCur = 0.90f, preEmphTgt = 0.90f;
    float peakGainCur = 0.f, peakGainTgt = 0.f, shelfGainCur = 0.f, shelfGainTgt = 0.f;

    // cached parameter values
    int order = 12;
    float sens = 0.5f, gateDb = -60.f, noiseGain = 1.f, driveAmt = 0.f, sibAmt = 0.35f,
          formShift = 0.f, dryAmt = 0.f;
    bool hardware = false;

    float vRms = 0.f, vRmsCoef = 0.f;
    uint32_t rngN = 22222u, rngD = 777u;
    juce::SmoothedValue<float> outGain;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TalkerAudioProcessor)
};
