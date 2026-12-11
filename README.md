# Tuntun Sahoer

**Smart Assistance Hazard Offline Edge Recognition** — a wearable assistive aid for blind and low-vision users built on an AI-Thinker ESP32-CAM.

It combines an ultrasonic sensor (for obstacles, fast-approaching objects, and optional drop-offs) with an on-device camera classifier that speaks Indonesian audio cues (*di depan ada orang*, *awas, ada mobil/motor*, *awas, ada halangan*, distance readouts, and optional stairs detection). Everything runs **100% offline** on the board.

![Platform](https://img.shields.io/badge/platform-ESP32--CAM-blue)
![Framework](https://img.shields.io/badge/framework-Arduino%20%7C%20PlatformIO-orange)
![ML](https://img.shields.io/badge/TinyML-TFLite%20Micro%20%7C%20Edge%20Impulse-green)

> **Safety:** This device is an extra aid, **not** a replacement for a white cane or a human guide. Test it thoroughly in safe environments with real users before anyone relies on it.

## Table of Contents

- [Features & Architecture](#features--architecture)
- [Hardware & Wiring](#hardware--wiring)
- [Sensor Mounting Modes](#sensor-mounting-modes)
- [What You Hear](#what-you-hear)
- [Quick Start (Build & Test)](#quick-start-build--test)
- [Flash the Board](#flash-the-board)
- [Power On](#power-on)
- [Vision Models (Built-in TinyML & Edge Impulse)](#vision-models-built-in-tinyml--edge-impulse)
- [Web Debugger (Phone)](#web-debugger-phone)
- [Voice Clips](#voice-clips)
- [Tuning](#tuning)
- [Performance & Limitations](#performance--limitations)
- [Project Layout](#project-layout)
- [Troubleshooting](#troubleshooting)
- [Credits](#credits)

---

## Features & Architecture

- **Offline edge inference:** Ships with a built-in quantized **TensorFlow Lite Micro (v10)** classifier for `orang` / `mobil` / `motor` / `lainnya` (`64×64 RGB int8`, `95.7 KB`) that works out of the box—no external model download required. Optionally supports a 4-class **Edge Impulse** classifier (`human`, `stairs_up`, `stairs_down`, `clear`).
- **Real-time ultrasonic hazard detection:** Interrupt-timed HC-SR04 readings every `40 ms` for progressive obstacle beeps (up to `2.0 m`), fast-approaching object alarms (`> 2.5 m/s`), and optional drop-off detection.
- **Indonesian voice feedback:** 20 pre-normalised WAV clips stored in LittleFS, played through a MAX98357 I2S amplifier.
- **On-demand force scan:** Single push button announces what is ahead plus distance (e.g. *"di depan ada orang, satu koma dua meter"*).
- **Phone web debugger:** Separate Wi-Fi AP debug build for live camera preview, probability bars, raw ultrasonic logging, and collecting training photos.

**FreeRTOS task split:**
- **Core 0:** Ultrasonic task (highest priority, interrupt-timed echo) + Audio task (I2S port 1, since ESP32-CAM's camera driver uses I2S port 0).
- **Core 1:** Vision + button task (and HTTP servers in debug builds only).

Design docs are in [`docs/superpowers/specs/`](docs/superpowers/specs/).

---

## Hardware & Wiring

Full parts notes, resistor colour codes, and assembly tips are in [`tuntun-sahoer.md`](tuntun-sahoer.md). The KiCad schematic is in [`hardware/tuntun-sahoer.kicad_sch`](hardware/tuntun-sahoer.kicad_sch).


### Parts Summary

| Component | Notes |
|---|---|
| AI-Thinker ESP32-CAM | Must have PSRAM (OV2640 camera) |
| HC-SR04 ultrasonic sensor | 5 V version; ECHO needs a voltage divider |
| MAX98357A I2S amplifier | Mono class-D amp |
| Speaker (2 W, 4–8 Ω) | Connect to MAX98357 `OUT+` / `OUT-` only |
| Momentary push button | Force scan (`INPUT_PULLUP` to GND) |
| 3 × 4.7 kΩ resistors | Voltage divider on ECHO (`5 V → 3.33 V`) |
| 470–1000 µF capacitor | Across 5 V and GND near MAX98357 |
| 5 V 2 A power supply / power bank | Weak USB ports cause brownouts |
| ESP32-CAM-MB programmer *(recommended)* | Simplifies flashing firmware & LittleFS |

### Pin Summary

| ESP32-CAM Pin | Connected To |
|---|---|
| `GPIO2` | HC-SR04 `TRIG` |
| `GPIO3` (`U0R`) | Push button → `GND` |
| `GPIO12` | HC-SR04 `ECHO` (via `4.7 kΩ / 9.4 kΩ` divider) |
| `GPIO13` | MAX98357 `DIN` |
| `GPIO14` | MAX98357 `BCLK` |
| `GPIO15` | MAX98357 `LRC` |

---

## Sensor Mounting Modes

Configure the mounting mode in [`src/config.h`](src/config.h) via `SENSOR_MOUNT_FORWARD`:

1. **Forward mode — default (`SENSOR_MOUNT_FORWARD 1`):**
   - Mount the HC-SR04 **chest-high, facing straight forward**.
   - Detects obstacles up to `2.0 m` (`OBSTACLE_DIST_M`) with progressive beeps and speaks once when entering `≤ 1.2 m` (*"di depan ada orang"*, *"awas, ada mobil/motor"* or *"awas, ada halangan"*).
   - Disables floor learning and drop-off alarms (prevents false *"awas, turunan"* in open spaces). Ready in `~0.8 s`.
2. **Floor-tilt mode (`SENSOR_MOUNT_FORWARD 0`):**
   - Mount the HC-SR04 **chest-high, tilted 35–40° downward** (not 15–20° as noted in the early `tuntun-sahoer.md` draft; at 15–20° the floor is 4–5 m away, past the sensor's reliable range).
   - At 35–40° the floor reads around `2 m`: closer than the floor band (`± 0.25 m`) is an obstacle; farther (or no echo for `200 ms`) triggers a drop-off alarm.
   - Learns the floor distance on boot (`~2 s`, fallback `2.0 m` after `5 s`) and re-learns automatically if a steady reading (`1.0–3.5 m`, `≥ obstacleM`) holds for `3 s`.

---

## What You Hear

| Sound / Voice | Meaning |
|---|---|
| *"siap"* | Ready (`~0.8 s` in forward mode; `~2 s` in floor-tilt mode after floor is learned) |
| Short beeps, faster when closer | Obstacle within `2.0 m` (`900 ms` interval at `2.0 m` → `100 ms` at `≤ 0.3 m`) |
| *"di depan ada orang"* / *"awas, ada mobil"* / *"awas, ada motor"* or *"awas, ada halangan"* | Spoken once when an object enters `≤ 1.2 m` (mobil/motor need a model trained with those classes) (re-arms after path clears `> 1.6 m`) |
| Rapid high triple beeps | Something approaching faster than `2.5 m/s` within `2.0 m` |
| *"di depan ada orang"* | Standalone camera classification |
| Button → *"di depan ada orang, satu koma dua meter"* | Force scan found a person (`≥ 0.58`) + distance |
| Button → *"awas, ada halangan, satu koma nol meter"* | Force scan found an obstacle `< 2.0 m` (not a person) + distance |
| Button → *"tidak ada apa-apa, …"* | Force scan found nothing within `2.0 m` |
| *"sensor jarak bermasalah"* | Ultrasonic sensor failure / no echo for `10 s` (check wiring) |
| Three low tones instead of *"siap"* (or button answer) | Voice clips missing: run `pio run -t uploadfs` |

Warnings always interrupt camera announcements. Obstacle beeps pause while a voice clip or button answer is playing, while fast-object and drop-off alarms still interrupt immediately.

### Hybrid mode (camera may speak first)

On by default (`CAMERA_EARLY_SPEAK 1` in [`src/config.h`](src/config.h)). The ultrasonic sensor stays the main trigger, but the camera may name an object **before** it is within `1.2 m` when it is very sure:

- the same `orang` / `mobil` / `motor` must reach `≥ 0.80` on **2 consecutive frames** (`EARLY_SPEAK_MIN_CONF`, `EARLY_SPEAK_FRAMES`);
- the same name is repeated at most every `10 s`, and any two early announcements are at least `4 s` apart;
- it never speaks while something else is playing or during a fast-object / drop-off warning, and every ultrasonic sound interrupts it;
- if the camera already said the same name within `6 s`, the `≤ 1.2 m` announcement is skipped (beeps only).

Why ultrasonic stays first: it reacts every `40 ms` (the camera needs ~2 s per frame), it knows the distance (the camera can't tell a car 2 m away from one 10 m away), and it detects every physical object, including ones the camera has no class for. Set `CAMERA_EARLY_SPEAK 0` to go back to ultrasonic-first only.

---

## Quick Start (Build & Test)

### Prerequisites

- [PlatformIO CLI](https://platformio.org/) (`pio`)
- USB-serial driver (e.g., CH340/CP2102) for your ESP32-CAM-MB or USB-TTL adapter
- Python 3 *(optional: `tools/process_voice.py` and `tools/dataset/prepare_dataset.py` use the standard library only; `prepare_vehicles.py` needs Pillow; `tools/train/` needs Python 3.11 + TensorFlow 2.18 — see the header of `train_classifier.py`)*

### Clone, Test & Build

```bash
git clone https://github.com/rayyanmd/tuntun-sahoer.git
cd tuntun-sahoer

# Unit tests for core decision logic (runs on your computer, no hardware needed)
pio test -e native

# Optional: unit tests for dataset preparation script
python3 -m unittest discover -s tools/dataset

# Build the firmware (includes built-in TFLite Micro 4-class v9 model)
pio run
```

---

## Flash the Board

Voice clips live in LittleFS and are uploaded separately from the firmware. Both persist when moving the board.

### With the ESP32-CAM-MB programmer *(recommended)*

Seat the ESP32-CAM on the MB and plug in USB (no `GPIO0` jumper needed; the MB handles bootloader reset automatically):

```bash
pio run -t upload      # firmware
pio run -t uploadfs    # voice clips (data/audio -> LittleFS)
```

Then move the ESP32-CAM back to the breadboard and power it from a `5 V 2 A` supply.

### Flashing in place on the breadboard (USB-serial adapter)

1. Unplug the button wire from `GPIO3` (`U0R`) and the `ECHO` wire from `GPIO12`.
2. Connect `GPIO0` to `GND`, then power/reset the board.
3. Run the two upload commands above.
4. Remove the `GPIO0` link, reconnect the button and `ECHO` wires, and press reset.

**Serial logs (`115200` baud):** `pio device monitor`. On the MB the ultrasonic sensor isn't connected, so `dist -1.00` is expected. To read logs on the breadboard, connect a USB-serial adapter's `RX` to **`U0T` (`GPIO1`)** and `GND` to `GND` (TX-only, since `GPIO3` is used by the button).

---

## Power On

Without a serial monitor, the boot audio tells you what happened:

| You hear | Meaning |
|---|---|
| *"siap"* after `~0.8 s` (forward mode) or `~2 s` (floor-tilt mode) | System ready |
| *"siap"* after `~5 s`, then *"awas, turunan"* *(floor-tilt mode)* | No echo: check `ECHO` divider → `GPIO12`, `TRIG` → `GPIO2`, sensor `5 V`/`GND` |
| *"sensor jarak bermasalah"* (every minute) | No ultrasonic echo detected: check sensor wiring |
| Three low tones | Voice clips missing: run `pio run -t uploadfs` |
| Silence | Check MAX98357 `VIN` `5 V`, shared grounds, `SD` pin not tied to `GND` |

---

## Vision Models (Built-in TinyML & Edge Impulse)

The firmware automatically selects a detector at compile time in this priority order:
1. **Edge Impulse** (`src/detector_ei.cpp`) — if `lib/tuntun-sahoer_inferencing/` is present.
2. **Built-in TFLite Micro** (`src/detector_tflm.cpp` + `src/vision_model_data.h`) — active by default.
3. **Stub / Ultrasonic-only** (`src/detector_stub.cpp`) — if neither model is present.

### Built-in TFLite Micro Model (Default — v10)

Included directly in [`src/vision_model_data.h`](src/vision_model_data.h):
- **Task:** 4-class image classifier: `orang` (*"di depan ada orang"*), `mobil` (*"awas, ada mobil"*), `motor` (*"awas, ada motor"*), `lainnya` (never announced; the ultrasonic sensor says *"awas, ada halangan"*)
- **Architecture:** MobileNetV1 (`alpha=0.25`, truncated at `conv_pw_8_relu`), **`64×64 RGB`**, full-integer `int8` quantization (`95.7 KB`)
- **Data:** COCO, Roboflow `vehicle-detection-ashiv` (Indonesian vehicles), `orang-nbo9x` (people) and `data-test_2-6-meter` (Indonesian sidewalks, pedestrian view), and 74 real ESP32-CAM person photos
- **Results, data sources & how it was trained (ID):** [`docs/model-report.md`](docs/model-report.md)

The firmware reads the class list and input size from the model header, so a retrained model drops in without code changes. To retrain:

```bash
# cut mobil/motor or orang crops from a Roboflow/COCO detection export
python -I tools/dataset/prepare_vehicles.py --coco <export> --out <crops>
python -I tools/dataset/prepare_people.py --coco <export> --out <crops>
# train (one folder per class) -> writes src/vision_model_data.h + docs/model-report.md
python -I tools/train/train_classifier.py --data <dataset> --size 64
# check on real ESP32-CAM photos (esp32*.jpg)
python -I tools/train/eval_real.py --data <dataset>
```

On boot, the serial log prints:
`TFLM model ready: 64x64x3 int8 (95 KB), arena used: 45204 / 262144 B, classes: orang mobil motor lainnya`

### Optional: 4-Class Edge Impulse Classifier

To classify `human`, `stairs_up`, `stairs_down`, and `clear` (`96×96` grayscale, MobileNetV2 transfer learning), follow the full pipeline in [`docs/model-pipeline.md`](docs/model-pipeline.md) *(ID)*:
- Downloading Roboflow datasets (`COCO JSON`)
- Collecting real ESP32-CAM photos with the web debugger
- Filtering and balancing with [`tools/dataset/prepare_dataset.py`](tools/dataset/prepare_dataset.py)
- Training in Edge Impulse Studio and field calibration

Export the trained project as an **Arduino library (Quantized int8)**, unzip it into `lib/` so `lib/tuntun-sahoer_inferencing/` exists, and rebuild. On boot the log prints: `model ready: 96x96 classifier, 4 labels`.

If your Edge Impulse project has a different name, either rename the project before exporting or update `#include` / `__has_include(<tuntun-sahoer_inferencing.h>)` in `src/detector_ei.cpp`, `src/detector_tflm.cpp`, and `src/detector_stub.cpp`.

---

## Web Debugger (Phone)

A separate debug build starts a Wi-Fi Access Point and serves a live diagnostic page. Use it for calibration and dataset collection only—**do not use the debug build as the everyday wearable** (the normal build has Wi-Fi disabled to save power and avoid current spikes).

1. Flash the debug build (`uploadfs` only needed if voice clips changed):
   ```bash
   pio run -e esp32cam-debug -t upload
   ```
2. Move the board back to the breadboard and power it.
3. On your phone, join Wi-Fi **`TuntunSahoer-debug`** (password: `tuntun123`) and open **`http://192.168.4.1`**. Stay connected if your phone reports *"No internet"*.

| Panel | Meaning |
|---|---|
| Camera view | Live MJPEG preview (`~22 FPS`). Darkened sides are outside the square crop fed to the model |
| What the model sees | Live class probability bars |
| Record sensor data | Records raw ultrasonic readings for `20 s`, downloads `.json`, and summarises no-echo %, noisy pulses, and jumps |
| Collect training photos | Saves the current `320×240` frame as `<class>.<time>.jpg` |
| Coloured strip | Current hazard & distance (green clear, yellow obstacle, red drop-off, violet fast object, grey disconnected) |
| Range waterfall | `0–4 m` across, last `10 s` downward (blue = floor band, dashed = obstacle limit, red ticks = no echo) |
| Sensor cycle | Slowest ultrasonic loop cycle in the last second (should stay `≤ 50 ms`) |
| Playing / Last said | Current audio state and last spoken phrase |
| Board | Model status, inference time, FPS, free heap/PSRAM, connected clients, last reset reason (`brownout` = power dipped) |

Return to normal wearable mode anytime by flashing `pio run -t upload`.

---

## Voice Clips

`data/audio/*.wav` contains **20 Indonesian clips** for the default forward-mode v9 build, generated with the macOS voice *Damayanti* and loudness-normalised by [`tools/process_voice.py`](tools/process_voice.py) (optional clips for floor-tilt drop-off and Edge Impulse stairs mode can be uncommented in `tools/make_voice.sh`):

```bash
bash tools/make_voice.sh     # regenerate clips (macOS only)
```

You can replace any clip with your own recording using the same filename. Required format: **16 kHz, mono, 16-bit PCM WAV**, with the audio data chunk starting within the first `4.5 KB` of the file. Run `pio run -t uploadfs` afterwards.

---

## Tuning

All pins and runtime settings live in [`src/config.h`](src/config.h); base hazard defaults are in [`lib/ts_core/src/hazard.h`](lib/ts_core/src/hazard.h).

| Parameter | Default (`src/config.h`) | Notes |
|---|---|---|
| `SENSOR_MOUNT_FORWARD` | `1` | `1` = straight forward, `0` = tilted 35–40° down |
| `ULTRASONIC_PERIOD_MS` | `40 ms` | Ultrasonic measurement interval |
| `OBSTACLE_DIST_M` | `2.0 m` | Progressive obstacle beep range (`900 ms` → `100 ms` at `≤ 0.3 m`) |
| `OBSTACLE_VOICE_DIST_M` | `1.2 m` | Speak once (*"di depan ada orang"* / *"awas, ada mobil/motor"* / *"awas, ada halangan"*) on approach |
| `OBSTACLE_VOICE_REARM_M` | `1.6 m` | Distance required to re-arm obstacle speech |
| Fast object (`fastSpeedMps` / `fastMaxM`) | `> 2.5 m/s` within `2.0 m` | Defined in `hazard.h` |
| Floor band / Drop-off *(floor-tilt mode)* | `floor ± 0.25 m` / `200 ms` no echo | `DROPOFF_COOLDOWN_MS = 4000 ms` |
| `ANNOUNCE_MIN_CONF` / `ANNOUNCE_FRAMES` | `0.60` in `2` consecutive frames | Or instant at `ANNOUNCE_INSTANT_CONF = 0.72` |
| `ANNOUNCE_COOLDOWN_MS` | `3500 ms` | Minimum gap between repeated standalone camera labels |
| `FORCE_SCAN_MIN_CONF` | `0.58` | Top class threshold on button press (ignores cooldown) |
| `BUTTON_LOCKOUT_MS` | `400 ms` | Button debounce lockout |
| `BEEP_VOLUME` / `VOICE_VOLUME` | `0.6` / `1.0` | Software gain (`0.0–1.0`) |

---

## Performance & Limitations

Built-in TinyML v10 model on the AI-Thinker ESP32-CAM ([`docs/model-report.md`](docs/model-report.md)):

| Metric | Value |
|---|---|
| Model size (`int8`) | `95.7 KB` (`~2.08M MACs`) |
| Inference time (`inferMs`) | estimated `~2 s` (not yet measured on the board) |
| PSRAM tensor arena used | `45 KB` / `262 KB` (measured) |
| Validation accuracy | `85.2%` (`1,480` images) |
| `P ≥ 0.60` recall / precision | `orang` `79%` / `94%`, `mobil` `85%` / `84%`, `motor` `78%` / `96%` |
| `P ≥ 0.82` precision (hybrid mode) | `orang` `99%`, `mobil` `93%`, `motor` `98%` |
| Real ESP32-CAM person photos (held out) | `13 / 15` at `P(orang) ≥ 0.60` |

**Known limitations:**
- **Lighting:** The OV2640 camera degrades in very low light or strong backlight; ultrasonic detection continues unaffected.
- **Power supply:** Requires a stable `5 V 2 A` power bank/supply and the `470–1000 µF` decoupling capacitor near MAX98357 to avoid brownouts during Wi-Fi or loud audio playback.
- **Ultrasonic acoustics:** Soft materials (thick fabric) or steep angles can absorb/deflect ultrasonic echoes.

---

## Project Layout

```text
lib/ts_core/         Pure C++ decision logic & telemetry JSON (no Arduino deps, host unit-tested)
src/                 ESP32-CAM firmware:
                       main.cpp, config.h, audio (I2S1), ultrasonic (ISR-timed echo),
                       camera, detector_tflm.cpp + vision_model_data.h (built-in TinyML v10),
                       detector_ei.cpp (optional Edge Impulse), detector_stub.cpp,
                       vision + button, debug_web (debug build only)
data/audio/          20 Indonesian voice clips uploaded to LittleFS
hardware/            KiCad schematic and project files (tuntun-sahoer.kicad_sch)
docs/                Model v9 report (ID), Edge Impulse pipeline (ID), specs & plans
test/                Native PlatformIO unit tests (hazard, announce, audio_policy, phrase, telemetry)
tools/               make_voice.sh, process_voice.py, dataset/prepare_dataset.py + prepare_vehicles.py + prepare_people.py (+ tests),
                     train/train_classifier.py + eval_real.py (camera model training)
tuntun-sahoer.md     Detailed hardware BOM, wiring guide, and power/upload troubleshooting
```

---

## Troubleshooting

See [`tuntun-sahoer.md`](tuntun-sahoer.md) for power, boot, and wiring troubleshooting. Firmware-specific checks:

| Problem | What to check |
|---|---|
| Beeps work but no speech; log says `clip missing` | Run `pio run -t uploadfs` |
| Drop-off alarm all the time *(floor-tilt mode)* | Sensor tilt too shallow (aim 35–40° down), or set `SENSOR_MOUNT_FORWARD 1` |
| Obstacle beeps all the time | Object within `2.0 m`, tilt too steep, or *"siap"* learned while facing a wall |
| `camera init failed` | Check camera ribbon seating and PSRAM board; ultrasonic still works |
| Random restarts (`brownout` in debugger) | Use a `5 V 2 A` supply and add a `470–1000 µF` capacitor across `5 V` and `GND` near MAX98357 |

---

## Credits

- **Libraries:** [TensorFlowLite_ESP32](https://github.com/tanakamasayuki/TensorFlowLite_ESP32), [PlatformIO](https://platformio.org/), [Edge Impulse](https://edgeimpulse.com/)
- **Datasets:** COCO (`train2017`), Roboflow Universe (`isabinimam/vehicle-detection-ashiv`, `object-detection-nsvxf/orang-nbo9x`, plus optional Edge Impulse stairs sets `indoor-person`, `escalator-stairs`, `sidewalk-segmentation`), and original ESP32-CAM captures.
