#!/usr/bin/env python3
"""Export the training dataset as labelled CSV files for the report.

Writes:
  <out>/dataset.csv          one row per image: gambar (image file), label, split (train/test exactly as
                             train_classifier.py split it) -- the simple labelled CSV for the report
  <out>/dataset_detail.csv   the same rows plus label_id, data_type, source, source_url, license, size
  <out>/dataset_summary.csv  image counts per source x label x split
  <out>/contoh_dataset.jpg   example images per label (real ESP32-CAM photos first), for the report
  <out>/kolase_dataset_N.jpg collages, 2 labels per image, 96 random real photos per label (no synthetic)
  <out>/kolase_esp32cam.jpg  collage of every real ESP32-CAM photo

  ~/.venvs/tstrain/bin/python -I tools/train/export_dataset_csv.py --data datasets/tuntun-dataset-v10 --out docs/dataset
"""
import argparse
import collections
import csv
import os
import sys

from PIL import Image, ImageDraw, ImageFont

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import train_classifier as tc  # noqa: E402

# file-name prefix -> (data_type, source, url, license). First match wins, so specific prefixes come first.
SOURCES = [
    ("esp32_drive2_", ("real_esp32cam", "Foto asli ESP32-CAM tim (batch 2 dari 2 zip esp32cam-dataset)", "", "milik tim")),
    ("esp32_", ("real_esp32cam", "Foto asli ESP32-CAM tim (batch 1)", "", "milik tim")),
    ("trotoar_", ("public_dataset", "Roboflow riset-image/data-test_2-6-meter v6 (trotoar Indonesia)",
                  "https://universe.roboflow.com/riset-image/data-test_2-6-meter-3hc6h", "CC BY 4.0")),
    ("id_", ("public_dataset", "Roboflow isabinimam/vehicle-detection-ashiv v11 (kendaraan Indonesia)",
             "https://universe.roboflow.com/isabinimam/vehicle-detection-ashiv", "CC BY 4.0")),
    ("orang.rf_", ("public_dataset", "Roboflow object-detection-nsvxf/orang-nbo9x v2",
                   "https://universe.roboflow.com/object-detection-nsvxf/orang-nbo9x", "CC BY 4.0 (sumber video tidak jelas)")),
    ("lainnya.wall_", ("synthetic", "Tembok/lantai polos sintetis (gradien + noise)", "", "buatan sendiri")),
    ("", ("public_dataset", "COCO 2017 train", "https://cocodataset.org", "CC BY 4.0")),
]


def source_of(name):
    for prefix, info in SOURCES:
        if name.startswith(prefix):
            return info
    raise AssertionError("unreachable")


