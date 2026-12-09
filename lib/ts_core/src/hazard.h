#pragma once
// Ultrasonic hazard logic: median filter, approach speed, floor baseline, hazard state.
#include "ts_types.h"

namespace ts {

struct HazardConfig {
  float obstacleM = 1.5f;      // general obstacle warning distance
  float fastSpeedMps = 2.5f;   // closing speed for "fast object" (above brisk walking)
  float fastMaxM = 2.0f;       // fast object only counts inside this distance
  float bandM = 0.25f;         // floor band = floor +/- bandM is "normal floor"
  uint32_t dropNoEchoMs = 200; // sustained no-echo that counts as drop-off
  uint32_t dropConfirmMs = 160;   // sustained far reading before drop-off triggers
  uint32_t dropCooldownMs = 0;    // minimum gap between drop-off events (ms)
  float dropHysteresisM = 0.08f;  // margin inside floor band required to re-arm drop-off
  uint32_t baselineWindowMs = 2000;
  uint32_t baselineTimeoutMs = 5000;
  float baselineMinM = 1.0f;   // a learned floor outside [min,max] is rejected (e.g. facing a wall)
  float baselineMaxM = 3.5f;
  float defaultFloorM = 2.0f;
  float trackAlpha = 0.01f;    // slow floor tracking while nothing is happening
  // Re-learn the floor when a reading stays steady (within bandM) outside the floor band for this
  // long, and is a plausible floor (>= obstacleM and inside [baselineMinM, baselineMaxM]).
  // Recovers from a bad boot baseline or a posture/tilt change. Close obstacles are never learned.
  uint32_t relearnMs = 3000;
  uint32_t sensorFailMs = 10000;
  // Forward-facing sensor mode (HC-SR04 aimed straight ahead, not tilted down at the floor):
  // disables false drop-off alerts on open space, uses full [0, obstacleM) range for objects,
  // and only flags sensorFailed if no echo was ever received since boot.
  bool forwardMode = false;
  uint32_t forwardReadyMs = 800;
};

struct HazardStatus {
  Hazard hazard;
  float distanceM;     // filtered; < 0 means no echo
  float speedMps;      // closing speed (positive = getting closer), 0 when unknown
  bool dropOffEvent;   // true only on the update that enters a new drop-off event
  bool sensorFailed;
  bool baselineReady;
  float floorM;
};

class HazardDetector {
 public:
  explicit HazardDetector(const HazardConfig& cfg = {});
  // rawM < 0 means no echo.
  HazardStatus update(float rawM, uint32_t nowMs);

 private:
  static const size_t kLearnMax = 64;

  float filter(float rawM);
  float speed(float d, uint32_t nowMs);
  void learn(float rawM, uint32_t nowMs);
  void relearn(float d, uint32_t nowMs);

  HazardConfig cfg_;
  float raw_[3] = {};
  uint8_t rawCount_ = 0;
  float prevFilt_[2] = {-1.0f, -1.0f};  // [0] = 2 samples ago, [1] = 1 sample ago
  uint32_t prevT_[2] = {0, 0};
  uint8_t filtCount_ = 0;

  bool started_ = false;
  uint32_t startMs_ = 0;
  bool ready_ = false;
  float floor_;
  float learnD_[kLearnMax] = {};
  uint32_t learnT_[kLearnMax] = {};
  size_t learnN_ = 0;
  size_t learnHead_ = 0;

  bool noEcho_ = false;
  uint32_t noEchoSince_ = 0;
  bool everSawEcho_ = false;
  bool farActive_ = false;
  uint32_t farSince_ = 0;
  bool dropArmed_ = true;
  bool hadDropEvent_ = false;
  uint32_t lastDropEventMs_ = 0;
  bool candActive_ = false;
  float cand_ = 0.0f;
  uint32_t candSince_ = 0;
};

// HC-SR04 echo pulse width -> metres (speed of sound 343 m/s, round trip). 0 -> -1 (no echo).
float echoUsToMeters(uint32_t us);

// Beep interval for the obstacle warning: 100 ms at 0.3 m -> 600 ms at 1.5 m, clamped.
uint32_t obstacleBeepIntervalMs(float distanceM);
// Configurable proximity beep interval: 100 ms at 0.3 m -> maxIntervalMs at maxDistM, clamped.
uint32_t obstacleBeepIntervalMs(float distanceM, float maxDistM, uint32_t maxIntervalMs);

}  // namespace ts
