#include "ultrasonic.h"

#include <Arduino.h>
#include <driver/gpio.h>
#include <esp_timer.h>
#include <soc/gpio_struct.h>

#include "audio.h"
#include "audio_policy.h"
#include "config.h"
#include "hazard.h"
#include "phrase.h"
#include "raw_log.h"
#include "shared_state.h"
#include "telemetry.h"

namespace {

// Echo timing by GPIO interrupt: robust against Wi-Fi interrupts on core 0 (a busy-wait
// pulseIn would be stretched by them) and frees the core while waiting.
TaskHandle_t gTask = nullptr;
volatile int64_t gRiseUs = 0;
volatile int64_t gFallUs = 0;
volatile bool gArmed = false;
volatile uint8_t gEdges = 0;   // diagnostics: all ECHO edges this cycle
volatile uint8_t gRises = 0;   // diagnostics: rising edges while armed
uint32_t gLastWidthUs = 0;

void IRAM_ATTR onEcho(void*) {
  int64_t now = esp_timer_get_time();
  if (gEdges < 255) gEdges++;
  if (!gArmed) return;
  bool high = (GPIO.in >> PIN_ECHO) & 1;
  if (high) {
    if (gRises < 255) gRises++;
    gRiseUs = now;
  } else if (gRiseUs != 0) {
    gFallUs = now;
    gArmed = false;
    BaseType_t woken = pdFALSE;
    vTaskNotifyGiveFromISR(gTask, &woken);
    if (woken) portYIELD_FROM_ISR();
  }
}

void ultrasonicTask(void*) {
  gTask = xTaskGetCurrentTaskHandle();
  // IRAM handler on the IRAM ISR service (installed in setup): keeps timing edges even while
  // audio reads clips from flash. Arduino's attachInterrupt dispatcher is not in IRAM here.
  gpio_set_intr_type((gpio_num_t)PIN_ECHO, GPIO_INTR_ANYEDGE);
  gpio_isr_handler_add((gpio_num_t)PIN_ECHO, onEcho, nullptr);

  ts::HazardDetector detector(kHazardCfg);
  ts::AlertScheduler scheduler(kAlertCfg);
  bool saidReady = false;
  uint32_t readySpokenMs = 0;
  bool waitingPersonUpgrade = false;
  uint32_t obstacleSpeechMs = 0;
  uint32_t lastLog = 0;
  uint32_t lastCycle = millis();
  uint32_t loopMax = 0;
  uint32_t loopWindowStart = lastCycle;
  TickType_t wake = xTaskGetTickCount();

  for (;;) {
    uint32_t cycleStart = millis();
    uint32_t cycleMs = cycleStart - lastCycle;
    lastCycle = cycleStart;
    if (cycleMs > loopMax) loopMax = cycleMs;
    if (cycleStart - loopWindowStart >= 1000) {
      g_loopMaxMs.store(loopMax);
      loopMax = 0;
      loopWindowStart = cycleStart;
    }

    float raw = ultrasonicReadM();
    uint32_t now = millis();
    ts::HazardStatus s = detector.update(raw, now);
    g_distanceM.store(s.distanceM);
    g_hazard.store((uint8_t)s.hazard);
    g_floorM.store(s.floorM);
    g_speedMps.store(s.speedMps);
    g_baselineReady.store(s.baselineReady);
    g_sensorFailed.store(s.sensorFailed);

    if (TS_DEBUG_WEB) {
      RawSample r{};
      r.t = now;
      r.widthUs = gLastWidthUs;
      r.edges = gEdges;
      r.rises = gRises;
      r.rawCm = raw < 0 ? -1 : (int16_t)(raw * 100);
      r.filtCm = s.distanceM < 0 ? -1 : (int16_t)(s.distanceM * 100);
      r.floorCm = (int16_t)(s.floorM * 100);
      r.speedCms = (int16_t)(s.speedMps * 100);
      r.hazard = (uint8_t)s.hazard;
      r.playing = (uint8_t)audioNowPlaying();
      rawLogAdd(r);
    }

    if (!saidReady && s.baselineReady) {
      saidReady = true;
      readySpokenMs = now;
      ts::Phrase p = ts::singleClip("siap");
      audioRequest(ts::PlayKind::PrioritySpeech, &p);
      Serial.printf("ready (mode=%s, floor=%.2f m)\n", kHazardCfg.forwardMode ? "forward" : "floor-tilt", s.floorM);
    }

    // Let "siap" finish playing after boot before hazard alerts can preempt it.
    if (saidReady && now - readySpokenMs >= 1200) {
      switch (scheduler.update(s, now)) {
        case ts::AlertAction::ObstacleBeep: audioRequest(ts::PlayKind::ObstacleBeep); break;
        case ts::AlertAction::ObstacleVoice: {
          // Identify object once at <= OBSTACLE_VOICE_DIST_M: "di depan ada orang" / "awas, ada mobil/motor" if the camera
          // freshly confirmed one, otherwise "awas, ada halangan" (with a one-time upgrade if the camera
          // confirms an object right after).
          ts::Label seen = (ts::Label)g_objectSeen.load();
          bool named = ts::isNamedObject(seen) && (now - g_objectSeenMs.load() < PERSON_FRESH_MS);
          // Hybrid mode: if the camera already named this object moments ago, just beep (no repeat).
          bool alreadySaid = named && (ts::Label)g_earlySaid.load() == seen &&
                             now - g_earlySaidMs.load() < EARLY_SPEAK_DEDUP_MS;
          if (alreadySaid) {
            audioRequest(ts::PlayKind::ObstacleBeep);
          } else {
            ts::Phrase p = named ? ts::announcePhrase(seen) : ts::singleClip("awas_halangan");
            audioRequest(ts::PlayKind::ObstacleBeep, &p);
          }
          waitingPersonUpgrade = !named;
          obstacleSpeechMs = now;
          break;
        }
        case ts::AlertAction::FastBeep: audioRequest(ts::PlayKind::FastBeep); break;
        case ts::AlertAction::DropOffSeq: audioRequest(ts::PlayKind::DropOffSeq); break;
        case ts::AlertAction::SensorError: {
          ts::Phrase p = ts::singleClip("sensor_error");
          audioRequest(ts::PlayKind::PrioritySpeech, &p);
          break;
        }
        case ts::AlertAction::None: break;
      }

      // If "awas, ada halangan" fired just before a fresh camera frame confirmed orang/mobil/motor at
      // <= 1.2 m, allow one single follow-up "awas, ada <x>" (never repeats until path clears > 1.6 m).
      if (waitingPersonUpgrade) {
        if (s.distanceM < 0.0f || s.distanceM > OBSTACLE_VOICE_REARM_M || now - obstacleSpeechMs > 3200) {
          waitingPersonUpgrade = false;
        } else if (now - obstacleSpeechMs >= 1900 && ts::isNamedObject((ts::Label)g_objectSeen.load()) &&
                   g_objectSeenMs.load() >= obstacleSpeechMs) {
          waitingPersonUpgrade = false;
          ts::Phrase p = ts::announcePhrase((ts::Label)g_objectSeen.load());
          audioRequest(ts::PlayKind::ObstacleBeep, &p);
        }
      }
    }

    if (now - lastLog >= ULTRASONIC_LOG_MS) {
      lastLog = now;
      Serial.printf("dist %.2f m  floor %.2f  %s%s\n", s.distanceM, s.floorM, ts::hazardName(s.hazard),
                    s.sensorFailed ? "  SENSOR FAIL" : "");
    }
    vTaskDelayUntil(&wake, pdMS_TO_TICKS(ULTRASONIC_PERIOD_MS));
  }
}

}  // namespace

