# Rekap Dataset & Model TinyML — Tuntun Sahoer (v4)

Dokumen ini merangkum seluruh dataset, proses kurasi, konfigurasi pelatihan, dan hasil evaluasi model **TinyML deteksi `orang` (offline di ESP32-CAM)** versi **v4**.

- **Paket arsip dataset lengkap (1 file `.zip`):** [`tuntun-dataset-v4.zip`](tuntun-dataset-v4.zip) (`5,58 MB` — berisi folder `orang/`, `not_orang/`, `manifest.csv`, dan `README.md`)
- **Model terkuantisasi (`int8` C header):** [`../src/vision_model_data.h`](../src/vision_model_data.h) (`100,4 KB`)
- **Preview visual sampel:** [`kaggle-people-selected.png`](kaggle-people-selected.png) & [`dataset-preview.png`](dataset-preview.png)

---

## 1. Tujuan & Pembagian Tugas Sistem

| Komponen | Tugas | Output Suara |
|---|---|---|
| **Kamera OV2640 + TinyML v4 (`48×48 RGB int8`)** | Mengidentifikasi **apakah objek adalah `orang`** (`orang` vs `not_orang`) | **`"orang"`** (1× saat jarak `≤ 1,2 m`) |
| **Sensor Ultrasonik HC-SR04 (lurus ke depan)** | Mendeteksi **semua halangan fisik** (`0,3–2,0 m`) + kecepatan mendekat | Bip progresif (`900 ms` di `2,0 m` → `100 ms` di `≤ 0,3 m`) + **`"awas, ada halangan"`** (1× di `≤ 1,2 m` jika bukan orang) |

> **Catatan:** Foto `not_orang` (bukan orang) **tidak diumumkan oleh kamera**; fungsinya hanya sebagai contoh negatif saat pelatihan agar benda biasa (kursi, meja, tembok, pintu, tangga, plafon) tidak salah ditebak sebagai `orang`.

---

## 2. Komposisi Dataset Final (`1.192` Gambar Unik)

### A. Kelas `orang` (Positif — `518` gambar)

| Sumber | Jumlah | Resolusi Arsip | Keterangan Kurasi |
|---|---:|---|---|
| **Kaggle `adilshamim8/people-detection`** | `386` | `160×160` | Disaring dari `15.386` gambar (`113.548` bbox): POV depan tegak (`tinggi bbox 45–93%`, rasio `1,6–3,5`, `cx ∈ [0,34..0,66]`), *center-crop* tepat pada **orang paling tengah** jika banyak orang; otomatis membuang `11` foto CCTV plafon (`point0*`) & `3` foto 4-panel mosaic |
| **Lokal `edge_impulse_coco.zip`** | `120` | `64×64` | Kelas `orang` dari dataset lokal awal (berdiri/berjalan indoor & outdoor) |
| **Foto Asli ESP32-CAM (POCO X8 Pro)** | `12` | `320×240` | Foto asli OV2640 jarak dekat–sedang dengan wajah/kepala & bahu yang jelas (`8` foto dada/kain tanpa wajah dan `3` duplikat MD5 dikeluarkan agar tidak memicu false positive pada benda putih) |
| **Total `orang`** | **`518`** | — | — |

### B. Kelas `not_orang` (Negatif / Clear — `674` gambar)

| Sumber | Jumlah | Resolusi Arsip | Keterangan Kurasi |
|---|---:|---|---|
| **Lokal `edge_impulse_coco.zip`** | `240` | `64×64` | `120` foto `obstacle` (kursi, meja, mobil, tiang, bangku, pot) + `120` foto `tangga` |
| **Close-up Crop Benda Non-Orang** | `190` | `64×64` | Crop 55% tengah dari foto `not_orang` agar benda jarak dekat (`0,4–1,2 m`) dikenali sebagai bukan orang |
| **Synthetik Dinding / Lantai Polos** | `100` | `64×64` | Gradien warna terang–gelap + noise sensor (`seed=42`) untuk mencegah alarm palsu pada tembok kosong |
| **COCO `val2017-mini500` (non-person)** | `74` | `64×64` | Foto indoor/outdoor resmi COCO yang tidak memiliki anotasi `person` |
| **COCO `coco128` (non-person)** | `65` | `64×64` | Foto benda/ruangan resmi COCO tanpa manusia |
| **Foto Asli ESP32-CAM (POCO X8 Pro)** | `5` | `320×240` | Plafon ruangan & tangga gelap asli kamera OV2640 |
| **Total `not_orang`** | **`674`** | — | — |

