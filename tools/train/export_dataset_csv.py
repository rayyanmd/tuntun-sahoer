#!/usr/bin/env python3
"""Export the training dataset as labelled CSV files for the report.

Writes two files:
  <out>/dataset.csv          one row per image: file, label, label_id, split (train/test exactly as
                             train_classifier.py split it), data_type, source, source_url, license,
                             width, height
  <out>/dataset_summary.csv  image counts per source x label x split

  ~/.venvs/tstrain/bin/python -I tools/train/export_dataset_csv.py --data datasets/tuntun-dataset-v10 --out docs/dataset
"""
import argparse
import collections
import csv
import os
import sys

from PIL import Image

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
        w = csv.DictWriter(f, fieldnames=fields)
        w.writeheader()
        w.writerows(rows)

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
