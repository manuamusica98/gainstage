#!/usr/bin/env python3
"""GainStage: liest einen GAINSTAGE-REPORT v1 (Text oder JSON) und gibt regelbasierte Vorschlaege je Spurtyp aus.
Aufruf: python analyze_report.py bericht.txt|bericht.json   (oder per stdin)"""
import json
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


def _ok(v):
    return v is not None and v > FLOOR


def analyze_track(t):
    """Liefert Liste (stufe, text); stufe in {'OK','HINWEIS','WARNUNG'}."""
    out = []
    typ, rms, peak, tp, lufs = t["type"], t.get("rms"), t.get("peak"), t.get("true_peak"), t.get("lufs_i")

    def rng(label, val, lo, hi, unit="dB"):
        if not _ok(val):
            return
        if val < lo:
            out.append(("HINWEIS", f"{label} {val:.1f} {unit} ist zu leise (Ziel {lo:.0f} bis {hi:.0f}); ca. {lo - val:+.1f} dB anheben."))
        elif val > hi:
            out.append(("HINWEIS", f"{label} {val:.1f} {unit} ist zu laut (Ziel {lo:.0f} bis {hi:.0f}); ca. {hi - val:+.1f} dB absenken."))
        else:
            out.append(("OK", f"{label} {val:.1f} {unit} im Zielbereich ({lo:.0f} bis {hi:.0f})."))

    if typ in ("Vocal Lead", "Vocal Double/Adlib"):
        rng("RMS", rms, -18, -14)
        if _ok(peak) and peak > -3:
            out.append(("WARNUNG", f"Peak {peak:.1f} dBFS ist hoch (Ziel ca. -6); Kompressor/Limiter oder Gain senken."))
        elif _ok(peak):
            rng("Peak", peak, -9, -4)
    elif typ in ("Kick", "Bass/808"):
        rng("Peak", peak, -10, -5)
    elif typ in DRUMS:
        rng("RMS", rms, -24, -18)
        if typ == "Drum-Bus" and _ok(peak) and peak > -3:
            out.append(("HINWEIS", f"Drum-Bus Peak {peak:.1f} dBFS: wenig Reserve fuer die Summe."))
    elif typ == "Instrumental/Beat":
        rng("LUFS-I", lufs, -18, -14, "LUFS")
    elif typ == "Master":
        rng("LUFS-I", lufs, -14, -9, "LUFS")
        if _ok(tp) and tp > -1.0:
            out.append(("WARNUNG", f"True-Peak {tp:.1f} dBTP liegt ueber -1 dBTP; Limiter-Ceiling auf -1 dBTP setzen."))
        elif _ok(tp):
            out.append(("OK", f"True-Peak {tp:.1f} dBTP ist <= -1 dBTP."))
    else:  # Synth/Keys, Gitarre, FX: allgemeine Heuristik
        rng("RMS", rms, -24, -16)

    c = t.get("correlation")
    if c is not None and c < 0:
        out.append(("WARNUNG", f"Korrelation {c:+.2f}: Phasenprobleme, Mono-Kompatibilitaet pruefen."))
    elif c is not None and c < 0.3 and typ not in ("FX",) and (t.get("width_pct") or 0) > 0:
        out.append(("WARNUNG", f"Korrelation {c:+.2f} unter 0.3: Mono-Kompatibilitaet pruefen (Breite/Chorus/Delay)."))
    if (t.get("dc_pct") or 0) > 0.5:
        out.append(("WARNUNG", f"DC-Offset {t['dc_pct']:.2f} %: Hochpass/DC-Filter einsetzen."))
    if (t.get("clips") or 0) > 0:
        out.append(("WARNUNG", f"{t['clips']} Clip-Ereignis(se) (>= -0.1 dBFS): Gain vor dieser Stelle senken."))
    if _ok(tp) and tp > -0.1 and typ != "Master":
        out.append(("WARNUNG", f"True-Peak {tp:.1f} dBTP: Inter-Sample-Clipping moeglich."))
    if (t.get("silence_pct") or 0) > 60:
        out.append(("HINWEIS", f"{t['silence_pct']:.0f} % Stille: Messung evtl. nicht repraesentativ (zu kurz abgespielt?)."))

    b = t.get("bands_db") or {}
    if all(k in b for k in BANDS) and _ok(b["1k"]):
        ref = sum(b[k] for k in ("500", "1k", "2k")) / 3.0
        if typ not in ("Kick", "Bass/808") and b["250"] - ref > 6:
            out.append(("HINWEIS", f"250 Hz liegt {b['250'] - ref:.0f} dB ueber den Mitten: Matsch, ggf. 200-300 Hz absenken."))
        if typ in ("Vocal Lead", "Vocal Double/Adlib", "Synth/Keys", "Gitarre", "Instrumental/Beat", "Master", "HiHat/Perc") \
                and b["8k"] - ref < -22:
            out.append(("HINWEIS", f"Wenig Luft: 8 kHz liegt {ref - b['8k']:.0f} dB unter den Mitten; ggf. High-Shelf ab 8-10 kHz."))
        if typ in ("Kick", "Bass/808") and b["63"] - b["250"] < -12:
            out.append(("HINWEIS", "Wenig Tiefbass (63 Hz) im Verhaeltnis zu 250 Hz."))
    return out


def analyze(tracks, notes=()):
    lines = []
    active = [t for t in tracks if t["active"]]
    for t in tracks:
        lines.append(f"== {t['name']} ({t['type']})" + ("" if t["active"] else "  [inaktiv, uebersprungen]"))
        if not t["active"]:
            continue
        for lvl, txt in analyze_track(t):
            lines.append(f"  [{lvl}] {txt}")
    non_master = [t for t in active if t["type"] != "Master"]
    if tracks and not non_master:
        lines.append("== Session\n  [HINWEIS] Nur Master gefunden: Bericht enthaelt nur die Summe. "
                     "Fuer Spuren-Analyse GainStage auf jede Spur oder Gruppe als ersten Insert setzen.")
    for n in notes:
        if "inaktiv" in n:
            lines.append(f"  (Hinweis aus Bericht: {n})")
    return "\n".join(lines)


def main(argv):
    text = open(argv[1], encoding="utf-8").read() if len(argv) > 1 else sys.stdin.read()
    tracks, notes = parse_any(text)
    print(analyze(tracks, notes))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
