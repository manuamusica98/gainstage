#include "PluginProcessor.h"
#include "PluginEditor.h"

juce::AudioProcessorValueTreeState::ParameterLayout GainStageProcessor::createLayout()
{
    using namespace juce;
    std::vector<std::unique_ptr<RangedAudioParameter>> p;
    auto dbText = [] (float v, int) { return String (v, 1) + " dB"; };
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "inputTrim", 1 }, "Input Trim",
                 NormalisableRange<float> (-24.0f, 24.0f, 0.1f), 0.0f,
                 AudioParameterFloatAttributes().withStringFromValueFunction (dbText)));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "target", 1 }, "Target",
                 NormalisableRange<float> (-30.0f, -6.0f, 0.1f), -18.0f,
                 AudioParameterFloatAttributes().withStringFromValueFunction (dbText)));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "outputTrim", 1 }, "Output Trim",
                 NormalisableRange<float> (-24.0f, 24.0f, 0.1f), 0.0f,
                 AudioParameterFloatAttributes().withStringFromValueFunction (dbText)));
    p.push_back (std::make_unique<AudioParameterBool> (ParameterID { "bypass", 1 }, "Bypass", false));
    return { p.begin(), p.end() };
}

GainStageProcessor::GainStageProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMS", createLayout())
{
    inputTrimParam = apvts.getRawParameterValue ("inputTrim");
    targetParam = apvts.getRawParameterValue ("target");
    outputTrimParam = apvts.getRawParameterValue ("outputTrim");
    bypassParam = apvts.getRawParameterValue ("bypass");
}

GainStageProcessor::~GainStageProcessor() { cancelPendingUpdate(); }

bool GainStageProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    const auto o = l.getMainOutputChannelSet();
    return (o == juce::AudioChannelSet::stereo() || o == juce::AudioChannelSet::mono())
           && o == l.getMainInputChannelSet();
}

void GainStageProcessor::prepareToPlay (double sr, int)
{
    inGain.reset (sr, 0.03);
    outGain.reset (sr, 0.03);
    inGain.setCurrentAndTargetValue (gs::fromDb (inputTrimParam->load()));
    outGain.setCurrentAndTargetValue (gs::fromDb (outputTrimParam->load()));
    inMeter.prepare (sr);
    outMeter.prepare (sr);
    learner.prepare (sr);
    learning = false;
    learnCommand = 0;
}

void GainStageProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    const int nch = buffer.getNumChannels();
    if (n == 0 || nch == 0) return;

    if (resetInHold.exchange (false)) inMeter.resetHold();
    if (resetOutHold.exchange (false)) outMeter.resetHold();

    // Eingang messen (vor dem Trim)
    inMeter.process (buffer.getArrayOfReadPointers(), nch, n);

    // Lernmodus
    const int cmd = learnCommand.exchange (0);
    if (cmd == 1) { learner.start(); learning = true; learnState = 0; }
    else if (cmd == 2) learner.stop();
    if (learner.isActive()) learner.process (buffer.getArrayOfReadPointers(), nch, n);
    if (learning.load()) learnElapsed = learner.elapsedSeconds();
    if (learner.isDone())
    {
        learning = false;
        if (learner.hasResult())
        {
            const float m = learner.measuredDb();
            const float t = gs::computeTrimDb (m, targetParam->load());
            learnMeasuredDb = m;
            learnTrimDb = t;
            pendingTrimShared = t;
            learnState = 1;
            triggerAsyncUpdate();
        }
        else
            learnState = 2;
        learner.clearDone();
    }

    if (bypassParam->load() > 0.5f)
    {
        // sauber ueberbruecken: Signal unveraendert, Gains laufen nach
        inGain.setCurrentAndTargetValue (gs::fromDb (inputTrimParam->load()));
        outGain.setCurrentAndTargetValue (gs::fromDb (outputTrimParam->load()));
    }
    else
    {
        inGain.setTargetValue (gs::fromDb (inputTrimParam->load()));
        outGain.setTargetValue (gs::fromDb (outputTrimParam->load()));
        for (int i = 0; i < n; ++i)
        {
            const float g = inGain.getNextValue() * outGain.getNextValue();
            for (int c = 0; c < nch; ++c)
                buffer.getWritePointer (c)[i] *= g;
        }
    }

    outMeter.process (buffer.getArrayOfReadPointers(), nch, n);

    inRmsDb = inMeter.rmsDb();   inPeakDb = inMeter.peakDb();   inMaxPeakDb = inMeter.maxPeakDb();
    outRmsDb = outMeter.rmsDb(); outPeakDb = outMeter.peakDb(); outMaxPeakDb = outMeter.maxPeakDb();
}

void GainStageProcessor::handleAsyncUpdate()
{
    if (auto* prm = apvts.getParameter ("inputTrim"))
        prm->setValueNotifyingHost (prm->convertTo0to1 (pendingTrimShared.load()));
}

juce::AudioProcessorEditor* GainStageProcessor::createEditor() { return new GainStageEditor (*this); }

void GainStageProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    if (auto xml = apvts.copyState().createXml()) copyXmlToBinary (*xml, dest);
}

void GainStageProcessor::setStateInformation (const void* data, int size)
{
    if (auto xml = getXmlFromBinary (data, size))
        if (xml->hasTagName (apvts.state.getType()))
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new GainStageProcessor(); }
