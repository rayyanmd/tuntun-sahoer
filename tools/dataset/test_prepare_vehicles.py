"""Tests for prepare_vehicles.py (needs Pillow). Run: python -I -m unittest discover -s tools/dataset -v"""
import json
import os
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
try:
    from PIL import Image

    import prepare_vehicles as pv  # noqa: E402
except ImportError:  # pragma: no cover
    pv = None


def make_coco(root, images, categories=("car", "motorcycle", "bus")):
    """images: list of (file_name, w, h, [(category, [x, y, w, h]), ...])"""
    os.makedirs(root, exist_ok=True)
    cid = {n: i + 1 for i, n in enumerate(categories)}
    coco = {"categories": [{"id": i, "name": n} for n, i in cid.items()], "images": [], "annotations": []}
    for i, (fn, w, h, anns) in enumerate(images):
        coco["images"].append({"id": i + 1, "file_name": fn, "width": w, "height": h})
        Image.new("RGB", (w, h), (40 * i % 255, 120, 200)).save(os.path.join(root, fn))
        for name, box in anns:
            coco["annotations"].append({"id": len(coco["annotations"]) + 1, "image_id": i + 1,
                                        "category_id": cid[name], "bbox": box})
    with open(os.path.join(root, "_annotations.coco.json"), "w") as f:
        json.dump(coco, f)


@unittest.skipIf(pv is None, "Pillow not installed")
class Helpers(unittest.TestCase):
    def test_class_names(self):
        self.assertEqual(pv.class_of("Car"), "mobil")
        self.assertEqual(pv.class_of("mobil"), "mobil")
        self.assertEqual(pv.class_of("Motorcycle"), "motor")
        self.assertEqual(pv.class_of("sepeda_motor"), "motor")
        self.assertIsNone(pv.class_of("bus"))
        self.assertIsNone(pv.class_of("truck"))

    def test_roboflow_copies_share_key(self):
        self.assertEqual(pv.original_key("IMG_1_jpg.rf.abc123.jpg"), pv.original_key("img_1_jpg.rf.ffee99.jpg"))
        self.assertNotEqual(pv.original_key("IMG_1_jpg.rf.abc.jpg"), pv.original_key("IMG_2_jpg.rf.abc.jpg"))

    def test_square_crop_stays_inside(self):
        l, t, r, b = pv.square_crop([0, 0, 100, 50], 320, 240, 1.15)
        self.assertEqual((l, t), (0, 0))
        self.assertEqual(r - l, b - t)
        l, t, r, b = pv.square_crop([0, 0, 300, 200], 320, 240, 1.15)
        self.assertLessEqual(r, 320)
        self.assertLessEqual(b, 240)


@unittest.skipIf(pv is None, "Pillow not installed")
class EndToEnd(unittest.TestCase):
    def test_filters_and_output(self):
        with tempfile.TemporaryDirectory() as tmp:
            src, out = os.path.join(tmp, "rf", "train"), os.path.join(tmp, "out")
            make_coco(src, [
                ("a_jpg.rf.1.jpg", 320, 240, [("car", [50, 40, 150, 120])]),             # kept
                ("a_jpg.rf.2.jpg", 320, 240, [("car", [50, 40, 150, 120])]),             # augmented copy
                ("b.jpg", 320, 240, [("motorcycle", [100, 60, 80, 120])]),               # kept
                ("c.jpg", 320, 240, [("car", [10, 10, 20, 20])]),                        # too small
                ("d.jpg", 320, 240, [("car", [50, 50, 100, 100]), ("motorcycle", [60, 60, 100, 100])]),  # overlap
                ("e.jpg", 320, 240, [("bus", [20, 20, 200, 200])]),                      # not a class
                ("f.jpg", 320, 240, [("car", [0, 0, 320, 240])]),                        # cut on all sides
            ])
            pv.main(["--coco", os.path.dirname(src), "--out", out, "--per-class", "10", "--closeup-prob", "0"])
            self.assertEqual(sorted(os.listdir(os.path.join(out, "mobil"))), ["mobil.full_0001.jpg"])
            self.assertEqual(sorted(os.listdir(os.path.join(out, "motor"))), ["motor.full_0001.jpg"])
            with Image.open(os.path.join(out, "mobil", "mobil.full_0001.jpg")) as im:
                self.assertEqual(im.size, (96, 96))
            for f in ("manifest.csv", "report.md", "review_mobil.jpg", "review_motor.jpg"):
                self.assertTrue(os.path.isfile(os.path.join(out, f)), f)
            report = open(os.path.join(out, "report.md")).read()
            self.assertIn("augmented copy", report)
            self.assertIn("overlaps another vehicle", report)
            self.assertIn("box too small", report)


@unittest.skipIf(pv is None, "Pillow not installed")
class Lainnya(unittest.TestCase):
    def test_sidewalk_objects_only_with_flag(self):
        self.assertIsNone(pv.class_of("tiang"))
        self.assertEqual(pv.class_of("tiang", lainnya=True), "lainnya")
        self.assertEqual(pv.class_of("tempat_sampah", lainnya=True), "lainnya")
        self.assertEqual(pv.class_of("motor", lainnya=True), "motor")
        with tempfile.TemporaryDirectory() as tmp:
            src, out = os.path.join(tmp, "rf", "train"), os.path.join(tmp, "out")
            make_coco(src, [("a.jpg", 320, 240, [("pohon", [100, 20, 60, 180])]),
                            ("b.jpg", 320, 240, [("car", [50, 40, 150, 120])])], categories=("car", "pohon"))
            pv.main(["--coco", os.path.dirname(src), "--out", out, "--closeup-prob", "0", "--lainnya"])
            self.assertEqual(sorted(os.listdir(os.path.join(out, "lainnya"))), ["lainnya.full_0001.jpg"])
            self.assertEqual(sorted(os.listdir(os.path.join(out, "mobil"))), ["mobil.full_0001.jpg"])
            self.assertTrue(os.path.isfile(os.path.join(out, "review_lainnya.jpg")))


if __name__ == "__main__":
    unittest.main()
