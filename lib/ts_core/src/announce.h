#pragma once
// Camera announcement rules, force-scan choice, button debounce.
#include "ts_types.h"

namespace ts {

struct AnnounceConfig {
  float minConf = 0.7f;
  uint8_t framesNeeded = 3;
  uint32_t cooldownMs = 5000;
};

class AnnounceFilter {
 public:
  explicit AnnounceFilter(const AnnounceConfig& cfg = {});
  // Call once per inference frame with the class probabilities. Returns true and fills *out
  // when a class should be spoken: >= minConf on framesNeeded consecutive frames, not in
  // cooldown, highest priority first. Clear is never announced.
  bool update(const Detection* dets, size_t n, uint32_t nowMs, Detection* out);

 private:
  static const size_t kLabels = (size_t)Label::Count;
  AnnounceConfig cfg_;
  uint8_t streak_[kLabels] = {};
  bool announced_[kLabels] = {};
  uint32_t lastMs_[kLabels] = {};
};

// Highest-probability class with probability >= minConf (may be Clear).
bool pickForceScan(const Detection* dets, size_t n, float minConf, Detection* out);

// Hybrid mode: lets the camera name an orang / mobil / motor before the ultrasonic sensor
// sees it (e.g. a vehicle 2-10 m away). Speaks only when the same named label stays
// >= minConf for `frames` consecutive inference frames, at most once per label per
// labelCooldownMs and never within globalGapMs of the previous early announcement.
struct EarlySpeakConfig {
  float minConf = 0.80f;
  uint8_t frames = 2;
  uint32_t labelCooldownMs = 10000;
  uint32_t globalGapMs = 4000;
};

class EarlySpeaker {
 public:
  explicit EarlySpeaker(const EarlySpeakConfig& cfg = {}) : cfg_(cfg) {}
  // Call once per inference frame with the best named label (Clear if none) and its probability.
  // Returns true when that label should be announced now; the caller still checks that the
  // speaker is free and that no ultrasonic warning is active.
  bool update(Label best, float conf, uint32_t nowMs);
  // Tell the speaker it could not play (busy): the label stays due and may fire on a later frame.
  void cancel(Label label);

 private:
  static const size_t kLabels = (size_t)Label::Count;
  EarlySpeakConfig cfg_;
  Label streakLabel_ = Label::Clear;
  uint8_t streak_ = 0;
  bool said_[kLabels] = {};
  uint32_t lastMs_[kLabels] = {};
  bool anySaid_ = false;
  uint32_t lastAnyMs_ = 0;
  uint32_t prevAnyMs_ = 0;
  bool prevAnySaid_ = false;
};

class Debouncer {
 public:
  explicit Debouncer(uint32_t lockoutMs = 400) : lockoutMs_(lockoutMs) {}
  // True if the press is accepted (first press, or >= lockoutMs after the last accepted one).
  bool onPress(uint32_t nowMs);

 private:
  uint32_t lockoutMs_;
  bool any_ = false;
  uint32_t lastMs_ = 0;
};

}  // namespace ts
