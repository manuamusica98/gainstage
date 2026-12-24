#!/usr/bin/env python3
"""GainStage: liest einen GAINSTAGE-REPORT v1 (Text oder JSON) und gibt regelbasierte Vorschlaege je Spurtyp aus.
Aufruf: python analyze_report.py bericht.txt|bericht.json   (oder per stdin)"""
import json
import math
import re
import sys

BANDS = ["63", "125", "250", "500", "1k", "2k", "4k", "8k"]
DRUMS = {"Snare/Clap", "HiHat/Perc", "Drum-Bus"}
FLOOR = -119.0


def _f(s):
    try:
        return float(s)
    except ValueError:
        return None


def parse_text(text):
    """Gibt (tracks, notes) zurueck. tracks = Liste von dicts."""
    lines = [l.strip() for l in text.splitlines()]
    if not any(l.startswith("GAINSTAGE-REPORT") for l in lines):
        raise ValueError("Kennung 'GAINSTAGE-REPORT v1' fehlt")
    tracks, notes = [], []
    for l in lines:
        if l.startswith("HINWEIS:"):
            notes.append(l[8:].strip())
        if " | " not in l or l.startswith(("Name |", "Datum:", "SUMME:")):
            continue
        p = [x.strip() for x in l.split(" | ")]
        if len(p) < 13:
            continue
        name = p[0]
        active = "[inaktiv]" not in name
        name = name.replace("[inaktiv]", "").strip()
        bands = {}
        for m in re.finditer(r"(\d+k?):(-?\d+(?:\.\d+)?)", p[12]):
            bands[m.group(1)] = float(m.group(2))
        tracks.append(dict(name=name, type=p[1], active=active, lufs_i=_f(p[2]), rms=_f(p[3]), peak=_f(p[4]),
                           true_peak=_f(p[5]), plr=_f(p[6]), correlation=_f(p[7]), width_pct=_f(p[8]),
                           dc_pct=_f(p[9]), clips=int(float(p[10])), silence_pct=_f(p[11]), bands_db=bands))
    return tracks, notes


def parse_any(text):
    t = text.lstrip()
    if t.startswith("{"):
        d = json.loads(t)
        notes = []
        if d.get("sum", {}).get("only_master"):
            notes.append("Nur Master gefunden: Bericht enthaelt nur die Summe.")
        tracks = []
        for x in d.get("tracks", []):
            x = dict(x)
            x["active"] = x.get("active", True)
            x["name"] = x.get("name", "?").replace("[inaktiv]", "").strip()
            tracks.append(x)
        return tracks, notes
    return parse_text(text)


GENRES = ["Standard", "Reggaeton/Dembow", "Latin Pop", "Urban/Trap", "Afrobeats", "Pop", "Hip-Hop", "EDM"]
# Richtwerte aus gaengiger Praxis, keine Gesetze. Reihenfolge wie in Source/Advisor.h:
# voc, low(Peak), drum, beat(LUFS), master(LUFS), generic(RMS) je (lo, hi); airDrop
PROFILES = [
    (( -18, -14), (-10, -5), (-24, -18), (-18, -14), (-14,  -9), (-24, -16), -22),
    (( -17, -13), ( -9, -5), (-22, -17), (-16, -12), (-11,  -8), (-23, -15), -22),
    (( -18, -14), (-10, -6), (-23, -18), (-17, -13), (-12,  -9), (-23, -16), -20),
    (( -17, -13), ( -8, -4), (-22, -17), (-16, -12), (-11,  -8), (-23, -15), -22),
    (( -18, -14), (-10, -6), (-23, -18), (-17, -13), (-12,  -9), (-23, -16), -22),
    (( -18, -14), (-10, -6), (-24, -18), (-17, -13), (-13,  -9), (-23, -16), -18),
    (( -17, -13), ( -9, -5), (-23, -18), (-16, -12), (-12,  -8), (-23, -15), -22),
    (( -18, -14), ( -8, -4), (-22, -16), (-15, -11), (-11,  -8), (-22, -14), -18),
]
VOCAL = ("Vocal Lead", "Vocal Double/Adlib")
LOW = ("Kick", "Bass/808")
DRUM = ("Snare/Clap", "HiHat/Perc", "Drum-Bus")
AIR_TYPES = VOCAL + ("Instrumental/Beat", "Master", "Synth/Keys", "Gitarre", "HiHat/Perc")


def _ok(v):
    return v is not None and v > FLOOR


def round_half(x):
    return math.floor(x * 2.0 + 0.5) / 2.0


def f1(v):
    return "%.1f" % v


