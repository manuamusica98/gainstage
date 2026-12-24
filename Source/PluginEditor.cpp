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
    setSize (560, 500);
    setupKnob (inSlider, inLabel, "Eingangs-Trim", *this);
    setupKnob (targetSlider, targetLabel, "Ziel (RMS)", *this);
    setupKnob (outSlider, outLabel, "Ausgangs-Trim", *this);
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

    for (auto* b : { &reportButton, &resetButton })
    {
        b->setColour (juce::TextButton::buttonColourId, panel);
        b->setColour (juce::TextButton::textColourOffId, gold);
        addAndMakeVisible (*b);
    }
    reportButton.onClick = [this] { reportText = proc.createSessionReport(); };
    resetButton.onClick = [this] { proc.requestAnalysisReset(); proc.resetInHold = true; proc.resetOutHold = true; };

    nameEditor.setText (proc.getTrackName(), juce::dontSendNotification);
    nameEditor.setTextToShowWhenEmpty ("Spurname", juce::Colours::grey);
    nameEditor.onTextChange = [this] { proc.setTrackName (nameEditor.getText()); };
    addAndMakeVisible (nameEditor);
    for (int i = 0; i < (int) gs::trackTypes().size(); ++i) typeBox.addItem (juce::String::fromUTF8 (gs::trackTypes()[(size_t) i].c_str()), i + 1);
    addAndMakeVisible (typeBox);
    typeAtt = std::make_unique<CA> (proc.apvts, "trackType", typeBox);

    listBox.setMultiLine (true, false);
    listBox.setReadOnly (true);
    listBox.setCaretVisible (false);
    listBox.setFont (juce::Font (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), 12.0f, juce::Font::plain)));
    listBox.setColour (juce::TextEditor::backgroundColourId, panel);
    listBox.setColour (juce::TextEditor::textColourId, textCol);
    listBox.setColour (juce::TextEditor::outlineColourId, juce::Colour (0xff3a3a46));
    addAndMakeVisible (listBox);

    // Coach (nur im Master-Modus sichtbar)
    coachButton.setColour (juce::TextButton::buttonColourId, gold);
    coachButton.setColour (juce::TextButton::buttonOnColourId, gold.brighter (0.3f));
    coachButton.setColour (juce::TextButton::textColourOffId, juce::Colours::black);
    coachButton.setColour (juce::TextButton::textColourOnId, juce::Colours::black);
    coachButton.setClickingTogglesState (true);
    coach = std::make_unique<CoachPanel> (proc);
    addChildComponent (*coach);
    addAndMakeVisible (coachButton);
    coachButton.onClick = [this] { coach->setVisible (coachButton.getToggleState()); resized(); };

    scaleBox.addItem ("100 %", 1); scaleBox.addItem ("125 %", 2); scaleBox.addItem ("150 %", 3);
    const float sc = proc.getUiScale();
    scaleBox.setSelectedId (sc > 1.4f ? 3 : sc > 1.1f ? 2 : 1, juce::dontSendNotification);
    scaleBox.onChange = [this]
    {
        const float s = scaleBox.getSelectedId() == 3 ? 1.5f : scaleBox.getSelectedId() == 2 ? 1.25f : 1.0f;
        proc.setUiScale (s);
        setScaleFactor (s);
    };
    addAndMakeVisible (scaleBox);
    setScaleFactor (sc);

    inSlider.setTooltip ("Eingangs-Trim: Pegel vor der Bearbeitung / input trim");
    targetSlider.setTooltip ("Ziel-Pegel (RMS) fuer den Lernmodus / target level (RMS) for learn mode");
    outSlider.setTooltip ("Ausgangs-Trim / output trim");
    learnButton.setTooltip ("Misst den Eingang und setzt den Eingangs-Trim auf den Zielpegel / measures input and sets trim to target");
    resetButton.setTooltip ("Setzt Messung und Spitzenanzeige zurueck / resets measurement and peak hold");
    reportButton.setTooltip ("Session-Bericht in Zwischenablage und Dateien / session report to clipboard and files");
    bypassButton.setTooltip ("Umgehen (mit kurzem Crossfade) / bypass (with short crossfade)");
    nameEditor.setTooltip ("Spurname fuer den Bericht / track name for the report");
    typeBox.setTooltip ("Spurtyp: bestimmt die Richtwerte. 'Master' aktiviert den Coach / track type; 'Master' enables the coach");
    scaleBox.setTooltip ("Fenstergroesse / window scale");

    startTimerHz (30);
}

GainStageEditor::~GainStageEditor() { stopTimer(); }

