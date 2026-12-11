# Model kamera v10 — orang / mobil / motor / lainnya

- **Data (`datasets/tuntun-dataset-v10`, tidak di-commit):**
  - COCO train2017 (CC BY 4.0): `orang` 750, `mobil` 1.012, `motor` 1.018, `lainnya` 1.389 (termasuk 120 tembok sintetis).
  - Roboflow `isabinimam/vehicle-detection-ashiv` v11 (CC BY 4.0, kendaraan Indonesia): +1.200 `mobil`, +1.200 `motor` (`tools/dataset/prepare_vehicles.py`, file `id_*`).
  - Roboflow `object-detection-nsvxf/orang-nbo9x` v2 (ditandai CC BY 4.0): +483 `orang` (`tools/dataset/prepare_people.py --unstretch 1.78 --min-rel 0.45`, file `orang.rf_*`). Semua frame dari satu video YouTube jalan-jalan; **hak cipta video sumber tidak jelas** — jangan dipakai untuk model yang dipublikasikan/dijual tanpa dicek.
  - **Roboflow `riset-image/data-test_2-6-meter` v6** (CC BY 4.0, trotoar Indonesia dari sudut pandang pejalan kaki, 149 foto): +65 `orang`, +50 `mobil`, +114 `motor`, +46 `lainnya` (tiang, pohon, bollard, bangku, tempat sampah, plang, pilar, pot) — `prepare_vehicles.py --lainnya` + `prepare_people.py`, file `trotoar_*`. Crop `lainnya` yang memuat orang/kendaraan dan mobil yang tertutup orang dibuang.
  - 74 foto asli ESP32-CAM `orang` (Google Drive tim, 10-12-2026). Diulang 3x saat training.
  - Tidak dipakai: Roboflow `blind-aid/surrounding-area-tanpa-pot` (lisensi *Private*).
- **Model:** MobileNetV1 0.25 dipotong di `conv_pw_8_relu`, input **64×64 RGB int8**, 95,7 KB, ±2,08 juta MAC (perkiraan ±2 detik per frame di ESP32-CAM; belum diukur).
- **Dibuat dengan:** `tools/train/train_classifier.py --data datasets/tuntun-dataset-v10 --size 64 --epochs 90 --lr 6e-4 --patience 14 --real-repeat 3`.
- **Foto asli ESP32-CAM (`tools/train/eval_real.py`):** P(orang) ≥ 0,60 pada 70/74 foto; **13/15 foto validasi yang tidak ikut dilatih**.
- **Dibanding v9:** akurasi 84,6% → 85,2%; @0,60 `orang` 79%/95% → 79%/94%, `mobil` 76%/91% → 85%/84%, `motor` 81%/93% → 78%/96%. **@0,82 (ambang mode hybrid ±0,80):** presisi `orang` 98,9%, `mobil` 92,9%, `motor` 98,0%.
- **Model hasil training lain** (v7–v9, …) ada di `datasets/runs/` (lokal, tidak di-commit). Model v4 (orang saja) ada di riwayat git: `git show 9284725:src/vision_model_data.h`.

## Hasil validasi int8 — Model report (2026-12-11)

- Classes: orang, mobil, motor, lainnya
- Size: 95.7 KB, input 64x64x3 int8 (scale 1.0000, zp -128)
- Ops: ADD, CONV_2D, DEPTHWISE_CONV_2D, FULLY_CONNECTED, MEAN, MUL, SOFTMAX

Val images: 1480   accuracy (argmax): 85.2%

Confusion matrix (rows = true, cols = predicted):

| true \ pred | orang | mobil | motor | lainnya |
|---|---|---|---|---|
| **orang** | 241 | 13 | 9 | 12 |
| **mobil** | 1 | 403 | 12 | 36 |
| **motor** | 9 | 58 | 379 | 20 |
| **lainnya** | 12 | 29 | 8 | 238 |

Per announced class at the firmware thresholds (P >= t):

| class | t | recall | precision | false alarms on other classes |
|---|---:|---:|---:|---:|
| orang | 0.50 | 84.4% | 92.8% | 18/1205 |
| orang | 0.60 | 79.3% | 94.4% | 13/1205 |
| orang | 0.72 | 72.4% | 97.5% | 5/1205 |
| orang | 0.82 | 67.3% | 98.9% | 2/1205 |
| mobil | 0.50 | 88.1% | 81.1% | 93/1028 |
| mobil | 0.60 | 84.7% | 83.6% | 75/1028 |
| mobil | 0.72 | 81.4% | 88.0% | 50/1028 |
| mobil | 0.82 | 77.7% | 92.9% | 27/1028 |
| motor | 0.50 | 81.1% | 94.3% | 23/1014 |
| motor | 0.60 | 78.1% | 96.0% | 15/1014 |
| motor | 0.72 | 74.5% | 97.5% | 9/1014 |
| motor | 0.82 | 71.9% | 98.0% | 7/1014 |
