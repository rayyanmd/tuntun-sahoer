#!/usr/bin/env python3
"""Train the ESP32-CAM camera classifier and write src/vision_model_data.h.

Same recipe as the v4 person model (docs/dataset-recap.md), with any number of classes:
  MobileNetV1 alpha=0.25 cut at conv_pw_8_relu -> GlobalAveragePooling -> Dropout(0.35) -> Dense(N, softmax)
  input 48x48 RGB (pixels 0..255, rescaled inside the model), OV2640-style augmentation,
  full-integer int8 post-training quantisation (int8 in / int8 out).

Data: one folder per class, e.g.
  DATA/orang/    *.jpg   people (v4 `orang/`)
  DATA/mobil/    *.jpg   cars        (tools/dataset/prepare_vehicles.py output)
  DATA/motor/    *.jpg   motorcycles (tools/dataset/prepare_vehicles.py output)
  DATA/lainnya/  *.jpg   everything else: walls, floors, chairs, stairs... (v4 `not_orang/` without cars)
Files whose name starts with "esp32" (or that sit in a sub-folder named esp32/) are real ESP32-CAM
photos: they are always split into both train and validation and repeated --real-repeat times in training.

The first class is index 0 in the model. The firmware maps names: orang -> "di depan ada orang",
mobil -> "awas, ada mobil", motor -> "awas, ada motor", any other name -> never announced.

Setup (TensorFlow needs Python 3.9-3.12):
  uv venv -p 3.11 ~/.venvs/tstrain && uv pip install -p ~/.venvs/tstrain/bin/python "tensorflow==2.18.*" "numpy>=2,<2.1" pillow
Run:
  ~/.venvs/tstrain/bin/python -I tools/train/train_classifier.py --data ~/Downloads/tuntun-dataset-v5 \\
      --classes orang mobil motor lainnya --out src/vision_model_data.h
Then: pio run -e esp32cam -t upload   (serial log: "TFLM model ready: 48x48x3 ... classes: orang mobil motor lainnya")
"""
import argparse
import datetime
import os
import random
import sys

import numpy as np
from PIL import Image

os.environ.setdefault("TF_CPP_MIN_LOG_LEVEL", "2")
import tensorflow as tf  # noqa: E402

IMAGE_EXTS = {".jpg", ".jpeg", ".png", ".bmp", ".webp"}
ALLOWED_OPS = {"ADD", "CONV_2D", "DEPTHWISE_CONV_2D", "FULLY_CONNECTED", "MEAN", "MUL", "SOFTMAX", "QUANTIZE",
               "RESHAPE", "AVERAGE_POOL_2D"}  # ops registered in src/detector_tflm.cpp
ANNOUNCED = {"orang", "human", "person", "mobil", "car", "motor", "motorcycle"}


# ------------------------------------------------------------------ data

def fit_shortest_axis(path, size):
    """Centre square crop + resize, exactly like the firmware does with the 320x240 camera frame."""
    with Image.open(path) as im:
        im = im.convert("RGB")
        s = min(im.size)
        l, t = (im.width - s) // 2, (im.height - s) // 2
        return np.asarray(im.crop((l, t, l + s, t + s)).resize((size, size), Image.BILINEAR), dtype=np.uint8)


def is_real(path):
    parts = path.lower().split(os.sep)
    return os.path.basename(path).lower().startswith("esp32") or "esp32" in parts[:-1]


def list_class(root, cls):
    d = os.path.join(root, cls)
    if not os.path.isdir(d):
        sys.exit(f"missing folder: {d}")
    out = []
    for dp, _, files in os.walk(d):
        out += [os.path.join(dp, f) for f in sorted(files) if os.path.splitext(f)[1].lower() in IMAGE_EXTS]
    return out


