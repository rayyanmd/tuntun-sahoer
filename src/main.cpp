#include <Arduino.h>
#include <driver/gpio.h>

#include "audio.h"
#include "config.h"
#include "shared_state.h"
#include "ts_types.h"
#include "ultrasonic.h"
#include "vision.h"
#include "detector.h"
#include "camera.h"
#include "frame_share.h"
#include "debug_web.h"
#include "raw_log.h"

std::atomic<float> g_distanceM{-1.0f};
std::atomic<uint8_t> g_hazard{0};
std::atomic<float> g_floorM{2.0f};
std::atomic<float> g_speedMps{0.0f};
std::atomic<bool> g_baselineReady{false};
std::atomic<bool> g_sensorFailed{false};
std::atomic<uint32_t> g_loopMaxMs{0};
std::atomic<uint32_t> g_buttonMs{0};
std::atomic<uint8_t> g_objectSeen{(uint8_t)ts::Label::Clear};
std::atomic<uint32_t> g_objectSeenMs{0};
std::atomic<uint8_t> g_earlySaid{(uint8_t)ts::Label::Clear};
std::atomic<uint32_t> g_earlySaidMs{0};

void setup() {
  Serial.begin(115200);               // TX only
  pinMode(PIN_BUTTON, INPUT_PULLUP);  // GPIO3 (U0R) becomes the button
  Serial.println("Tuntun Sahoer boot");

  // One IRAM GPIO interrupt service for echo, button and camera (the camera driver accepts an
  // already-installed service). Must come before anything attaches a GPIO interrupt.
  esp_err_t isr = gpio_install_isr_service(ESP_INTR_FLAG_IRAM);
  if (isr != ESP_OK && isr != ESP_ERR_INVALID_STATE) Serial.printf("GPIO ISR service failed: 0x%x\n", isr);

  if (!audioBegin()) Serial.println("audio init failed");
#if TS_DEBUG_WEB
  rawLogBegin();
#endif
  ultrasonicBegin();  // says "siap" once the floor distance is learned
  if (!detectorBegin()) Serial.println("detector init failed: camera announcements off");
#if TS_DEBUG_WEB
  // Debug build: camera runs even without a model so the stream works.
  cameraBegin();
  frameShareBegin();
#endif
  debugWebBegin();  // no-op in the normal build
  visionBegin();
}

void loop() { vTaskDelete(nullptr); }
