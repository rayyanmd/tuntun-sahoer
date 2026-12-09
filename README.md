# Tuntun Sahoer

**Smart Assistance Hazard Offline Edge Recognition**: a wearable aid for blind users built on an AI-Thinker ESP32-CAM. It beeps for obstacles, fast-approaching objects and drop-offs (ultrasonic). It also speaks in Indonesian when the camera classifies the view as a person (*orang*). Everything runs offline on the board.

> **Safety:** This is an extra aid, not a replacement for a cane or guide. Test it with real users before anyone relies on it.

Hardware, parts list and wiring are in [`tuntun-sahoer.md`](tuntun-sahoer.md). The firmware design is in [`docs/superpowers/specs/`](docs/superpowers/specs/).

## One wiring change from `tuntun-sahoer.md`

Mount the HC-SR04 **chest-high, tilted 35–40° downward** (not 15–20°). At 15–20° the floor is 4–5 m ahead, past the sensor's reliable range, so normal floor would trigger drop-off alarms. At 35–40° the floor reads about 2 m ahead:

- anything closer than the floor is an obstacle,
- anything farther (or no echo) is a drop-off.

## What you hear

| Sound | Meaning |
|---|---|
| "siap" | Ready. The floor distance has been learned |
| Short beeps, faster when closer | Obstacle within 1.5 m |
| Rapid high triple beeps | Something approaching faster than 2.5 m/s |
| Low two-tone + "awas, turunan" | Drop-off / stairs going down |
| "tangga turun" / "tangga naik" / "orang" | Camera classification (≥ 0.7 on 3 frames in a row) |
| Button → "orang, satu koma dua meter" | Force scan (top class ≥ 0.5) + distance |
| Button → "tidak ada apa-apa, …" | Force scan found nothing |
| "sensor jarak bermasalah" | No ultrasonic echo for 10 s (check wiring) |
| Three low tones instead of "siap" (or instead of a button answer) | Voice clips missing: run `pio run -t uploadfs` |

Warnings always interrupt camera announcements. Obstacle beeps pause while a button answer is playing. Fast-object and drop-off warnings still interrupt it.

## Build and test

Needs [PlatformIO](https://platformio.org/) (`pio`).

```bash
pio test -e native     # unit tests for all decision logic (runs on your computer)
pio run                # build the firmware
```

## Flash the board

The voice clips live in LittleFS and are uploaded separately from the firmware. Both survive moving the board.

**With the ESP32-CAM-MB programmer (recommended):** seat the ESP32-CAM on the MB and plug in USB (no GPIO0 link needed, the MB resets into the bootloader itself):

```bash
pio run -t upload      # firmware
pio run -t uploadfs    # voice clips (data/audio -> LittleFS)
```

Then move the ESP32-CAM back to the breadboard and power it from the 5V supply.

**Flashing in place on the breadboard (USB-serial adapter):**

1. Unplug the button wire from GPIO3 (U0R) and the ECHO wire from GPIO12.
2. Connect GPIO0 to GND, then power/reset the board.
3. Run the two upload commands above.
4. Remove the GPIO0 link, reconnect the button and ECHO wires, press reset.

**Logs:** `pio device monitor`. On the MB the sensor isn't connected, so `dist -1.00` and "drop-off" are expected there. To read logs on the breadboard, connect a USB-serial adapter's RX to **U0T (GPIO1)** and GND to GND (TX only: GPIO3 is the button).

## Power on

Without a serial log, the sounds tell you what is happening:

| You hear | Meaning |
|---|---|
| "siap" about 2 s after power-on | Sensor OK, floor learned |
| "siap" only after ~5 s, then "awas, turunan" | No echo: check ECHO divider -> GPIO12, TRIG -> GPIO2, sensor 5V/GND |
| "sensor jarak bermasalah" (every minute) | Still no echo after 10 s: same check |
| Three low tones | Voice clips missing: run `pio run -t uploadfs` on the MB |
| Silence | Check MAX98357 VIN 5V, shared grounds, SD pin not tied to GND |

Stand still, facing open floor, until you hear **"siap"** (about 2 s). The device learns the floor distance in that time. If it can't (you're facing a wall, or the sensor is unplugged), it falls back to 2.0 m after 5 s. If the learned floor was wrong (someone stood in front of you) or your posture changes, it re-learns the floor once a steady new reading between 1.5 and 3.5 m holds for 3 s.

## Add the Edge Impulse model

Until a model is installed, the firmware runs with ultrasonic and the button only. The button answers "tidak ada apa-apa" plus the distance.

The camera runs an **image classifier** with 4 classes: `human`, `stairs_up`, `stairs_down`, `clear` (96×96 grayscale, MobileNetV2 transfer learning). The full pipeline is in [`docs/model-pipeline.md`](docs/model-pipeline.md):
- downloading the Roboflow datasets,
- taking real ESP32-CAM photos with the debugger,
- sorting and balancing with `tools/dataset/prepare_dataset.py`,
- Edge Impulse settings,
- field calibration.