def split(classes, root, val_frac, seed):
    """Stratified per class and per source (web / real ESP32-CAM)."""
    rng = random.Random(seed)
    train, val = [], []
    for ci, cls in enumerate(classes):
        files = list_class(root, cls)
        for group in ([f for f in files if not is_real(f)], [f for f in files if is_real(f)]):
            rng.shuffle(group)
            nv = int(round(len(group) * val_frac)) if len(group) > 1 else 0
            val += [(f, ci) for f in group[:nv]]
            train += [(f, ci) for f in group[nv:]]
    return train, val


def load(items, size):
    x = np.stack([fit_shortest_axis(f, size) for f, _ in items]) if items else np.zeros((0, size, size, 3), np.uint8)
    y = np.array([c for _, c in items], dtype=np.int32)
    return x, y


# ------------------------------------------------------------------ model

def augmenter(seed):
    geo = tf.keras.Sequential([
        tf.keras.layers.RandomFlip("horizontal", seed=seed),
        tf.keras.layers.RandomRotation(0.10, fill_mode="reflect", seed=seed),
        tf.keras.layers.RandomZoom((-0.14, 0.14), fill_mode="reflect", seed=seed),
    ])

    def aug(x, y):
        x = geo(x, training=True)
        x = tf.image.random_contrast(x, 0.78, 1.22)
        x = tf.image.random_brightness(x, 0.20 * 255.0)
        x = x * tf.random.uniform([tf.shape(x)[0], 1, 1, 1], 0.55, 1.15)  # OV2640 dark / gain
        x = x + tf.random.normal(tf.shape(x), stddev=4.0)  # sensor noise
        return tf.clip_by_value(x, 0.0, 255.0), y

    return aug


def build_model(n_classes, size, alpha, cut, pretrained):
    base = tf.keras.applications.MobileNet(input_shape=(size, size, 3), alpha=alpha, include_top=False,
                                           weights="imagenet" if pretrained else None)
    trunk = tf.keras.Model(base.input, base.get_layer(cut).output)
    inp = tf.keras.Input((size, size, 3))
    x = tf.keras.layers.Rescaling(1.0 / 127.5, offset=-1.0)(inp)
    x = trunk(x)
    x = tf.keras.layers.GlobalAveragePooling2D()(x)
    x = tf.keras.layers.Dropout(0.35)(x)
    out = tf.keras.layers.Dense(n_classes, activation="softmax")(x)
    return tf.keras.Model(inp, out), trunk


def class_weights(y, classes, neg_weight):
    counts = np.bincount(y, minlength=len(classes)).astype(float)
    w = counts.sum() / (len(classes) * np.maximum(counts, 1))
    for i, c in enumerate(classes):
        if c not in ANNOUNCED:
            w[i] *= neg_weight  # false "awas, ada ..." on ordinary things costs more than a miss
    return {i: float(v) for i, v in enumerate(w)}


# ------------------------------------------------------------------ int8 export

def quantize(model, x_rep):
    conv = tf.lite.TFLiteConverter.from_keras_model(model)
    conv.optimizations = [tf.lite.Optimize.DEFAULT]

    def rep():
        for i in range(min(len(x_rep), 300)):
            yield [x_rep[i: i + 1].astype(np.float32)]

    conv.representative_dataset = rep
    conv.target_spec.supported_ops = [tf.lite.OpsSet.TFLITE_BUILTINS_INT8]
    conv.inference_input_type = tf.int8
    conv.inference_output_type = tf.int8
    return conv.convert()


def tflite_ops(blob):
    interp = tf.lite.Interpreter(model_content=blob)
    try:
        return sorted({d["op_name"] for d in interp._get_ops_details()})
    except Exception:  # pragma: no cover - private API
        return []


def eval_int8(blob, x, y, n_classes):
    interp = tf.lite.Interpreter(model_content=blob)
    interp.allocate_tensors()
    i, o = interp.get_input_details()[0], interp.get_output_details()[0]
    s_in, z_in = i["quantization"]
    s_out, z_out = o["quantization"]
    probs = np.zeros((len(x), n_classes), np.float32)
    for k in range(len(x)):
        q = np.clip(np.round(x[k].astype(np.float32) / s_in + z_in), -128, 127).astype(np.int8)
        interp.set_tensor(i["index"], q[None])
        interp.invoke()
        probs[k] = (interp.get_tensor(o["index"])[0].astype(np.float32) - z_out) * s_out
    return probs, (s_in, z_in)


