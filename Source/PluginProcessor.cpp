#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <cmath>

TalkerAudioProcessor::TalkerAudioProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Voice",   juce::AudioChannelSet::stereo(), true)
                          .withInput  ("Carrier", juce::AudioChannelSet::stereo(), false)   // optional sidechain
                          .withOutput ("Output",  juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMS", createLayout())
{
    pMode    = apvts.getRawParameterValue ("mode");
    pSynth   = apvts.getRawParameterValue ("synth");
    pCons    = apvts.getRawParameterValue ("cons");
    pFormant = apvts.getRawParameterValue ("formant");
    pDrive   = apvts.getRawParameterValue ("drive");
    pOut     = apvts.getRawParameterValue ("out");
}

juce::AudioProcessorValueTreeState::ParameterLayout TalkerAudioProcessor::createLayout()
{
    using juce::ParameterID;
    using Attr = juce::AudioParameterFloatAttributes;
    juce::AudioProcessorValueTreeState::ParameterLayout l;

    l.add (std::make_unique<juce::AudioParameterChoice> (ParameterID { "mode", 1 }, "Mode",
                                                         juce::StringArray { "TalkBox", "NuVo", "Vocoder" }, 0));
    l.add (std::make_unique<juce::AudioParameterBool> (ParameterID { "synth", 1 }, "Internal Synth", true));
    l.add (std::make_unique<juce::AudioParameterFloat> (ParameterID { "cons", 1 }, "Consonants",
               juce::NormalisableRange<float> (0.f, 1.f, 0.01f), 0.6f));
    l.add (std::make_unique<juce::AudioParameterFloat> (ParameterID { "formant", 1 }, "Formant",
               juce::NormalisableRange<float> (-7.f, 7.f, 0.1f), 0.f, Attr().withLabel (" st")));
    l.add (std::make_unique<juce::AudioParameterFloat> (ParameterID { "drive", 1 }, "Drive",
               juce::NormalisableRange<float> (0.f, 1.f, 0.01f), 0.2f));
    l.add (std::make_unique<juce::AudioParameterFloat> (ParameterID { "out", 1 }, "Volume",
               juce::NormalisableRange<float> (-24.f, 12.f, 0.1f), 0.f, Attr().withLabel (" dB")));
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

    core.setParams ((int) pMode->load(), pCons->load(), pFormant->load(), pDrive->load());
    const bool useSynth = pSynth->load() > 0.5f;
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

        const float v = vL != nullptr ? 0.5f * (vL[s] + vR[s]) : 0.f;

        float c0 = 0.f, c1 = 0.f;
        if (useSynth)           saw.next (c0, c1);
        else if (cL != nullptr) { c0 = cL[s]; c1 = cR[s]; }
        cPeak = juce::jmax (cPeak, std::abs (c0), std::abs (c1));

        float y0 = 0.f, y1 = 0.f;
        core.process (v, c0, c1, y0, y1);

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
