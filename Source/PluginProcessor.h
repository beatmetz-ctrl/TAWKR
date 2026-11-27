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

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "TalkerLPC"; }
    bool acceptsMidi() const override { return true; }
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

    juce::MidiKeyboardState keyboardState;   // on-screen keyboard -> internal carrier
    std::atomic<float> meterLevel { 0.f }, meterVoiced { 0.f }, meterUnvoiced { 0.f };   // for the editor

private:
    static constexpr int kMaxOrder = 16;
    static constexpr int kMaxLag = 28;   // autocorrelation lags needed for formant shift

    enum Mode { TalkBox = 0, NuVo = 1 };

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
        void setBandpass (double fs, double f, double q);
        void setPeak (double fs, double f, double q, double gainDb);
        void setHighShelf (double fs, double f, double q, double gainDb);

    private:
        void set (double B0, double B1, double B2, double A0, double A1, double A2);
    };

    // one synthesis channel (L/R). The LPC analysis runs once on the (mono)
    // voice; each channel keeps its own lattice, excitation and output filters.
    struct Synth
    {
        // lattice + excitation state
        float bState[kMaxOrder + 1] = {};
        float envC = 0.f, deemPrev = 0.f;

        // host-rate carrier anti-alias + output anti-image filters + cubic history
        Biquad lpC[2], lpO[3];
        float outHist[4] = {};

        // internal-rate tone shaping (per channel)
        Biquad peak, shelf;

        // sibilance carrier band + delay
        Biquad sibCbp;
        float sibDelay[64] = {};
        int sibDpos = 0;
    };

    //--------------------------------------------------------------------------
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

    void applyMode (int mode);
    void analyse();
    void step (float voice, float cL, float cR, float& yL, float& yR);  // internal rate
    float rand01() noexcept;
    void handleMidi (const juce::MidiMessage& m);
    float nextSaw (float glideCoef, float atk, float rel) noexcept;

    // parameters
    std::atomic<float> *pMode = nullptr, *pOrder = nullptr, *pVuv = nullptr, *pNoise = nullptr,
                       *pGate = nullptr, *pDrive = nullptr, *pSib = nullptr, *pDry = nullptr,
                       *pWidth = nullptr, *pHw = nullptr, *pOut = nullptr, *pFormant = nullptr,
                       *pSaw = nullptr, *pGlide = nullptr, *pDetune = nullptr;

    // rates
    double hostSr = 44100.0, intSr = 16000.0;
    int decim = 3, phase = 0;

    // voice anti-alias filters (host rate, mono analysis)
    Biquad lpV[2];

    // sibilance recovery (host rate): voice envelope shared, carrier band per channel
    Biquad sibVbp;
    float sibEnv = 0.f, sibRms = 0.f, sibAtk = 0.f, sibRel = 0.f, sibSlow = 0.f;
    int sibDlen = 0;

    // analysis
    int winLen = 320, hopSize = 160, hopCount = 0, wpos = 0;
    std::vector<float> ring, rawRing, window, xw;
    float lagWin[kMaxOrder + 1] {};
    float winEnergy = 1.f;
    float wn = 1e-4f;
    float voicePrev = 0.f;   // pre-emphasis history (analysis)
    int lastMode = -1;

    // synthesis state shared by both channels (one mono analysis drives both)
    float kCur[kMaxOrder + 1] {}, kTgt[kMaxOrder + 1] {};
    float gainCur = 0.f, gainTgt = 0.f, uCur = 0.f, uTgt = 0.f;
    float kSm = 0.01f, gSm = 0.01f, uSm = 0.01f, envCoef = 0.001f, envAtk = 0.2f;

    // gate with attack/release + click-free mode transitions
    float gateTgt = 0.f, gateCur = 0.f, gAtk = 0.f, gRel = 0.f;
    float preEmphCur = 0.90f, preEmphTgt = 0.90f;
    float peakGainCur = 0.f, peakGainTgt = 0.f, shelfGainCur = 0.f, shelfGainTgt = 0.f;

    // cached parameter values
    int order = 12;
    float sens = 0.5f, gateDb = -60.f, noiseGain = 1.f, driveAmt = 0.f, sibAmt = 0.35f, formantSt = 0.f;
    float dryAmt = 0.f, widthAmt = 0.5f;
    float glideMs = 0.f, detuneCt = 0.f;
    bool hardware = false, useSaw = false;

    // internal MIDI carrier: mono, last-note priority, two PolyBLEP saws
    int noteStack[16] {};
    int noteCount = 0;
    float noteCur = 60.f, noteTgt = 60.f, bendSemis = 0.f, sawEnv = 0.f;
    double oscPhase1 = 0.0, oscPhase2 = 0.0;

    // two synthesis channels (L/R)
    Synth ch[2];

    uint32_t rngN = 22222u, rngD = 777u;
    juce::SmoothedValue<float> outGain;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TalkerAudioProcessor)
};
