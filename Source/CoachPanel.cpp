#include "CoachPanel.h"

namespace
{
const juce::Colour bgCol (0xff15151a), panelCol (0xff1f1f27), goldCol (0xffd4af37), textCol (0xffe8e8ec), dimCol (0xff9a9aa6);
juce::Colour prioColour (int p) { return p >= 3 ? juce::Colour (0xffe04b4b) : p == 2 ? goldCol : juce::Colour (0xff6c8cc4); }
juce::String sg (float v) { return (v >= 0 ? "+" : "") + juce::String (v, 1); }
}

class CoachPanel::RowComp : public juce::Component
{
public:
    RowComp (const RowData& d, bool checked, std::function<void (bool)> onToggle) : data (d)
    {
        if (d.hasCheck)
        {
            check.setToggleState (checked, juce::dontSendNotification);
            check.setColour (juce::ToggleButton::tickColourId, goldCol);
            check.onClick = [this, onToggle] { onToggle (check.getToggleState()); };
            addAndMakeVisible (check);
        }
    }
    void resized() override { check.setBounds (4, 4, 22, 22); }
    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().reduced (2, 2);
        g.setColour (panelCol);
        g.fillRoundedRectangle (r.toFloat(), 4.0f);
        g.setColour (prioColour (data.prio));
        g.fillRect (r.getX(), r.getY() + 2, 3, r.getHeight() - 4);
        auto t = r.reduced (30, 3);
        auto top = t.removeFromTop (16);
        g.setColour (textCol);
        g.setFont (juce::Font (juce::FontOptions (13.0f, juce::Font::bold)));
        if (data.change.isNotEmpty())
        {
            g.setColour (goldCol);
            g.drawText (data.change, top.removeFromRight (190), juce::Justification::centredRight);
            g.setColour (textCol);
        }
        g.drawText (data.title, top, juce::Justification::centredLeft);
        g.setColour (dimCol);
        g.setFont (juce::Font (juce::FontOptions (12.0f)));
        g.drawFittedText (data.body, t, juce::Justification::topLeft, 2);
    }
    juce::ToggleButton check;
    RowData data;
};

class CoachPanel::RowsContent : public juce::Component
{
public:
    static constexpr int kRowH = 54;
    void resized() override
    {
        for (size_t i = 0; i < comps.size(); ++i) comps[i]->setBounds (0, (int) i * kRowH, getWidth(), kRowH);
    }
    std::vector<std::unique_ptr<RowComp>> comps;
};

