#include "telemetry.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

namespace ts {

namespace {

struct Writer {
  char* buf;
  size_t len;
  size_t pos = 0;
  bool ok = true;

  void put(const char* fmt, ...) {
    if (!ok) return;
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(buf + pos, len - pos, fmt, ap);
    va_end(ap);
    if (n < 0 || (size_t)n >= len - pos) {
      ok = false;
      return;
    }
    pos += (size_t)n;
  }
};

const char* b(bool v) { return v ? "true" : "false"; }

}  // namespace

const char* labelName(Label l) {
  switch (l) {
    case Label::Human: return "human";
    case Label::Car: return "car";
    case Label::Motorcycle: return "motorcycle";
    case Label::Obstacle: return "obstacle";
    case Label::StairsUp: return "stairs_up";
    case Label::StairsDown: return "stairs_down";
    default: return "clear";
  }
}

const char* hazardName(Hazard h) {
  switch (h) {
    case Hazard::Obstacle: return "obstacle";
    case Hazard::DropOff: return "dropoff";
    case Hazard::Fast: return "fast";
    default: return "none";
  }
}

const char* playKindName(PlayKind k) {
  switch (k) {
    case PlayKind::CameraSpeech: return "camera";
    case PlayKind::PrioritySpeech: return "priority";
    case PlayKind::ObstacleBeep: return "obstacle";
    case PlayKind::DropOffSeq: return "dropoff";
    case PlayKind::FastBeep: return "fast";
    default: return "idle";
  }
}

void phraseToText(const Phrase& p, char* buf, size_t len) {
  if (len == 0) return;
  buf[0] = '\0';
  size_t pos = 0;
  for (size_t i = 0; i < p.count; i++) {
    size_t need = strlen(p.clips[i]) + (i ? 1 : 0);
    if (pos + need >= len) break;
    if (i) buf[pos++] = ' ';
    strcpy(buf + pos, p.clips[i]);
    pos += strlen(p.clips[i]);
  }
}

size_t buildStatusJson(const Telemetry& t, char* buf, size_t len) {
  if (!buf || len == 0) return 0;
  Writer w{buf, len};
  w.put("{\"t\":%lu,\"dist\":%.2f,\"floor\":%.2f,\"speed\":%.2f,\"hazard\":\"%s\",", (unsigned long)t.t, t.dist,
        t.floor, t.speed, hazardName(t.hazard));
  w.put("\"baseline\":%s,\"sensorFail\":%s,\"playing\":\"%s\",\"lastPhrase\":\"%s\",\"buttonMs\":%lu,", b(t.baseline),
        b(t.sensorFail), playKindName(t.playing), t.lastPhrase, (unsigned long)t.buttonMs);
  w.put("\"model\":%s,\"inferMs\":%lu,\"fps\":%.1f,\"frameSeq\":%lu,\"dets\":[", b(t.model), (unsigned long)t.inferMs,
        t.fps, (unsigned long)t.frameSeq);
  size_t n = t.nDets < kMaxTelemetryDets ? t.nDets : kMaxTelemetryDets;
  for (size_t i = 0; i < n; i++) {
    const Detection& d = t.dets[i];
    w.put("%s{\"label\":\"%s\",\"conf\":%.2f}", i ? "," : "", labelName(d.label), d.confidence);
  }
  w.put("],\"heap\":%lu,\"psram\":%lu,\"clients\":%u,\"loopMs\":%lu,\"reset\":\"%s\"}", (unsigned long)t.heap,
        (unsigned long)t.psram, (unsigned)t.clients, (unsigned long)t.loopMs, t.reset ? t.reset : "unknown");
  if (!w.ok) {
    buf[0] = '\0';
    return 0;
  }
  return w.pos;
}

}  // namespace ts
