#include "PluginProcessor.h"
#include "PluginEditor.h"

juce::AudioProcessorValueTreeState::ParameterLayout GainStageProcessor::createLayout()
{
    using namespace juce;
    std::vector<std::unique_ptr<RangedAudioParameter>> p;
    auto dbText = [] (float v, int) { return String (v, 1) + " dB"; };
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "inputTrim", 1 }, "Eingangs-Trim",
                 NormalisableRange<float> (-24.0f, 24.0f, 0.1f), 0.0f,
                 AudioParameterFloatAttributes().withStringFromValueFunction (dbText)));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "target", 1 }, "Ziel-Pegel RMS",
                 NormalisableRange<float> (-30.0f, -6.0f, 0.1f), -18.0f,
                 AudioParameterFloatAttributes().withStringFromValueFunction (dbText)));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "outputTrim", 1 }, "Ausgangs-Trim",
                 NormalisableRange<float> (-24.0f, 24.0f, 0.1f), 0.0f,
                 AudioParameterFloatAttributes().withStringFromValueFunction (dbText)));
    p.push_back (std::make_unique<AudioParameterBool> (ParameterID { "bypass", 1 }, "Bypass (Umgehen)", false));
    StringArray types;
    for (auto& t : gs::trackTypes()) types.add (t);
    p.push_back (std::make_unique<AudioParameterChoice> (ParameterID { "trackType", 1 }, "Spurtyp", types, 0));
    StringArray genres;
    for (int g = 0; g < gs::kNumGenres; ++g) genres.add (gs::profile ((gs::Genre) g).name);
    p.push_back (std::make_unique<AudioParameterChoice> (ParameterID { "genre", 1 }, "Genre-Profil", genres, 0));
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
    instanceId = gs::Registry::get().add();
    {
        gs::Controls ctl;
        ctl.get = [this] { return gs::ParamState { inputTrimParam->load(), outputTrimParam->load() }; };
        ctl.set = [this] (std::optional<float> trim, std::optional<float> out)
        {
            // nur im Message-Thread; Host bekommt saubere Automations-Gesten
            auto setP = [this] (const char* id, float db)
            {
                if (auto* prm = apvts.getParameter (id))
                {
                    prm->beginChangeGesture();
                    prm->setValueNotifyingHost (prm->convertTo0to1 (juce::jlimit (-24.0f, 24.0f, db)));
                    prm->endChangeGesture();
                }
            };
            if (trim) setP ("inputTrim", *trim);
            if (out) setP ("outputTrim", *out);
        };
        ctl.resetAnalysis = [this] { analysisReset = true; };
        gs::Registry::get().setControls (instanceId, ctl);
    }
    timerCallback();
    startTimer (500);
}

GainStageProcessor::~GainStageProcessor()
{
    stopTimer();
    cancelPendingUpdate();
    gs::Registry::get().remove (instanceId);
}

gs::Genre GainStageProcessor::getGenre() const
{
    return (gs::Genre) juce::jlimit (0, gs::kNumGenres - 1, (int) apvts.getRawParameterValue ("genre")->load());
}

void GainStageProcessor::beginAB (std::vector<ABEntry> e)
{
    abEntries = std::move (e);
    abAfter = true;
    abLufs[0] = abLufs[1] = 1.0e9;
    abCompDb = 0.0f;
    abSince = std::chrono::steady_clock::now();
}
void GainStageProcessor::clearAB() { abEntries.clear(); abCompDb = 0.0f; abAfter = true; }

void GainStageProcessor::toggleAB()
{
    if (abEntries.empty()) return;
    const auto now = std::chrono::steady_clock::now();
    const double secs = std::chrono::duration<double> (now - abSince).count();
    gs::Snapshot s;
    if (secs >= 4.0 && getOwnSnapshot (s) && s.lufsShortNow > gs::kFloorDb + 1.f)
        abLufs[abAfter ? 1 : 0] = (double) s.lufsShortNow - (abAfter ? (double) abCompDb.load() : 0.0);
    abAfter = ! abAfter;
    for (auto& e : abEntries)
    {
        const auto& st = abAfter ? e.after : e.before;
        gs::Registry::get().setParams (e.id, st.trimDb, st.outDb);
    }
    const bool both = abLufs[0] < 1.0e8 && abLufs[1] < 1.0e8;
    abCompDb = (abAfter && both) ? (float) juce::jlimit (-24.0, 24.0, abLufs[0] - abLufs[1]) : 0.0f;
    abSince = now;
}

