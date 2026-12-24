#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include "PluginProcessor.h"
#include "CoachPanel.h"

class GainStageEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit GainStageEditor (GainStageProcessor&);
    ~GainStageEditor() override;
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;

private:
    void timerCallback() override;
    void updateInstanceList();
    void drawMeter (juce::Graphics&, juce::Rectangle<int>, const juce::String& label,
                    float rms, float peak, float maxPeak);

    GainStageProcessor& proc;
    juce::Slider inSlider, targetSlider, outSlider;
    juce::Label inLabel, targetLabel, outLabel;
    juce::TextButton learnButton { "Lernen" }, reportButton { "Session-Bericht" }, resetButton { "Messung neu" };
    juce::ToggleButton bypassButton { "Bypass" };
    juce::TextEditor nameEditor, listBox;
    juce::ComboBox typeBox, scaleBox;
    juce::TextButton coachButton { "Coach" };
    std::unique_ptr<CoachPanel> coach;
    juce::TooltipWindow tooltipWindow { this, 600 };
    using SA = juce::AudioProcessorValueTreeState::SliderAttachment;
    using BA = juce::AudioProcessorValueTreeState::ButtonAttachment;
    using CA = juce::AudioProcessorValueTreeState::ComboBoxAttachment;
    std::unique_ptr<SA> inAtt, targetAtt, outAtt;
    std::unique_ptr<BA> bypassAtt;
    std::unique_ptr<CA> typeAtt;
    juce::Rectangle<int> inMeterArea, outMeterArea, statusArea;
    juce::String statusText, reportText, listHeader;
    int listTick = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GainStageEditor)
};
