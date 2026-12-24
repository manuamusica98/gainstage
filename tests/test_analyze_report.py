import os, sys, unittest, json
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "tools"))
import analyze_report as ar

class T(unittest.TestCase):
    def setUp(self):
        self.text = open(os.path.join(HERE, "example_report.txt"), encoding="utf-8").read()
        self.tracks, self.notes = ar.parse_text(self.text)
        self.out = ar.analyze(self.tracks, self.notes)

    def test_parse(self):
        self.assertEqual(len(self.tracks), 5)
        self.assertEqual(self.tracks[0]["bands_db"]["250"], -27.0)
        self.assertEqual(self.tracks[0]["clips"], 2)

    def test_rules(self):
        o = self.out
        self.assertIn("Matsch", o)                 # Vocal: 250 Hz zu hoch
        self.assertIn("Wenig Luft", o)             # Vocal: 8 kHz zu leise
        self.assertIn("DC-Offset", o)              # Kick DC 0.8 %
        self.assertIn("Clip-Ereignis", o)
        self.assertIn("Korrelation +0.15 unter 0.3", o)  # Beat
        self.assertIn("ueber -1 dBTP", o)          # Master TP
        self.assertIn("zu laut", o)                # Master/Beat LUFS

    def test_ok_case(self):
        t = dict(name="V", type="Vocal Lead", active=True, rms=-16.0, peak=-6.0, true_peak=-5.5, lufs_i=-18.0,
                 correlation=1.0, width_pct=0.0, dc_pct=0.0, clips=0, silence_pct=0.0, bands_db={})
        lv = [l for l, _ in ar.analyze_track(t)]
        self.assertNotIn("WARNUNG", lv)
        self.assertIn("OK", lv)

    def test_json_and_only_master(self):
        d = {"tracks": [{"name": "M", "type": "Master", "lufs_i": -12.0, "true_peak": -1.5, "rms": -15, "peak": -3,
                         "correlation": 0.8, "width_pct": 10, "dc_pct": 0, "clips": 0, "silence_pct": 0, "bands_db": {}}],
             "sum": {"only_master": True}}
        tr, notes = ar.parse_any(json.dumps(d))
        o = ar.analyze(tr, notes)
        self.assertIn("Nur Master gefunden", o)
        self.assertIn("im Zielbereich", o)

    def test_bad_input(self):
        with self.assertRaises(ValueError):
            ar.parse_text("hallo")

    def test_roundtrip_cpp_format(self):
        p = os.path.join(HERE, "cpp_sample.txt")
        if os.path.exists(p):
            tr, _ = ar.parse_text(open(p, encoding="utf-8").read())
            self.assertGreaterEqual(len(tr), 1)

if __name__ == "__main__":
    unittest.main()