float ultrasonicReadM() {
  ulTaskNotifyTake(pdTRUE, 0);  // drop any stale notification
  gEdges = 0;
  gRises = 0;
  gLastWidthUs = 0;
  gRiseUs = 0;
  gFallUs = 0;
  gArmed = true;
  digitalWrite(PIN_TRIG, LOW);
  delayMicroseconds(2);
  digitalWrite(PIN_TRIG, HIGH);
  delayMicroseconds(10);
  digitalWrite(PIN_TRIG, LOW);

  bool got = ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(ECHO_TIMEOUT_US / 1000 + 2)) > 0;
  gArmed = false;  // ignore a late falling edge from a pulse that outlived the timeout
  if (!got || gRiseUs == 0 || gFallUs <= gRiseUs) return -1.0f;
  int64_t width = gFallUs - gRiseUs;
  gLastWidthUs = (uint32_t)width;
  if (width > ECHO_TIMEOUT_US) return -1.0f;
  return ts::echoUsToMeters((uint32_t)width);
}

void ultrasonicBegin() {
  pinMode(PIN_TRIG, OUTPUT);
  digitalWrite(PIN_TRIG, LOW);
  pinMode(PIN_ECHO, INPUT);
  xTaskCreatePinnedToCore(ultrasonicTask, "ultrasonic", 4096, nullptr, 5, nullptr, 0);
}
