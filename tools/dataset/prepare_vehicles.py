#!/usr/bin/env python3
"""Cut `mobil` / `motor` classifier images out of Roboflow object-detection exports.

The camera model is a small image *classifier* (like the v4 person model), not FOMO, so every
vehicle box is turned into its own square crop, the way the v4 `orang` images were made.

Input : one or more Roboflow exports in **COCO JSON** format (folders holding
        `_annotations.coco.json` + images, e.g. train/ valid/ test/), for example
        https://universe.roboflow.com/isabinimam/vehicle-detection-ashiv
Output: OUT/mobil/*.jpg, OUT/motor/*.jpg   (square, --size px)
        OUT/manifest.csv                   (where every crop came from)
        OUT/report.md                      (counts, what was dropped and why)
        OUT/review_mobil.jpg, review_motor.jpg (contact sheets for the manual check)

Filters, chosen for a chest-high camera seeing a vehicle 0.5-3 m away:
  * class names: car/mobil/sedan/suv/... -> mobil, motorcycle/motor/motorbike -> motor
    (bus, truck, bicycle, person, plate ... are ignored)
  * box shorter than --min-box px (too small/far: no detail left at 48x48)
  * box height < --min-rel of the image height (far away traffic seen from CCTV)
  * box overlapping another vehicle box by IoU > --max-iou (crop would show two vehicles)
  * box cut by the image border on 2+ sides (mostly not the vehicle)
  * Roboflow augmentation copies (`name_jpg.rf.<hash>.jpg`): only one copy of each original is used
  * at most --per-image crops from one photo (otherwise one traffic jam fills the class)
Each kept box also gives a "close-up" crop (centre --closeup of the box) with probability
--closeup-prob, because at <= 1.2 m the camera only sees part of a car (bumper, door, wheel).

Example:
  python3 -m venv ~/.venvs/ts && ~/.venvs/ts/bin/pip install pillow
  ~/.venvs/ts/bin/python -I tools/dataset/prepare_vehicles.py \\
      --coco ~/Downloads/vehicle-detection-ashiv --out ~/Downloads/tuntun-vehicles
"""
import argparse
import csv
import hashlib
import json
import os
import random
import re
import sys

try:
    from PIL import Image, ImageDraw
except ImportError:  # pragma: no cover
    sys.exit("Pillow is needed: python3 -m venv ~/.venvs/ts && ~/.venvs/ts/bin/pip install pillow")

CLASSES = ["mobil", "motor"]
CLASS_WORDS = {
    "mobil": {"car", "cars", "mobil", "sedan", "suv", "van", "minibus", "pickup", "pick-up", "pick up", "taxi", "jeep"},
    "motor": {"motorcycle", "motorcycles", "motor", "motorbike", "motorbikes", "motor-bike", "sepeda motor", "scooter",
              "motorcyclist"},
}
# Sidewalk objects that are neither people nor vehicles: with --lainnya they become extra
# `lainnya` (never announced) examples, e.g. from Indonesian sidewalk datasets.
LAINNYA_WORDS = {"tiang", "pohon", "bollard", "bangku", "tempat sampah", "plang", "pilar", "pot", "pole", "tree",
                 "bench", "trash can", "trash bin", "sign", "pillar", "fence", "pagar", "hydrant", "pot bunga"}
PERSON_WORDS = {"person", "people", "orang", "human", "pedestrian", "manusia"}
RF_SUFFIX = re.compile(r"\.rf\.[0-9a-f]+$", re.IGNORECASE)


def class_of(name, lainnya=False):
    n = name.strip().lower().replace("_", " ")
    for cls, words in CLASS_WORDS.items():
        if n in words:
            return cls
    if lainnya and n in LAINNYA_WORDS:
        return "lainnya"
    return None


def active_classes(a):
    return CLASSES + (["lainnya"] if getattr(a, "lainnya", False) else [])


def original_key(file_name):
    """'IMG_12_jpg.rf.ab12.jpg' -> 'img_12_jpg': Roboflow augmented copies share this key."""
    stem = os.path.splitext(os.path.basename(file_name))[0]
    return RF_SUFFIX.sub("", stem).lower()


def iou(a, b):
    ax, ay, aw, ah = a
    bx, by, bw, bh = b
    ix = max(0.0, min(ax + aw, bx + bw) - max(ax, bx))
    iy = max(0.0, min(ay + ah, by + bh) - max(ay, by))
    inter = ix * iy
    union = aw * ah + bw * bh - inter
    return inter / union if union > 0 else 0.0


def covered(a, b):
    """Share of box a's area that lies inside box b (both [x, y, w, h])."""
    ix = max(0.0, min(a[0] + a[2], b[0] + b[2]) - max(a[0], b[0]))
    iy = max(0.0, min(a[1] + a[3], b[1] + b[3]) - max(a[1], b[1]))
    return ix * iy / (a[2] * a[3]) if a[2] * a[3] > 0 else 0.0


def border_sides(box, w, h, tol=2.0):
    x, y, bw, bh = box
    return sum([x <= tol, y <= tol, x + bw >= w - tol, y + bh >= h - tol])


