# GainStage by MANUA

Gain-Staging-Plugin mit **Session-Messung** und eingebautem, **offline** arbeitendem **Mix-Coach** (VST3 + Audio Unit, Windows/macOS/Linux).
Kein Internet, kein KI-Dienst, keine Laufzeitkosten.

## Installation (UNSIGNIERT, nicht notarisiert)

**macOS**
1. `GainStage.vst3` nach `~/Library/Audio/Plug-Ins/VST3`, `GainStage.component` nach `~/Library/Audio/Plug-Ins/Components` kopieren.
2. Weil unsigniert, im Terminal die Quarantaene entfernen: `xattr -dr com.apple.quarantine <Pfad zum Plugin>` (fuer beide Dateien).
3. **Logic Pro:** Plug-in-Manager oeffnen, "Neu scannen" (bei Bedarf Plugin aktivieren). **FL Studio:** Optionen > Manage plugins, Suchpfade pruefen, "Find installed plugins" / neu scannen.

**Windows:** `GainStage.vst3` nach `C:\Program Files\Common Files\VST3` kopieren, in FL Studio neu scannen. **Linux:** `GainStage.vst3` nach `~/.vst3`.

## Bedienung

**Basis (jede Instanz):** Eingangs-Trim -> Ausgangs-Trim, Bypass mit kurzem Crossfade, Pegelbalken (RMS, Peak-Strich, Clip-Anzeige rot bei Peak > -0.1 dBFS nach Gain; Klick auf den Balken setzt zurueck). Latenz 0.
**Lernmodus:** Spur abspielen, **Lernen** druecken, nach einigen Sekunden erneut druecken (oder automatisch nach 20 s) – der Eingangs-Trim wird so gesetzt, dass der Pegel dem Ziel (Standard -18 dBFS RMS) entspricht. "Gemessen: -23.0 dBFS RMS -> Trim +5.0 dB". Kein Ergebnis = zu leise / kein Signal.

**Spurname und Spurtyp** pro Instanz setzen (Vocal Lead, Kick, Bass/808 ... Master). GainStage als **ersten Insert** auf jede Spur oder Gruppe legen.

**Mix-Coach (Spurtyp "Master" auf dem Master-Kanal):**
1. Knopf **Coach** oeffnen, **Genre-Profil** waehlen, **Alles analysieren** druecken und die Session ab dem Anfang abspielen (ca. 20 s Audio, Fortschrittsbalken; "Jetzt auswerten" geht frueher).
2. Liste: Spur | Befund | Empfehlung | Haken | alt -> neu. **Ausgewaehlte anwenden** setzt nur Pegel (Trim, Master-Ausgang). EQ- und Kompressor-Empfehlungen bleiben Hinweistexte. **Rueckgaengig** stellt alle alten Werte wieder her (mehrstufig). **Ignorieren** verwirft die Liste. Nichts wird ohne Klick angewendet; Werte werden im Message-Thread mit Automations-Gesten gesetzt.
3. **Fair A/B:** schaltet zwischen Vorher/Nachher um und gleicht die Lautheit (Short-Term-LUFS) aus, damit "lauter" nicht wie "besser" klingt. Dazu je Zustand mindestens 4 s abspielen.
4. Texte Deutsch/Englisch umschaltbar, Fenster 100/125/150 %, Tooltips.

**Optional:** *Bericht kopieren* (Text `GAINSTAGE-REPORT v1` in die Zwischenablage, dazu JSON + Markdown in `Dokumente/GainStage Reports`) und *Vorschlag einfuegen* (liest `GAINSTAGE-APPLY v1` aus der Zwischenablage). Das Auswertungsskript `tools/analyze_report.py bericht.txt --genre "Pop"` liefert dieselben Regeln auf der Kommandozeile.

## Gemessen wird (pro Instanz, nach dem Trim)
Integrierte Lautheit LUFS (ITU-R BS.1770-4, Gate -70 LUFS / -10 LU), Short-Term-/Momentary-Maximum, RMS-Mittel (Gate -60 dBFS), Sample- und True-Peak (4x), PLR/Crest, Korrelation, Mid/Side-Breite, DC-Offset, Clips, Stille-Anteil, 8 Oktavbaender (63 Hz - 8 kHz). Mono-Spuren werden als Dual-Mono gewertet.

## Gain-Staging in drei Saetzen
Gain-Staging heisst, jedes Signal in jeder Stufe der Kette mit sinnvollem Pegel (viel Headroom, aber deutlich ueber dem Rauschen) zu fuehren. Dadurch arbeiten Plugins und Summen in ihrem besten Bereich und der Master uebersteuert nicht. Als Faustregel gelten Spuren um -18 dBFS RMS mit Spitzen deutlich unter 0 dBFS.

## Genre-Profile: Richtwerte, keine Gesetze
Standard, Reggaeton/Dembow, Latin Pop, Urban/Trap, Afrobeats, Pop, Hip-Hop, EDM. Die Zielbereiche (z. B. Master zwischen -14 und -8 LUFS-I je Genre, True-Peak <= -1 dBTP, Vocal ca. -18 bis -13 dBFS RMS) beruhen auf gaengiger Praxis, nicht auf Studien; sie stehen in `Source/Advisor.h` und `tools/analyze_report.py` (ein Test stellt sicher, dass beide dieselben Zahlen liefern). Die Empfehlungen sind ein Ausgangspunkt, kein Urteil – deine Ohren entscheiden.

## Bekannte Grenzen
- **Nicht signiert/notarisiert** (macOS fragt, Windows SmartScreen kann warnen). Kein AAX. Nur Mono/Stereo.
- **Im echten DAW (Logic, FL Studio) noch nicht gehoert/getestet.** Automatisch getestet sind nur der DSP-/Mess-Kern, der Advisor, Apply/Undo und die Python-Regeln (CI); die Plugin-Huelle und GUI sind kompiliert, aber nicht von Menschen ausprobiert.
- Der Coach sieht nur Instanzen **im selben Prozess**. Isolierte/sandboxed Plugins oder andere Prozesse sind nicht erreichbar; mit nur einer Master-Instanz gibt es nur die Summenanalyse. Instanzen ohne Audio seit > 10 s gelten als inaktiv.
- Fair A/B braucht laufende Wiedergabe; die Lautheit wird gemessen, nicht vorhergesagt. Die Messung beginnt erst, wenn das DAW Audio liefert (Offline-Bounce in manchen DAWs nur, wenn es das Plugin aufruft).
- Eine Referenztrack-Funktion gibt es nicht.

## Entwicklung
`tests/` (g++ -std=c++17): `test_dsp.cpp`, `test_analysis.cpp`, `test_apply.cpp`, `test_advisor.cpp`; Python: `tests/test_analyze_report.py`, `tests/test_parity.py`. Build: CMake + JUCE 8.0.6 (FetchContent), GitHub Actions `.github/workflows/build.yml` (macOS Universal, Windows, Linux).
