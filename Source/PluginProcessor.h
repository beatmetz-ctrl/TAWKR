#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>   // v0.9.1: WAV-Reader fuer das Test-Sample
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <vector>
#include "TalkerCore.h"

//==============================================================================
// TAWKR - retro talker (DigiTech Talker / Robot Rocket school).
//   Main input  : VOICE (mic / vocal track)
//   Source      : INTERN = internal synth (keys) | EXTERN = sidechain input
//   Sound       : single Nu Vo program (LPC; hidden voice compressor in the core)
//   Knobs       : Voice, Source, Drive, Sat, Sibilants, Out  +  2nd row: Release, Glide,
//                 Attack, Sustain (transient shaper on the sibilants), Vowel
//   Switches    : V BYPASS (carrier straight to out), S BYPASS (dry voice),
//                 INTERN/EXTERN (exclusive), MONOPHON (lowest note), CHORUS
//==============================================================================
namespace talker
{
    // Juno-Style-Chorus: eine Delay-Line pro Kanal, Sinus-LFO (fest verdrahtet),
    // L/R-Phase versetzt fuer Breite, kein Feedback. Nur AN/AUS - der Klang ist fix.
    class JunoChorus
    {
    public:
        void prepare (double sampleRate)
        {
            sr = (float) sampleRate;
            const int n = juce::jmax (16, (int) std::ceil (sr * 0.06f));   // 60 ms Puffer
            for (auto& b : buf)
                b.assign ((size_t) n, 0.f);
            pos = 0;
            phase = 0.f;
            mix = 0.f;
            on = false;
        }

        void setOn (bool o) { on = o; }
        void setAmount (float a) { amt = a; }   // Wet-Anteil 0..1 (0.5 = bisheriger fester Klang)

        void process (float& l, float& r)
        {
            const int n = (int) buf[0].size();

            // immer weiterschreiben: die Delay-Lines veralten nie, kein Blip beim Re-Enable
            buf[0][(size_t) pos] = l;
            buf[1][(size_t) pos] = r;

            mix += ((on ? 1.f : 0.f) - mix) * ramp;   // Soft-Bypass ~10 ms
            if (mix > 0.0005f)
            {
                phase += juce::MathConstants<float>::twoPi * rate / sr;
                if (phase >= juce::MathConstants<float>::twoPi)
                    phase -= juce::MathConstants<float>::twoPi;

                const float dL = (base + depth * std::sin (phase))                * 0.001f * sr;
                const float dR = (base + depth * std::sin (phase + 1.5707964f))   * 0.001f * sr;
                const float wl = read (buf[0], pos, dL, n);
                const float wr = read (buf[1], pos, dR, n);
                l += mix * amt * (wl - l);
                r += mix * amt * (wr - r);
            }

            pos = (pos + 1) % n;
        }

    private:
        static float read (const std::vector<float>& b, int p, float d, int n)
        {
            const float rp = std::fmod ((float) p - d + (float) n * 8.f, (float) n);
            const int   i0 = (int) rp;
            const int   i1 = (i0 + 1) % n;
            const float f  = rp - (float) i0;
            return b[(size_t) i0] + f * (b[(size_t) i1] - b[(size_t) i0]);
        }

        float amt = 0.5f;
        static constexpr float rate  = 0.6f;    // Hz, langsame Juno-Sweep
        static constexpr float base  = 15.f;    // ms Mittenverzoegerung
        static constexpr float depth = 4.f;     // ms Modulationstiefe
        static constexpr float ramp  = 0.0025f; // pro Sample ~10 ms Ein-/Ausblenden

        std::array<std::vector<float>, 2> buf;
        int   pos = 0;
        float phase = 0.f, mix = 0.f, sr = 48000.f;
        bool  on = false;
    };
}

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

    const juce::String getName() const override { return "TAWKR"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 1.2; }   // release up to 1 s

    // single program: keep the host-facing program slots but expose one fixed
    // "Nu Vo" entry (JUCE hosts want at least one program)
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int index) override { juce::ignoreUnused (index); }
    const juce::String getProgramName (int index) override { return index == 0 ? "Nu Vo" : ""; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState apvts;
    juce::MidiKeyboardState keyboardState;   // on-screen keyboard
    std::atomic<float> meterLevel { 0.f }, meterVoiced { 0.f }, meterUnvoiced { 0.f }, meterCarrier { 0.f };

    // v0.9.1: Logo-Klick-Gimmick -- spielt das eingebettete, gesprochene
    // TAWKR-Sample einmal durch die Voice-Kette (Carrier-Test). Es werden keine
    // Parameter veraendert; solange der Test laeuft, spielt das interne Synth
    // einen fixen Ton (A2) darunter.
    void requestVoiceTest() { testRequested.store (true, std::memory_order_release); }

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    void handleMidi (const juce::MidiMessage& m);
    void buildTestSample();   // v0.9.1: BinaryData::tawkr_wav laden

    talker::Core core;
    talker::PolySaw saw;
    talker::JunoChorus chorus;   // Juno-Style, fest verdrahtet, nur AN/AUS
    juce::SmoothedValue<float> outGain;

    // v0.9.1: Carrier-Test-Sample (gesprochenes TAWKR)
    std::atomic<bool> testRequested { false };
    std::vector<float> rawSample;      // Original-44k1-Mono aus dem Binary
    std::vector<float> testSample;     // auf die Plugin-Rate gebracht, Peak -6 dBFS
    double rawSampleRate = 44100.0;
    double procSr = 48000.0;
    int    testPos = -1;               // -1 = Test aus

    std::atomic<float> *pVoice = nullptr, *pSource = nullptr,
                       *pSynth = nullptr, *pBypass = nullptr, *pOut = nullptr,
                       *pDrive = nullptr, *pSat = nullptr, *pHigh = nullptr, *pMono = nullptr,
                       *pChorus = nullptr, *pVByp = nullptr, *pExtern = nullptr,
                       *pRelease = nullptr, *pGlide = nullptr, *pTAtt = nullptr, *pTSus = nullptr, *pVowel = nullptr, *pChorusMix = nullptr;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TalkerAudioProcessor)
};