def square_crop(box, w, h, pad):
    """Square around the box centre, side = longest box side * pad, shifted/clamped inside the image."""
    x, y, bw, bh = box
    side = min(max(bw, bh) * pad, w, h)
    cx, cy = x + bw / 2, y + bh / 2
    left = min(max(cx - side / 2, 0), w - side)
    top = min(max(cy - side / 2, 0), h - side)
    return (int(round(left)), int(round(top)), int(round(left + side)), int(round(top + side)))


def closeup_crop(box, frac):
    """Square on the centre `frac` of the box (part of the vehicle filling the frame)."""
    x, y, bw, bh = box
    side = min(bw, bh) * frac
    cx, cy = x + bw / 2, y + bh / 2
    return (int(round(cx - side / 2)), int(round(cy - side / 2)), int(round(cx + side / 2)), int(round(cy + side / 2)))


def coco_files(root):
    for dirpath, _, files in os.walk(root):
        for f in sorted(files):
            if f.endswith(".json") and "annotations" in f:
                yield os.path.join(dirpath, f)


def find_candidates(roots, a):
    """Returns (candidates, dropped-counter). Candidate: dict(cls, src, key, box, w, h, closeup)."""
    drop = {}

    def dropped(reason):
        drop[reason] = drop.get(reason, 0) + 1

    seen = set()
    rng = random.Random(a.seed)
    out = []
    for root in roots:
        for path in coco_files(root):
            with open(path) as f:
                coco = json.load(f)
            base = os.path.dirname(path)
            cats = {c["id"]: c["name"] for c in coco.get("categories", [])}
            anns = {}
            for an in coco.get("annotations", []):
                anns.setdefault(an["image_id"], []).append(an)
            for im in coco.get("images", []):
                src = os.path.join(base, im["file_name"])
                if not os.path.isfile(src):
                    dropped("image file missing")
                    continue
                key = original_key(im["file_name"])
                if key in seen:
                    dropped("augmented copy of an image already used")
                    continue
                seen.add(key)
                w, h = float(im["width"]), float(im["height"])
                boxes = [(class_of(cats.get(an["category_id"], ""), a.lainnya), [float(v) for v in an["bbox"]])
                         for an in anns.get(im["id"], [])]
                vehicles = [(c, b) for c, b in boxes if c]
                people = [[float(v) for v in an["bbox"]] for an in anns.get(im["id"], [])
                          if cats.get(an["category_id"], "").strip().lower() in PERSON_WORDS]
                named = people + [b for c, b in vehicles if c != "lainnya"]
                kept = []
                for i, (cls, box) in enumerate(vehicles):
                    if cls == "lainnya":
                        rect = square_crop(box, w, h, a.pad)
                        rect = [rect[0], rect[1], rect[2] - rect[0], rect[3] - rect[1]]
                        if any(covered(o, rect) > 0.2 for o in named):
                            dropped("lainnya crop shows a person/vehicle")
                            continue
                    elif cls == "mobil" and any(covered(box, p) > 0.3 for p in people):
                        dropped("car hidden behind a person")
                        continue
                    if min(box[2], box[3]) < a.min_box:
                        dropped("box too small (px)")
                    elif box[3] / h < a.min_rel:
                        dropped("vehicle too far (box height < min-rel)")
                    elif any(iou(box, o) > a.max_iou for j, (_, o) in enumerate(vehicles) if j != i):
                        dropped("overlaps another vehicle")
                    elif border_sides(box, w, h) >= 2:
                        dropped("cut by image border on 2+ sides")
                    else:
                        kept.append((cls, box))
                kept.sort(key=lambda cb: cb[1][2] * cb[1][3], reverse=True)
                if len(kept) > a.per_image:
                    for _ in kept[a.per_image:]:
                        dropped("more than per-image limit in one photo")
                    kept = kept[: a.per_image]
                for cls, box in kept:
                    out.append(dict(cls=cls, src=src, key=key, box=box, w=w, h=h, closeup=False))
                    if rng.random() < a.closeup_prob and min(box[2], box[3]) * a.closeup >= a.min_box:
                        out.append(dict(cls=cls, src=src, key=key, box=box, w=w, h=h, closeup=True))
    return out, drop


def write_crops(cands, a):
    rng = random.Random(a.seed)
    by_cls = {c: [x for x in cands if x["cls"] == c] for c in active_classes(a)}
    chosen = {}
    for c, items in by_cls.items():
        full = [x for x in items if not x["closeup"]]
        close = [x for x in items if x["closeup"]]
        rng.shuffle(full)
        rng.shuffle(close)
        n_close = min(len(close), int(round(a.per_class * a.closeup_share)))
        pick = close[:n_close] + full[: a.per_class - n_close]
        if len(pick) < a.per_class:  # not enough full crops: top up with more close-ups
            pick += close[n_close: n_close + a.per_class - len(pick)]
        chosen[c] = pick

    os.makedirs(a.out, exist_ok=True)
    rows, hashes = [], set()
    for c, items in chosen.items():
        d = os.path.join(a.out, c)
        os.makedirs(d, exist_ok=True)
        n = 0
        for x in items:
            with Image.open(x["src"]) as im:
                im = im.convert("RGB")
                rect = closeup_crop(x["box"], a.closeup) if x["closeup"] else square_crop(x["box"], im.width, im.height, a.pad)
                crop = im.crop(rect).resize((a.size, a.size), Image.BILINEAR)
            data = crop.tobytes()
            md5 = hashlib.md5(data).hexdigest()
            if md5 in hashes:
                continue
            hashes.add(md5)
            n += 1
            name = f"{c}.{'close' if x['closeup'] else 'full'}_{n:04d}.jpg"
            crop.save(os.path.join(d, name), quality=92)
            rows.append(dict(file=f"{c}/{name}", cls=c, kind="closeup" if x["closeup"] else "full",
                             source=x["src"], bbox=" ".join(f"{v:.0f}" for v in x["box"])))
    return rows


