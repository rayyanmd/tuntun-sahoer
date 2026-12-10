#!/usr/bin/env python3
"""Cut `orang` classifier images out of a person-detection export (Roboflow/COCO JSON).

Same idea as prepare_vehicles.py, with the filters used for the v8 COCO `orang` crops: keep people
that look like someone standing in front of a chest-high camera.
  * box height >= --min-rel of the image (near, not a far crowd) and >= --min-box px
  * upright: height / width between --min-aspect and --max-aspect
  * box centre inside the middle --centre of the image width
  * not overlapping another person by IoU > --max-iou (crowds give mixed crops)
  * Roboflow augmentation copies (`name_jpg.rf.<hash>.jpg`): one copy per original image
  * at most --per-image people from one photo
Output: OUT/orang/orang.<tag>_NNNN.jpg (square, --size px), OUT/manifest.csv, OUT/report.md, OUT/review_orang.jpg

  ~/.venvs/ts/bin/python -I tools/dataset/prepare_people.py --coco datasets/raw/orang-nbo9x --out datasets/crops/orang-nbo9x
"""
import argparse
import csv
import json
import os
import random
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from prepare_vehicles import Image, coco_files, contact_sheet, iou, original_key, square_crop  # noqa: E402

PERSON_WORDS = {"person", "people", "orang", "human", "pedestrian", "manusia"}


def main(argv=None):
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--coco", nargs="+", required=True)
    p.add_argument("--out", required=True)
    p.add_argument("--tag", default="rf", help="file name tag, e.g. orang.rf_0001.jpg")
    p.add_argument("--per-class", type=int, default=600)
    p.add_argument("--size", type=int, default=96)
    p.add_argument("--min-box", type=float, default=60)
    p.add_argument("--min-rel", type=float, default=0.35)
    p.add_argument("--min-aspect", type=float, default=1.3)
    p.add_argument("--max-aspect", type=float, default=4.0)
    p.add_argument("--centre", type=float, default=0.7, help="box centre must be in the middle fraction of the width")
    p.add_argument("--max-iou", type=float, default=0.25)
    p.add_argument("--per-image", type=int, default=2)
    p.add_argument("--pad", type=float, default=1.05)
    p.add_argument("--unstretch", type=float, default=1.0,
                   help="undo Roboflow 'Stretch to' resizing: widen images by this factor before cropping "
                        "(16:9 video squeezed to 640x640 -> 1.78)")
    p.add_argument("--seed", type=int, default=1)
    a = p.parse_args(argv)

    drop, cands, seen = {}, [], set()

    def dropped(r):
        drop[r] = drop.get(r, 0) + 1

    for root in a.coco:
        for path in coco_files(root):
            coco = json.load(open(path))
            base = os.path.dirname(path)
            cats = {c["id"]: c["name"].strip().lower() for c in coco.get("categories", [])}
            anns = {}
            for an in coco.get("annotations", []):
                anns.setdefault(an["image_id"], []).append(an)
            for im in coco.get("images", []):
                src = os.path.join(base, im["file_name"])
                key = original_key(im["file_name"])
                if not os.path.isfile(src):
                    dropped("image file missing")
                    continue
                if key in seen:
                    dropped("augmented copy of an image already used")
                    continue
                seen.add(key)
                k = a.unstretch
                w, h = float(im["width"]) * k, float(im["height"])
                people = [[float(an["bbox"][0]) * k, float(an["bbox"][1]), float(an["bbox"][2]) * k, float(an["bbox"][3])]
                          for an in anns.get(im["id"], []) if cats.get(an["category_id"], "") in PERSON_WORDS]
                kept = []
                for i, b in enumerate(people):
                    cx = (b[0] + b[2] / 2) / w
                    if min(b[2], b[3]) < a.min_box:
                        dropped("box too small (px)")
                    elif b[3] / h < a.min_rel:
                        dropped("person too far (box height < min-rel)")
                    elif not (a.min_aspect <= b[3] / max(b[2], 1) <= a.max_aspect):
                        dropped("not upright (aspect)")
                    elif abs(cx - 0.5) > a.centre / 2:
                        dropped("not near the image centre")
                    elif any(iou(b, o) > a.max_iou for j, o in enumerate(people) if j != i):
                        dropped("overlaps another person")
                    else:
                        kept.append(b)
                kept.sort(key=lambda b: b[2] * b[3], reverse=True)
                for b in kept[a.per_image:]:
                    dropped("more than per-image limit in one photo")
                cands += [dict(src=src, box=b) for b in kept[: a.per_image]]

    random.Random(a.seed).shuffle(cands)
    out_dir = os.path.join(a.out, "orang")
    os.makedirs(out_dir, exist_ok=True)
    rows = []
    for n, c in enumerate(cands[: a.per_class], 1):
        with Image.open(c["src"]) as im:
            im = im.convert("RGB")
            if a.unstretch != 1.0:
                im = im.resize((round(im.width * a.unstretch), im.height), Image.BILINEAR)
            crop = im.crop(square_crop(c["box"], im.width, im.height, a.pad)).resize((a.size, a.size), Image.BILINEAR)
        name = f"orang.{a.tag}_{n:04d}.jpg"
        crop.save(os.path.join(out_dir, name), quality=92)
        rows.append(dict(file=f"orang/{name}", source=c["src"], bbox=" ".join(f"{v:.0f}" for v in c["box"])))
    with open(os.path.join(a.out, "manifest.csv"), "w", newline="") as f:
        wr = csv.DictWriter(f, fieldnames=["file", "source", "bbox"])
        wr.writeheader()
        wr.writerows(rows)
    contact_sheet(a, "orang")
    lines = [f"# Dataset orang ({a.tag})", "", f"Crops: **{len(rows)}** (candidates {len(cands)})", "",
             "| Dibuang | Jumlah |", "|---|---:|"] + [f"| {k} | {v} |" for k, v in sorted(drop.items(), key=lambda kv: -kv[1])]
    open(os.path.join(a.out, "report.md"), "w").write("\n".join(lines) + "\n")
    print("\n".join(lines))


if __name__ == "__main__":
    main()
