#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "BinaryData.h"   // v0.9.1: tawkr.wav (Logo-Klick-Carrier-Test)
#include <cmath>

namespace
{
    // Robot-Rocket-style retro Talker: single program (Nu Vo) on the LPC engine
    // - intelligible, sibilant sounds pass through with their real top end.
    constexpr int    kFixedMode     = 1;     // NuVo
    constexpr float  kFixedCons     = 1.00f;
    constexpr float  kFixedFormant  = 0.f;
    constexpr float  kFixedDrive    = 0.0f;
    constexpr float  kFixedOutLpf   = 9000.f;   // ref keeps vowel air up to 8 kHz
    constexpr int    kTestNote      = 21;       // v0.9.2: A0 (MIDI 21) fuer den Logo-Klick-Test
}

TalkerAudioProcessor::TalkerAudioProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Voice",   juce::AudioChannelSet::stereo(), true)
                          .withInput  ("Carrier", juce::AudioChannelSet::stereo(), false)   // optional sidechain
                          .withOutput ("Output",  juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMS", createLayout())
{
    pVoice   = apvts.getRawParameterValue ("voice");
    pSource  = apvts.getRawParameterValue ("source");
    pSynth   = apvts.getRawParameterValue ("synth");
    pBypass  = apvts.getRawParameterValue ("bypass");
    pOut     = apvts.getRawParameterValue ("out");
    pDrive   = apvts.getRawParameterValue ("drive");
    pSat     = apvts.getRawParameterValue ("sat");
    pHigh    = apvts.getRawParameterValue ("high");
    pMono      = apvts.getRawParameterValue ("mono");
    pChorus    = apvts.getRawParameterValue ("chorus");
    pVByp      = apvts.getRawParameterValue ("voiceBypass");
    pExtern    = apvts.getRawParameterValue ("extern");
    pRelease   = apvts.getRawParameterValue ("release");
    pGlide     = apvts.getRawParameterValue ("glide");
    pTAtt      = apvts.getRawParameterValue ("tattack");
    pTSus      = apvts.getRawParameterValue ("tsustain");
    pVowel     = apvts.getRawParameterValue ("vowel");
    pChorusMix = apvts.getRawParameterValue ("chorusmix");

    buildTestSample();   // v0.9.1: gesprochenes TAWKR aus dem Binary laden
}

juce::AudioProcessorValueTreeState::ParameterLayout TalkerAudioProcessor::createLayout()
{
    using juce::ParameterID;
    using Attr = juce::AudioParameterFloatAttributes;
    juce::AudioProcessorValueTreeState::ParameterLayout l;

    l.add (std::make_unique<juce::AudioParameterFloat> (ParameterID { "voice", 1 }, "Voice",
               juce::NormalisableRange<float> (0.f, 1.3f, 0.01f), 1.0f));
    l.add (std::make_unique<juce::AudioParameterFloat> (ParameterID { "source", 1 }, "Source",
               juce::NormalisableRange<float> (0.f, 1.3f, 0.01f), 1.0f));
    l.add (std::make_unique<juce::AudioParameterFloat> (ParameterID { "out", 1 }, "Output",
               juce::NormalisableRange<float> (-24.f, 12.f, 0.1f), 0.f, Attr().withLabel (" dB")));
    l.add (std::make_unique<juce::AudioParameterFloat> (ParameterID { "drive", 1 }, "Drive",
               juce::NormalisableRange<float> (0.f, 1.3f, 0.01f), 1.0f));
    l.add (std::make_unique<juce::AudioParameterFloat> (ParameterID { "sat", 1 }, "Saturation",
               juce::NormalisableRange<float> (0.f, 1.3f, 0.01f), 1.0f));
    l.add (std::make_unique<juce::AudioParameterFloat> (ParameterID { "high", 1 }, "Sibilants",
               juce::NormalisableRange<float> (0.f, 1.f, 0.01f), 0.5f));   // 0.5 = dry top end at unity
    // ---- 2nd row (v0.9) ----
    // RELEASE: carrier release after key-up, 1.2 ms (= old fixed value) .. 1 s, exponential
    l.add (std::make_unique<juce::AudioParameterFloat> (ParameterID { "release", 1 }, "Release",
               juce::NormalisableRange<float> (0.f, 1.f, 0.001f), 0.f,
               Attr().withStringFromValueFunction ([] (float v, int)
               {
                   const float ms = 1.2f * std::pow (833.f, v);
                   return ms < 100.f ? juce::String (ms, 1) + " ms" : juce::String (ms / 1000.f, 2) + " s";
               })));
    // GLIDE: 0 = off | 0..50 % portamento (smooth, up to 0.5 s) | 50..100 % glissando (semitone steps, 0.05..0.5 s)
    l.add (std::make_unique<juce::AudioParameterFloat> (ParameterID { "glide", 1 }, "Glide",
               juce::NormalisableRange<float> (0.f, 1.f, 0.001f), 0.f,
               Attr().withStringFromValueFunction ([] (float v, int)
               {
                   if (v < 0.005f) return juce::String ("OFF");
                   if (v <= 0.5f)  return "P " + juce::String (juce::roundToInt (v / 0.5f * 500.f)) + " ms";
                   return "G " + juce::String (juce::roundToInt ((0.05f + (v - 0.5f) / 0.5f * 0.45f) * 1000.f)) + " ms";
               })));
    // ATTACK / SUSTAIN: transient shaper on the dry high band (sibilants), -12..+12 dB, 0.5 = neutral
    auto pct = [] (float v, int) { const int p = juce::roundToInt ((v - 0.5f) * 200.f); return (p > 0 ? "+" : "") + juce::String (p) + "%"; };
    l.add (std::make_unique<juce::AudioParameterFloat> (ParameterID { "tattack", 1 }, "Attack",
               juce::NormalisableRange<float> (0.f, 1.f, 0.01f), 0.5f, Attr().withStringFromValueFunction (pct)));
    l.add (std::make_unique<juce::AudioParameterFloat> (ParameterID { "tsustain", 1 }, "Sustain",
               juce::NormalisableRange<float> (0.f, 1.f, 0.01f), 0.5f, Attr().withStringFromValueFunction (pct)));
    // VOWEL: how much dry top end passes during vowels/nasals (not plosive, not sibilant); 0.30 = 0.20 gain = -14 dB
    l.add (std::make_unique<juce::AudioParameterFloat> (ParameterID { "vowel", 1 }, "Vowel",
               juce::NormalisableRange<float> (0.f, 1.f, 0.01f), 0.30f));
    // CHORUS DRY/WET: Wet-Anteil des Choruses; 50 % = bisheriger Klang. Der CHORUS-Schalter bleibt der An/Aus.
    l.add (std::make_unique<juce::AudioParameterFloat> (ParameterID { "chorusmix", 1 }, "Chorus Dry/Wet",
               juce::NormalisableRange<float> (0.f, 1.f, 0.01f), 0.5f,
               Attr().withStringFromValueFunction ([] (float v, int) { return juce::String (juce::roundToInt (v * 100.f)) + "%"; })));
    l.add (std::make_unique<juce::AudioParameterBool> (ParameterID { "synth", 1 }, "Internal Synth", true));
    l.add (std::make_unique<juce::AudioParameterBool> (ParameterID { "extern", 1 }, "External Carrier", false));
    l.add (std::make_unique<juce::AudioParameterBool> (ParameterID { "voiceBypass", 1 }, "Voice Bypass", false));
    l.add (std::make_unique<juce::AudioParameterBool> (ParameterID { "bypass", 1 }, "Bypass", false));
    l.add (std::make_unique<juce::AudioParameterBool> (ParameterID { "mono", 1 }, "Mono Synth", false));
    l.add (std::make_unique<juce::AudioParameterBool> (ParameterID { "chorus", 1 }, "Chorus", false));
    return l;
}

bool TalkerAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto mono = juce::AudioChannelSet::mono(), stereo = juce::AudioChannelSet::stereo();
    const auto& out = layouts.getMainOutputChannelSet();
    const auto& in  = layouts.getMainInputChannelSet();
    const auto& sc  = layouts.getChannelSet (true, 1);

    return (out == mono || out == stereo) && (in == mono || in == stereo)
        && (sc.isDisabled() || sc == mono || sc == stereo);
}

