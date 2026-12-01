#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <cmath>

namespace
{
    // Robot-Rocket-style retro Talker: only the two classic programs, both on
    // the LPC engine. Nu Vo = intelligible (sibilant sounds pass through),
    // Talk Box = the classic dark talkbox sound.
    struct ProgSpec { int mode; float cons, formant, drive, lpfHz; };
    constexpr ProgSpec kPrograms[2] =
    {
        { 1, 1.00f, 0.f, 0.0f, 9000.f },   // Nu Vo     (ref keeps vowel air up to 8 kHz)
        { 0, 0.85f, 0.f, 0.2f, 5000.f },   // Talk Box  (ref: dark top but real HF air)
    };
}

TalkerAudioProcessor::TalkerAudioProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Voice",   juce::AudioChannelSet::stereo(), true)
                          .withInput  ("Carrier", juce::AudioChannelSet::stereo(), false)   // optional sidechain
                          .withOutput ("Output",  juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMS", createLayout())
{
    pProgram = apvts.getRawParameterValue ("program");
    pVoice   = apvts.getRawParameterValue ("voice");
    pSource  = apvts.getRawParameterValue ("source");
    pSynth   = apvts.getRawParameterValue ("synth");
    pBypass  = apvts.getRawParameterValue ("bypass");
    pOut     = apvts.getRawParameterValue ("out");
    pDrive   = apvts.getRawParameterValue ("drive");
    pSat     = apvts.getRawParameterValue ("sat");
    pHigh    = apvts.getRawParameterValue ("high");
    pDeEss   = apvts.getRawParameterValue ("deess");
    pDeEssAuto = apvts.getRawParameterValue ("deessauto");
    refreshPresets();
    currentPreset = 0;   // defaults == ROBOT ROCKET
}

juce::AudioProcessorValueTreeState::ParameterLayout TalkerAudioProcessor::createLayout()
{
    using juce::ParameterID;
    using Attr = juce::AudioParameterFloatAttributes;
    juce::AudioProcessorValueTreeState::ParameterLayout l;

    l.add (std::make_unique<juce::AudioParameterChoice> (ParameterID { "program", 1 }, "Program",
             juce::StringArray { "Nu Vo", "Talk Box" }, 0));
    l.add (std::make_unique<juce::AudioParameterFloat> (ParameterID { "voice", 1 }, "Voice",
               juce::NormalisableRange<float> (0.f, 1.f, 0.01f), 0.7f));
    l.add (std::make_unique<juce::AudioParameterFloat> (ParameterID { "source", 1 }, "Source",
               juce::NormalisableRange<float> (0.f, 1.f, 0.01f), 0.7f));
    l.add (std::make_unique<juce::AudioParameterFloat> (ParameterID { "out", 1 }, "Output",
               juce::NormalisableRange<float> (-24.f, 12.f, 0.1f), 0.f, Attr().withLabel (" dB")));
    l.add (std::make_unique<juce::AudioParameterFloat> (ParameterID { "drive", 1 }, "Drive",
               juce::NormalisableRange<float> (0.f, 1.f, 0.01f), 0.3f));
    l.add (std::make_unique<juce::AudioParameterFloat> (ParameterID { "sat", 1 }, "Saturation",
               juce::NormalisableRange<float> (0.f, 1.f, 0.01f), 0.3f));
    l.add (std::make_unique<juce::AudioParameterFloat> (ParameterID { "high", 1 }, "High",
               juce::NormalisableRange<float> (0.f, 1.f, 0.01f), 1.0f));
    l.add (std::make_unique<juce::AudioParameterFloat> (ParameterID { "deess", 1 }, "De-Ess",
               juce::NormalisableRange<float> (0.f, 1.f, 0.01f), 0.f));
    l.add (std::make_unique<juce::AudioParameterBool> (ParameterID { "deessauto", 1 }, "De-Ess Auto", false));
    l.add (std::make_unique<juce::AudioParameterBool> (ParameterID { "synth", 1 }, "Internal Synth", true));
    l.add (std::make_unique<juce::AudioParameterBool> (ParameterID { "bypass", 1 }, "Bypass", false));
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

void TalkerAudioProcessor::prepareToPlay (double sampleRate, int)
{
    core.prepare (sampleRate);
    saw.prepare (sampleRate);
    outGain.reset (sampleRate, 0.02);
    outGain.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (pOut->load()));
    setLatencySamples (core.getLatencySamples());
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

    const auto& pk = kPrograms[(int) pProgram->load() % 2];
    core.setParams (pk.mode, pk.cons, pk.formant, pk.drive);
    core.setOutLp (pk.lpfHz);
    core.setCarrierShape (pDrive->load(), pSat->load());
    // natural top end: everything above 7 kHz comes from the dry voice (s/k/t keep their real air),
    // synthetic sibilance noise only 30%.  Variants: (10000,1,1) (7000,1,0.3) (5000,1,0)
    core.setHfPass (7000.f, pHigh->load(), 0.3f);          // High knob: 1.0 = dry top end at unity (never louder)
    core.setDeEss (pDeEss->load());
    core.setDeEssAuto (pDeEssAuto->load() > 0.5f);
    const bool useSynth = pSynth->load() > 0.5f;
    const bool bypassed = pBypass->load() > 0.5f;
    const float vGain = 2.f * pVoice->load();
    const float sGain = 2.f * pSource->load();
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

        const float v = vGain * (vL != nullptr ? 0.5f * (vL[s] + vR[s]) : 0.f);

        float c0 = 0.f, c1 = 0.f;
        if (useSynth)           { saw.next (c0, c1); c0 *= sGain; c1 *= sGain; }
        else if (cL != nullptr) { c0 = cL[s] * sGain; c1 = cR[s] * sGain; }
        cPeak = juce::jmax (cPeak, std::abs (c0), std::abs (c1));

        float y0 = 0.f, y1 = 0.f;
        core.process (v, c0, c1, y0, y1);
        if (bypassed) { y0 = v; y1 = v; }   // pedal bypass: dry voice through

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
    meterDeEss.store    (juce::jlimit (0.f, 1.f, core.deEssReductionDb() / 12.0f), std::memory_order_relaxed);
    meterCarrier.store  (juce::jlimit (0.f, 1.f, (20.f * std::log10 (cPeak + 1e-6f) + 80.f) / 80.f),
                         std::memory_order_relaxed);
}


//==============================================================================
// Presets
//==============================================================================
namespace
{
    const char* const kIds[9] = { "program", "voice", "source", "out", "drive", "sat", "high", "deess", "deessauto" };
}

juce::File TalkerAudioProcessor::presetDir()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
               .getChildFile ("TAWKR").getChildFile ("Presets");
}

