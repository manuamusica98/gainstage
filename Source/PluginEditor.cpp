#include "PluginEditor.h"

namespace
{
const juce::Colour bg (0xff15151a), panel (0xff1f1f27), gold (0xffd4af37), textCol (0xffe8e8ec);

void setupKnob (juce::Slider& s, juce::Label& l, const juce::String& name, GainStageEditor& ed)
{
    s.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    s.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 80, 20);
    s.setTextValueSuffix (" dB");
    s.setNumDecimalPlacesToDisplay (1);
    s.setColour (juce::Slider::rotarySliderFillColourId, gold);
    s.setColour (juce::Slider::rotarySliderOutlineColourId, juce::Colour (0xff3a3a46));
    s.setColour (juce::Slider::thumbColourId, gold);
    s.setColour (juce::Slider::textBoxTextColourId, textCol);
    s.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    l.setText (name, juce::dontSendNotification);
    l.setJustificationType (juce::Justification::centred);
    l.setColour (juce::Label::textColourId, textCol);
    ed.addAndMakeVisible (s);
    ed.addAndMakeVisible (l);
}
float dbToFrac (float db) { return juce::jlimit (0.0f, 1.0f, (db + 60.0f) / 60.0f); }
}

GainStageEditor::GainStageEditor (GainStageProcessor& p) : AudioProcessorEditor (&p), proc (p)
{
    setSize (520, 320);
    setupKnob (inSlider, inLabel, "Input Trim", *this);
    setupKnob (targetSlider, targetLabel, "Target (RMS)", *this);
    setupKnob (outSlider, outLabel, "Output Trim", *this);
    inAtt = std::make_unique<SA> (proc.apvts, "inputTrim", inSlider);
    targetAtt = std::make_unique<SA> (proc.apvts, "target", targetSlider);
    outAtt = std::make_unique<SA> (proc.apvts, "outputTrim", outSlider);

    learnButton.setColour (juce::TextButton::buttonColourId, panel);
    learnButton.setColour (juce::TextButton::buttonOnColourId, gold);
    learnButton.setColour (juce::TextButton::textColourOffId, gold);
    learnButton.setColour (juce::TextButton::textColourOnId, juce::Colours::black);
    learnButton.onClick = [this] { proc.toggleLearn(); };
    addAndMakeVisible (learnButton);

    bypassButton.setColour (juce::ToggleButton::textColourId, textCol);
    bypassButton.setColour (juce::ToggleButton::tickColourId, gold);
    addAndMakeVisible (bypassButton);
    bypassAtt = std::make_unique<BA> (proc.apvts, "bypass", bypassButton);

    startTimerHz (30);
}

GainStageEditor::~GainStageEditor() { stopTimer(); }

void GainStageEditor::resized()
{
    auto r = getLocalBounds().reduced (12);
    r.removeFromTop (34);
    auto bottom = r.removeFromBottom (36);
    learnButton.setBounds (bottom.removeFromLeft (100));
    bottom.removeFromLeft (10);
    bypassButton.setBounds (bottom.removeFromRight (90));
    auto meters = r.removeFromRight (90);
    inMeterArea = meters.removeFromLeft (42);
    outMeterArea = meters.removeFromRight (42);
    r.removeFromRight (8);
    const int w = r.getWidth() / 3;
    for (auto* pair : { std::pair<juce::Slider*, juce::Label*> { &inSlider, &inLabel },
                        { &targetSlider, &targetLabel }, { &outSlider, &outLabel } })
    {
        auto col = r.removeFromLeft (w);
        pair.second->setBounds (col.removeFromTop (20));
        pair.first->setBounds (col.reduced (4, 8));
    }
}

void GainStageEditor::drawMeter (juce::Graphics& g, juce::Rectangle<int> area, const juce::String& label,
                                 float rms, float peak, float maxPeak)
{
    auto labelArea = area.removeFromTop (16);
    g.setColour (textCol);
    g.setFont (12.0f);
    g.drawText (label, labelArea, juce::Justification::centred);
    auto clip = area.removeFromBottom (14).reduced (4, 2);
    g.setColour (maxPeak > -0.1f ? juce::Colours::red : juce::Colour (0xff3a2a2a));
    g.fillRect (clip);
    area.removeFromBottom (3);
    auto bar = area.reduced (8, 0);
    g.setColour (panel);
    g.fillRect (bar);
    const float h = (float) bar.getHeight();
    const float rmsH = dbToFrac (rms) * h;
    g.setColour (gold);
    g.fillRect ((float) bar.getX(), (float) bar.getBottom() - rmsH, (float) bar.getWidth(), rmsH);
    const float py = (float) bar.getBottom() - dbToFrac (peak) * h;
    g.setColour (juce::Colours::white);
    g.fillRect ((float) bar.getX(), py - 1.0f, (float) bar.getWidth(), 2.0f);
    // -18 dB Markierung
    const float my = (float) bar.getBottom() - dbToFrac (-18.0f) * h;
    g.setColour (juce::Colours::white.withAlpha (0.25f));
    g.drawHorizontalLine ((int) my, (float) bar.getX(), (float) bar.getRight());
}

void GainStageEditor::paint (juce::Graphics& g)
{
    g.fillAll (bg);
    g.setColour (gold);
    g.setFont (juce::FontOptions (22.0f, juce::Font::bold));
    g.drawText ("GainStage by MANUA", 16, 8, 380, 28, juce::Justification::centredLeft);
    g.setColour (gold.withAlpha (0.5f));
    g.drawHorizontalLine (38, 12.0f, (float) getWidth() - 12.0f);

    drawMeter (g, inMeterArea, "IN", proc.inRmsDb, proc.inPeakDb, proc.inMaxPeakDb);
    drawMeter (g, outMeterArea, "OUT", proc.outRmsDb, proc.outPeakDb, proc.outMaxPeakDb);

    g.setColour (textCol);
    g.setFont (juce::FontOptions (14.0f));
    g.drawText (statusText, 124, getHeight() - 48, getWidth() - 124 - 110, 36, juce::Justification::centredLeft);
}

void GainStageEditor::mouseDown (const juce::MouseEvent& e)
{
    // Klick auf Pegelbalken oder Clip-Anzeige setzt Spitzen-/Clip-Anzeige zurueck
    if (inMeterArea.contains (e.getPosition())) proc.resetInHold = true;
    if (outMeterArea.contains (e.getPosition())) proc.resetOutHold = true;
}

void GainStageEditor::timerCallback()
{
    const bool learning = proc.learning.load();
    learnButton.setToggleState (learning, juce::dontSendNotification);
    learnButton.setButtonText (learning ? "Stopp" : "Lernen");
    const int st = proc.learnState.load();
    if (learning)
        statusText = "Lerne... " + juce::String (proc.learnElapsed.load(), 1) + " s (max. 20 s)";
    else if (st == 1)
        statusText = "Gemessen: " + juce::String (proc.learnMeasuredDb.load(), 1) + " dBFS RMS -> Trim "
                     + (proc.learnTrimDb.load() >= 0 ? "+" : "") + juce::String (proc.learnTrimDb.load(), 1) + " dB";
    else if (st == 2)
        statusText = "Kein Ergebnis: zu leise / kein Signal";
    else
        statusText = "Spur abspielen, 'Lernen' druecken";
    repaint();
}
