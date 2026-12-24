#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include "PluginProcessor.h"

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
    void drawMeter (juce::Graphics&, juce::Rectangle<int>, const juce::String& label,
                    float rms, float peak, float maxPeak);

    GainStageProcessor& proc;
    juce::Slider inSlider, targetSlider, outSlider;
    juce::Label inLabel, targetLabel, outLabel;
    juce::TextButton learnButton { "Lernen" };
    juce::ToggleButton bypassButton { "Bypass" };
    using SA = juce::AudioProcessorValueTreeState::SliderAttachment;
    using BA = juce::AudioProcessorValueTreeState::ButtonAttachment;
    std::unique_ptr<SA> inAtt, targetAtt, outAtt;
    std::unique_ptr<BA> bypassAtt;
    juce::Rectangle<int> inMeterArea, outMeterArea;
    juce::String statusText;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GainStageEditor)
};