def contact_sheet(a, cls, cols=20, cell=64):
    d = os.path.join(a.out, cls)
    files = sorted(f for f in os.listdir(d) if f.endswith(".jpg"))
    if not files:
        return
    rows = (len(files) + cols - 1) // cols
    sheet = Image.new("RGB", (cols * cell, rows * (cell + 12)), "white")
    draw = ImageDraw.Draw(sheet)
    for i, f in enumerate(files):
        with Image.open(os.path.join(d, f)) as im:
            x, y = (i % cols) * cell, (i // cols) * (cell + 12)
            sheet.paste(im.resize((cell, cell)), (x, y))
            draw.text((x + 2, y + cell), f.split("_")[-1].split(".")[0], fill="black")
    sheet.save(os.path.join(a.out, f"review_{cls}.jpg"), quality=85)


def write_report(a, rows, cands, drop):
    with open(os.path.join(a.out, "manifest.csv"), "w", newline="") as f:
        w = csv.DictWriter(f, fieldnames=["file", "cls", "kind", "source", "bbox"])
        w.writeheader()
        w.writerows(rows)
    lines = ["# Dataset mobil / motor", "", "| Kelas | Full crop | Close-up | Total | Kandidat tersedia |",
             "|---|---:|---:|---:|---:|"]
    warnings = []
    for c in active_classes(a):
        full = sum(1 for r in rows if r["cls"] == c and r["kind"] == "full")
        close = sum(1 for r in rows if r["cls"] == c and r["kind"] == "closeup")
        avail = sum(1 for x in cands if x["cls"] == c)
        lines.append(f"| `{c}` | {full} | {close} | **{full + close}** | {avail} |")
        if full + close < a.per_class:
            warnings.append(f"`{c}` hanya {full + close} gambar (target {a.per_class}). Tambah dataset lain / foto ESP32-CAM.")
    lines += ["", "## Dibuang", "", "| Alasan | Jumlah |", "|---|---:|"]
    lines += [f"| {k} | {v} |" for k, v in sorted(drop.items(), key=lambda kv: -kv[1])]
    if warnings:
        lines += ["", "## Peringatan", ""] + [f"- {w}" for w in warnings]
    lines += ["", "## Cek manual (wajib)", "",
              "Buka `review_mobil.jpg` dan `review_motor.jpg`. Nomor di bawah tiap gambar = nomor file "
              "(`mobil.full_0042.jpg`). Hapus: crop yang isinya bukan kendaraan, salah kelas, terlalu blur/gelap, "
              "atau didominasi orang (pengendara motor boleh, asal motornya jelas)."]
    with open(os.path.join(a.out, "report.md"), "w") as f:
        f.write("\n".join(lines) + "\n")
    return "\n".join(lines)


def parse_args(argv=None):
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--coco", nargs="+", required=True, help="Roboflow COCO JSON export folder(s)")
    p.add_argument("--out", required=True)
    p.add_argument("--per-class", type=int, default=500)
    p.add_argument("--size", type=int, default=96, help="output side in px (model input is 48; keep extra for augmentation)")
    p.add_argument("--min-box", type=float, default=40, help="min box side in px")
    p.add_argument("--min-rel", type=float, default=0.12, help="min box height / image height")
    p.add_argument("--max-iou", type=float, default=0.30)
    p.add_argument("--per-image", type=int, default=3)
    p.add_argument("--pad", type=float, default=1.15, help="context around the box")
    p.add_argument("--closeup", type=float, default=0.6, help="close-up = centre fraction of the box")
    p.add_argument("--closeup-prob", type=float, default=0.5)
    p.add_argument("--closeup-share", type=float, default=0.25, help="share of close-ups in each class")
    p.add_argument("--lainnya", action="store_true",
                   help="also crop sidewalk objects (tiang, pohon, bollard, bangku, ...) as `lainnya`")
    p.add_argument("--seed", type=int, default=1)
    return p.parse_args(argv)


def main(argv=None):
    a = parse_args(argv)
    cands, drop = find_candidates(a.coco, a)
    rows = write_crops(cands, a)
    for c in active_classes(a):
        contact_sheet(a, c)
    print(write_report(a, rows, cands, drop))
    print(f"\nOutput: {a.out}")


if __name__ == "__main__":
    main()
