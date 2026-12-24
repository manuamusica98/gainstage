// Rueckrichtung: "GAINSTAGE-APPLY v1" parsen, Plan erstellen, anwenden, rueckgaengig machen (ohne JUCE).
#pragma once
#include "Report.h"
#include <cstdlib>
#include <functional>
#include <map>
#include <optional>

namespace gs
{
constexpr float kTrimMin = -24.0f, kTrimMax = 24.0f;

struct ApplyLine
{
    int lineNo = 0;
    bool isMaster = false;
    std::string name, hint;
    std::optional<float> trim, out;
    bool clamped = false;
};

struct ParsedApply
{
    std::vector<ApplyLine> lines;
    std::vector<std::string> errors;
};

inline std::string trimStr (const std::string& s)
{
    const auto a = s.find_first_not_of (" \t\r\n");
    if (a == std::string::npos) return {};
    return s.substr (a, s.find_last_not_of (" \t\r\n") - a + 1);
}
inline bool startsWithCI (const std::string& s, const std::string& p)
{
    if (s.size() < p.size()) return false;
    for (size_t i = 0; i < p.size(); ++i) if (std::tolower ((unsigned char) s[i]) != std::tolower ((unsigned char) p[i])) return false;
    return true;
}
inline bool parseDb (std::string s, float& out)
{
    s = trimStr (s);
    if (s.size() >= 2 && startsWithCI (s.substr (s.size() - 2), "db")) s = trimStr (s.substr (0, s.size() - 2));
    for (auto& c : s) if (c == ',') c = '.';
    if (s.empty()) return false;
    char* end = nullptr;
    const double v = std::strtod (s.c_str(), &end);
    if (end == s.c_str() || *end != '\0' || ! std::isfinite (v)) return false;
    out = (float) v;
    return true;
}

inline ParsedApply parseApply (const std::string& text)
{
    ParsedApply r;
    std::vector<std::string> rows;
    { std::string cur; for (char c : text) { if (c == '\n') { rows.push_back (cur); cur.clear(); } else cur += c; } rows.push_back (cur); }

    bool headerSeen = false;
    for (size_t n = 0; n < rows.size(); ++n)
    {
        const std::string line = trimStr (rows[n]);
        const int lineNo = (int) n + 1;
        if (line.empty() || line[0] == '#') continue;
        if (! headerSeen)
        {
            if (line.rfind ("GAINSTAGE-APPLY v1", 0) == 0) { headerSeen = true; continue; }
            r.errors.push_back ("Zeile " + std::to_string (lineNo) + ": Kennung 'GAINSTAGE-APPLY v1' fehlt");
            return r;
        }
        if (line == "ENDE") break;

        // Felder an ';' trennen; Hinweis= nimmt den Rest der Zeile
        std::vector<std::string> fields; std::string hint;
        { size_t pos = 0;
          while (pos <= line.size())
          {
              size_t semi = line.find (';', pos);
              std::string f = trimStr (line.substr (pos, semi == std::string::npos ? std::string::npos : semi - pos));
              if (startsWithCI (f, "Hinweis=")) { hint = trimStr (line.substr (line.find ('=', pos) + 1)); break; }
              fields.push_back (f);
              if (semi == std::string::npos) break;
              pos = semi + 1;
          } }

        ApplyLine al; al.lineNo = lineNo; al.hint = hint;
        bool bad = false;
        auto err = [&] (const std::string& m) { r.errors.push_back ("Zeile " + std::to_string (lineNo) + ": " + m); bad = true; };
        if (fields.empty()) { err ("leer"); continue; }
        size_t first = 1;
        if (startsWithCI (fields[0], "Spur="))
        {
            al.name = trimStr (fields[0].substr (5));
            if (al.name.empty()) err ("Spurname leer");
        }
        else if (fields[0] == "Master" || fields[0] == "master") al.isMaster = true;
        else { err ("unbekannte Zeile (erwartet 'Spur=<Name>; trim=<dB>' oder 'Master; out=<dB>')"); continue; }

        for (size_t k = first; k < fields.size() && ! bad; ++k)
        {
            const auto eq = fields[k].find ('=');
            if (fields[k].empty()) continue;
            if (eq == std::string::npos) { err ("Feld ohne '=': " + fields[k]); break; }
            const std::string key = trimStr (fields[k].substr (0, eq));
            float v = 0.f;
            if (key == "trim" || key == "out")
            {
                if (! parseDb (fields[k].substr (eq + 1), v)) { err ("ungueltiger Zahlenwert bei " + key); break; }
                const float c = std::clamp (v, kTrimMin, kTrimMax);
                if (c != v) al.clamped = true;
                if (key == "trim") al.trim = c; else al.out = c;
            }
            else err ("unbekanntes Feld '" + key + "'");
        }
        if (bad) continue;
        if (! al.trim && ! al.out) { err ("weder trim noch out angegeben"); continue; }
        r.lines.push_back (al);
    }
    if (! headerSeen && r.errors.empty()) r.errors.push_back ("Leere Eingabe: 'GAINSTAGE-APPLY v1' fehlt");
    return r;
}

enum class ItemStatus { Found, NotFound, DuplicateLine };

struct PlanItem
{
    ApplyLine line;
    ItemStatus status = ItemStatus::NotFound;
    int instanceId = -1;
    int recIndex = -1;             // Index der Empfehlung (Advisor), sonst -1
    std::string label;             // Name, wie er im Bericht steht
    ParamState oldVals;
    float newTrim = 0.f, newOut = 0.f;
    bool checked = false;
    std::string warning;
};

struct Plan
{
    std::vector<PlanItem> items;
    std::vector<std::string> errors, warnings;
};

inline Plan buildPlan (const ParsedApply& pa, const std::vector<InstanceInfo>& rawInstances)
{
    Plan p; p.errors = pa.errors;
    const auto inst = normalizeNames (rawInstances);
    // Warnung bei doppelten Originalnamen
    for (size_t a = 0; a < inst.size(); ++a)
        if (inst[a].name != sanitizeName (rawInstances[a].name) && ! sanitizeName (rawInstances[a].name).empty())
            p.warnings.push_back ("Doppelter Spurname '" + sanitizeName (rawInstances[a].name) + "': Instanz heisst im Bericht '" + inst[a].name + "'. Bitte in der DAW eindeutig benennen.");
    std::vector<int> used;
    for (auto& l : pa.lines)
    {
        PlanItem it; it.line = l; it.label = l.isMaster ? "Master" : l.name;
        int found = -1;
        for (size_t k = 0; k < inst.size(); ++k)
            if (l.isMaster ? inst[k].type == "Master" : inst[k].name == l.name) { found = (int) k; break; }
        if (found < 0) { it.status = ItemStatus::NotFound; it.warning = "nicht gefunden"; p.items.push_back (it); continue; }
        it.instanceId = inst[(size_t) found].id;
        if (std::find (used.begin(), used.end(), it.instanceId) != used.end())
        { it.status = ItemStatus::DuplicateLine; it.warning = "Spur kommt im Vorschlag mehrfach vor (nur erste Zeile wird angeboten)"; p.items.push_back (it); continue; }
        used.push_back (it.instanceId);
        it.status = ItemStatus::Found;
        if (! inst[(size_t) found].active) it.warning = "Instanz inaktiv (kein Audio seit > 10 s)";
        if (l.clamped) it.warning += std::string (it.warning.empty() ? "" : "; ") + "Wert auf +-24 dB begrenzt";
        if (! Registry::get().getParams (it.instanceId, it.oldVals)) { it.status = ItemStatus::NotFound; it.warning = "nicht erreichbar"; p.items.push_back (it); continue; }
        it.newTrim = l.trim ? *l.trim : it.oldVals.trimDb;
        it.newOut = l.out ? *l.out : it.oldVals.outDb;
        it.checked = true;
        p.items.push_back (it);
    }
    return p;
}

struct UndoEntry { int id; ParamState before; };
using UndoStep = std::vector<UndoEntry>;
inline std::vector<UndoStep>& undoStack() { static std::vector<UndoStep> s; return s; } // nur Message-Thread

// Wendet alle angehakten, gefundenen Eintraege an. Rueckgabe: Anzahl angewendet.
inline int applyPlan (const Plan& plan)
{
    UndoStep step;
    int n = 0;
    for (auto& it : plan.items)
    {
        if (! it.checked || it.status != ItemStatus::Found) continue;
        ParamState cur;
        if (! Registry::get().getParams (it.instanceId, cur)) continue;
        if (Registry::get().setParams (it.instanceId, it.line.trim, it.line.out))
        { step.push_back ({ it.instanceId, cur }); ++n; }
    }
    if (! step.empty()) undoStack().push_back (step);
    return n;
}

// Letzten Schritt zurueck. Rueckgabe: Anzahl wiederhergestellter Instanzen (0 = nichts zu tun)
inline int undoLast()
{
    auto& st = undoStack();
    if (st.empty()) return 0;
    const auto step = st.back(); st.pop_back();
    int n = 0;
    for (auto& e : step)
        if (Registry::get().setParams (e.id, e.before.trimDb, e.before.outDb)) ++n;
    return n;
}
} // namespace gs
