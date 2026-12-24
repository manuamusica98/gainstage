"""Paritaet: Python-Regeln (tools/analyze_report.py) == C++ Advisor (Source/Advisor.h) fuer alle Genre-Profile."""
import os, random, subprocess, sys, tempfile, unittest, shutil
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "tools"))
import analyze_report as ar

TYPES = ["Vocal Lead", "Vocal Double/Adlib", "Kick", "Snare/Clap", "HiHat/Perc", "Bass/808", "Synth/Keys", "Gitarre",
         "FX", "Drum-Bus", "Instrumental/Beat", "Master"]

def make_report(rng):
    lines = ["GAINSTAGE-REPORT v1", "Datum: x | Spuren: 0 | Messung", "Name | Typ | LUFS-I | RMS | Peak | TP | PLR | Korr | Breite% | DC% | Clips | Stille% | Baender(dBFS)"]
    for k in range(rng.randint(3, 10)):
        typ = rng.choice(TYPES)
        rms = rng.uniform(-40, -6); peak = rms + rng.uniform(3, 18); tp = peak + rng.uniform(0, 1.5)
        lufs = rms + rng.uniform(-2, 2)
        base = rng.uniform(-50, -20)
        bands = " ".join("%s:%.1f" % (b, base + rng.uniform(-12, 12)) for b in ar.BANDS)
        lines.append(" | ".join([rng.choice(["Vox", "Kick", "Snare", "Vox", "Bus"]) + ("" if rng.random() < .5 else " x"), typ,
            "%.1f" % lufs, "%.1f" % rms, "%.1f" % peak, "%.1f" % tp, "%.1f" % (tp - lufs), "%+.2f" % rng.uniform(-0.5, 1),
            "%.1f" % rng.uniform(0, 80), "%.2f" % rng.choice([0, 0, 0.8]), str(rng.choice([0, 0, 3])), "%.1f" % rng.choice([0, 0, 70]), bands]))
    lines.append("ENDE")
    return "\n".join(lines) + "\n"

class Parity(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cc = shutil.which("g++") or shutil.which("c++") or shutil.which("clang++")
        if not cc:
            raise unittest.SkipTest("kein C++-Compiler")
        cls.tmp = tempfile.mkdtemp()
        cls.exe = os.path.join(cls.tmp, "advisor_cli")
        subprocess.check_call([cc, "-std=c++17", "-o", cls.exe, os.path.join(HERE, "advisor_cli.cpp")])

    def test_parity(self):
        rng = random.Random(1234)
        reports = [open(os.path.join(HERE, "example_report.txt"), encoding="utf-8").read()] + [make_report(rng) for _ in range(60)]
        n = 0
        for idx, text in enumerate(reports):
            path = os.path.join(self.tmp, "r%d.txt" % idx)
            open(path, "w", encoding="utf-8").write(text)
            tracks, _ = ar.parse_text(text)
            for g in range(len(ar.GENRES)):
                cpp = subprocess.check_output([self.exe, path, str(g)], text=True).strip().splitlines()
                py = ar.canonical(ar.advise(tracks, g))
                self.assertEqual(cpp, py, "Bericht %d Genre %d" % (idx, g))
                n += len(py)
        self.assertGreater(n, 200)

if __name__ == "__main__":
    unittest.main()
