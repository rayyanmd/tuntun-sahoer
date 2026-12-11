#pragma once
// All pins and tuning values in one place. Values from tuntun-sahoer.md and the design doc.
#include <stdint.h>

#include "audio_policy.h"
#include "hazard.h"

// ---- Debug web UI (only in `pio run -e esp32cam-debug`) ----
#ifndef TS_DEBUG_WEB
#define TS_DEBUG_WEB 0
#endif
#define DEBUG_AP_SSID "TuntunSahoer-debug"
#define DEBUG_AP_PASS "tuntun123"
#define DEBUG_AP_CHANNEL 1
#define DEBUG_AP_MAX_CLIENTS 2

// ---- Pins (AI-Thinker ESP32-CAM) ----
#define PIN_TRIG 2
#define PIN_ECHO 12        // through 4.7k / 9.4k divider
#define PIN_BUTTON 3       // U0R, INPUT_PULLUP, button to GND
#define PIN_I2S_BCLK 14
#define PIN_I2S_LRC 15
#define PIN_I2S_DIN 13

// ---- Audio ----
#define AUDIO_SAMPLE_RATE 16000
#define BEEP_VOLUME 0.6f   // 0..1 software scale for generated beeps
#define VOICE_VOLUME 1.0f  // 0..1 software scale for voice clips (clips are pre-normalised by tools/process_voice.py)

#define BEEP_OBSTACLE_HZ 1000
#define BEEP_OBSTACLE_MS 60
#define BEEP_FAST_HZ 2000
#define BEEP_FAST_COUNT 3
#define BEEP_FAST_MS 50
#define BEEP_FAST_GAP_MS 40
#define BEEP_FAST_REPEAT_MS 300
#define BEEP_DROP_HZ_1 600
#define BEEP_DROP_HZ_2 400
#define BEEP_DROP_MS 150
#define BEEP_MISSING_CLIP_HZ 300  // played when a priority message clip is missing
#define BEEP_MISSING_CLIP_MS 120

// ---- Ultrasonic ----
// 1 = HC-SR04 mounted straight forward (detects objects/obstacles up to OBSTACLE_DIST_M,
//     no false "awas, turunan" on open space).
// 0 = HC-SR04 tilted 35-40 degrees DOWN to watch the floor and drop-offs.
#define SENSOR_MOUNT_FORWARD 1
#define OBSTACLE_DIST_M 2.0f           // detect objects up to 2.0 m ahead (slow beep at 2 m -> fast beep at 0.3 m)
#define OBSTACLE_BEEP_MAX_MS 900       // slow beep interval at 2.0 m (scales down to 100 ms at <= 0.3 m)
#define OBSTACLE_VOICE_DIST_M 1.2f     // speak object ID once when entering <= 1.2 m ("di depan ada orang", "awas, ada mobil/motor" or "awas, ada halangan")
#define OBSTACLE_VOICE_REARM_M 1.6f    // path must clear past 1.6 m before voice speaks again (no repeat spam)
#define OBSTACLE_VOICE_REPEAT_MS 3000  // minimum cooldown between separate approach voice announcements
#define OBSTACLE_VOICE_QUIET_MS 2000   // pause proximity beeps while voice clip finishes playing
#define PERSON_FRESH_MS 4500           // how long a camera orang/mobil/motor detection counts as fresh (64x64 model: ~2 s per frame)
#define DROPOFF_COOLDOWN_MS 4000       // minimum gap between drop-off alerts in floor-tilt mode
#define ULTRASONIC_PERIOD_MS 40
#define ECHO_TIMEOUT_US 25000  // ~4 m
#define SENSOR_ERROR_REPEAT_MS 60000
#define ULTRASONIC_LOG_MS 500

inline ts::HazardConfig makeHazardCfg() {
  ts::HazardConfig cfg{};
  cfg.obstacleM = OBSTACLE_DIST_M;
  cfg.dropCooldownMs = DROPOFF_COOLDOWN_MS;
  cfg.forwardMode = (SENSOR_MOUNT_FORWARD != 0);
  return cfg;
}
inline const ts::HazardConfig kHazardCfg = makeHazardCfg();
inline const ts::AlertConfig kAlertCfg{
    BEEP_FAST_REPEAT_MS,
    SENSOR_ERROR_REPEAT_MS,
    OBSTACLE_VOICE_REPEAT_MS,
    OBSTACLE_DIST_M,
    OBSTACLE_BEEP_MAX_MS,
    OBSTACLE_VOICE_DIST_M,
    OBSTACLE_VOICE_QUIET_MS,
    true,  // obstacleVoiceOnce: speak only once per approach, then progressive beeps only
    OBSTACLE_VOICE_REARM_M,
};

// ---- Vision / button ----
#define ANNOUNCE_MIN_CONF 0.60f
#define ANNOUNCE_INSTANT_CONF 0.72f
#define ANNOUNCE_FRAMES 2
#define ANNOUNCE_COOLDOWN_MS 3500
#define FORCE_SCAN_MIN_CONF 0.58f
#define BUTTON_LOCKOUT_MS 400

// ---- Hybrid mode: camera may speak first ----
// 1 = the camera names an orang / mobil / motor as soon as it is very sure, before the ultrasonic
//     sensor sees it (useful for vehicles 2-10 m away and for demos). Ultrasonic warnings still
//     interrupt it, and the <= 1.2 m announcement is skipped if the camera already said the same thing.
// 0 = ultrasonic-first only (the camera names objects only when something is <= 1.2 m).
#define CAMERA_EARLY_SPEAK 1
#define EARLY_SPEAK_MIN_CONF 0.80f      // stricter than ANNOUNCE_MIN_CONF: no distance check, so fewer false alarms
#define EARLY_SPEAK_FRAMES 2            // consecutive inference frames (~2 s each)
#define EARLY_SPEAK_LABEL_COOLDOWN_MS 10000  // same object name at most every 10 s
#define EARLY_SPEAK_GAP_MS 4000         // any two early announcements at least 4 s apart
#define EARLY_SPEAK_DEDUP_MS 6000       // skip the <= 1.2 m voice if the camera said the same name this recently
