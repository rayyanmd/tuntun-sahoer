#pragma once
// Which sound may interrupt which, and when the ultrasonic side should request a sound.
#include "hazard.h"
#include "ts_types.h"

namespace ts {

// True if a request of kind `incoming` should stop what is `playing` and play instead.
bool shouldPreempt(PlayKind playing, PlayKind incoming);

enum class AlertAction : uint8_t { None, ObstacleBeep, FastBeep, DropOffSeq, SensorError, ObstacleVoice };

struct AlertConfig {
  uint32_t fastRepeatMs = 300;
  uint32_t sensorErrorRepeatMs = 60000;
  // When > 0, speaks "awas, ada halangan" at most every obstacleVoiceRepeatMs when within
  // obstacleVoiceMaxM, while playing distance-scaled proximity beeps in between.
  uint32_t obstacleVoiceRepeatMs = 0;
  float obstacleBeepMaxM = 1.5f;
  uint32_t obstacleBeepMaxMs = 600;
  float obstacleVoiceMaxM = 1.5f;      // distance threshold to also speak object ID
  uint32_t obstacleVoiceQuietMs = 0;   // pause beeps briefly while voice clip plays (e.g. 2100 ms)
  bool obstacleVoiceOnce = false;      // true: speak only once per approach until distance > obstacleVoiceRearmM
  float obstacleVoiceRearmM = 1.6f;    // distance to clear before voice can fire again (hysteresis)
};

class AlertScheduler {
 public:
  explicit AlertScheduler(const AlertConfig& cfg = {}) : cfg_(cfg) {}
  // Call every ultrasonic cycle with the detector status.
  AlertAction update(const HazardStatus& s, uint32_t nowMs);

 private:
  AlertConfig cfg_;
  Hazard last_ = Hazard::None;
  uint32_t lastBeepMs_ = 0;
  bool hadObstacleVoice_ = false;
  uint32_t lastObstacleVoiceMs_ = 0;
  bool voiceArmed_ = true;
  bool failActive_ = false;
  uint32_t lastFailMs_ = 0;
};

}  // namespace ts
