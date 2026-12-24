#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include "PluginProcessor.h"

// Mix-Coach: Analyse ueber die ganze Session, Empfehlungen mit Haken, Anwenden / Rueckgaengig / Fair A/B.
class CoachPanel : public juce::Component, private juce::Timer
{
public:
    explicit CoachPanel (GainStageProcessor&);
    ~CoachPanel() override;
    void paint (juce::Graphics&) override;
    void resized() override;
    void refreshTexts();

private:
    struct RowData { int prio = 1; bool hasCheck = false; int planIndex = -1; juce::String title, body, change; };
    class RowComp;
    class RowsContent;

    void timerCallback() override;
    void startAnalysis();
    void finishAnalysis();
    void showPaste();
    void rebuildRows();
    void applySelected();
    void doUndo();
    void ignoreAll();
    juce::String T (const char* de, const char* en) const { return proc.isEnglish() ? juce::String (en) : juce::String::fromUTF8 (de); }

    enum class State { Idle, Analyzing, Ready } state = State::Idle;
    GainStageProcessor& proc;
    juce::ComboBox genreBox;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> genreAtt;
    juce::TextButton langButton { "DE | EN" }, startButton, finishButton, applyButton, undoButton, ignoreButton, abButton, copyButton, pasteButton;
    double progress = 0.0;
    juce::ProgressBar progressBar { progress };
    juce::Label statusLabel, abLabel;
    juce::Viewport viewport;
    std::unique_ptr<RowsContent> content;

    std::vector<gs::Recommendation> recs;
    gs::Plan plan;
    std::vector<RowData> rows;
    juce::StringArray notes;
    juce::String message;
    juce::Rectangle<int> footArea;
    static constexpr double kTargetSeconds = 20.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CoachPanel)
};
