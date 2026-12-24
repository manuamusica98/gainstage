#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "GainStageDSP.h"
#include "Analysis.h"
#include "Registry.h"
#include "Report.h"
#include "Advisor.h"
#include <chrono>

class GainStageProcessor : public juce::AudioProcessor, private juce::AsyncUpdater, private juce::Timer
{
public:
    GainStageProcessor();
    ~GainStageProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "GainStage"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    void updateTrackProperties (const TrackProperties& p) override;

    // Spurname (im State gespeichert) und Typ
    juce::String getTrackName() const;
    void setTrackName (const juce::String&);
    juce::String getTrackTypeName() const;
    bool isMasterMode() const;

    // Session-Bericht (Message-Thread): Zwischenablage + Dateien; liefert Meldung fuer die GUI
    juce::String createSessionReport();
    // Liste fuer die Master-Ansicht
    std::vector<gs::InstanceInfo> getSessionInstances() const { return gs::Registry::get().all(); }
    int getInstanceId() const { return instanceId; }
    void requestAnalysisReset() { analysisReset = true; }

    // Mix-Coach
    gs::Genre getGenre() const;
    bool isEnglish() const { return apvts.state.getProperty ("lang", "de").toString() == "en"; }
    void setEnglish (bool en) { apvts.state.setProperty ("lang", en ? "en" : "de", nullptr); }
    float getUiScale() const { return (float) (double) apvts.state.getProperty ("uiScale", 1.0); }
    void setUiScale (float s) { apvts.state.setProperty ("uiScale", (double) s, nullptr); }
    bool getOwnSnapshot (gs::Snapshot& s) const { return gs::Registry::get().snapshotOf (instanceId, s); }

    // Fair A/B: Vorher/Nachher umschalten, Lautheit wird ausgeglichen (Message-Thread)
    struct ABEntry { int id; gs::ParamState before, after; };
    void beginAB (std::vector<ABEntry> e);
    void clearAB();
    bool abActive() const { return ! abEntries.empty(); }
    void toggleAB();
    bool abShowingAfter() const { return abAfter; }
    juce::String abStatus (bool english) const;
    std::atomic<float> abCompDb { 0.0f };

    juce::AudioProcessorValueTreeState apvts;

    // Messwerte fuer die GUI
    std::atomic<float> inRmsDb { gs::kFloorDb }, inPeakDb { gs::kFloorDb }, inMaxPeakDb { gs::kFloorDb };
    std::atomic<float> outRmsDb { gs::kFloorDb }, outPeakDb { gs::kFloorDb }, outMaxPeakDb { gs::kFloorDb };
    std::atomic<bool> resetInHold { false }, resetOutHold { false };

    // Lernmodus
    void toggleLearn() { learnCommand.store (learning.load() ? 2 : 1); }
    std::atomic<bool> learning { false };
    std::atomic<float> learnElapsed { 0.0f };
    std::atomic<int> learnState { 0 };   // 0 = noch nichts, 1 = Ergebnis, 2 = kein Signal / zu leise
    std::atomic<float> learnMeasuredDb { gs::kFloorDb };
    std::atomic<float> learnTrimDb { 0.0f };

private:
    void handleAsyncUpdate() override;
    void timerCallback() override;

    juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

    std::atomic<float>* inputTrimParam = nullptr;
    std::atomic<float>* targetParam = nullptr;
    std::atomic<float>* outputTrimParam = nullptr;
    std::atomic<float>* bypassParam = nullptr;
    gs::Analyzer analyzer;
    int instanceId = 0;
    std::atomic<bool> analysisReset { false };
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> wetMix;
    juce::String hostTrackName;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> abGain;
    std::vector<ABEntry> abEntries;
    bool abAfter = true;
    double abLufs[2] = { 1.0e9, 1.0e9 }; // [0] vorher, [1] nachher (ohne Ausgleich gemessen); 1e9 = unbekannt
    std::chrono::steady_clock::time_point abSince;

    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> inGain, outGain;
    gs::LevelMeter inMeter, outMeter;
    gs::Learner learner;
    std::atomic<int> learnCommand { 0 };
    float pendingTrim = 0.0f;
    std::atomic<float> pendingTrimShared { 0.0f };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GainStageProcessor)
};