void TalkerAudioProcessor::setParam (const char* id, float value)
{
    if (auto* p = apvts.getParameter (id))
    {
        p->beginChangeGesture();
        p->setValueNotifyingHost (p->convertTo0to1 (value));
        p->endChangeGesture();
    }
}

void TalkerAudioProcessor::refreshPresets()
{
    const auto keepName = getCurrentPresetName();
    presets.clear();

    //            name              user   prog voice src  out   drive sat   high  deess auto
    presets.push_back ({ "ROBOT ROCKET",   false, 0, 0.70f, 0.70f, 0.f, 0.30f, 0.30f, 1.00f, 0.00f, 0.f });
    presets.push_back ({ "CLEAN ROBOT",    false, 0, 0.70f, 0.70f, 0.f, 0.00f, 0.10f, 1.00f, 0.00f, 1.f });
    presets.push_back ({ "GRITTY",         false, 0, 0.70f, 0.70f, 0.f, 0.60f, 0.50f, 1.00f, 0.00f, 0.f });
    presets.push_back ({ "SOFT SILK",      false, 0, 0.70f, 0.70f, 0.f, 0.10f, 0.20f, 0.70f, 0.00f, 1.f });
    presets.push_back ({ "TALK BOX",       false, 1, 0.70f, 0.70f, 0.f, 0.30f, 0.30f, 0.80f, 0.30f, 0.f });
    presets.push_back ({ "DARK BOX",       false, 1, 0.75f, 0.65f, 0.f, 0.45f, 0.40f, 0.40f, 0.60f, 0.f });

    auto files = presetDir().findChildFiles (juce::File::findFiles, false, "*.xml");
    files.sort();
    for (auto& f : files)
    {
        if (auto xml = juce::XmlDocument::parse (f))
        {
            if (! xml->hasTagName ("TawkrPreset")) continue;
            Preset p;
            p.user = true;
            p.name = xml->getStringAttribute ("name", f.getFileNameWithoutExtension());
            p.program = (float) xml->getDoubleAttribute (kIds[0], 0.0);
            p.voice   = (float) xml->getDoubleAttribute (kIds[1], 0.7);
            p.source  = (float) xml->getDoubleAttribute (kIds[2], 0.7);
            p.out     = (float) xml->getDoubleAttribute (kIds[3], 0.0);
            p.drive   = (float) xml->getDoubleAttribute (kIds[4], 0.3);
            p.sat     = (float) xml->getDoubleAttribute (kIds[5], 0.3);
            p.high    = (float) xml->getDoubleAttribute (kIds[6], 1.0);
            p.deess   = (float) xml->getDoubleAttribute (kIds[7], 0.0);
            p.deessAuto = (float) xml->getDoubleAttribute (kIds[8], 0.0);
            presets.push_back (p);
        }
    }

    currentPreset = -1;
    for (size_t i = 0; i < presets.size(); ++i)
        if (presets[i].name == keepName) currentPreset = (int) i;
}

