#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif
#include "../Source/Advisor.h"
#include <cstdio>
static int fails = 0;
#define CHECK(c, m) do { if (!(c)) { std::printf("FAIL: %s\n", m); ++fails; } else std::printf("ok:   %s\n", m); } while (0)

static gs::InstanceInfo mk (int id, const char* name, const char* type, float lufs, float rms, float peak, float tp)
{
    gs::InstanceInfo i; i.id = id; i.name = name; i.type = type; auto& s = i.snap; s.valid = true;
    s.lufsI = lufs; s.rmsMean = rms; s.samplePeak = peak; s.truePeak = tp; s.corr = 1.f; s.widthPct = 0.f;
    const float flat[8] = { -40, -36, -34, -32, -32, -32, -34, -38 };
    for (int b = 0; b < 8; ++b) s.band[b] = flat[b];
    return i;
}
static const gs::Recommendation* find (const std::vector<gs::Recommendation>& r, const char* track, const char* code)
{
    for (auto& x : r) if (x.track == track && x.code == code) return &x;
    return nullptr;
}
int main()
{
    using namespace gs;
    { // Master -18 LUFS -> Anhebung
        auto r = advise ({ mk (1, "Master", "Master", -18.f, -21.f, -14.f, -12.f) }, Genre::Standard);
        auto* x = find (r, "Master", "LEVEL_LUFS");
        CHECK (x && x->kind == RecKind::MasterOut && std::fabs (x->valueDb - 6.5f) < 1e-3, "Master -18 LUFS (Ziel -14..-9, Mitte -11.5) -> +6.5 dB");
        CHECK (x && x->prio == 3, "Prioritaet hoch bei >= 3 dB");
        CHECK (x && ! x->de.empty() && ! x->en.empty(), "Text Deutsch + Englisch");
    }
    { // Reggaeton: strengeres Ziel
        auto r = advise ({ mk (1, "Master", "Master", -13.f, -16.f, -12.f, -10.f) }, Genre::ReggaetonDembow);
        auto* x = find (r, "Master", "LEVEL_LUFS");
        CHECK (x && std::fabs (x->valueDb - 3.5f) < 1e-3, "Reggaeton: -13 LUFS (Ziel -11..-8) -> +3.5 dB");
        auto r2 = advise ({ mk (1, "Master", "Master", -13.f, -16.f, -12.f, -10.f) }, Genre::Standard);
        CHECK (find (r2, "Master", "LEVEL_LUFS") == nullptr, "Standard: -13 LUFS im Bereich");
    }
    { // True-Peak
        auto r = advise ({ mk (1, "Master", "Master", -10.f, -13.f, -0.3f, 0.3f) }, Genre::Standard);
        auto* x = find (r, "Master", "MASTER_TP");
        CHECK (x && x->valueDb < 0.f && x->prio == 3, "True-Peak +0.3 -> Master-Out absenken");
        CHECK (r[0].code == "MASTER_TP", "hoechste Prioritaet zuerst");
    }
    { // Anhebung durch Peak begrenzt -> Hinweis Kompressor
        auto r = advise ({ mk (1, "Vox", "Vocal Lead", -24.f, -26.f, -4.f, -3.5f) }, Genre::Standard);
        CHECK (find (r, "Vox", "HEADROOM") != nullptr, "Vocal leise aber Peak hoch -> HEADROOM-Hinweis (Kompressor)");
        auto* t = find (r, "Vox", "LEVEL_RMS");
        CHECK (t == nullptr || t->valueDb <= 2.5f, "Trim durch True-Peak begrenzt");
    }
    { // Matsch bei 250 Hz
        auto v = mk (1, "Gtr", "Gitarre", -20.f, -20.f, -8.f, -7.f);
        v.snap.band[2] = -22.f; // +10 dB ueber Mitten (-32)
        auto r = advise ({ v }, Genre::Standard);
        auto* x = find (r, "Gtr", "MUD");
        CHECK (x && x->valueDb == -3.f, "250 Hz +10 dB -> MUD, EQ -3 dB");
        CHECK (find (advise ({ [&] { auto k = v; k.type = "Kick"; return k; }() }, Genre::Standard), "Gtr", "MUD") == nullptr, "Kick: kein MUD-Hinweis");
    }
    { // Luft / Praesenz / Korrelation / DC / Clips / Stille
        auto v = mk (1, "V", "Vocal Lead", -16.f, -16.f, -6.f, -5.f);
        v.snap.band[7] = -60.f; v.snap.band[5] = v.snap.band[6] = -45.f;
        v.snap.corr = 0.1f; v.snap.widthPct = 30.f; v.snap.dcPct = 1.f; v.snap.clips = 2; v.snap.silencePct = 70.f;
        auto r = advise ({ v }, Genre::Standard);
        CHECK (find (r, "V", "AIR") && find (r, "V", "PRESENCE") && find (r, "V", "CORR_LOW") && find (r, "V", "DC") && find (r, "V", "CLIP") && find (r, "V", "SILENCE"),
               "AIR, PRESENCE, CORR_LOW, DC, CLIP, SILENCE");
        v.snap.corr = -0.4f;
        CHECK (find (advise ({ v }, Genre::Standard), "V", "CORR_NEG") != nullptr, "negative Korrelation");
    }
    { // Kick/Bass-Konflikt
        auto k = mk (1, "Kick", "Kick", -14.f, -14.f, -7.f, -6.f); k.snap.band[0] = -20.f;
        auto b = mk (2, "808", "Bass/808", -14.f, -14.f, -7.f, -6.f); b.snap.band[0] = -21.f;
        CHECK (find (advise ({ k, b }, Genre::Standard), "808", "LOW_CONFLICT") != nullptr, "Kick/808 unter 100 Hz: Konflikt");
        b.snap.band[0] = -30.f;
        CHECK (find (advise ({ k, b }, Genre::Standard), "808", "LOW_CONFLICT") == nullptr, "kein Konflikt bei 9 dB Abstand");
    }
    { // inaktive Instanzen ignorieren, Vorschlag -> Plan
        auto a = mk (1, "A", "Vocal Lead", -30.f, -30.f, -15.f, -14.f); a.active = false;
        CHECK (advise ({ a }, Genre::Standard).empty(), "inaktive Instanz ohne Empfehlung");
        auto& reg = Registry::get();
        ParamState st { 0.f, 0.f };
        int id = reg.add(); reg.setMeta (id, "Vox", "Vocal Lead");
        Controls c; c.get = [&] { return st; };
        c.set = [&] (std::optional<float> t, std::optional<float> o) { if (t) st.trimDb = *t; if (o) st.outDb = *o; };
        reg.setControls (id, c);
        auto vx = mk (id, "Vox", "Vocal Lead", -24.f, -24.f, -12.f, -11.f);
        auto plan = planFromRecommendations (advise ({ vx }, Genre::Standard));
        CHECK (plan.items.size() == 1 && std::fabs (plan.items[0].newTrim - 8.f) < 1e-3, "Plan: Vocal -24 RMS -> Trim +8 (Ziel Mitte -16)");
        CHECK (st.trimDb == 0.f, "Plan allein aendert nichts");
        CHECK (applyPlan (plan) == 1 && std::fabs (st.trimDb - 8.f) < 1e-3, "Anwenden setzt Trim");
        CHECK (undoLast() == 1 && st.trimDb == 0.f, "Rueckgaengig");
        reg.remove (id);
    }
    CHECK (kNumGenres == 8 && std::string (profile (Genre::EDM).name) == "EDM", "8 Genre-Profile");
    std::printf (fails ? "\n%d FEHLER\n" : "\nALLE TESTS BESTANDEN\n", fails);
    return fails ? 1 : 0;
}
