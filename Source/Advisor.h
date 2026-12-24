// Mix-Coach: regelbasierter, offline arbeitender Berater (ohne JUCE).
// Zielwerte sind RICHTWERTE aus gaengiger Praxis, keine Gesetze und keine Studienergebnisse.
#pragma once
#include "Apply.h"
#include <cmath>

namespace gs
{
enum class Genre { Standard = 0, ReggaetonDembow, LatinPop, UrbanTrap, Afrobeats, Pop, HipHop, EDM };

struct GenreProfile
{
    const char* name;
    float vocLo, vocHi;     // Vocal RMS
    float lowLo, lowHi;     // Kick/Bass Peak
    float drumLo, drumHi;   // Drums RMS
    float beatLo, beatHi;   // Instrumental/Beat LUFS-I
    float mastLo, mastHi;   // Master LUFS-I
    float genLo, genHi;     // Synth/Gitarre/FX RMS
    float airDrop;          // 8 kHz darf maximal so viel unter den Mitten liegen
};

inline const GenreProfile& profile (Genre g)
{
    static const GenreProfile t[] = {
        { "Standard",          -18, -14, -10, -5, -24, -18, -18, -14, -14,  -9, -24, -16, -22 },
        { "Reggaeton/Dembow",  -17, -13,  -9, -5, -22, -17, -16, -12, -11,  -8, -23, -15, -22 },
        { "Latin Pop",         -18, -14, -10, -6, -23, -18, -17, -13, -12,  -9, -23, -16, -20 },
        { "Urban/Trap",        -17, -13,  -8, -4, -22, -17, -16, -12, -11,  -8, -23, -15, -22 },
        { "Afrobeats",         -18, -14, -10, -6, -23, -18, -17, -13, -12,  -9, -23, -16, -22 },
        { "Pop",               -18, -14, -10, -6, -24, -18, -17, -13, -13,  -9, -23, -16, -18 },
        { "Hip-Hop",           -17, -13,  -9, -5, -23, -18, -16, -12, -12,  -8, -23, -15, -22 },
        { "EDM",               -18, -14,  -8, -4, -22, -16, -15, -11, -11,  -8, -22, -14, -18 } };
    return t[(int) g];
}
constexpr int kNumGenres = 8;

enum class RecKind { Trim, MasterOut, Hint };

struct Recommendation
{
    int instanceId = -1;
    std::string track, code;
    int prio = 1;               // 3 = hoch, 2 = mittel, 1 = Info
    RecKind kind = RecKind::Hint;
    float valueDb = 0.f;        // Trim: relative Aenderung in dB (zum aktuellen Wert); Hint: Staerke der EQ-Aenderung
    std::string de, en;
};

inline float roundHalf (float x) { return std::floor (x * 2.0f + 0.5f) / 2.0f; }
inline bool okv (float v) { return v > -119.0f; }
inline std::string sgn (float v) { return fmt ("%+.1f", v); }

enum class Group { Vocal, Low, Drum, Beat, Master, Generic };
inline Group groupOf (const std::string& t)
{
    if (t == "Vocal Lead" || t == "Vocal Double/Adlib") return Group::Vocal;
    if (t == "Kick" || t == "Bass/808") return Group::Low;
    if (t == "Snare/Clap" || t == "HiHat/Perc" || t == "Drum-Bus") return Group::Drum;
    if (t == "Instrumental/Beat") return Group::Beat;
    if (t == "Master") return Group::Master;
    return Group::Generic;
}

inline std::vector<Recommendation> advise (const std::vector<InstanceInfo>& raw, Genre genre)
{
    const auto& P = profile (genre);
    const auto inst = normalizeNames (raw);
    std::vector<Recommendation> out;
    auto add = [&] (const InstanceInfo& i, const char* code, int prio, RecKind k, float v, std::string de, std::string en)
    {
        Recommendation r; r.instanceId = i.id; r.track = i.name; r.code = code; r.prio = prio; r.kind = k; r.valueDb = v;
        r.de = std::move (de); r.en = std::move (en); out.push_back (std::move (r));
    };

    for (auto& i : inst)
    {
        if (! i.active || ! i.snap.valid) continue;
        const auto& s = i.snap;
        const Group g = groupOf (i.type);
        const char* metric = "RMS"; float val = s.rmsMean, lo = P.genLo, hi = P.genHi; const char* code = "LEVEL_RMS";
        switch (g)
        {
            case Group::Vocal:  val = s.rmsMean; lo = P.vocLo; hi = P.vocHi; break;
            case Group::Low:    metric = "Peak"; code = "LEVEL_PEAK"; val = s.samplePeak; lo = P.lowLo; hi = P.lowHi; break;
            case Group::Drum:   val = s.rmsMean; lo = P.drumLo; hi = P.drumHi; break;
            case Group::Beat:   metric = "LUFS-I"; code = "LEVEL_LUFS"; val = s.lufsI; lo = P.beatLo; hi = P.beatHi; break;
            case Group::Master: metric = "LUFS-I"; code = "LEVEL_LUFS"; val = s.lufsI; lo = P.mastLo; hi = P.mastHi; break;
            case Group::Generic: break;
        }
        const bool isMaster = g == Group::Master;
        float delta = 0.f;
        if (okv (val) && (val < lo || val > hi)) delta = roundHalf ((lo + hi) * 0.5f - val);
        const RecKind kind = isMaster ? RecKind::MasterOut : RecKind::Trim;
        const std::string range = fmt ("%.0f", lo) + " bis " + fmt ("%.0f", hi);
        const std::string rangeEn = fmt ("%.0f", lo) + " to " + fmt ("%.0f", hi);

        if (isMaster && okv (s.truePeak) && s.truePeak > -1.0f)
        {
            const float d = roundHalf (-1.0f - s.truePeak - 0.25f); // leicht darunter
            add (i, "MASTER_TP", 3, kind, d,
                 "True-Peak " + num (s.truePeak) + " dBTP liegt ueber -1 dBTP: Master-Ausgang " + sgn (d) + " dB (oder Limiter-Ceiling auf -1 dBTP).",
                 "True peak " + num (s.truePeak) + " dBTP is above -1 dBTP: master output " + sgn (d) + " dB (or set limiter ceiling to -1 dBTP).");
        }
        else if (delta != 0.f)
        {
            float d = delta; bool limited = false;
            if (d > 0.f && okv (s.truePeak) && s.truePeak + d > -1.0f)
            { d = std::max (0.f, roundHalf (-1.0f - s.truePeak - 0.25f)); limited = true; }
            if (limited)
                add (i, "HEADROOM", 2, RecKind::Hint, delta,
                     metric + std::string (" ") + num (val) + " liegt unter dem Richtwert (" + range + "), aber der Peak laesst nur " + sgn (d)
                     + " dB zu: Dynamik mit Kompressor (Ratio 3:1, leicht) verringern statt nur Gain anzuheben.",
                     metric + std::string (" ") + num (val) + " is below the guide range (" + rangeEn + "), but the peak only allows " + sgn (d)
                     + " dB: reduce dynamics with a light compressor (3:1) instead of only raising gain.");
            if (! limited || d > 0.f)
                add (i, code, (std::fabs (d) >= 3.f ? 3 : 2), kind, d,
                     metric + std::string (" ") + num (val) + " ausserhalb Richtwert (" + range + "): " + (isMaster ? "Master-Ausgang " : "Trim ") + sgn (d) + " dB.",
                     metric + std::string (" ") + num (val) + " outside guide range (" + rangeEn + "): " + (isMaster ? "master output " : "trim ") + sgn (d) + " dB.");
        }
        if (g == Group::Vocal && okv (s.samplePeak) && s.samplePeak > -3.0f)
            add (i, "VOC_PEAK", 2, RecKind::Hint, 0.f,
                 "Peak " + num (s.samplePeak) + " dBFS ist hoch (Richtwert ca. -6): Kompressor, Ratio 3:1 leicht, oder De-Esser/Limiter.",
                 "Peak " + num (s.samplePeak) + " dBFS is high (guide about -6): light compressor (3:1) or de-esser/limiter.");
        if (s.corr < 0.f)
            add (i, "CORR_NEG", 3, RecKind::Hint, 0.f,
                 "Korrelation " + fmt ("%+.2f", s.corr) + ": Phasenproblem, Mono-Kompatibilitaet pruefen.",
                 "Correlation " + fmt ("%+.2f", s.corr) + ": phase problem, check mono compatibility.");
        else if (s.corr < 0.3f && s.widthPct > 0.f && i.type != "FX")
            add (i, "CORR_LOW", 2, RecKind::Hint, 0.f,
                 "Korrelation " + fmt ("%+.2f", s.corr) + " unter 0.3: Mono-Kompatibilitaet pruefen (Breite/Chorus/Delay).",
                 "Correlation " + fmt ("%+.2f", s.corr) + " below 0.3: check mono compatibility (width/chorus/delay).");
        if (s.dcPct > 0.5f)
            add (i, "DC", 2, RecKind::Hint, 0.f, "DC-Offset " + fmt ("%.2f", s.dcPct) + " %: Hochpass/DC-Filter einsetzen.",
                 "DC offset " + fmt ("%.2f", s.dcPct) + " %: insert a high-pass/DC filter.");
        if (s.clips > 0)
            add (i, "CLIP", 3, RecKind::Hint, (float) s.clips, std::to_string (s.clips) + " Clip-Ereignis(se) (>= -0.1 dBFS): Gain vor dieser Stelle senken.",
                 std::to_string (s.clips) + " clip event(s) (>= -0.1 dBFS): lower gain before this point.");
        if (okv (s.truePeak) && s.truePeak > -0.1f && ! isMaster)
            add (i, "TP_HOT", 2, RecKind::Hint, 0.f, "True-Peak " + num (s.truePeak) + " dBTP: Inter-Sample-Clipping moeglich.",
                 "True peak " + num (s.truePeak) + " dBTP: inter-sample clipping possible.");
        if (s.silencePct > 60.f)
            add (i, "SILENCE", 1, RecKind::Hint, 0.f, fmt ("%.0f", s.silencePct) + " % Stille: Messung evtl. nicht repraesentativ (zu kurz abgespielt?).",
                 fmt ("%.0f", s.silencePct) + " % silence: measurement may not be representative (played too briefly?).");

        if (okv (s.band[4]))
        {
            const float ref = (s.band[3] + s.band[4] + s.band[5]) / 3.0f;
            const bool lowType = (i.type == "Kick" || i.type == "Bass/808");
            const float excess = s.band[2] - ref;
            if (! lowType && excess > 6.f)
            {
                const float eq = excess < 9.f ? -2.f : -3.f;
                add (i, "MUD", 2, RecKind::Hint, eq,
                     "250 Hz liegt " + fmt ("%.0f", excess) + " dB ueber den Mitten (Matsch): EQ " + sgn (eq) + " dB bei 250 Hz, breit.",
                     "250 Hz is " + fmt ("%.0f", excess) + " dB above the mids (mud): EQ " + sgn (eq) + " dB at 250 Hz, wide.");
            }
            const bool airType = g == Group::Vocal || g == Group::Beat || g == Group::Master || i.type == "Synth/Keys" || i.type == "Gitarre" || i.type == "HiHat/Perc";
            if (airType && s.band[7] - ref < P.airDrop)
                add (i, "AIR", 1, RecKind::Hint, 2.f,
                     "Wenig Luft: 8 kHz liegt " + fmt ("%.0f", ref - s.band[7]) + " dB unter den Mitten: High-Shelf +2 dB ab 8-10 kHz.",
                     "Little air: 8 kHz is " + fmt ("%.0f", ref - s.band[7]) + " dB below the mids: high shelf +2 dB from 8-10 kHz.");
            if (lowType && s.band[0] - s.band[2] < -12.f)
                add (i, "LOW_THIN", 1, RecKind::Hint, 0.f, "Wenig Tiefbass (63 Hz) im Verhaeltnis zu 250 Hz.",
                     "Little sub (63 Hz) relative to 250 Hz.");
            if (g == Group::Vocal && std::max (s.band[5], s.band[6]) - ref < -8.f)
                add (i, "PRESENCE", 2, RecKind::Hint, 2.f,
                     "Wenig Praesenz (2-5 kHz): EQ +2 dB bei 3 kHz, breit.",
                     "Little presence (2-5 kHz): EQ +2 dB at 3 kHz, wide.");
        }
    }

    // Sitzungsregel: Kick und Bass/808 konkurrieren unter 100 Hz
    const InstanceInfo *kick = nullptr, *bass = nullptr;
    for (auto& i : inst)
    {
        if (! i.active || ! i.snap.valid) continue;
        if (! kick && i.type == "Kick") kick = &i;
        if (! bass && i.type == "Bass/808") bass = &i;
    }
    if (kick && bass && okv (kick->snap.band[0]) && okv (bass->snap.band[0]) && std::fabs (kick->snap.band[0] - bass->snap.band[0]) < 3.f)
        add (*bass, "LOW_CONFLICT", 2, RecKind::Hint, 0.f,
             "Kick und Bass/808 haben gleich viel Energie bei 63 Hz: Sidechain-Kompression am Bass oder EQ-Aufteilung (Kick ca. 50-60 Hz, Bass ab ca. 70 Hz).",
             "Kick and bass/808 carry equal energy at 63 Hz: sidechain the bass or split by EQ (kick around 50-60 Hz, bass from about 70 Hz).");

    std::stable_sort (out.begin(), out.end(), [] (const Recommendation& a, const Recommendation& b) { return a.prio > b.prio; });
    return out;
}

// Empfehlungen -> Plan fuer Trim/Master-Out (nur Pegel; EQ/Kompression bleiben Hinweise)
inline Plan planFromRecommendations (const std::vector<Recommendation>& recs)
{
    Plan p;
    for (size_t ri = 0; ri < recs.size(); ++ri)
    {
        const auto& r = recs[ri];
        if (r.kind == RecKind::Hint || r.valueDb == 0.f) continue;
        PlanItem it; it.recIndex = (int) ri; it.instanceId = r.instanceId; it.label = r.track;
        ParamState cur;
        if (! Registry::get().getParams (r.instanceId, cur)) continue;
        it.oldVals = cur;
        ApplyLine l; l.name = r.track; l.hint = r.de;
        if (r.kind == RecKind::Trim) { l.trim = std::clamp (cur.trimDb + r.valueDb, kTrimMin, kTrimMax); it.newTrim = *l.trim; it.newOut = cur.outDb; }
        else { l.out = std::clamp (cur.outDb + r.valueDb, kTrimMin, kTrimMax); it.newOut = *l.out; it.newTrim = cur.trimDb; l.isMaster = true; }
        it.line = l; it.status = ItemStatus::Found; it.checked = true;
        p.items.push_back (it);
    }
    return p;
}
} // namespace gs
