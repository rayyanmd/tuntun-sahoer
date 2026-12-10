#!/usr/bin/env python3
"""Check a trained model header on real ESP32-CAM photos (files named esp32*.jpg or in an esp32/ folder).

Prints the class probabilities per photo, marks photos that were held out for validation
(VAL = never trained on: the honest score), and counts how many reach the firmware thresholds.

  ~/.venvs/tstrain/bin/python -I tools/train/eval_real.py --model src/vision_model_data.h \\
      --data ~/Downloads/tuntun-dataset-v7 --cls orang
"""
import argparse
import os
import re
import sys

import numpy as np

os.environ.setdefault("TF_CPP_MIN_LOG_LEVEL", "3")
import tensorflow as tf  # noqa: E402

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import train_classifier as tc  # noqa: E402


def load_header(path):
    text = open(path).read()
    labels = re.search(r"kVisionModelLabels\[\] = \{([^}]*)\}", text)
    labels = re.findall(r'"([^"]+)"', labels.group(1)) if labels else ["orang", "clear"]
    body = text[text.index("g_vision_model_data[] = {"):]
    body = body[: body.index("};")]
    return bytes(int(h, 16) for h in re.findall(r"0x([0-9a-f]{2})", body)), labels


def main(argv=None):
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--model", default="src/vision_model_data.h")
    p.add_argument("--data", required=True, help="dataset folder used for training (one sub-folder per class)")
    p.add_argument("--cls", default="orang", help="class folder whose real photos are checked")
    p.add_argument("--val", type=float, default=0.2, help="same --val as training")
    p.add_argument("--seed", type=int, default=42, help="same --seed as training")
    a = p.parse_args(argv)

    blob, labels = load_header(a.model)
    it = tf.lite.Interpreter(model_content=blob)
    it.allocate_tensors()
    i, o = it.get_input_details()[0], it.get_output_details()[0]
    size = int(i["shape"][1])
    s_in, z_in = i["quantization"]
    s_out, z_out = o["quantization"]
    ci = labels.index(a.cls)

    folders = [c for c in sorted(os.listdir(a.data)) if os.path.isdir(os.path.join(a.data, c))]
    _, val = tc.split([c for c in labels if c in folders], a.data, a.val, a.seed)
    held_out = {f for f, _ in val}

    hits = {"all": [0, 0], "val": [0, 0]}
    for f in tc.list_class(a.data, a.cls):
        if not tc.is_real(f):
            continue
        x = tc.fit_shortest_axis(f, size).astype(np.float32)
        it.set_tensor(i["index"], np.clip(np.round(x / s_in + z_in), -128, 127).astype(np.int8)[None])
        it.invoke()
        prob = (it.get_tensor(o["index"])[0].astype(np.float32) - z_out) * s_out
        tag = "VAL  " if f in held_out else "train"
        print(f"{tag} {os.path.basename(f)[:28]:28s} " + "  ".join(f"{l} {v:.2f}" for l, v in zip(labels, prob)))
        for k in ("all", "val") if f in held_out else ("all",):
            hits[k][0] += int(prob[ci] >= 0.60)
            hits[k][1] += 1
    print(f"\nP({a.cls}) >= 0.60: all {hits['all'][0]}/{hits['all'][1]}   held-out (VAL) {hits['val'][0]}/{hits['val'][1]}")


if __name__ == "__main__":
    main()