---

## 3. Strategi Pelatihan & Kuantisasi (`v4`)

- **Pembagian Data:** Stratified 80% Train / 20% Val (`Val = 235` gambar: `101 orang`, `134 not_orang`), plus **6 foto asli ESP32-CAM held-out** (`4 orang`, `2 negatif`). Pada set latih, foto asli ESP32-CAM diberi pengulangan ringan (`3×` untuk `orang`, `8×` untuk negatif plafon/tangga) → total `988` sampel latih (`429 orang`, `559 not_orang`).
- **Bobot Kelas (*Sample Weight*):** `not_orang = 1,30`, `orang = 0,82` (penalti ~1,58× lebih berat untuk false positive `orang` pada benda biasa).
- **Arsitektur:** `MobileNetV1 (alpha=0.25)` dipotong pada layer `conv_pw_8_relu` + `GlobalAveragePooling2D` + `Dropout(0.35)` + `Dense(2, softmax)` — input **`48×48 RGB`**.
- **Augmentasi Domain OV2640:** flip horizontal, rotasi `±10%`, zoom `±14%`, kontras `±22%`, brightness `±20%`, penggelapan/penguatan gain `0,55–1,15×`, dan *Gaussian noise* (`stddev=4,0`).
- **Kuantisasi:** Full-Integer **INT8 PTQ** (input `int8`, output `int8`, `scale=1.0`, `zp=-128`), hanya menggunakan **7 operator TFLite standar** (`ADD`, `CONV_2D`, `DEPTHWISE_CONV_2D`, `FULLY_CONNECTED`, `MEAN`, `MUL`, `SOFTMAX`).

---

## 4. Hasil Evaluasi & Performa Aktual di ESP32-CAM

### A. Kurva Akurasi Validasi (`int8`, `235` gambar val + `17` foto asli POCO)

| Ambang `P(orang)` | Recall `orang` | Precision `orang` | False Positive Rate (`not_orang`) | Foto Asli POCO (`neg_FP`) |
|---:|---:|---:|---:|---:|
| `0,50` | `97,0%` (`98/101`) | `87,5%` | `10,4%` (`14/134`) | `0 / 5` (`0,11–0,17`) |
| **`0,60` *(2 frame)*** | **`94,1%` (`95/101`)** | **`91,3%`** | **`6,7%` (`9/134`)** | **`0 / 5`** |
| **`0,72` *(1 frame instan)*** | **`~86%`** | **`94,5%`** | **`3,7%` (`5/134`)** | **`0 / 5`** |
| `0,82` | `79,2%` (`80/101`) | `95,2%` | `3,0%` (`4/134`) | `0 / 5` |

- **Close-up benda non-orang salah tebak @ `0,82`:** `0 / 38` (`0%`)
- **Dinding kosong salah tebak @ `0,82`:** `0 / 20` (`0%`)
- **Ambang aktif di firmware ([`src/config.h`](../src/config.h)):** `ANNOUNCE_MIN_CONF = 0.60f` (konfirmasi 2 frame berturut-turut) atau `ANNOUNCE_INSTANT_CONF = 0.72f` (1 frame langsung).

### B. Jejak Sumber Daya Terukur di Chip AI-Thinker ESP32-CAM

| Metrik Hardware | Nilai Terukur |
|---|---|
| **Ukuran Model `int8`** | **`100,4 KB`** |
| **Komputasi** | **`1,17 juta MACs`** |
| **Waktu Inferensi Aktual (`inferMs`)** | **`~1.128 ms`** *(turun 3,9× dari `4.422 ms`)* |
| **Arena PSRAM Terpakai (`arena_used_bytes`)** | **`30.868 B` (~30 KB)** dari `262 KB` |
| **Flash Firmware (`esp32cam-debug`)** | **`38,5%`** (`1.135.765 / 2.949.120 B`) |
| **RAM Internal (`esp32cam-debug`)** | **`21,5%`** (`70.292 / 327.680 B`) |
| **Preview Kamera HP (`http://192.168.4.1`)** | **`~22 FPS`** |