juce::String GainStageProcessor::abStatus (bool en) const
{
    if (abEntries.empty()) return {};
    const bool both = abLufs[0] < 1.0e8 && abLufs[1] < 1.0e8;
    juce::String st = abAfter ? (en ? "AFTER" : "NACHHER") : (en ? "BEFORE" : "VORHER");
    if (both)
        return st + (en ? " | loudness matched: compensation " : " | Lautheit angeglichen: Ausgleich ") + juce::String (abCompDb.load(), 1) + " dB";
    return st + (en ? " | play at least 4 s in each state to match loudness" : " | spiele je Zustand mind. 4 s fuer den Lautheitsausgleich");
}

juce::String GainStageProcessor::getTrackName() const
{
    auto n = apvts.state.getProperty ("trackName", "").toString();
    return n.isNotEmpty() ? n : hostTrackName;
}
void GainStageProcessor::setTrackName (const juce::String& n) { apvts.state.setProperty ("trackName", n, nullptr); }
juce::String GainStageProcessor::getTrackTypeName() const
{
    const int idx = juce::jlimit (0, (int) gs::trackTypes().size() - 1, (int) apvts.getRawParameterValue ("trackType")->load());
    return gs::trackTypes()[(size_t) idx];
}
bool GainStageProcessor::isMasterMode() const { return getTrackTypeName() == "Master"; }
void GainStageProcessor::updateTrackProperties (const TrackProperties& p)
{
    if (p.name.has_value()) hostTrackName = *p.name;
}
void GainStageProcessor::timerCallback()
{
    gs::Registry::get().setMeta (instanceId, getTrackName().toStdString(), getTrackTypeName().toStdString());
}

juce::String GainStageProcessor::createSessionReport()
{
    auto inst = gs::Registry::get().all();
    const auto date = juce::Time::getCurrentTime().formatted ("%Y-%m-%d %H:%M").toStdString();
    const auto txt = gs::reportText (inst, date);
    juce::SystemClipboard::copyTextToClipboard (juce::String::fromUTF8 (txt.c_str()));

    auto dir = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("GainStage Reports");
    juce::String where;
    if (dir.createDirectory().wasOk())
    {
        const auto stamp = juce::Time::getCurrentTime().formatted ("%Y%m%d-%H%M%S");
        const bool a = dir.getChildFile ("GainStage-Bericht-" + stamp + ".json").replaceWithText (juce::String::fromUTF8 (gs::reportJson (inst, date).c_str()));
        const bool b = dir.getChildFile ("GainStage-Bericht-" + stamp + ".md").replaceWithText (juce::String::fromUTF8 (gs::reportMarkdown (inst, date).c_str()));
        where = (a && b) ? "Dateien: " + dir.getFullPathName() : "Dateien konnten nicht geschrieben werden";
    }
    else
        where = "Ordner konnte nicht angelegt werden";
    return juce::String ((int) inst.size()) + " Instanz(en) im Bericht, in die Zwischenablage kopiert. " + where;
}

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
    abGain.reset (sr, 0.05);
    abGain.setCurrentAndTargetValue (gs::fromDb (abCompDb.load()));
    wetMix.reset (sr, 0.02);
    wetMix.setCurrentAndTargetValue (bypassParam->load() > 0.5f ? 0.0f : 1.0f);
    analyzer.prepare (sr);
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

    // Gains laufen immer mit; Bypass ueber kurzen Crossfade (20 ms) zwischen trocken und bearbeitet
    inGain.setTargetValue (gs::fromDb (inputTrimParam->load()));
    outGain.setTargetValue (gs::fromDb (outputTrimParam->load()));
    abGain.setTargetValue (gs::fromDb (abCompDb.load()));
    wetMix.setTargetValue (bypassParam->load() > 0.5f ? 0.0f : 1.0f);
    float* wp[2] = { buffer.getWritePointer (0), nch > 1 ? buffer.getWritePointer (1) : nullptr };
    for (int i = 0; i < n; ++i)
    {
        const float g = inGain.getNextValue() * outGain.getNextValue() * abGain.getNextValue();
        const float m = wetMix.getNextValue();
        const float k = 1.0f + m * (g - 1.0f); // = dry + m * (wet - dry)
        wp[0][i] *= k;
        if (wp[1] != nullptr) wp[1][i] *= k;
    }

    outMeter.process (buffer.getArrayOfReadPointers(), nch, n);

    inRmsDb = inMeter.rmsDb();   inPeakDb = inMeter.peakDb();   inMaxPeakDb = inMeter.maxPeakDb();
    // Session-Analyse auf dem Ausgangssignal (nach Trim)
    if (analysisReset.exchange (false)) analyzer.reset();
    if (analyzer.process (buffer.getArrayOfReadPointers(), nch, n))
        gs::Registry::get().update (instanceId, analyzer.snapshot());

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
