#include "audio_policy.h"

namespace ts {

bool shouldPreempt(PlayKind playing, PlayKind incoming) {
  using K = PlayKind;
  if (incoming == K::Idle) return false;
  switch (playing) {
    case K::Idle: return true;
    case K::CameraSpeech: return incoming != K::CameraSpeech;
    case K::PrioritySpeech: return incoming == K::DropOffSeq || incoming == K::FastBeep;
    case K::ObstacleBeep: return incoming == K::DropOffSeq || incoming == K::FastBeep || incoming == K::PrioritySpeech;
    case K::DropOffSeq: return incoming == K::FastBeep;
    case K::FastBeep: return false;
  }
  return false;
}

AlertAction AlertScheduler::update(const HazardStatus& s, uint32_t nowMs) {
  AlertAction a = AlertAction::None;
  bool entered = s.hazard != last_;
  last_ = s.hazard;

  // Re-arm one-shot obstacle speech once the path clears past hysteresis threshold.
  if (cfg_.obstacleVoiceOnce && (s.distanceM < 0.0f || s.distanceM > cfg_.obstacleVoiceRearmM)) {
    voiceArmed_ = true;
  }

  if (s.dropOffEvent) {
    a = AlertAction::DropOffSeq;
  } else if (s.hazard == Hazard::Fast) {
    if (entered || nowMs - lastBeepMs_ >= cfg_.fastRepeatMs) a = AlertAction::FastBeep;
  } else if (s.hazard == Hazard::Obstacle) {
    bool cooldownOk = !hadObstacleVoice_ || nowMs - lastObstacleVoiceMs_ >= cfg_.obstacleVoiceRepeatMs;
    bool armedOk = !cfg_.obstacleVoiceOnce || voiceArmed_;
    bool wantVoice = cfg_.obstacleVoiceRepeatMs > 0 && s.distanceM >= 0.0f &&
                     s.distanceM <= cfg_.obstacleVoiceMaxM && armedOk && cooldownOk;
    if (wantVoice) {
      a = AlertAction::ObstacleVoice;
      hadObstacleVoice_ = true;
      lastObstacleVoiceMs_ = nowMs;
      lastBeepMs_ = nowMs;
      if (cfg_.obstacleVoiceOnce) voiceArmed_ = false;
    } else if (cfg_.obstacleVoiceRepeatMs == 0 || cfg_.obstacleVoiceQuietMs > 0) {
      bool inVoiceQuiet = hadObstacleVoice_ && cfg_.obstacleVoiceQuietMs > 0 &&
                          (nowMs - lastObstacleVoiceMs_ < cfg_.obstacleVoiceQuietMs);
      uint32_t interval = obstacleBeepIntervalMs(s.distanceM, cfg_.obstacleBeepMaxM, cfg_.obstacleBeepMaxMs);
      if (!inVoiceQuiet && (entered || nowMs - lastBeepMs_ >= interval)) {
        a = AlertAction::ObstacleBeep;
      }
    }
  }
  if (a == AlertAction::FastBeep || a == AlertAction::ObstacleBeep) lastBeepMs_ = nowMs;

  if (!s.sensorFailed) {
    failActive_ = false;
  } else if (a == AlertAction::None && (!failActive_ || nowMs - lastFailMs_ >= cfg_.sensorErrorRepeatMs)) {
    failActive_ = true;
    lastFailMs_ = nowMs;
    a = AlertAction::SensorError;
  }
  return a;
}

}  // namespace ts
