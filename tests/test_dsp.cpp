#include "../Source/GainStageDSP.h"
#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif
#include <cstdio>
#include <vector>
#include <cmath>
static int fails = 0;
#define CHECK(cond, msg) do { if (!(cond)) { std::printf("FAIL: %s\n", msg); ++fails; } else std::printf("ok:   %s\n", msg); } while (0)
static std::vector<float> sine (double sr, double sec, double amp, double f = 1000.0)
{
    std::vector<float> v ((size_t) (sr * sec));
    for (size_t i = 0; i < v.size(); ++i) v[i] = (float) (amp * std::sin (2.0 * M_PI * f * i / sr));
    return v;
}
int main()
{
    const double sr = 48000.0;
    { // Meter
        gs::LevelMeter m; m.prepare (sr);
        auto s = sine (sr, 3.0, 0.5); const float* ch[1] = { s.data() };
        m.process (ch, 1, (int) s.size());
        std::printf("RMS %.2f dB, Peak %.2f dB\n", m.rmsDb(), m.maxPeakDb());
        CHECK (std::fabs (m.rmsDb() - (-9.03f)) < 0.15f, "Meter: Sinus 0.5 -> -9.03 dBFS RMS");
        CHECK (std::fabs (m.maxPeakDb() - (-6.02f)) < 0.05f, "Meter: Spitze -6.02 dBFS");
    }
    { // Stereo-Meter gleicher Pegel
        gs::LevelMeter m; m.prepare (sr);
        auto s = sine (sr, 3.0, 0.5); const float* ch[2] = { s.data(), s.data() };
        m.process (ch, 2, (int) s.size());
        CHECK (std::fabs (m.rmsDb() - (-9.03f)) < 0.15f, "Meter: Stereo identisch zu Mono");
    }
    { // Lernen
        gs::Learner L; L.prepare (sr); L.start();
        auto s = sine (sr, 4.0, 0.1); const float* ch[1] = { s.data() };
        L.process (ch, 1, (int) s.size());
        float meas = L.measuredDb(); float trim = gs::computeTrimDb (meas, -18.0f);
        std::printf("gemessen %.2f dB, trim %.2f dB\n", meas, trim);
        CHECK (L.hasResult(), "Lernen: Ergebnis vorhanden");
        CHECK (std::fabs (meas - (-23.01f)) < 0.1f, "Lernen: -23.01 dBFS RMS gemessen");
        CHECK (std::fabs (trim - 5.01f) < 0.15f, "Lernen: Trim +5 dB auf Ziel -18");
    }
    { // Stille wird ignoriert
        gs::Learner L; L.prepare (sr); L.start();
        std::vector<float> silence ((size_t) (sr * 3.0), 0.0f);
        auto s = sine (sr, 3.0, 0.1);
        const float* a[1] = { silence.data() }; const float* b[1] = { s.data() };
        L.process (a, 1, (int) silence.size()); L.process (b, 1, (int) s.size());
        CHECK (std::fabs (L.measuredDb() - (-23.01f)) < 0.1f, "Lernen: Stille unter Gate zaehlt nicht mit");
    }
    { // Nur Stille: kein Ergebnis
        gs::Learner L; L.prepare (sr); L.start();
        std::vector<float> silence ((size_t) (sr * 3.0), 0.0f); const float* a[1] = { silence.data() };
        L.process (a, 1, (int) silence.size());
        CHECK (! L.hasResult(), "Lernen: nur Stille liefert kein Ergebnis");
    }
    { // Begrenzung
        CHECK (gs::computeTrimDb (-80.0f, -18.0f) == 24.0f, "Trim begrenzt auf +24 dB");
        CHECK (gs::computeTrimDb (10.0f, -18.0f) == -24.0f, "Trim begrenzt auf -24 dB");
    }
    { // Automatisches Ende
        gs::Learner L; L.prepare (sr); L.start (-60.0f, 2.0f);
        auto s = sine (sr, 5.0, 0.1); const float* ch[1] = { s.data() };
        L.process (ch, 1, (int) s.size());
        CHECK (! L.isActive() && L.isDone(), "Lernen: stoppt automatisch nach Maximaldauer");
    }
    std::printf(fails ? "\n%d FEHLER\n" : "\nALLE TESTS BESTANDEN\n", fails);
    return fails ? 1 : 0;
}