juce::String TalkerAudioProcessor::getCurrentPresetName() const
{
    if (currentPreset >= 0 && currentPreset < (int) presets.size())
        return presets[(size_t) currentPreset].name;
    return {};
}

void TalkerAudioProcessor::loadPreset (int index)
{
    if (index < 0 || index >= (int) presets.size()) return;
    const auto& p = presets[(size_t) index];
    setParam ("program", p.program);
    setParam ("voice",   p.voice);
    setParam ("source",  p.source);
    setParam ("out",     p.out);
    setParam ("drive",   p.drive);
    setParam ("sat",     p.sat);
    setParam ("high",    p.high);
    setParam ("deess",   p.deess);
    setParam ("deessauto", p.deessAuto);
    currentPreset = index;
}

bool TalkerAudioProcessor::saveUserPreset (const juce::String& rawName)
{
    auto name = rawName.trim().toUpperCase().substring (0, 24);
    if (name.isEmpty()) return false;
    for (auto& p : presets)
        if (! p.user && p.name == name) name << " 2";          // never shadow a factory preset

    const auto dir = presetDir();
    if (! dir.createDirectory().wasOk()) return false;

    juce::XmlElement xml ("TawkrPreset");
    xml.setAttribute ("name", name);
    for (auto* id : kIds)
        xml.setAttribute (id, (double) apvts.getRawParameterValue (id)->load());

    const auto file = dir.getChildFile (juce::File::createLegalFileName (name) + ".xml");
    if (! xml.writeTo (file)) return false;

    currentPreset = -1;
    refreshPresets();
    for (size_t i = 0; i < presets.size(); ++i)
        if (presets[i].name == name) currentPreset = (int) i;
    return true;
}

bool TalkerAudioProcessor::deleteUserPreset (int index)
{
    if (index < 0 || index >= (int) presets.size() || ! presets[(size_t) index].user) return false;
    const auto file = presetDir().getChildFile (juce::File::createLegalFileName (presets[(size_t) index].name) + ".xml");
    const bool ok = file.deleteFile();
    currentPreset = -1;
    refreshPresets();
    return ok;
}

juce::AudioProcessorEditor* TalkerAudioProcessor::createEditor()
{
    return new TalkerEditor (*this);
}

void TalkerAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    state.setProperty ("presetName", getCurrentPresetName(), nullptr);
    if (auto xml = state.createXml())
        copyXmlToBinary (*xml, destData);
}

void TalkerAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType()))
        {
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
            const auto nm = apvts.state.getProperty ("presetName").toString();
            currentPreset = -1;
            for (size_t i = 0; i < presets.size(); ++i)
                if (presets[i].name == nm) currentPreset = (int) i;
        }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new TalkerAudioProcessor();
}