void GainStageEditor::resized()
{
    auto r = getLocalBounds().reduced (12);
    r.removeFromTop (30);
    auto row = r.removeFromTop (28);
    nameEditor.setBounds (row.removeFromLeft (220));
    row.removeFromLeft (8);
    typeBox.setBounds (row.removeFromLeft (170));
    row.removeFromLeft (8);
    scaleBox.setBounds (row.removeFromRight (80));
    row.removeFromRight (6);
    coachButton.setBounds (row.removeFromRight (80));
    r.removeFromTop (8);
    if (coach) coach->setBounds (r);
    listBox.setBounds (r.removeFromBottom (110));
    r.removeFromBottom (6);
    statusArea = r.removeFromBottom (40);
    auto buttons = r.removeFromBottom (32);
    r.removeFromBottom (4);
    learnButton.setBounds (buttons.removeFromLeft (90));
    buttons.removeFromLeft (6);
    resetButton.setBounds (buttons.removeFromLeft (110));
    buttons.removeFromLeft (6);
    reportButton.setBounds (buttons.removeFromLeft (140));
    bypassButton.setBounds (buttons.removeFromRight (90));
    auto meters = r.removeFromRight (100);
    inMeterArea = meters.removeFromLeft (46);
    outMeterArea = meters.removeFromRight (46);
    const int w = r.getWidth() / 3;
    juce::Slider* sl[3] = { &inSlider, &targetSlider, &outSlider };
    juce::Label* lb[3] = { &inLabel, &targetLabel, &outLabel };
    for (int i = 0; i < 3; ++i)
    {
        auto col = r.removeFromLeft (w);
        lb[i]->setBounds (col.removeFromTop (20));
        sl[i]->setBounds (col.reduced (4, 4));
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
    g.setFont (juce::Font (juce::FontOptions (22.0f, juce::Font::bold)));
    g.drawText ("GainStage by MANUA", 16, 8, 380, 28, juce::Justification::centredLeft);
    g.setColour (gold.withAlpha (0.5f));
    g.drawHorizontalLine (38, 12.0f, (float) getWidth() - 12.0f);

    drawMeter (g, inMeterArea, "IN", proc.inRmsDb, proc.inPeakDb, proc.inMaxPeakDb);
    drawMeter (g, outMeterArea, "OUT", proc.outRmsDb, proc.outPeakDb, proc.outMaxPeakDb);

    g.setColour (textCol);
    g.setFont (juce::Font (juce::FontOptions (14.0f)));
    g.drawFittedText (statusText + "\n" + reportText, statusArea, juce::Justification::topLeft, 3);
}

void GainStageEditor::mouseDown (const juce::MouseEvent& e)
{
    // Klick auf Pegelbalken oder Clip-Anzeige setzt Spitzen-/Clip-Anzeige zurueck
    if (inMeterArea.contains (e.getPosition())) proc.resetInHold = true;
    if (outMeterArea.contains (e.getPosition())) proc.resetOutHold = true;
}

void GainStageEditor::timerCallback()
{
    const bool master = proc.isMasterMode();
    if (coachButton.isVisible() != master)
    {
        coachButton.setVisible (master);
        if (! master) { coachButton.setToggleState (false, juce::dontSendNotification); coach->setVisible (false); }
    }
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
    if (++listTick >= 15) { listTick = 0; updateInstanceList(); } // 2 Hz
    repaint();
}

void GainStageEditor::updateInstanceList()
{
    const auto inst = proc.getSessionInstances();
    int others = 0;
    juce::String s;
    for (auto& i : inst)
    {
        if (i.id != proc.getInstanceId()) ++others;
        s << juce::String (i.name.empty() ? "(ohne Name)" : i.name).paddedRight (' ', 18).substring (0, 18) << " "
          << juce::String (i.type).paddedRight (' ', 18).substring (0, 18) << " "
          << (i.snap.valid ? juce::String (i.snap.lufsI, 1) + " LUFS" : juce::String ("keine Messung"))
          << (i.active ? "" : "  [inaktiv]") << (i.id == proc.getInstanceId() ? "  <- diese" : "") << "\n";
    }
    juce::String head = "Gefundene Instanzen im Prozess: " + juce::String ((int) inst.size()) + "\n";
    if (proc.isMasterMode() && others == 0)
        head += "Nur Master gefunden: Bericht enthaelt nur die Summe. Fuer Spuren-Analyse GainStage auf jede Spur oder Gruppe als ersten Insert setzen.\n";
    else if (proc.isMasterMode())
        head += "Master-Sammler aktiv. (Instanzen in anderen Prozessen sind nicht erreichbar.)\n";
    const auto text = head + s;
    if (listBox.getText() != text) listBox.setText (text, false);
}