CoachPanel::CoachPanel (GainStageProcessor& p) : proc (p)
{
    for (int g = 0; g < gs::kNumGenres; ++g) genreBox.addItem (gs::profile ((gs::Genre) g).name, g + 1);
    addAndMakeVisible (genreBox);
    genreAtt = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (proc.apvts, "genre", genreBox);

    for (auto* b : { &langButton, &startButton, &finishButton, &applyButton, &undoButton, &ignoreButton, &abButton, &copyButton, &pasteButton })
    {
        b->setColour (juce::TextButton::buttonColourId, panelCol);
        b->setColour (juce::TextButton::textColourOffId, goldCol);
        addAndMakeVisible (*b);
    }
    startButton.setColour (juce::TextButton::buttonColourId, goldCol);
    startButton.setColour (juce::TextButton::textColourOffId, juce::Colours::black);
    applyButton.setColour (juce::TextButton::buttonColourId, goldCol.darker (0.3f));
    applyButton.setColour (juce::TextButton::textColourOffId, juce::Colours::black);

    langButton.onClick = [this] { proc.setEnglish (! proc.isEnglish()); refreshTexts(); };
    startButton.onClick = [this] { startAnalysis(); };
    finishButton.onClick = [this] { finishAnalysis(); };
    applyButton.onClick = [this] { applySelected(); };
    undoButton.onClick = [this] { doUndo(); };
    ignoreButton.onClick = [this] { ignoreAll(); };
    abButton.onClick = [this] { proc.toggleAB(); };
    copyButton.onClick = [this]
    {
        message = proc.createSessionReport();
    };
    pasteButton.onClick = [this] { showPaste(); };

    progressBar.setColour (juce::ProgressBar::foregroundColourId, goldCol);
    progressBar.setColour (juce::ProgressBar::backgroundColourId, panelCol);
    addAndMakeVisible (progressBar);
    for (auto* l : { &statusLabel, &abLabel })
    {
        l->setColour (juce::Label::textColourId, textCol);
        l->setFont (juce::Font (juce::FontOptions (12.5f)));
        addAndMakeVisible (*l);
    }
    content = std::make_unique<RowsContent>();
    viewport.setViewedComponent (content.get(), false);
    viewport.setScrollBarsShown (true, false);
    addAndMakeVisible (viewport);

    genreBox.setTooltip ("Genre-Profil: Richtwerte, keine Gesetze / Genre profile: guide values, not rules");
    startButton.setTooltip ("Setzt alle Messungen zurueck und analysiert ca. 20 s Wiedergabe / Resets all meters and analyses ~20 s of playback");
    applyButton.setTooltip ("Nur Pegel (Trim, Master-Ausgang) werden gesetzt; EQ/Kompression bleiben Hinweise");
    abButton.setTooltip ("Vorher/Nachher umschalten, Lautheit wird ausgeglichen / toggle before/after, loudness-matched");
    copyButton.setTooltip ("Optional: Session-Bericht als Text in die Zwischenablage / optional: copy session report");
    pasteButton.setTooltip ("Optional: externen Vorschlag (GAINSTAGE-APPLY v1) aus der Zwischenablage lesen");
    refreshTexts();
    startTimerHz (10);
}

CoachPanel::~CoachPanel() { stopTimer(); }

void CoachPanel::refreshTexts()
{
    startButton.setButtonText (T ("Alles analysieren", "Analyse everything"));
    finishButton.setButtonText (T ("Jetzt auswerten", "Evaluate now"));
    applyButton.setButtonText (T ("Ausgewaehlte anwenden", "Apply selected"));
    undoButton.setButtonText (T ("Rueckgaengig", "Undo"));
    ignoreButton.setButtonText (T ("Ignorieren", "Dismiss"));
    abButton.setButtonText (T ("Fair A/B", "Fair A/B"));
    copyButton.setButtonText (T ("Bericht kopieren", "Copy report"));
    pasteButton.setButtonText (T ("Vorschlag einfuegen", "Paste proposal"));
    rebuildRows();
    repaint();
}

void CoachPanel::startAnalysis()
{
    gs::Registry::get().resetAllAnalyses();
    recs.clear(); plan = {}; notes.clear(); rows.clear();
    state = State::Analyzing; progress = 0.0;
    message = T ("Analyse laeuft: bitte die Session ab dem Anfang abspielen (ca. 20 s Audio).", "Analysing: please play the session from the start (about 20 s of audio).");
    rebuildRows();
}

