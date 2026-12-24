#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif
#include "../Source/Apply.h"
#include <cstdio>
static int fails = 0;
#define CHECK(c, m) do { if (!(c)) { std::printf("FAIL: %s\n", m); ++fails; } else std::printf("ok:   %s\n", m); } while (0)

struct Fake { gs::ParamState st; int setCalls = 0; };
static int addFake (std::vector<Fake*>& store, const char* name, const char* type, float trim, float out)
{
    auto& reg = gs::Registry::get();
    int id = reg.add();
    auto* f = new Fake { { trim, out }, 0 };
    store.push_back (f);
    reg.setMeta (id, name, type);
    gs::Controls c;
    c.get = [f] { return f->st; };
    c.set = [f] (std::optional<float> t, std::optional<float> o)
    { if (t) f->st.trimDb = std::clamp (*t, -24.f, 24.f); if (o) f->st.outDb = std::clamp (*o, -24.f, 24.f); ++f->setCalls; };
    reg.setControls (id, c);
    return id;
}
int main()
{
    // Parser
    {
        auto p = gs::parseApply ("GAINSTAGE-APPLY v1\nSpur=Kick; trim=-3.5; out=0; Hinweis=EQ: -2 dB bei 250 Hz; breit\nMaster; out=-1,5\nSpur=X; trim=abc\nQuatsch\nSpur=Y\nSpur=Z; trim=+40\n");
        CHECK (p.lines.size() == 3, "3 gueltige Zeilen");
        CHECK (p.errors.size() == 3, "3 ungueltige Zeilen gemeldet");
        CHECK (p.lines[0].hint == "EQ: -2 dB bei 250 Hz; breit", "Hinweis nimmt Rest inkl. ';'");
        CHECK (p.lines[1].isMaster && *p.lines[1].out == -1.5f, "Master, Dezimalkomma");
        CHECK (*p.lines[2].trim == 24.f && p.lines[2].clamped, "Klemmung auf +24 dB");
        CHECK (gs::parseApply ("hallo\nSpur=A; trim=1").lines.empty(), "ohne Kennung: nichts");
        CHECK (! gs::parseApply ("hallo").errors.empty(), "ohne Kennung: Fehler");
        auto q = gs::parseApply ("GAINSTAGE-APPLY v1\n\n# Kommentar\nSpur=A B; trim=2 dB");
        CHECK (q.errors.empty() && *q.lines[0].trim == 2.f && q.lines[0].name == "A B", "Leerzeilen, Kommentar, 'dB'-Suffix, Name mit Leerzeichen");
    }
    // Plan + Anwenden + Undo
    {
        std::vector<Fake*> fk;
        int kick = addFake (fk, "Kick", "Kick", 0.f, 0.f);
        int v1 = addFake (fk, "Vox", "Vocal Lead", 1.f, 0.f);
        int v2 = addFake (fk, "Vox", "Vocal Lead", 2.f, 0.f);
        int mst = addFake (fk, "", "Master", 0.f, 0.f);
        auto& reg = gs::Registry::get();
        reg.update (kick, gs::Snapshot());
        auto parsed = gs::parseApply ("GAINSTAGE-APPLY v1\nSpur=Kick; trim=-3\nSpur=Vox #2; trim=5; out=-1\nSpur=Vox; trim=4\nSpur=Gibtsnicht; trim=1\nSpur=Kick; trim=9\nMaster; out=-0.5\n");
        auto plan = gs::buildPlan (parsed, reg.all());
        CHECK (plan.items.size() == 6, "6 Planzeilen");
        CHECK (plan.items[0].status == gs::ItemStatus::Found && plan.items[0].oldVals.trimDb == 0.f && plan.items[0].newTrim == -3.f, "Kick alt->neu");
        CHECK (plan.items[1].instanceId == v2 && plan.items[2].instanceId == v1, "Doppelnamen -> #2 eindeutig zugeordnet");
        CHECK (plan.items[3].status == gs::ItemStatus::NotFound, "unbekannter Name: nicht gefunden");
        CHECK (plan.items[4].status == gs::ItemStatus::DuplicateLine, "doppelte Zeile erkannt");
        CHECK (plan.items[5].instanceId == mst, "Master-Zeile -> Master-Instanz");
        CHECK (! plan.warnings.empty(), "Warnung bei Doppelnamen");
        CHECK (fk[0]->setCalls == 0 && fk[1]->setCalls == 0, "Vor 'Anwenden' wird nichts veraendert");
        plan.items[2].checked = false; // Haekchen entfernt
        CHECK (gs::applyPlan (plan) == 3, "3 Eintraege angewendet");
        CHECK (fk[0]->st.trimDb == -3.f && fk[2]->st.trimDb == 5.f && fk[2]->st.outDb == -1.f && fk[3]->st.outDb == -0.5f, "Werte gesetzt");
        CHECK (fk[1]->st.trimDb == 1.f, "abgewaehlte Zeile unveraendert");
        // zweite Stufe
        auto plan2 = gs::buildPlan (gs::parseApply ("GAINSTAGE-APPLY v1\nSpur=Kick; trim=-6\n"), reg.all());
        CHECK (gs::applyPlan (plan2) == 1 && fk[0]->st.trimDb == -6.f, "zweite Anwendung");
        CHECK (gs::undoLast() == 1 && fk[0]->st.trimDb == -3.f, "Undo Stufe 1");
        CHECK (gs::undoLast() == 3 && fk[0]->st.trimDb == 0.f && fk[2]->st.trimDb == 2.f && fk[2]->st.outDb == 0.f && fk[3]->st.outDb == 0.f, "Undo Stufe 2 stellt alles her");
        CHECK (gs::undoLast() == 0, "Undo leer");
        reg.remove (kick);
        auto plan3 = gs::buildPlan (gs::parseApply ("GAINSTAGE-APPLY v1\nSpur=Kick; trim=1\n"), reg.all());
        CHECK (plan3.items[0].status == gs::ItemStatus::NotFound, "entfernte Instanz: nicht gefunden");
        reg.remove (v1); reg.remove (v2); reg.remove (mst);
    }
    // Bericht-Namen sind parserfest
    {
        std::vector<gs::InstanceInfo> v (3);
        v[0].name = "Vocal Lead"; v[1].name = "Vocal Lead"; v[2].name = "";  v[2].type = "Kick";
        auto n = gs::normalizeNames (v);
        CHECK (n[0].name == "Vocal Lead" && n[1].name == "Vocal Lead #2" && n[2].name == "Kick", "normalizeNames: #2, leer -> Typ");
    }
    std::printf (fails ? "\n%d FEHLER\n" : "\nALLE TESTS BESTANDEN\n", fails);
    return fails ? 1 : 0;
}
