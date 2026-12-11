#include "vision.h"

#include <Arduino.h>
#include <driver/gpio.h>
#include <esp_timer.h>

#include "announce.h"
#include "audio.h"
#include "camera.h"
#include "config.h"
#include "detector.h"
#include "frame_share.h"
#include "phrase.h"
#include "shared_state.h"
#include "telemetry.h"

namespace {

constexpr size_t kMaxDetections = 10;

volatile bool gPressed = false;
volatile uint32_t gPressMs = 0;

void IRAM_ATTR onButton(void*) {
  gPressMs = (uint32_t)(esp_timer_get_time() / 1000);  // millis() is not in IRAM in this core
  gPressed = true;
}

void visionTask(void*) {
  ts::AnnounceFilter filter(ts::AnnounceConfig{ANNOUNCE_MIN_CONF, ANNOUNCE_FRAMES, ANNOUNCE_COOLDOWN_MS});
  ts::EarlySpeaker early(ts::EarlySpeakConfig{EARLY_SPEAK_MIN_CONF, EARLY_SPEAK_FRAMES,
                                              EARLY_SPEAK_LABEL_COOLDOWN_MS, EARLY_SPEAK_GAP_MS});
  ts::Debouncer debouncer(BUTTON_LOCKOUT_MS);
  ts::Detection dets[kMaxDetections];
  size_t lastN = 0;
  uint32_t lastInferMs = 0;
  uint32_t lastInferAt = 0;

  for (;;) {
    bool force = false;
    if (gPressed) {
      gPressed = false;
      force = debouncer.onPress(gPressMs);
      if (force) g_buttonMs.store(gPressMs);
    }

    uint32_t now = millis();
    bool ranInfer = false;
    bool wantFrame = detectorHasModel() || (TS_DEBUG_WEB && cameraReady());
    camera_fb_t* fb = wantFrame ? cameraGrab() : nullptr;
    if (fb) {
      // In debug web mode, throttle AI inference so live MJPEG stays smooth (~15-22 FPS),
      // running slightly faster when ultrasonic sees an object approaching <= 1.6 m so
      // g_objectSeen is fresh before the <= 1.2 m speech trigger fires.
      float curDist = g_distanceM.load();
      uint32_t minGap = (curDist >= 0.0f && curDist <= OBSTACLE_VOICE_REARM_M) ? 200 : 450;
      bool doInfer = detectorHasModel() && (force || !TS_DEBUG_WEB || lastInferAt == 0 || (now - lastInferAt >= minGap));
      if (doInfer) {
        size_t n = 0;
        uint32_t inferMs = 0;
        if (detectFrame(fb, dets, kMaxDetections, &n, &inferMs)) {
          lastN = n;
          lastInferMs = inferMs;
          ranInfer = true;
        }
        lastInferAt = millis();
      }
#if TS_DEBUG_WEB
      framePublish(fb->buf, fb->len, dets, lastN, lastInferMs);
#endif
      cameraRelease(fb);
    }
    now = millis();

    if (force) {
      ts::Detection top;
      bool found = pickForceScan(dets, lastN, FORCE_SCAN_MIN_CONF, &top);
      float dist = g_distanceM.load();
      ts::Phrase p;
      if (found && top.label != ts::Label::Clear) {
        p = ts::forceScanPhrase(&top, dist);
      } else if (dist >= 0.0f && dist < OBSTACLE_DIST_M) {
        p = ts::singleClip("awas_halangan");
        ts::appendDistance(p, dist);
      } else {
        p = ts::forceScanPhrase(nullptr, dist);
      }
      audioRequest(ts::PlayKind::PrioritySpeech, &p);
      Serial.printf("force scan: %s (%.2f) dist=%.2f m\n",
                    found ? ts::labelName(top.label) : (dist >= 0.0f && dist < OBSTACLE_DIST_M ? "obstacle" : "nothing"),
                    found ? top.confidence : 0.0f, dist);
    } else if (ranInfer) {
      // High-precision object confirmation (orang / mobil / motor): the same label must stay
      // >= ANNOUNCE_MIN_CONF for ANNOUNCE_FRAMES consecutive frames (or one frame >= ANNOUNCE_INSTANT_CONF)
      // so ordinary objects never false-trigger "di depan ada orang" / "awas, ada mobil/motor".
      static ts::Label streakLabel = ts::Label::Clear;
      static uint8_t streak = 0;
      ts::Label best = ts::Label::Clear;
      float pBest = 0.0f;
      for (size_t i = 0; i < lastN; i++) {
        if (ts::isNamedObject(dets[i].label) && dets[i].confidence > pBest) {
          best = dets[i].label;
          pBest = dets[i].confidence;
        }
      }
      if (pBest >= ANNOUNCE_MIN_CONF) {
        if (best != streakLabel) {
          streakLabel = best;
          streak = 0;
        }
        if (streak < 10) streak++;
      } else {
        streakLabel = ts::Label::Clear;
        streak = 0;
      }
      bool confirmed = streakLabel != ts::Label::Clear &&
                       (streak >= ANNOUNCE_FRAMES || pBest >= ANNOUNCE_INSTANT_CONF);
      g_objectSeen.store((uint8_t)(confirmed ? streakLabel : ts::Label::Clear));
      if (confirmed) g_objectSeenMs.store(now);
      // Hybrid mode: name a very confident orang / mobil / motor before the ultrasonic sensor sees it.
      // Skipped while an ultrasonic warning is active, while anything is playing, and when the object
      // is already <= OBSTACLE_VOICE_DIST_M (the ultrasonic announcement handles that case).
      if (CAMERA_EARLY_SPEAK && kHazardCfg.forwardMode && early.update(best, pBest, now)) {
        float d = g_distanceM.load();
        bool nearVoice = d >= 0.0f && d <= OBSTACLE_VOICE_DIST_M;
        ts::Hazard hz = (ts::Hazard)g_hazard.load();
        bool warning = hz == ts::Hazard::Fast || hz == ts::Hazard::DropOff;
        if (!nearVoice && !warning && audioNowPlaying() == ts::PlayKind::Idle) {
          ts::Phrase p = ts::announcePhrase(best);
          audioRequest(ts::PlayKind::CameraSpeech, &p);
          g_earlySaid.store((uint8_t)best);
          g_earlySaidMs.store(now);
          Serial.printf("early announce: %s (%.2f)\n", ts::labelName(best), pBest);
        } else {
          early.cancel(best);
        }
      }
      // Keep AnnounceFilter updated only for non-forward / fallback mode when ultrasonic is absent.
      ts::Detection hit;
      bool say = filter.update(dets, lastN, now, &hit);
      if (say && !kHazardCfg.forwardMode && (ts::Hazard)g_hazard.load() == ts::Hazard::None &&
          audioNowPlaying() == ts::PlayKind::Idle) {
        ts::Phrase p = ts::announcePhrase(hit.label);
        audioRequest(ts::PlayKind::CameraSpeech, &p);
        Serial.printf("announce: %s (%.2f)\n", ts::labelName(hit.label), hit.confidence);
      }
    }

    if (!detectorHasModel()) vTaskDelay(pdMS_TO_TICKS(100));
    else if (TS_DEBUG_WEB && !ranInfer) vTaskDelay(pdMS_TO_TICKS(45));
  }
}

}  // namespace

void visionBegin() {
  pinMode(PIN_BUTTON, INPUT_PULLUP);
  gpio_set_intr_type((gpio_num_t)PIN_BUTTON, GPIO_INTR_NEGEDGE);
  gpio_isr_handler_add((gpio_num_t)PIN_BUTTON, onButton, nullptr);
  xTaskCreatePinnedToCore(visionTask, "vision", 8192, nullptr, 2, nullptr, 1);
}