void CoachPanel::finishAnalysis()
{
    gs::Snapshot own;
    if (! proc.getOwnSnapshot (own) || ! own.valid)
    {
        message = T ("Noch kein Audio gemessen: Wiedergabe starten.", "No audio measured yet: start playback.");
        return;
    }
    const auto inst = gs::Registry::get().all();
    recs = gs::advise (inst, proc.getGenre());
    plan = gs::planFromRecommendations (recs);
    notes.clear();
    int others = 0;
    for (auto& i : inst) if (i.id != proc.getInstanceId() && i.snap.valid && i.active) ++others;
    if (others == 0)
        notes.add (T ("Nur Master gefunden: Bericht enthaelt nur die Summe. Fuer Spuren-Analyse GainStage auf jede Spur oder Gruppe als ersten Insert setzen.",
                      "Only master found: the report contains the sum only. For per-track analysis put GainStage as the first insert on each track or group."));
    notes.add (T ("Instanzen in anderen Prozessen (z. B. isolierte AU) sind nicht erreichbar.", "Instances in other processes (e.g. sandboxed AU) cannot be reached."));
    state = State::Ready;
    progress = 1.0;
    rows.clear();
    for (size_t i = 0; i < recs.size(); ++i)
    {
        const auto& r = recs[i];
        RowData d; d.prio = r.prio;
        d.title = juce::String::fromUTF8 (r.track.c_str()) + "  [" + r.code + "]";
        d.body = juce::String::fromUTF8 ((proc.isEnglish() ? r.en : r.de).c_str());
        for (size_t k = 0; k < plan.items.size(); ++k)
            if (plan.items[k].recIndex == (int) i)
            {
                d.hasCheck = true; d.planIndex = (int) k;
                const auto& it = plan.items[k];
                d.change = r.kind == gs::RecKind::MasterOut ? "Master-Out " + sg (it.oldVals.outDb) + " -> " + sg (it.newOut) + " dB"
                                                            : "Trim " + sg (it.oldVals.trimDb) + " -> " + sg (it.newTrim) + " dB";
            }
        rows.push_back (d);
    }
    message = recs.empty() ? T ("Keine Auffaelligkeiten gefunden.", "No issues found.")
                           : juce::String ((int) recs.size()) + T (" Empfehlungen (Richtwerte, keine Gesetze). Nichts wird ohne Klick angewendet.", " recommendations (guide values, not rules). Nothing is applied without a click.");
    rebuildRows();
}

void CoachPanel::showPaste()
{
    const auto text = juce::SystemClipboard::getTextFromClipboard().toStdString();
    const auto parsed = gs::parseApply (text);
    plan = gs::buildPlan (parsed, gs::Registry::get().all());
    recs.clear(); rows.clear(); notes.clear();
    for (auto& e : plan.errors) notes.add (juce::String::fromUTF8 (e.c_str()));
    for (auto& w : plan.warnings) notes.add (juce::String::fromUTF8 (w.c_str()));
    for (size_t k = 0; k < plan.items.size(); ++k)
    {
        const auto& it = plan.items[k];
        RowData d; d.title = juce::String::fromUTF8 (it.label.c_str());
        d.prio = it.status == gs::ItemStatus::Found ? 2 : 3;
        d.body = juce::String::fromUTF8 (it.line.hint.c_str());
        if (it.warning.size()) d.body += (d.body.isEmpty() ? "" : "  ") + juce::String ("(") + juce::String::fromUTF8 (it.warning.c_str()) + ")";
        if (it.status == gs::ItemStatus::Found)
        {
            d.hasCheck = true; d.planIndex = (int) k;
            if (it.line.trim) d.change += "Trim " + sg (it.oldVals.trimDb) + " -> " + sg (it.newTrim) + " ";
            if (it.line.out) d.change += "Out " + sg (it.oldVals.outDb) + " -> " + sg (it.newOut);
        }
        rows.push_back (d);
    }
    state = State::Ready;
    message = rows.empty() ? T ("Kein gueltiger Vorschlag in der Zwischenablage (GAINSTAGE-APPLY v1).", "No valid proposal on the clipboard (GAINSTAGE-APPLY v1).")
                           : T ("Vorschlag gelesen. Nichts wurde veraendert.", "Proposal read. Nothing has been changed.");
    rebuildRows();
}

void CoachPanel::rebuildRows()
{
    content->comps.clear();
    content->removeAllChildren();
    for (auto& d : rows)
    {
        const int pi = d.planIndex;
        auto comp = std::make_unique<RowComp> (d, pi >= 0 && plan.items[(size_t) pi].checked,
                                               [this, pi] (bool on) { if (pi >= 0) plan.items[(size_t) pi].checked = on; });
        content->addAndMakeVisible (*comp);
        content->comps.push_back (std::move (comp));
    }
    // Hinweise (Notizen) als letzte Zeilen
    content->setSize (viewport.getMaximumVisibleWidth(), std::max (1, (int) content->comps.size() * RowsContent::kRowH));
    content->resized();
    repaint();
}