def report(classes, y, probs, thresholds=(0.5, 0.6, 0.72, 0.82)):
    pred = probs.argmax(1)
    n = len(classes)
    cm = np.zeros((n, n), int)
    for t, p in zip(y, pred):
        cm[t, p] += 1
    lines = [f"Val images: {len(y)}   accuracy (argmax): {(pred == y).mean() * 100:.1f}%", "",
             "Confusion matrix (rows = true, cols = predicted):", "",
             "| true \\ pred | " + " | ".join(classes) + " |", "|---" * (n + 1) + "|"]
    for i, c in enumerate(classes):
        lines.append(f"| **{c}** | " + " | ".join(str(v) for v in cm[i]) + " |")
    lines += ["", "Per announced class at the firmware thresholds (P >= t):", "",
              "| class | t | recall | precision | false alarms on other classes |", "|---|---:|---:|---:|---:|"]
    for ci, c in enumerate(classes):
        if c not in ANNOUNCED:
            continue
        pos = y == ci
        for t in thresholds:
            hit = probs[:, ci] >= t
            tp = int((hit & pos).sum())
            fp = int((hit & ~pos).sum())
            rec = tp / max(int(pos.sum()), 1) * 100
            prec = tp / max(tp + fp, 1) * 100
            lines.append(f"| {c} | {t:.2f} | {rec:.1f}% | {prec:.1f}% | {fp}/{int((~pos).sum())} |")
    return "\n".join(lines)


def write_header(path, blob, classes, size, summary):
    rows = []
    for i in range(0, len(blob), 16):
        rows.append("  " + ", ".join(f"0x{b:02x}" for b in blob[i: i + 16]) + ",")
    labels = ", ".join(f'"{c}"' for c in classes)
    text = f"""#pragma once
// Auto-generated by tools/train/train_classifier.py on {datetime.date.today()} -- do not edit.
// {size}x{size} RGB int8 classifier, {len(classes)} classes: {' / '.join(classes)}  |  {len(blob) / 1024:.1f} KB
// {summary}
#include <stdint.h>

#define VISION_MODEL_HAS_LABELS 1
constexpr int kVisionModelW = {size};
constexpr int kVisionModelH = {size};
constexpr int kVisionModelLabelCount = {len(classes)};
const char* const kVisionModelLabels[] = {{{labels}}};
alignas(16) const unsigned char g_vision_model_data[] = {{
{chr(10).join(rows)}
}};
const unsigned int g_vision_model_data_len = {len(blob)};
"""
    with open(path, "w") as f:
        f.write(text)


# ------------------------------------------------------------------ main

