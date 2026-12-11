#include "announce.h"

namespace ts {

AnnounceFilter::AnnounceFilter(const AnnounceConfig& cfg) : cfg_(cfg) {}

bool AnnounceFilter::update(const Detection* dets, size_t n, uint32_t nowMs, Detection* out) {
  Detection best[kLabels] = {};
  bool hit[kLabels] = {};
  for (size_t i = 0; i < n; i++) {
    size_t l = (size_t)dets[i].label;
    if (l >= kLabels || dets[i].confidence < cfg_.minConf) continue;
    if (!hit[l] || dets[i].confidence > best[l].confidence) best[l] = dets[i];
    hit[l] = true;
  }
  for (size_t l = 0; l < kLabels; l++) {
    if (!hit[l]) {
      streak_[l] = 0;
    } else if (streak_[l] < 255) {
      streak_[l]++;
    }
  }
  // Label enum order is the priority order: StairsDown > StairsUp > Human.
  for (size_t l = 0; l < kLabels; l++) {
    if ((Label)l == Label::Clear) continue;
    if (streak_[l] < cfg_.framesNeeded) continue;
    if (announced_[l] && nowMs - lastMs_[l] < cfg_.cooldownMs) continue;
    announced_[l] = true;
    lastMs_[l] = nowMs;
    *out = best[l];
    return true;
  }
  return false;
}

bool pickForceScan(const Detection* dets, size_t n, float minConf, Detection* out) {
  bool found = false;
  for (size_t i = 0; i < n; i++) {
    if (dets[i].confidence < minConf) continue;
    if (!found || dets[i].confidence > out->confidence) *out = dets[i];
    found = true;
  }
  return found;
}

bool EarlySpeaker::update(Label best, float conf, uint32_t nowMs) {
  if (!isNamedObject(best) || conf < cfg_.minConf) {
    streakLabel_ = Label::Clear;
    streak_ = 0;
    return false;
  }
  if (best != streakLabel_) {
    streakLabel_ = best;
    streak_ = 0;
  }
  if (streak_ < 255) streak_++;
  if (streak_ < cfg_.frames) return false;
  size_t l = (size_t)best;
  if (said_[l] && nowMs - lastMs_[l] < cfg_.labelCooldownMs) return false;
  if (anySaid_ && nowMs - lastAnyMs_ < cfg_.globalGapMs) return false;
  prevAnySaid_ = anySaid_;
  prevAnyMs_ = lastAnyMs_;
  said_[l] = true;
  lastMs_[l] = nowMs;
  anySaid_ = true;
  lastAnyMs_ = nowMs;
  return true;
}

void EarlySpeaker::cancel(Label label) {
  size_t l = (size_t)label;
  if (l >= kLabels) return;
  said_[l] = false;
  anySaid_ = prevAnySaid_;
  lastAnyMs_ = prevAnyMs_;
}

bool Debouncer::onPress(uint32_t nowMs) {
  if (any_ && nowMs - lastMs_ < lockoutMs_) return false;
  any_ = true;
  lastMs_ = nowMs;
  return true;
}

}  // namespace ts