def advise(tracks, genre=0):
    """Gibt Liste von dicts (track, code, prio, kind, value, text) zurueck; identische Regeln wie Source/Advisor.h.
    kind: 0 Trim, 1 MasterOut, 2 Hinweis."""
    voc, low, drum, beat, mast, gen, air_drop = PROFILES[genre]
    out = []
    names, seen = [], []
    for t in tracks:
        base = t["name"] or t["type"] or "Spur"
        cand, k = base, 1
        while cand in seen:
            k += 1
            cand = "%s #%d" % (base, k)
        seen.append(cand)
        names.append(cand)

    def add(t, name, code, prio, kind, value, text):
        out.append(dict(track=name, code=code, prio=prio, kind=kind, value=value, text=text))

    for t, name in zip(tracks, names):
        if not t.get("active", True):
            continue
        typ = t["type"]
        rms, peak, tp, lufs = t.get("rms"), t.get("peak"), t.get("true_peak"), t.get("lufs_i")
        if typ in VOCAL:
            metric, val, (lo, hi), code = "RMS", rms, voc, "LEVEL_RMS"
        elif typ in LOW:
            metric, val, (lo, hi), code = "Peak", peak, low, "LEVEL_PEAK"
        elif typ in DRUM:
            metric, val, (lo, hi), code = "RMS", rms, drum, "LEVEL_RMS"
        elif typ == "Instrumental/Beat":
            metric, val, (lo, hi), code = "LUFS-I", lufs, beat, "LEVEL_LUFS"
        elif typ == "Master":
            metric, val, (lo, hi), code = "LUFS-I", lufs, mast, "LEVEL_LUFS"
        else:
            metric, val, (lo, hi), code = "RMS", rms, gen, "LEVEL_RMS"
        is_master = typ == "Master"
        delta = 0.0
        if _ok(val) and (val < lo or val > hi):
            delta = round_half((lo + hi) * 0.5 - val)
        kind = 1 if is_master else 0
        if is_master and _ok(tp) and tp > -1.0:
            d = round_half(-1.0 - tp - 0.25)
            add(t, name, "MASTER_TP", 3, kind, d, f"True-Peak {tp:.1f} dBTP liegt ueber -1 dBTP: Master-Ausgang {d:+.1f} dB (oder Limiter-Ceiling auf -1 dBTP).")
        elif delta != 0.0:
            d, limited = delta, False
            if d > 0 and _ok(tp) and tp + d > -1.0:
                d, limited = max(0.0, round_half(-1.0 - tp - 0.25)), True
            if limited:
                add(t, name, "HEADROOM", 2, 2, delta, f"{metric} {val:.1f} unter Richtwert ({lo:.0f} bis {hi:.0f}), Peak erlaubt nur {d:+.1f} dB: Dynamik mit Kompressor (Ratio 3:1, leicht) verringern.")
            if not limited or d > 0:
                add(t, name, code, 3 if abs(d) >= 3 else 2, kind, d, f"{metric} {val:.1f} ausserhalb Richtwert ({lo:.0f} bis {hi:.0f}): {'Master-Ausgang' if is_master else 'Trim'} {d:+.1f} dB.")
        if typ in VOCAL and _ok(peak) and peak > -3.0:
            add(t, name, "VOC_PEAK", 2, 2, 0.0, f"Peak {peak:.1f} dBFS ist hoch (Richtwert ca. -6): Kompressor, Ratio 3:1 leicht, oder De-Esser/Limiter.")
        c = t.get("correlation")
        if c is not None and c < 0:
            add(t, name, "CORR_NEG", 3, 2, 0.0, f"Korrelation {c:+.2f}: Phasenproblem, Mono-Kompatibilitaet pruefen.")
        elif c is not None and c < 0.3 and (t.get("width_pct") or 0) > 0 and typ != "FX":
            add(t, name, "CORR_LOW", 2, 2, 0.0, f"Korrelation {c:+.2f} unter 0.3: Mono-Kompatibilitaet pruefen (Breite/Chorus/Delay).")
        if (t.get("dc_pct") or 0) > 0.5:
            add(t, name, "DC", 2, 2, 0.0, f"DC-Offset {t['dc_pct']:.2f} %: Hochpass/DC-Filter einsetzen.")
        if (t.get("clips") or 0) > 0:
            add(t, name, "CLIP", 3, 2, float(t["clips"]), f"{t['clips']} Clip-Ereignis(se) (>= -0.1 dBFS): Gain vor dieser Stelle senken.")
        if _ok(tp) and tp > -0.1 and not is_master:
            add(t, name, "TP_HOT", 2, 2, 0.0, f"True-Peak {tp:.1f} dBTP: Inter-Sample-Clipping moeglich.")
        if (t.get("silence_pct") or 0) > 60:
            add(t, name, "SILENCE", 1, 2, 0.0, f"{t['silence_pct']:.0f} % Stille: Messung evtl. nicht repraesentativ.")
        b = t.get("bands_db") or {}
        if all(k in b for k in BANDS) and _ok(b["1k"]):
            ref = (b["500"] + b["1k"] + b["2k"]) / 3.0
            low_type = typ in LOW
            excess = b["250"] - ref
            if not low_type and excess > 6:
                eq = -2.0 if excess < 9 else -3.0
                add(t, name, "MUD", 2, 2, eq, f"250 Hz liegt {excess:.0f} dB ueber den Mitten (Matsch): EQ {eq:+.1f} dB bei 250 Hz, breit.")
            if typ in AIR_TYPES and b["8k"] - ref < air_drop:
                add(t, name, "AIR", 1, 2, 2.0, f"Wenig Luft: 8 kHz liegt {ref - b['8k']:.0f} dB unter den Mitten: High-Shelf +2 dB ab 8-10 kHz.")
            if low_type and b["63"] - b["250"] < -12:
                add(t, name, "LOW_THIN", 1, 2, 0.0, "Wenig Tiefbass (63 Hz) im Verhaeltnis zu 250 Hz.")
            if typ in VOCAL and max(b["2k"], b["4k"]) - ref < -8:
                add(t, name, "PRESENCE", 2, 2, 2.0, "Wenig Praesenz (2-5 kHz): EQ +2 dB bei 3 kHz, breit.")

    kick = bass = None
    for t, name in zip(tracks, names):
        if not t.get("active", True):
            continue
        if kick is None and t["type"] == "Kick":
            kick = t
        if bass is None and t["type"] == "Bass/808":
            bass, bass_name = t, name
    if kick and bass and _ok((kick.get("bands_db") or {}).get("63")) and _ok((bass.get("bands_db") or {}).get("63")) \
            and abs(kick["bands_db"]["63"] - bass["bands_db"]["63"]) < 3:
        add(bass, bass_name, "LOW_CONFLICT", 2, 2, 0.0, "Kick und Bass/808 haben gleich viel Energie bei 63 Hz: Sidechain am Bass oder EQ-Aufteilung (Kick ca. 50-60 Hz, Bass ab ca. 70 Hz).")
    out.sort(key=lambda r: -r["prio"])  # stabil
    return out


