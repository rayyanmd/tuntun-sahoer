#include "phrase.h"

#include <math.h>


namespace ts {

namespace {
const char* const kDigits[10] = {"n0", "n1", "n2", "n3", "n4", "n5", "n6", "n7", "n8", "n9"};

}  // namespace

const char* const kAllClips[] = {
    "orang", "tangga", "naik", "turun", "awas", "turunan", "awas_halangan", "tidak_ada",
    "depan_ada_orang", "awas_ada_mobil", "awas_ada_motor",
    "n0", "n1", "n2", "n3", "n4", "n5", "n6", "n7", "n8", "n9",
    "koma", "meter", "jarak_tidak_terbaca", "sensor_error", "siap",
};
const size_t kAllClipsCount = sizeof(kAllClips) / sizeof(kAllClips[0]);

void Phrase::add(const char* clip) {
  if (count < kMaxClips) clips[count++] = clip;
}

Phrase announcePhrase(Label label) {
  Phrase p;
  switch (label) {
    case Label::Human: p.add("depan_ada_orang"); break;
    case Label::Car: p.add("awas_ada_mobil"); break;
    case Label::Motorcycle: p.add("awas_ada_motor"); break;
    case Label::Obstacle: p.add("awas_halangan"); break;
    case Label::StairsUp: p.add("tangga"); p.add("naik"); break;
    case Label::StairsDown: p.add("tangga"); p.add("turun"); break;
    default: break;  // Clear: nothing to say
  }
  return p;
}

void appendDistance(Phrase& p, float distanceM) {
  float d = distanceM < 0.0f ? 0.0f : distanceM > 4.0f ? 4.0f : distanceM;
  int tenths = (int)floorf(d * 10.0f + 0.5f);
  if (tenths > 40) tenths = 40;
  p.add(kDigits[tenths / 10]);
  p.add("koma");
  p.add(kDigits[tenths % 10]);
  p.add("meter");
}

Phrase forceScanPhrase(const Detection* top, float distanceM) {
  Phrase p;
  if (top && top->label != Label::Clear) {
    p = announcePhrase(top->label);
  } else {
    p.add("tidak_ada");
  }
  if (distanceM < 0) {
    p.add("jarak_tidak_terbaca");
  } else {
    appendDistance(p, distanceM);
  }
  return p;
}

Phrase singleClip(const char* clip) {
  Phrase p;
  p.add(clip);
  return p;
}

}  // namespace ts