def example_sheet(a, rows, per_class=8, cell=128):
    """One row of example images per label; real ESP32-CAM photos first, then one per other source."""
    import random
    rng = random.Random(a.seed)
    font = ImageFont.load_default(size=18)
    small = ImageFont.load_default(size=11)
    left, top = 110, 34
    sheet = Image.new("RGB", (left + per_class * (cell + 6), top + len(a.classes) * (cell + 26)), "white")
    d = ImageDraw.Draw(sheet)
    d.text((8, 6), f"Contoh dataset ({len(rows)} gambar, {len(a.classes)} label)", fill="black", font=font)
    for li, c in enumerate(a.classes):
        mine = [r for r in rows if r["label"] == c]
        real = [r for r in mine if r["data_type"] == "real_esp32cam"]
        by_src = {}
        for r in mine:
            if r["data_type"] == "public_dataset":  # real photos only; synthetic walls are not shown
                by_src.setdefault(r["source"], []).append(r)
        pick = rng.sample(real, min(3, len(real)))
        pools = [rng.sample(v, len(v)) for v in by_src.values()]
        while len(pick) < per_class and any(pools):
            for pool in pools:
                if pool and len(pick) < per_class:
                    pick.append(pool.pop())
        y = top + li * (cell + 26)
        d.text((8, y + cell // 2 - 10), c, fill="black", font=font)
        for k, r in enumerate(pick):
            x = left + k * (cell + 6)
            with Image.open(os.path.join(a.data, r["file"])) as im:
                im = im.convert("RGB")
                s = min(im.size)
                l, t = (im.width - s) // 2, (im.height - s) // 2
                sheet.paste(im.crop((l, t, l + s, t + s)).resize((cell, cell)), (x, y))
            tag = "ESP32-CAM" if r["data_type"] == "real_esp32cam" else r["source"].split(" ")[0].replace("Roboflow", "Roboflow")
            d.text((x + 2, y + cell + 3), tag, fill="black", font=small)
    sheet.save(os.path.join(a.out, "contoh_dataset.jpg"), quality=90)


def _square(path, cell):
    with Image.open(path) as im:
        im = im.convert("RGB")
        s = min(im.size)
        l, t = (im.width - s) // 2, (im.height - s) // 2
        return im.crop((l, t, l + s, t + s)).resize((cell, cell))


def collage(a, rows, per_class=96, cols=16, cell=96, per_sheet=2):
    """kolase_dataset_N.jpg: `per_sheet` labels per image, `per_class` random real photos per label."""
    import random
    rng = random.Random(a.seed)
    font = ImageFont.load_default(size=20)
    band, gap = 30, 2
    class_rows = (per_class + cols - 1) // cols
    groups = [a.classes[i: i + per_sheet] for i in range(0, len(a.classes), per_sheet)]
    for old in os.listdir(a.out):
        if old.startswith("kolase_dataset") and old.endswith(".jpg"):
            os.remove(os.path.join(a.out, old))
    for gi, group in enumerate(groups, 1):
        width = cols * (cell + gap) + gap
        height = 44 + len(group) * (band + class_rows * (cell + gap))
        sheet = Image.new("RGB", (width, height), "white")
        d = ImageDraw.Draw(sheet)
        d.text((8, 10), f"Kolase dataset kamera Tuntun Sahoer ({gi}/{len(groups)}) - label: {', '.join(group)}",
               fill="black", font=font)
        y = 44
        for c in group:
            mine = [r for r in rows if r["label"] == c and r["data_type"] != "synthetic"]
            real = [r for r in mine if r["data_type"] == "real_esp32cam"]
            other = [r for r in mine if r["data_type"] != "real_esp32cam"]
            pick = rng.sample(real, min(len(real), per_class // 4)) + rng.sample(other, min(len(other), per_class))
            pick = pick[:per_class]
            rng.shuffle(pick)
            n = sum(1 for r in rows if r["label"] == c)
            d.text((8, y + 4), f"{c}  ({n} gambar, ditampilkan {len(pick)})", fill="black", font=font)
            y += band
            for k, r in enumerate(pick):
                sheet.paste(_square(os.path.join(a.data, r["file"]), cell),
                            (gap + (k % cols) * (cell + gap), y + (k // cols) * (cell + gap)))
            y += class_rows * (cell + gap)
        sheet.save(os.path.join(a.out, f"kolase_dataset_{gi}.jpg"), quality=85)

    real = [r for r in rows if r["data_type"] == "real_esp32cam"]
    if real:
        rcell, rcols = 160, 10
        rrows = (len(real) + rcols - 1) // rcols
        sheet = Image.new("RGB", (rcols * (rcell + gap) + gap, 44 + rrows * (rcell + gap)), "white")
        d = ImageDraw.Draw(sheet)
        d.text((8, 10), f"Foto asli ESP32-CAM (OV2640) - {len(real)} gambar", fill="black", font=font)
        for k, r in enumerate(real):
            sheet.paste(_square(os.path.join(a.data, r["file"]), rcell),
                        (gap + (k % rcols) * (rcell + gap), 44 + (k // rcols) * (rcell + gap)))
        sheet.save(os.path.join(a.out, "kolase_esp32cam.jpg"), quality=85)


def main(argv=None):
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--data", required=True)
    p.add_argument("--classes", nargs="+", default=["orang", "mobil", "motor", "lainnya"])
    p.add_argument("--out", required=True)
    p.add_argument("--val", type=float, default=0.2, help="same --val as training")
    p.add_argument("--seed", type=int, default=42, help="same --seed as training")
    a = p.parse_args(argv)

    train, val = tc.split(a.classes, a.data, a.val, a.seed)
    rows = []
    for split_name, items in (("train", train), ("test", val)):
        for path, ci in items:
            name = os.path.basename(path)
            data_type, source, url, lic = source_of(name)
            with Image.open(path) as im:
                w, h = im.size
            rows.append({"file": f"{a.classes[ci]}/{name}", "label": a.classes[ci], "label_id": ci,
                         "split": split_name, "data_type": data_type, "source": source, "source_url": url,
                         "license": lic, "width": w, "height": h})
    rows.sort(key=lambda r: (r["label_id"], r["file"]))

    os.makedirs(a.out, exist_ok=True)
    fields = ["file", "label", "label_id", "split", "data_type", "source", "source_url", "license", "width", "height"]
    with open(os.path.join(a.out, "dataset.csv"), "w", newline="") as f:
        w = csv.writer(f)
        w.writerow(["gambar", "label", "split"])
        w.writerows([r["file"], r["label"], r["split"]] for r in rows)
    with open(os.path.join(a.out, "dataset_detail.csv"), "w", newline="") as f:
        w = csv.DictWriter(f, fieldnames=fields)
        w.writeheader()
        w.writerows(rows)
    example_sheet(a, rows)
    collage(a, rows)

    count = collections.Counter((r["data_type"], r["source"], r["license"], r["label"], r["split"]) for r in rows)
    keys = sorted({k[:3] for k in count})
    with open(os.path.join(a.out, "dataset_summary.csv"), "w", newline="") as f:
        w = csv.writer(f)
        header = ["data_type", "source", "license"]
        for c in a.classes:
            header += [f"{c}_train", f"{c}_test"]
        w.writerow(header + ["total"])
        totals = collections.Counter()
        for k in keys:
            line, tot = list(k), 0
            for c in a.classes:
                for s in ("train", "test"):
                    n = count[k + (c, s)]
                    line.append(n)
                    totals[(c, s)] += n
                    tot += n
            w.writerow(line + [tot])
        w.writerow(["TOTAL", "", ""] + [totals[(c, s)] for c in a.classes for s in ("train", "test")]
                   + [sum(totals.values())])
    print(f"{len(rows)} rows -> {os.path.join(a.out, 'dataset.csv')} and dataset_summary.csv")


if __name__ == "__main__":
    main()