In short: export the trained project as an **Arduino library**, unzip it into `lib/` so that `lib/tuntun-sahoer_inferencing/` exists, and rebuild. On boot the log says `model ready: 96x96 classifier, 4 labels`.

If your Edge Impulse project has a different name, the header has a different name too. Either rename the project before exporting, or change the `__has_include(<tuntun-sahoer_inferencing.h>)` lines in `src/detector_ei.cpp` and `src/detector_stub.cpp`.

Better data reduces false alarms. Take more pictures **with the ESP32-CAM itself**, mounted at chest height, in varied light and places.

## Web debugger (phone)

A separate debug build adds a Wi-Fi network from the board and a page that shows the camera view (with the model's class probabilities) and live sensor data, records raw sensor data, and saves training photos. Use it for tuning only. **Don't use the debug build as the everyday wearable**: the normal build has no Wi-Fi.

1. Put the ESP32-CAM on the MB and flash the debug build (voice clips are unchanged, `uploadfs` only if you changed them):
   ```bash
   pio run -e esp32cam-debug -t upload
   ```
2. Move it to the breadboard and power it.
3. On your phone, join Wi-Fi **`TuntunSahoer-debug`** (password `tuntun123`) and open **http://192.168.4.1**. Phones may say "no internet"; stay connected anyway.

What the page shows:

| Part | Meaning |
|---|---|
| Camera view | What the camera sees. The darkened sides are outside the square the model looks at. The label is the top class and its probability |
| What the model sees | Probability bars for human / stairs up / stairs down / clear |
| Record sensor data | Records every raw ultrasonic reading for 20 s, downloads a `.json` file and shows a summary (no echo %, noisy pulses, jumps) |
| Collect training photos | Saves the current frame as `<class>.<time>.jpg` for the dataset |
| Coloured strip | Current hazard and distance (green clear, yellow obstacle, red drop-off, violet fast object, grey board not reachable) |
| Range waterfall | 0–4 m across, last 10 s downward. Blue band = learned floor ± 0.25 m, dashed line = 1.5 m obstacle limit, red ticks on the right = no echo |
| Sensor cycle | Slowest ultrasonic cycle in the last second. Should stay at or under 50 ms (red above that) |
| Playing / Last said | What the speaker is doing and the last phrase spoken |
| Board | Model installed, inference time, frames per second, free memory, connected phones, why the board last restarted (`brownout` = power dipped) |

Back to normal: flash `pio run -t upload` again.

## Voice clips

`data/audio/*.wav` were generated with the macOS Indonesian voice *Damayanti*:

```bash
bash tools/make_voice.sh     # regenerate all 22 clips (macOS only)
```

You can replace any file with your own recording of the same name. Format: 16 kHz, mono, 16-bit PCM WAV, with the audio data starting within the first 4.5 KB of the file (normal WAV files do). Run `pio run -t uploadfs` afterwards.

## Tuning

All pins and values are in [`src/config.h`](src/config.h). Hazard thresholds are the defaults in [`lib/ts_core/src/hazard.h`](lib/ts_core/src/hazard.h).

| Value | Default |
|---|---|
| Ultrasonic reading interval | 40 ms |
| Obstacle warning | closer than 1.5 m (and below the floor band) |
| Fast object | closing faster than 2.5 m/s and closer than 2 m |
| Floor band | learned floor ± 0.25 m |
| Drop-off | above the floor band, or no echo for 200 ms |
| Camera announcement | confidence ≥ 0.7 in 3 consecutive frames, same label at most every 5 s |
| Force scan | top result ≥ 0.5, ignores cooldown |
| Button lockout | 400 ms |
| Beep volume | `BEEP_VOLUME` 0.6 |
| Voice volume | `VOICE_VOLUME` 1.0 (clips are pre-normalised) |

## Project layout

```
lib/ts_core/     decision logic + telemetry JSON, no Arduino code, unit tested (test/)
src/             hardware: audio (I2S1), ultrasonic (interrupt-timed echo), camera, detector, vision + button,
                 debug_web (debug build only), config
data/audio/      voice clips for LittleFS
tools/           make_voice.sh
```

Tasks: ultrasonic (core 0, highest priority), audio (core 0) and vision (core 1). Audio uses I2S port 1, because the ESP32 camera driver uses port 0.

## Troubleshooting

See the troubleshooting table in [`tuntun-sahoer.md`](tuntun-sahoer.md) for power, boot and upload problems. Firmware-specific:

| Problem | Check |
|---|---|
| Beeps but no speech, log says `clip missing` | Run `pio run -t uploadfs` |
| Drop-off alarm all the time | Sensor tilt too shallow; aim it 35–40° down |
| Obstacle beeps all the time | Sensor tilt too steep, or "siap" was learned while facing something close |
| `camera init failed` | Camera ribbon seated? PSRAM board? Ultrasonic still works |
