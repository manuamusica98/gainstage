#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "GainStageDSP.h"

class GainStageProcessor : public juce::AudioProcessor, private juce::AsyncUpdater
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

    juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

    std::atomic<float>* inputTrimParam = nullptr;
    std::atomic<float>* targetParam = nullptr;
    std::atomic<float>* outputTrimParam = nullptr;
    std::atomic<float>* bypassParam = nullptr;

    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> inGain, outGain;
    gs::LevelMeter inMeter, outMeter;
    gs::Learner learner;
    std::atomic<int> learnCommand { 0 };
    float pendingTrim = 0.0f;
    std::atomic<float> pendingTrimShared { 0.0f };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GainStageProcessor)
};
