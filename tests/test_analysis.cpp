#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif
#include <cstdlib>
#include "../Source/Report.h"
#include <cstdio>
#include <vector>
#include <cmath>
static int fails = 0;
#define CHECK(c, m) do { if (!(c)) { std::printf("FAIL: %s\n", m); ++fails; } else std::printf("ok:   %s\n", m); } while (0)
static bool near (double a, double b, double tol) { return std::fabs (a - b) <= tol; }

struct Sig { std::vector<float> l, r; };
static Sig gen (double sr, double sec, double ampDb, double f, int mode = 0) // 0 dual-mono, 1 L=-R, 2 sin/cos
{
    Sig s; size_t n = (size_t) (sr * sec); s.l.resize (n); s.r.resize (n);
    const double a = std::pow (10.0, ampDb / 20.0);
    for (size_t i = 0; i < n; ++i)
    {
        const double ph = 2.0 * M_PI * f * i / sr;
        s.l[i] = (float) (a * std::sin (ph));
        s.r[i] = mode == 0 ? s.l[i] : mode == 1 ? -s.l[i] : (float) (a * std::cos (ph));
    }
    return s;
}
static gs::Snapshot run (double sr, const Sig& s, int ch = 2)
{
    gs::Analyzer an; an.prepare (sr);
    const float* p[2] = { s.l.data(), s.r.data() };
    const int n = (int) s.l.size();
    for (int pos = 0; pos < n; pos += 512) { const float* q[2] = { p[0] + pos, p[1] + pos }; an.process (q, ch, std::min (512, n - pos)); }
    return an.snapshot();
}
static Sig cat (const Sig& a, const Sig& b)
{
    Sig o = a; o.l.insert (o.l.end(), b.l.begin(), b.l.end()); o.r.insert (o.r.end(), b.r.begin(), b.r.end()); return o;
}
int main()
{
    for (double sr : { 44100.0, 48000.0, 96000.0 })
    {
        auto s = run (sr, gen (sr, 8.0, -23.0, 1000.0));
        std::printf ("sr %.0f: LUFS-I %.2f maxM %.2f maxS %.2f RMS %.2f\n", sr, s.lufsI, s.lufsMaxM, s.lufsMaxS, s.rmsMean);
        CHECK (near (s.lufsI, -23.0, 0.2), "LUFS-I 1 kHz -23 dBFS dual-mono = -23.0 (+-0.2)");
        CHECK (near (s.lufsMaxS, -23.0, 0.2) && near (s.lufsMaxM, -23.0, 0.2), "Momentary/Short-Term Max = -23");
        CHECK (near (s.rmsMean, -26.01, 0.1), "RMS-Mittel = Peak - 3.01");
        CHECK (near (s.samplePeak, -23.0, 0.1), "Sample-Peak");
    }
    { // Mono-Instanz entspricht Dual-Mono
        auto g = gen (48000, 6.0, -23.0, 1000.0);
        auto s = run (48000, g, 1);
        CHECK (near (s.lufsI, -23.0, 0.2), "Mono-Eingang: LUFS-I -23 (Dual-Mono-Aequivalent)");
        CHECK (s.corr == 1.f && s.widthPct == 0.f, "Mono: Korr 1, Breite 0");
    }
    { // Absolutes Gate: Stille + Ton
        Sig sil = gen (48000, 10.0, -200.0, 1000.0), t = gen (48000, 10.0, -23.0, 1000.0);
        auto s = run (48000, cat (sil, t));
        CHECK (near (s.lufsI, -23.0, 0.2), "Absolutes Gate: 10 s Stille ignoriert");
        CHECK (near (s.silencePct, 50.0, 3.0), "Stille-Anteil ~50 %");
        auto q = gen (48000, 10.0, -80.0, 1000.0); // unter -70 LUFS
        auto s2 = run (48000, cat (q, t));
        CHECK (near (s2.lufsI, -23.0, 0.2), "Absolutes Gate: -80 dB Material ignoriert");
    }
    { // Relatives Gate
        Sig loud = gen (48000, 10.0, -20.0, 1000.0), quiet = gen (48000, 10.0, -40.0, 1000.0), mid = gen (48000, 10.0, -25.0, 1000.0);
        auto s = run (48000, cat (loud, quiet));
        CHECK (near (s.lufsI, -20.0, 0.3), "Relatives Gate: -20 dB leiser Teil faellt raus");
        auto s2 = run (48000, cat (loud, mid));
        std::printf ("loud+mid: %.2f\n", s2.lufsI);
        CHECK (near (s2.lufsI, -22.0, 0.5), "Relatives Gate: -5 dB leiserer Teil zaehlt (~ -21.9)");
    }
    { // True-Peak: fs/4, 45 Grad -> Samples +-0.707, wahre Spitze 1.0
        const double sr = 48000.0; Sig s; s.l.resize (48000); s.r.resize (48000);
        for (size_t i = 0; i < s.l.size(); ++i) s.l[i] = s.r[i] = (float) std::sin (2.0 * M_PI * 12000.0 * i / sr + M_PI / 4.0);
        auto r = run (sr, s);
        std::printf ("TP: sample %.2f true %.2f\n", r.samplePeak, r.truePeak);
        CHECK (near (r.samplePeak, -3.01, 0.1), "Sample-Peak -3.01");
        CHECK (near (r.truePeak, 0.0, 0.3), "True-Peak ~ 0 dBTP (+-0.3)");
    }
    { // Korrelation / Breite
        auto a = run (48000, gen (48000, 3.0, -12.0, 1000.0, 0));
        auto b = run (48000, gen (48000, 3.0, -12.0, 1000.0, 1));
        auto c = run (48000, gen (48000, 3.0, -12.0, 1000.0, 2));
        std::printf ("corr %.3f %.3f %.3f width %.1f %.1f %.1f\n", a.corr, b.corr, c.corr, a.widthPct, b.widthPct, c.widthPct);
        CHECK (near (a.corr, 1.0, 0.01) && near (a.widthPct, 0, 0.5), "Korrelation +1, Breite 0 %");
        CHECK (near (b.corr, -1.0, 0.01) && near (b.widthPct, 100, 0.5), "Korrelation -1, Breite 100 %");
        CHECK (near (c.corr, 0.0, 0.02) && near (c.widthPct, 50, 1.0), "Korrelation 0, Breite 50 %");
    }
    { // DC und Clips
        Sig g = gen (48000, 2.0, -20.0, 1000.0);
        for (auto& v : g.l) v += 0.1f;
        auto s = run (48000, g);
        std::printf ("DC %.2f %%\n", s.dcPct);
        CHECK (near (s.dcPct, 10.0, 0.3), "DC-Offset 10 %");
        Sig c = gen (48000, 2.0, -30.0, 1000.0);
        for (size_t pos : { 5000u, 30000u, 70000u }) for (int k = 0; k < 5; ++k) c.l[pos + (size_t) k] = c.r[pos + (size_t) k] = 1.0f;
        auto sc = run (48000, c);
        CHECK (sc.clips == 3, "Clip-Zaehlung: 3 Ereignisse");
        CHECK (run (48000, gen (48000, 1.0, -6.0, 1000.0)).clips == 0, "Keine Clips bei -6 dBFS");
    }
    { // Baender
        auto s = run (48000, gen (48000, 4.0, -9.03, 1000.0));
        std::printf ("Baender %s\n", gs::bandsText (s).c_str());
        CHECK (near (s.band[4], -12.04, 0.7), "Band 1k: Sinus-RMS");
        CHECK (s.band[3] < s.band[4] - 5.0f && s.band[5] < s.band[4] - 5.0f, "Nachbarbaender >= 5 dB leiser");
        CHECK (s.band[0] < s.band[4] - 25.0f && s.band[7] < s.band[4] - 20.0f, "Fernbaender deutlich leiser");
    }
    { // Registry + Bericht
        auto& reg = gs::Registry::get();
        int a = reg.add(), b = reg.add(), c = reg.add();
        auto sn = run (48000, gen (48000, 4.0, -18.0, 1000.0));
        reg.setMeta (a, "Kick|1", "Kick"); reg.setMeta (b, "Master", "Master"); reg.setMeta (c, "Old", "FX");
        reg.update (a, sn); reg.update (b, sn); reg.update (c, sn);
        auto v = reg.all();
        CHECK (v.size() == 3 && v[0].active, "Registry: 3 Instanzen, aktiv");
        auto vi = reg.all (-1.0);
        CHECK (! vi[0].active, "Registry: inaktiv nach Timeout");
        reg.remove (c);
        CHECK (reg.all().size() == 2, "Registry: remove");
        auto t = gs::reportText (reg.all(), "2026-01-01 12:00");
        CHECK (t.rfind ("GAINSTAGE-REPORT v1", 0) == 0, "Bericht beginnt mit Kennung");
        CHECK (t.find ("Kick/1") != std::string::npos, "Trennzeichen im Namen bereinigt");
        auto only = reg.all(); only.erase (only.begin());
        CHECK (gs::reportText (only, "x").find ("Nur Master gefunden") != std::string::npos, "Nur-Master-Hinweis");
        CHECK (gs::reportText (reg.all (-1.0), "x").find ("[inaktiv]") != std::string::npos, "Inaktiv-Vermerk");
        CHECK (gs::reportJson (reg.all(), "x").find ("\"tracks\"") != std::string::npos, "JSON");
        CHECK (! gs::reportMarkdown (reg.all(), "x").empty(), "Markdown");
        if (std::getenv ("GS_WRITE_SAMPLE")) { std::FILE* f = std::fopen (std::getenv ("GS_WRITE_SAMPLE"), "w"); std::fputs (t.c_str(), f); std::fclose (f); }
        reg.remove (a); reg.remove (b);
    }
    std::printf (fails ? "\n%d FEHLER\n" : "\nALLE TESTS BESTANDEN\n", fails);
    return fails ? 1 : 0;
}