def canonical(recs):
    return ["%s|%s|%d|%d|%s" % (r["track"], r["code"], r["prio"], r["kind"], f1(r["value"])) for r in recs]


def analyze(tracks, notes=(), genre=0):
    recs = advise(tracks, genre)
    lines = [f"Genre-Profil: {GENRES[genre]} (Richtwerte, keine Gesetze)"]
    by = {}
    for r in recs:
        by.setdefault(r["track"], []).append(r)
    for t in tracks:
        if not t.get("active", True):
            lines.append(f"== {t['name']} ({t['type']})  [inaktiv, uebersprungen]")
    for name, rs in by.items():
        lines.append(f"== {name}")
        for r in rs:
            lines.append(f"  [{('', 'INFO', 'HINWEIS', 'WARNUNG')[r['prio']]}] {r['text']}")
    if not recs:
        lines.append("Keine Auffaelligkeiten.")
    non_master = [t for t in tracks if t.get("active", True) and t["type"] != "Master"]
    if tracks and not non_master:
        lines.append("== Session\n  [HINWEIS] Nur Master gefunden: Bericht enthaelt nur die Summe. "
                     "Fuer Spuren-Analyse GainStage auf jede Spur oder Gruppe als ersten Insert setzen.")
    return "\n".join(lines)


def analyze_track(t):
    """Kompatibel zu frueher: Liste (stufe, text) fuer eine Spur."""
    return [(("OK", "INFO", "HINWEIS", "WARNUNG")[r["prio"]], r["text"]) for r in advise([t], 0)]


def main(argv):
    import argparse
    ap = argparse.ArgumentParser(description="GainStage Berichtsauswertung (offline)")
    ap.add_argument("datei", nargs="?")
    ap.add_argument("--genre", default="Standard", help="; ".join(GENRES))
    ap.add_argument("--codes", action="store_true", help="kanonische Ausgabe fuer Paritaetstest")
    a = ap.parse_args(argv[1:])
    genre = next((i for i, g in enumerate(GENRES) if g.lower() == a.genre.lower()), None)
    if genre is None:
        try:
            genre = int(a.genre)
        except ValueError:
            ap.error("unbekanntes Genre")
    text = open(a.datei, encoding="utf-8").read() if a.datei else sys.stdin.read()
    tracks, notes = parse_any(text)
    if a.codes:
        print("\n".join(canonical(advise(tracks, genre))))
    else:
        print(analyze(tracks, notes, genre))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