void TalkerAudioProcessor::buildTestSample()
{
    // Source/tawkr.wav (mono, 44.1 kHz, 16 bit, ~1.08 s) ist per
    // juce_add_binary_data fest ins Binary gebacken - kein Pfad-Zeug zur Laufzeit.
    // Bei leerem Binary scheitert der Reader -> Rueckkehr.
    std::unique_ptr<juce::InputStream> in (new juce::MemoryInputStream (
        BinaryData::tawkr_wav, (size_t) BinaryData::tawkr_wavSize, false));
    std::unique_ptr<juce::AudioFormatReader> r (
        juce::WavAudioFormat().createReaderFor (in.release(), true));
    if (r == nullptr)
        return;

    const int len = (int) r->lengthInSamples;
    if (len <= 0)
        return;

    rawSampleRate = r->sampleRate;
    juce::AudioBuffer<float> tmp (1, len);
    r->read (&tmp, 0, len, 0, true, true);
    rawSample.assign (tmp.getReadPointer (0), tmp.getReadPointer (0) + len);
}

void TalkerAudioProcessor::prepareToPlay (double sampleRate, int)
{
    core.prepare (sampleRate);
    saw.prepare (sampleRate);
    chorus.prepare (sampleRate);
    outGain.reset (sampleRate, 0.02);
    outGain.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (pOut->load()));
    setLatencySamples (core.getLatencySamples());
    procSr = sampleRate;

    // v0.9.1: Test-Sample auf die aktuelle Rate bringen (linear) und auf
    // -6 dBFS Peak normalisieren; vGain (VOICE-Regler, Default 2x) faehrt es dann.
    testSample.clear();
    testPos = -1;
    if (! rawSample.empty())
    {
        if (std::abs (sampleRate - rawSampleRate) < 1.0)
        {
            testSample = rawSample;
        }
        else
        {
            const int outLen = juce::jmax (1, (int) ((double) rawSample.size() * sampleRate / rawSampleRate));
            testSample.resize ((size_t) outLen);
            for (int i = 0; i < outLen; ++i)
            {
                const double src = (double) i * rawSampleRate / sampleRate;
                const int    i0  = juce::jlimit (0, (int) rawSample.size() - 1, (int) src);
                const int    i1  = juce::jmin ((int) rawSample.size() - 1, i0 + 1);
                const float  f   = (float) (src - (double) i0);
                testSample[(size_t) i] = rawSample[(size_t) i0] * (1.f - f) + rawSample[(size_t) i1] * f;
            }
        }

        float peak = 0.f;
        for (auto s : testSample)
            peak = juce::jmax (peak, std::abs (s));
        if (peak > 0.0001f)
        {
            const float g = 0.5f / peak;   // 0.5 = -6 dBFS
            for (auto& s : testSample)
                s *= g;
        }
    }
}

