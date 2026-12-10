# Model kamera v9 — orang / mobil / motor / lainnya

- **Data (`datasets/tuntun-dataset-v9`, tidak di-commit):**
  - COCO train2017 (CC BY 4.0): `orang` 750, `mobil` 1.012, `motor` 1.018, `lainnya` 1.389 (termasuk 120 tembok sintetis).
  - Roboflow `isabinimam/vehicle-detection-ashiv` v11 (CC BY 4.0, kendaraan Indonesia): +1.200 `mobil`, +1.200 `motor` (`tools/dataset/prepare_vehicles.py`, file `id_*`).
  - **Roboflow `object-detection-nsvxf/orang-nbo9x` v2** (ditandai CC BY 4.0): +483 `orang` (`tools/dataset/prepare_people.py --unstretch 1.78 --min-rel 0.45`, file `orang.rf_*`). Semua frame berasal dari satu video YouTube jalan-jalan (jalan/mal), di-*stretch* 16:9 → 640×640 oleh Roboflow; proporsi dikembalikan sebelum crop. **Hak cipta video sumber tidak jelas** — jangan dipakai untuk model yang dipublikasikan/dijual tanpa dicek.
  - 74 foto asli ESP32-CAM `orang` (Google Drive tim, 10-12-2026; 18 batch 1 + 56 dari 2 zip `esp32cam-dataset-*`). Diulang 3x saat training.
- **Model:** MobileNetV1 0.25 dipotong di `conv_pw_8_relu`, input **64×64 RGB int8**, 95,7 KB, ±2,08 juta MAC (perkiraan ±2 detik per frame di ESP32-CAM; belum diukur).
- **Dibuat dengan:** `tools/train/train_classifier.py --data datasets/tuntun-dataset-v9 --size 64 --epochs 90 --lr 6e-4 --patience 14 --real-repeat 3`.
- **Foto asli ESP32-CAM (`tools/train/eval_real.py`):** P(orang) ≥ 0,60 pada 65/74 foto; **12/15 foto validasi yang tidak ikut dilatih** (11/11 dari batch baru, 1/4 dari batch 1 kaos putih jarak sangat dekat).
- **Dibanding v8** (set validasi sedikit berbeda karena data `orang` bertambah): akurasi 82,3% → 84,6%; `orang` recall 72% → 79%, presisi 84% → 95% @0,60; `motor` 79%/94% → 81%/93%; `mobil` 77%/89% → 76%/91%.
- **Model hasil training lain** (v7, v8, …) ada di `datasets/runs/` (lokal, tidak di-commit). Model v4 (orang saja) ada di riwayat git: `git show 9284725:src/vision_model_data.h`.

## Hasil validasi int8 — Model report (2026-12-10)

- Classes: orang, mobil, motor, lainnya
- Size: 95.7 KB, input 64x64x3 int8 (scale 1.0000, zp -128)
- Ops: ADD, CONV_2D, DEPTHWISE_CONV_2D, FULLY_CONNECTED, MEAN, MUL, SOFTMAX

Val images: 1426   accuracy (argmax): 84.6%

Confusion matrix (rows = true, cols = predicted):

| true \ pred | orang | mobil | motor | lainnya |
|---|---|---|---|---|
| **orang** | 219 | 6 | 16 | 21 |
| **mobil** | 4 | 363 | 27 | 48 |
| **motor** | 7 | 37 | 379 | 21 |
| **lainnya** | 8 | 20 | 5 | 245 |

Per announced class at the firmware thresholds (P >= t):

| class | t | recall | precision | false alarms on other classes |
|---|---:|---:|---:|---:|
| orang | 0.50 | 81.3% | 94.2% | 13/1164 |
| orang | 0.60 | 78.6% | 95.4% | 10/1164 |
| orang | 0.72 | 72.9% | 96.0% | 8/1164 |
| orang | 0.82 | 64.9% | 97.1% | 5/1164 |
| mobil | 0.50 | 81.0% | 88.0% | 49/984 |
| mobil | 0.60 | 76.0% | 90.6% | 35/984 |
| mobil | 0.72 | 70.8% | 93.7% | 21/984 |
| mobil | 0.82 | 64.9% | 96.3% | 11/984 |
| motor | 0.50 | 84.2% | 91.2% | 36/982 |
| motor | 0.60 | 81.3% | 92.8% | 28/982 |
| motor | 0.72 | 77.0% | 95.0% | 18/982 |
| motor | 0.82 | 70.7% | 95.7% | 14/982 |
