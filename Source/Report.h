// Session-Bericht (Text / JSON / Markdown) ohne JUCE.
#pragma once
#include "Registry.h"
#include <cstdio>
#include <string>
#include <vector>

namespace gs
{
inline const std::vector<std::string>& trackTypes()
{
    static const std::vector<std::string> t = {
        "Vocal Lead", "Vocal Double/Adlib", "Kick", "Snare/Clap", "HiHat/Perc", "Bass/808",
        "Synth/Keys", "Gitarre", "FX", "Drum-Bus", "Instrumental/Beat", "Master" };
    return t;
}

inline std::string fmt (const char* f, double v)
{
    char b[64]; std::snprintf (b, sizeof b, f, v); return b;
}
inline std::string num (double v) { return fmt ("%.1f", v < -120.0 ? -120.0 : v); }

inline std::string displayName (const InstanceInfo& i)
{
    std::string n = i.name;
    for (auto& c : n) if (c == '|' || c == '\n' || c == '\r') c = '/';
    if (n.empty()) n = "(ohne Name)";
    return i.active ? n : n + " [inaktiv]";
}
// Eindeutige, parserfeste Namen: leere Namen -> Typ; Trennzeichen entfernt; Duplikate -> "Name #2", "Name #3"
inline std::string sanitizeName (std::string n)
{
    for (auto& c : n) if (c == '|' || c == ';' || c == '\n' || c == '\r' || c == '\t') c = (c == ';') ? ',' : '/';
    const auto a = n.find_first_not_of (' ');
    if (a == std::string::npos) return {};
    return n.substr (a, n.find_last_not_of (' ') - a + 1);
}
inline std::vector<InstanceInfo> normalizeNames (std::vector<InstanceInfo> v)
{
    for (auto& i : v) { i.name = sanitizeName (i.name); if (i.name.empty()) i.name = i.type.empty() ? std::string ("Spur") : i.type; }
    std::vector<std::string> seen;
    for (auto& i : v)
    {
        std::string base = i.name, cand = base;
        int k = 1;
        auto taken = [&] (const std::string& s) { for (auto& x : seen) if (x == s) return true; return false; };
        while (taken (cand)) cand = base + " #" + std::to_string (++k);
        i.name = cand;
        seen.push_back (cand);
    }
    return v;
}
inline std::string cleanField (std::string s)
{
    for (auto& c : s) if (c == '|' || c == '\n' || c == '\r') c = '/';
    return s.empty() ? std::string ("(ohne Name)") : s;
}
inline std::string jsonEsc (const std::string& s)
{
    std::string o;
    for (unsigned char c : s)
    {
        if (c == '"') o += "\\\""; else if (c == '\\') o += "\\\\";
        else if (c == '\n') o += "\\n"; else if (c == '\r') o += "\\r"; else if (c < 0x20) o += ' ';
        else o += (char) c;
    }
    return o;
}

struct SessionSummary
{
    int tracks = 0, withData = 0;
    float sumRmsDb = kFloorDb;      // Schaetzung, unkorreliert, ohne Master/Drum-Bus
    bool hasMaster = false;
    int activeTracks = 0, inactive = 0; // ohne Master
    bool onlyMaster = false;
    float masterLufs = kFloorDb, masterTp = kFloorDb, headroom = 0.f;
};

inline SessionSummary summarize (const std::vector<InstanceInfo>& v)
{
    SessionSummary s; s.tracks = (int) v.size();
    double p = 0.0; bool any = false;
    for (auto& i : v)
    {
        if (! i.snap.valid) continue;
        ++s.withData;
        if (i.type != "Master") { if (i.active) ++s.activeTracks; else ++s.inactive; }
        if (i.type == "Master")
        {
            if (! s.hasMaster) { s.hasMaster = true; s.masterLufs = i.snap.lufsI; s.masterTp = i.snap.truePeak; s.headroom = -i.snap.truePeak; }
        }
        else if (i.active && i.type != "Drum-Bus" && i.snap.rmsMean > kFloorDb + 1.f)
        { p += std::pow (10.0, i.snap.rmsMean / 10.0); any = true; }
    }
    s.onlyMaster = s.hasMaster && s.activeTracks == 0;
    if (any) s.sumRmsDb = (float) (10.0 * std::log10 (p));
    return s;
}

inline std::string bandsText (const Snapshot& s)
{
    static const char* names[kNumBands] = { "63", "125", "250", "500", "1k", "2k", "4k", "8k" };
    std::string o;
    for (int b = 0; b < kNumBands; ++b)
    {
        if (b) o += ' ';
        o += names[b]; o += ':'; o += num (s.band[b]);
    }
    return o;
}

inline std::string reportText (const std::vector<InstanceInfo>& vIn, const std::string& date)
{
    const auto v = normalizeNames (vIn);
    const auto sum = summarize (v);
    std::string o = "GAINSTAGE-REPORT v1\n";
    o += "Datum: " + date + " | Spuren: " + std::to_string (v.size()) + " | Messung: Ausgang der Instanz (nach Trim), Pegel in dBFS/LUFS\n";
    o += "Name | Typ | LUFS-I | RMS | Peak | TP | PLR | Korr | Breite% | DC% | Clips | Stille% | Baender(dBFS)\n";
    int n = 0;
    for (auto& i : v)
    {
        if (++n > 40) { o += "... weitere Spuren ausgelassen\n"; break; }
        o += displayName (i) + " | " + cleanField (i.type) + " | ";
        if (! i.snap.valid) { o += "keine Messung\n"; continue; }
        const auto& s = i.snap;
        o += num (s.lufsI) + " | " + num (s.rmsMean) + " | " + num (s.samplePeak) + " | " + num (s.truePeak) + " | "
           + num (s.plr) + " | " + fmt ("%+.2f", s.corr) + " | " + num (s.widthPct) + " | " + fmt ("%.2f", s.dcPct) + " | "
           + std::to_string (s.clips) + " | " + num (s.silencePct) + " | " + bandsText (s) + "\n";
    }
    o += "SUMME: Spuren=" + std::to_string (sum.tracks) + " | Summen-RMS(Schaetzung, unkorreliert)=" + num (sum.sumRmsDb) + " dBFS | ";
    if (sum.hasMaster)
        o += "Master: LUFS-I=" + num (sum.masterLufs) + " TP=" + num (sum.masterTp) + " dBTP Headroom=" + num (sum.headroom) + " dB\n";
    else
        o += "Master: keine Instanz mit Typ Master\n";
    if (sum.onlyMaster)
        o += "HINWEIS: Nur Master gefunden: Bericht enthaelt nur die Summe. Fuer Spuren-Analyse GainStage auf jede Spur oder Gruppe als ersten Insert setzen.\n";
    if (sum.inactive > 0)
        o += "HINWEIS: " + std::to_string (sum.inactive) + " Instanz(en) inaktiv (seit > 10 s keine Audiodaten), nicht in der Summe.\n";
    o += "HINWEIS: Instanzen in anderen Prozessen (z. B. isolierte AU) sind nicht erreichbar und fehlen im Bericht.\n";
    o += "ENDE\n";
    return o;
}

inline std::string reportJson (const std::vector<InstanceInfo>& vIn, const std::string& date)
{
    const auto v = normalizeNames (vIn);
    const auto sum = summarize (v);
    static const char* names[kNumBands] = { "63", "125", "250", "500", "1k", "2k", "4k", "8k" };
    std::string o = "{\n  \"format\": \"GAINSTAGE-REPORT v1\",\n  \"date\": \"" + jsonEsc (date) + "\",\n  \"tracks\": [\n";
    bool first = true;
    for (auto& i : v)
    {
        if (! i.snap.valid) continue;
        const auto& s = i.snap;
        if (! first) o += ",\n";
        first = false;
        o += "    {\"name\": \"" + jsonEsc (displayName (i)) + "\", \"active\": " + std::string (i.active ? "true" : "false") + ", \"type\": \"" + jsonEsc (i.type) + "\""
           + ", \"lufs_i\": " + num (s.lufsI) + ", \"lufs_max_short\": " + num (s.lufsMaxS) + ", \"lufs_max_momentary\": " + num (s.lufsMaxM)
           + ", \"rms\": " + num (s.rmsMean) + ", \"peak\": " + num (s.samplePeak) + ", \"true_peak\": " + num (s.truePeak)
           + ", \"plr\": " + num (s.plr) + ", \"crest\": " + num (s.crest) + ", \"correlation\": " + fmt ("%.2f", s.corr)
           + ", \"width_pct\": " + num (s.widthPct) + ", \"dc_pct\": " + fmt ("%.2f", s.dcPct)
           + ", \"clips\": " + std::to_string (s.clips) + ", \"silence_pct\": " + num (s.silencePct) + ", \"bands_db\": {";
        for (int b = 0; b < kNumBands; ++b) o += std::string (b ? ", " : "") + "\"" + names[b] + "\": " + num (s.band[b]);
        o += "}}";
    }
    o += "\n  ],\n  \"sum\": {\"tracks\": " + std::to_string (sum.tracks) + ", \"sum_rms_estimate\": " + num (sum.sumRmsDb)
       + ", \"master_lufs_i\": " + (sum.hasMaster ? num (sum.masterLufs) : std::string ("null"))
       + ", \"master_true_peak\": " + (sum.hasMaster ? num (sum.masterTp) : std::string ("null")) + ", \"only_master\": " + std::string (sum.onlyMaster ? "true" : "false") + ", \"inactive\": " + std::to_string (sum.inactive) + ", \"note\": \"Instanzen in anderen Prozessen sind nicht erreichbar\"" + "}\n}\n";
    return o;
}

inline std::string reportMarkdown (const std::vector<InstanceInfo>& vIn, const std::string& date)
{
    const auto v = normalizeNames (vIn);
    const auto sum = summarize (v);
    std::string o = "# GainStage Session-Bericht\n\nDatum: " + date + "\n\n";
    o += "| Name | Typ | LUFS-I | RMS | Peak | TP | PLR | Korr | Breite % | DC % | Clips | Stille % |\n|---|---|---|---|---|---|---|---|---|---|---|---|\n";
    for (auto& i : v)
    {
        if (! i.snap.valid) continue;
        const auto& s = i.snap;
        o += "| " + displayName (i) + " | " + cleanField (i.type) + " | " + num (s.lufsI) + " | " + num (s.rmsMean) + " | " + num (s.samplePeak)
           + " | " + num (s.truePeak) + " | " + num (s.plr) + " | " + fmt ("%+.2f", s.corr) + " | " + num (s.widthPct) + " | "
           + fmt ("%.2f", s.dcPct) + " | " + std::to_string (s.clips) + " | " + num (s.silencePct) + " |\n";
    }
    o += "\n## Baender (dBFS, Mittel)\n\n| Name | 63 | 125 | 250 | 500 | 1k | 2k | 4k | 8k |\n|---|---|---|---|---|---|---|---|---|\n";
    for (auto& i : v)
    {
        if (! i.snap.valid) continue;
        o += "| " + displayName (i) + " |";
        for (int b = 0; b < kNumBands; ++b) o += " " + num (i.snap.band[b]) + " |";
        o += "\n";
    }
    o += "\nSumme (Schaetzung, unkorreliert): " + num (sum.sumRmsDb) + " dBFS RMS. ";
    if (sum.onlyMaster) o += "**Nur Master gefunden: Bericht enthaelt nur die Summe.** ";
    o += "Instanzen in anderen Prozessen (z. B. isolierte AU) sind nicht erreichbar. ";
    o += sum.hasMaster ? "Master: " + num (sum.masterLufs) + " LUFS-I, " + num (sum.masterTp) + " dBTP.\n" : "Kein Master-Instanz.\n";
    return o;
}
} // namespace gs
