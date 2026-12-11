#!/usr/bin/env python3
"""Turn walking videos into auto-labelled frames for the camera classifier.

Only use videos you recorded yourself or whose owner gave permission (note the permission in
docs/model-report.md).

For each video:
  1. ffmpeg takes one frame every --every seconds (scaled to --width px wide);
  2. near-duplicate frames (camera standing still) are skipped;
  3. a pretrained YOLO detector (ultralytics, COCO classes) boxes person / bicycle / car /
     motorcycle / bus / truck; boxes >= --conf are written to OUT/<video>/_annotations.coco.json,
     so tools/dataset/prepare_people.py and prepare_vehicles.py can crop them like any
     Roboflow/COCO export;
  4. frames where the detector sees none of those classes (not even >= --empty-conf) become
     `lainnya` crops in OUT/lainnya/ (centre square, like the camera sees).

Needs ffmpeg and:  uv venv -p 3.11 ~/.venvs/label && uv pip install -p ~/.venvs/label/bin/python ultralytics
  ~/.venvs/label/bin/python -I tools/dataset/video_to_coco.py datasets/raw/youtube/*.mp4 --out datasets/raw/youtube-frames
"""
import argparse
import json
import os
import random
import subprocess
import sys
import tempfile

import numpy as np
from PIL import Image

COCO_KEEP = {0: "person", 1: "bicycle", 2: "car", 3: "motorcycle", 5: "bus", 7: "truck"}


def extract_frames(video, every, width, tmp):
    pattern = os.path.join(tmp, "f_%05d.jpg")
    subprocess.run(["ffmpeg", "-loglevel", "error", "-i", video, "-vf", f"fps=1/{every},scale={width}:-2",
                    "-q:v", "3", pattern], check=True)
    return sorted(os.path.join(tmp, f) for f in os.listdir(tmp) if f.endswith(".jpg"))


def thumb(path):
    with Image.open(path) as im:
        return np.asarray(im.convert("L").resize((16, 16)), dtype=np.float32)


def main(argv=None):
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("videos", nargs="+")
    p.add_argument("--out", required=True)
    p.add_argument("--every", type=float, default=2.0, help="seconds between frames")
    p.add_argument("--width", type=int, default=640)
    p.add_argument("--dedup", type=float, default=6.0, help="skip a frame whose 16x16 grey thumbnail differs less than this")
    p.add_argument("--model", default="yolov8s.pt")
    p.add_argument("--conf", type=float, default=0.5, help="min detector confidence for a box")
    p.add_argument("--empty-conf", type=float, default=0.2, help="lainnya only if nothing scores above this")
    p.add_argument("--lainnya-per-video", type=int, default=60)
    p.add_argument("--size", type=int, default=96)
    p.add_argument("--seed", type=int, default=1)
    a = p.parse_args(argv)

    from ultralytics import YOLO  # imported late so --help works without it

    model = YOLO(a.model)
    rng = random.Random(a.seed)
    os.makedirs(os.path.join(a.out, "lainnya"), exist_ok=True)
    summary = []
    for video in a.videos:
        vid = os.path.splitext(os.path.basename(video))[0]
        vdir = os.path.join(a.out, vid)
        os.makedirs(vdir, exist_ok=True)
        with tempfile.TemporaryDirectory() as tmp:
            frames = extract_frames(video, a.every, a.width, tmp)
            kept, last = [], None
            for f in frames:
                t = thumb(f)
                if last is not None and np.abs(t - last).mean() < a.dedup:
                    continue
                last = t
                dst = os.path.join(vdir, f"{vid}_{os.path.basename(f)[2:]}")
                os.replace(f, dst)
                kept.append(dst)

        coco = {"categories": [{"id": i, "name": n} for i, n in COCO_KEEP.items()], "images": [], "annotations": []}
        empties, n_boxes = [], 0
        for i, path in enumerate(kept):
            r = model.predict(path, conf=min(a.conf, a.empty_conf), verbose=False)[0]
            w, h = Image.open(path).size
            coco["images"].append({"id": i, "file_name": os.path.basename(path), "width": w, "height": h})
            any_obj = False
            for (x1, y1, x2, y2), c, s in zip(r.boxes.xyxy.tolist(), r.boxes.cls.tolist(), r.boxes.conf.tolist()):
                c = int(c)
                if c not in COCO_KEEP:
                    continue
                any_obj = True
                if s >= a.conf:
                    coco["annotations"].append({"id": len(coco["annotations"]), "image_id": i, "category_id": c,
                                                "bbox": [x1, y1, x2 - x1, y2 - y1], "score": round(s, 3), "iscrowd": 0})
                    n_boxes += 1
            if not any_obj:
                empties.append(path)
        with open(os.path.join(vdir, "_annotations.coco.json"), "w") as fh:
            json.dump(coco, fh)

        rng.shuffle(empties)
        for j, path in enumerate(empties[: a.lainnya_per_video], 1):
            with Image.open(path) as im:
                im = im.convert("RGB")
                s = min(im.size)
                l, t = (im.width - s) // 2, (im.height - s) // 2
                im.crop((l, t, l + s, t + s)).resize((a.size, a.size), Image.BILINEAR).save(
                    os.path.join(a.out, "lainnya", f"lainnya.{vid}_{j:03d}.jpg"), quality=92)
        line = f"{vid}: {len(kept)} frames, {n_boxes} boxes, {len(empties)} empty -> {min(len(empties), a.lainnya_per_video)} lainnya"
        print(line)
        summary.append(line)
    with open(os.path.join(a.out, "summary.txt"), "w") as fh:
        fh.write("\n".join(summary) + "\n")


if __name__ == "__main__":
    sys.exit(main())
