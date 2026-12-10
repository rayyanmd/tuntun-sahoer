# Model kamera v8 — orang / mobil / motor / lainnya

- **Data (`datasets/tuntun-dataset-v8`, tidak di-commit):**
  - COCO train2017 (CC BY 4.0): `orang` 750, `mobil` 1.012, `motor` 1.018, `lainnya` 1.389 (termasuk 120 tembok sintetis).
  - **Roboflow `isabinimam/vehicle-detection-ashiv` v11** (CC BY 4.0, kendaraan Indonesia): +1.200 `mobil`, +1.200 `motor` (crop `tools/dataset/prepare_vehicles.py`, file `id_*`; asli di `datasets/raw/vehicle-detection-ashiv`).
  - **74 foto asli ESP32-CAM `orang`** (Google Drive tim, 10-12-2026): 18 foto batch 1 + 56 foto dari 2 zip `esp32cam-dataset-*` (1 foto tanpa orang di tengah frame dibuang; 4 foto plafon/`stairs_*` batch 1 tidak dipakai). Diulang 3x saat training.
- **Model:** MobileNetV1 0.25 dipotong di `conv_pw_8_relu`, input **64×64 RGB int8**, 95,7 KB, ±2,08 juta MAC (perkiraan ±2 detik per frame di ESP32-CAM).
- **Dibuat dengan:** `tools/train/train_classifier.py --data datasets/tuntun-dataset-v8 --size 64 --epochs 90 --lr 6e-4 --patience 14 --real-repeat 3`.
- **Foto asli ESP32-CAM (`tools/train/eval_real.py`):** P(orang) ≥ 0,60 pada 60/74 foto; **9/15 foto validasi yang tidak ikut dilatih** (8/9 dari batch baru, 1/6 dari batch 1 kaos putih jarak sangat dekat).
- **Dibanding v7:** recall `orang` (validasi) 58% → 72% @0,60; presisi `mobil` 86% → 89%, `motor` 87% → 94%; recall `mobil`/`motor` turun sedikit (81% → 77%, 87% → 79%).
- **Model hasil training lain** (v7 dll.) ada di `datasets/runs/` (lokal, tidak di-commit). Model v4 (orang saja) masih bisa diambil dari riwayat git: `git show 9284725:src/vision_model_data.h`.

## Hasil validasi int8 — Model report (2026-12-10)

- Classes: orang, mobil, motor, lainnya
- Size: 95.7 KB, input 64x64x3 int8 (scale 1.0000, zp -128)
- Ops: ADD, CONV_2D, DEPTHWISE_CONV_2D, FULLY_CONNECTED, MEAN, MUL, SOFTMAX

Val images: 1329   accuracy (argmax): 82.3%

Confusion matrix (rows = true, cols = predicted):

| true \ pred | orang | mobil | motor | lainnya |
|---|---|---|---|---|
| **orang** | 129 | 9 | 12 | 15 |
| **mobil** | 12 | 358 | 23 | 49 |
| **motor** | 10 | 44 | 372 | 18 |
| **lainnya** | 20 | 16 | 7 | 235 |

Per announced class at the firmware thresholds (P >= t):

| class | t | recall | precision | false alarms on other classes |
|---|---:|---:|---:|---:|
| orang | 0.50 | 74.5% | 78.8% | 33/1164 |
| orang | 0.60 | 72.1% | 84.4% | 22/1164 |
| orang | 0.72 | 64.8% | 87.0% | 16/1164 |
| orang | 0.82 | 59.4% | 86.7% | 15/1164 |
| mobil | 0.50 | 79.6% | 86.5% | 55/887 |
| mobil | 0.60 | 76.9% | 88.5% | 44/887 |
| mobil | 0.72 | 73.1% | 92.0% | 28/887 |
| mobil | 0.82 | 69.7% | 94.8% | 17/887 |
| motor | 0.50 | 82.0% | 91.9% | 32/885 |
| motor | 0.60 | 78.6% | 93.6% | 24/885 |
| motor | 0.72 | 73.2% | 94.8% | 18/885 |
| motor | 0.82 | 66.0% | 96.1% | 12/885 |
