"""Tests for prepare_people.py (needs Pillow). Run: python -I -m unittest discover -s tools/dataset -v"""
import os
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
try:
    from PIL import Image

    import prepare_people as pp  # noqa: E402
    from test_prepare_vehicles import make_coco  # noqa: E402
except ImportError:  # pragma: no cover
    pp = None


@unittest.skipIf(pp is None, "Pillow not installed")
class People(unittest.TestCase):
    def run_on(self, images, *extra):
        tmp = tempfile.mkdtemp()
        make_coco(os.path.join(tmp, "rf", "train"), images, categories=("person", "car"))
        out = os.path.join(tmp, "out")
        pp.main(["--coco", os.path.join(tmp, "rf"), "--out", out, *extra])
        return sorted(os.listdir(os.path.join(out, "orang"))), out

    def test_filters(self):
        files, out = self.run_on([
            ("a_jpg.rf.1.jpg", 640, 640, [("person", [260, 100, 120, 400])]),  # kept
            ("a_jpg.rf.2.jpg", 640, 640, [("person", [260, 100, 120, 400])]),  # augmented copy
            ("b.jpg", 640, 640, [("person", [280, 500, 20, 60])]),            # too small / far
            ("c.jpg", 640, 640, [("person", [10, 100, 120, 400])]),            # at the edge
            ("d.jpg", 640, 640, [("person", [200, 100, 300, 300])]),          # not upright
            ("e.jpg", 640, 640, [("car", [200, 100, 100, 400])]),             # not a person
        ])
        self.assertEqual(files, ["orang.rf_0001.jpg"])
        report = open(os.path.join(out, "report.md")).read()
        for reason in ("augmented copy", "too small", "not near the image centre", "not upright"):
            self.assertIn(reason, report)

    def test_unstretch_widens_person(self):
        # 16:9 frame squeezed to 640x640: person looks 6x taller than wide; after 1.78x it is upright, not a pole
        files, _ = self.run_on([("a.jpg", 640, 640, [("person", [290, 100, 60, 400])])],
                               "--unstretch", "1.78", "--max-aspect", "4.0")
        self.assertEqual(len(files), 1)
        files, _ = self.run_on([("a.jpg", 640, 640, [("person", [290, 100, 60, 400])])], "--max-aspect", "4.0")
        self.assertEqual(files, [])  # without unstretch: aspect 6.7 > 4.0 -> dropped


if __name__ == "__main__":
    unittest.main()