void CoachPanel::applySelected()
{
    std::vector<GainStageProcessor::ABEntry> entries;
    for (auto& it : plan.items)
    {
        if (! it.checked || it.status != gs::ItemStatus::Found) continue;
        gs::ParamState cur;
        if (gs::Registry::get().getParams (it.instanceId, cur)) entries.push_back ({ it.instanceId, cur, cur });
    }
    const int n = gs::applyPlan (plan);
    for (auto& e : entries) gs::Registry::get().getParams (e.id, e.after);
    if (n > 0) proc.beginAB (entries);
    message = juce::String (n) + T (" Wert(e) gesetzt. 'Rueckgaengig' stellt alles wieder her.", " value(s) set. 'Undo' restores everything.");
}

void CoachPanel::doUndo()
{
    const int n = gs::undoLast();
    proc.clearAB();
    message = n > 0 ? juce::String (n) + T (" Instanz(en) zurueckgesetzt.", " instance(s) restored.") : T ("Nichts rueckgaengig zu machen.", "Nothing to undo.");
}

void CoachPanel::ignoreAll()
{
    recs.clear(); plan = {}; rows.clear(); notes.clear();
    state = State::Idle; progress = 0.0;
    message = {};
    rebuildRows();
}

void CoachPanel::timerCallback()
{
    if (state == State::Analyzing)
    {
        gs::Snapshot s;
        if (proc.getOwnSnapshot (s) && s.valid)
        {
            progress = juce::jlimit (0.0, 1.0, (double) s.seconds / kTargetSeconds);
            if (progress >= 1.0) finishAnalysis();
        }
    }
    abLabel.setText (proc.abStatus (proc.isEnglish()), juce::dontSendNotification);
    abButton.setEnabled (proc.abActive());
    undoButton.setEnabled (! gs::undoStack().empty());
    applyButton.setEnabled (state == State::Ready && ! plan.items.empty());
    finishButton.setEnabled (state == State::Analyzing);
    statusLabel.setText (message, juce::dontSendNotification);
    repaint();
}

void CoachPanel::paint (juce::Graphics& g)
{
    g.fillAll (bgCol);
    g.setColour (dimCol);
    g.setFont (juce::Font (juce::FontOptions (11.5f)));
    juce::String foot;
    for (auto& n : notes) foot << n << "  ";
    if (foot.isEmpty())
        foot = T ("Richtwerte aus gaengiger Praxis, keine Gesetze. Alles laeuft lokal und offline.", "Guide values from common practice, not rules. Everything runs locally and offline.");
    g.drawFittedText (foot, footArea, juce::Justification::topLeft, 3);
}

void CoachPanel::resized()
{
    auto r = getLocalBounds();
    auto top = r.removeFromTop (30);
    genreBox.setBounds (top.removeFromLeft (150)); top.removeFromLeft (6);
    langButton.setBounds (top.removeFromLeft (64)); top.removeFromLeft (6);
    startButton.setBounds (top.removeFromLeft (150)); top.removeFromLeft (6);
    finishButton.setBounds (top.removeFromLeft (110));
    r.removeFromTop (6);
    progressBar.setBounds (r.removeFromTop (14));
    statusLabel.setBounds (r.removeFromTop (22));
    footArea = r.removeFromBottom (44);
    auto row2 = r.removeFromBottom (30);
    r.removeFromBottom (4);
    auto row1 = r.removeFromBottom (30);
    r.removeFromBottom (4);
    applyButton.setBounds (row1.removeFromLeft (170)); row1.removeFromLeft (6);
    undoButton.setBounds (row1.removeFromLeft (100)); row1.removeFromLeft (6);
    ignoreButton.setBounds (row1.removeFromLeft (90)); row1.removeFromLeft (6);
    abButton.setBounds (row1.removeFromLeft (90));
    copyButton.setBounds (row2.removeFromLeft (130)); row2.removeFromLeft (6);
    pasteButton.setBounds (row2.removeFromLeft (150)); row2.removeFromLeft (6);
    abLabel.setBounds (row2);
    viewport.setBounds (r);
    content->setSize (viewport.getMaximumVisibleWidth(), std::max (1, (int) content->comps.size() * RowsContent::kRowH));
    content->resized();
}