void TalkerAudioProcessor::handleMidi (const juce::MidiMessage& m)
{
    if (m.isNoteOn())                            saw.noteOn (m.getNoteNumber());
    else if (m.isNoteOff())                      saw.noteOff (m.getNoteNumber());
    else if (m.isAllNotesOff() || m.isAllSoundOff()) saw.allOff();
    else if (m.isPitchWheel())                   saw.setBend ((float) (m.getPitchWheelValue() - 8192) / 8192.0f * 2.0f);
}

void TalkerAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    const int numSamples = buffer.getNumSamples();

    keyboardState.processNextMidiBuffer (midi, 0, numSamples, true);

    // v0.9.1: Logo-Klick-Gimmick -- das eingebettete, gesprochene TAWKR-Sample
    // laeuft einmal durch die Voice-Kette, damit man den Carrier-Sound mit den
    // aktuellen Reglern direkt hoeren kann. Solange der Test laeuft, spielt das
    // interne Synth einen fixen Ton (A0) darunter und die Voice-Eingabe kommt
    // aus dem Sample (30 ms Fades an/aus). Es werden keine Parameter veraendert
    // (INTERN/EXTERN, MONO, BYPASS bleiben unangetastet) -- nach dem Test ist
    // alles exakt wie vorher. Ein erneuter Klick startet den Test neu.
    if (testRequested.exchange (false) && ! testSample.empty())
    {
        testPos = 0;
        saw.noteOn (kTestNote);   // A0 waehrend des Tests
    }
    const bool testActive = testPos >= 0;

    core.setParams (kFixedMode, kFixedCons, kFixedFormant, kFixedDrive);
    core.setOutLp (kFixedOutLpf);
    core.setCarrierShape (pDrive->load(), pSat->load());
    saw.setMono (testActive || pMono->load() > 0.5f);   // waehrend des Tests: Solo-Trigger
    // natural top end: everything above 7 kHz comes from the dry voice (s/k/t keep their real air),
    // synthetic sibilance noise only 30%.  SIBILANTS knob: 0.5 = dry top end at unity,
    // 1.0 = +6 dB (2x), 0.25 = fully faded out.
    core.setHfPass (7000.f, 2.0f * pHigh->load(), 0.3f);
    core.setSibShape (0.67f * pVowel->load(), 2.f * (pTAtt->load() - 0.5f), 2.f * (pTSus->load() - 0.5f));
    saw.setRelease (0.0012f * std::pow (833.f, pRelease->load()));
    saw.setGlide (pGlide->load());
    const bool externOn = pExtern->load() > 0.5f;   // EXTERN: nur die Sidechain speist den Vocoder
    // v0.8.3: Invariante -- INTERN/EXTERN koennen nie beide aus sein (die UI
    // erzwingt das). Faellt der Zustand doch mal auf "beide aus" (alter Song-
    // State, API-Zugriff), gilt INTERN als Default statt Stille. EXTERN gewinnt,
    // wenn (ausschliesslich per API) beide anstehen sollten.
    const bool useSynth = testActive || ! externOn;
    const bool bypassed = ! testActive && pBypass->load() > 0.5f;    // S BYPASS: trockene Stimme durch
    const bool vBypass  = ! testActive && pVByp->load() > 0.5f;     // V BYPASS: geformter Carrier direkt auf den Ausgang
    const float vGain = 2.f * pVoice->load();
    const float sGain = 4.f * pSource->load();   // doppelter Wirkbereich: SOURCE drueckt deutlich auf den Carrier (Synth + SC)
    outGain.setTargetValue (juce::Decibels::decibelsToGain (pOut->load()));

    // voice = main input
    auto voiceBus = getBusBuffer (buffer, true, 0);
    const float* vL = voiceBus.getNumChannels() > 0 ? voiceBus.getReadPointer (0) : nullptr;
    const float* vR = voiceBus.getNumChannels() > 1 ? voiceBus.getReadPointer (1) : vL;

    // optional sidechain carrier
    const float* cL = nullptr;
    const float* cR = nullptr;
    if (auto* sc = getBus (true, 1); sc != nullptr && sc->isEnabled())
    {
        auto b = getBusBuffer (buffer, true, 1);
        if (b.getNumChannels() > 0)
        {
            cL = b.getReadPointer (0);
            cR = b.getNumChannels() > 1 ? b.getReadPointer (1) : cL;
        }
    }

    // outputs (in place: inputs are read before the output sample is written)
    auto outBus = getBusBuffer (buffer, false, 0);
    const int numOut = outBus.getNumChannels();
    if (numOut == 0) return;

    auto midiIt = midi.begin();
    float cPeak = 0.f;

    for (int s = 0; s < numSamples; ++s)
    {
        while (midiIt != midi.end() && (*midiIt).samplePosition <= s)
        {
            handleMidi ((*midiIt).getMessage());
            ++midiIt;
        }

        // v0.9.1: waehrend des Logo-Tests ersetzt das Sample die Voice-Eingabe
        float voiceIn = (vL != nullptr ? 0.5f * (vL[s] + vR[s]) : 0.f);
        if (testPos >= 0)   // v0.9.2: pro Sample pruefen (testActive ist nur der Block-Stand) -> stoppt sicher nach einem Durchlauf
        {
            const int n = (int) testSample.size();
            if (testPos >= n)
            {
                testPos = -1;
                saw.noteOff (kTestNote);   // A0 wieder aus
            }
            else
            {
                const int   fadeN = juce::jmax (1, (int) (0.03f * procSr));
                const float fade  = juce::jmin (1.f, (float) testPos / (float) fadeN,
                                                (float) (n - testPos) / (float) fadeN);
                voiceIn = testSample[(size_t) testPos] * 2.f * fade;
                ++testPos;
            }
        }
        const float v = vGain * voiceIn;

        float c0 = 0.f, c1 = 0.f;
        if (useSynth)           { saw.next (c0, c1); c0 *= sGain; c1 *= sGain; }
        else if (cL != nullptr) { c0 = cL[s] * sGain; c1 = cR[s] * sGain; }
        cPeak = juce::jmax (cPeak, std::abs (c0), std::abs (c1));

        float y0 = 0.f, y1 = 0.f;
        if (vBypass)
        {
            // V BYPASS: Carrier (inkl. Drive + Sat) direkt auf den Ausgang - der
            // Synth spielt sich wie ein simpler Synth; der Vocoder-Kern pausiert.
            // v0.8.4: derselbe oversampled Shaper wie im Core (shapeCarrier)
            core.shapeCarrier (c0, c1);
            y0 = c0;
            y1 = c1;
        }
        else
        {
            core.process (v, c0, c1, y0, y1);
        }
        if (bypassed) { y0 = v; y1 = v; }   // S BYPASS: trockene Stimme durch (gewinnt gegen V BYPASS)

        // Juno-Style-Chorus nach dem Core, vor dem Out-Gain; fest verdrahtet,
        // nur AN/AUS. Soft-Bypass blendet den Wet-Anteil in ~10 ms ein/aus.
        // Bypass (B) = trocken: dann schaltet der Chorus sich selbst ab.
        chorus.setAmount (pChorusMix->load());
        chorus.setOn (! bypassed && pChorus->load() > 0.5f);
        chorus.process (y0, y1);

        const float g = outGain.getNextValue();
        if (numOut > 1)
        {
            outBus.getWritePointer (0)[s] = y0 * g;
            outBus.getWritePointer (1)[s] = y1 * g;
        }
        else
        {
            outBus.getWritePointer (0)[s] = 0.5f * (y0 + y1) * g;
        }
    }

    for (int ch = getTotalNumOutputChannels(); ch < buffer.getNumChannels(); ++ch)
        buffer.clear (ch, 0, numSamples);

    meterLevel.store    (core.meterLevel(),    std::memory_order_relaxed);
    meterVoiced.store   (core.meterVoiced(),   std::memory_order_relaxed);
    meterUnvoiced.store (core.meterUnvoiced(), std::memory_order_relaxed);
    meterCarrier.store  (juce::jlimit (0.f, 1.f, (20.f * std::log10 (cPeak + 1e-6f) + 80.f) / 80.f),
                         std::memory_order_relaxed);
}



juce::AudioProcessorEditor* TalkerAudioProcessor::createEditor()
{
    return new TalkerEditor (*this);
}

void TalkerAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    if (auto xml = state.createXml())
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