def main(argv=None):
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--data", required=True, help="folder with one sub-folder per class")
    p.add_argument("--classes", nargs="+", default=["orang", "mobil", "motor", "lainnya"])
    p.add_argument("--out", default="src/vision_model_data.h")
    p.add_argument("--report", default="docs/model-report.md", help="markdown report (accuracy, confusion matrix)")
    p.add_argument("--size", type=int, default=48)
    p.add_argument("--alpha", type=float, default=0.25)
    p.add_argument("--cut", default="conv_pw_8_relu")
    p.add_argument("--epochs", type=int, default=40, help="fine-tuning epochs (after 8 head-only epochs)")
    p.add_argument("--head-epochs", type=int, default=8)
    p.add_argument("--batch", type=int, default=32)
    p.add_argument("--lr", type=float, default=2e-4, help="fine-tuning learning rate")
    p.add_argument("--patience", type=int, default=8, help="early-stopping patience (epochs)")
    p.add_argument("--val", type=float, default=0.2)
    p.add_argument("--real-repeat", type=int, default=3, help="repeat real ESP32-CAM photos in training")
    p.add_argument("--neg-weight", type=float, default=1.3, help="extra weight for never-announced classes")
    p.add_argument("--no-pretrained", action="store_true", help="skip the ImageNet download (much worse accuracy)")
    p.add_argument("--seed", type=int, default=42)
    a = p.parse_args(argv)

    random.seed(a.seed)
    np.random.seed(a.seed)
    tf.random.set_seed(a.seed)
    if len(a.classes) > 8:
        sys.exit("firmware supports at most 8 classes")

    train_items, val_items = split(a.classes, a.data, a.val, a.seed)
    train_items += [it for it in train_items if is_real(it[0])] * (a.real_repeat - 1)
    x_tr, y_tr = load(train_items, a.size)
    x_va, y_va = load(val_items, a.size)
    print("train:", {c: int((y_tr == i).sum()) for i, c in enumerate(a.classes)},
          " val:", {c: int((y_va == i).sum()) for i, c in enumerate(a.classes)})
    if len(x_tr) == 0 or len(x_va) == 0:
        sys.exit("not enough images")

    cw = class_weights(y_tr, a.classes, a.neg_weight)
    aug = augmenter(a.seed)
    ds_tr = (tf.data.Dataset.from_tensor_slices((x_tr.astype(np.float32), y_tr)).shuffle(len(x_tr), seed=a.seed)
             .batch(a.batch).map(aug, num_parallel_calls=tf.data.AUTOTUNE).prefetch(tf.data.AUTOTUNE))
    ds_va = tf.data.Dataset.from_tensor_slices((x_va.astype(np.float32), y_va)).batch(a.batch)

    model, trunk = build_model(len(a.classes), a.size, a.alpha, a.cut, not a.no_pretrained)
    loss = tf.keras.losses.SparseCategoricalCrossentropy()

    trunk.trainable = False
    model.compile(tf.keras.optimizers.Adam(1e-3), loss, metrics=["accuracy"])
    model.fit(ds_tr, validation_data=ds_va, epochs=a.head_epochs, class_weight=cw, verbose=2)

    trunk.trainable = True
    model.compile(tf.keras.optimizers.Adam(a.lr), loss, metrics=["accuracy"])
    cb = [tf.keras.callbacks.EarlyStopping("val_loss", patience=a.patience, restore_best_weights=True),
          tf.keras.callbacks.ReduceLROnPlateau("val_loss", factor=0.5, patience=max(2, a.patience // 2))]
    model.fit(ds_tr, validation_data=ds_va, epochs=a.epochs, class_weight=cw, callbacks=cb, verbose=2)

    blob = quantize(model, x_tr[np.random.permutation(len(x_tr))])
    ops = tflite_ops(blob)
    bad = [o for o in ops if o not in ALLOWED_OPS]
    if bad:
        sys.exit(f"model uses ops the firmware does not register: {bad} (add them in src/detector_tflm.cpp)")

    probs, (s_in, z_in) = eval_int8(blob, x_va, y_va, len(a.classes))
    rep = report(a.classes, y_va, probs)
    acc = (probs.argmax(1) == y_va).mean() * 100
    write_header(a.out, blob, a.classes, a.size, f"int8 val accuracy {acc:.1f}% on {len(y_va)} images")

    rep_path = a.report
    with open(rep_path, "w") as f:
        f.write(f"# Model report ({datetime.date.today()})\n\n")
        f.write(f"- Classes: {', '.join(a.classes)}\n- Size: {len(blob) / 1024:.1f} KB, input "
                f"{a.size}x{a.size}x3 int8 (scale {s_in:.4f}, zp {z_in})\n- Ops: {', '.join(ops)}\n\n{rep}\n")
    print(rep)
    print(f"\nWrote {a.out} ({len(blob) / 1024:.1f} KB) and {rep_path}")


if __name__ == "__main__":
    main()
