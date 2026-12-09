// Used until an Edge Impulse or TFLite Micro model is present.
#if !__has_include(<tuntun-sahoer_inferencing.h>) && !__has_include("vision_model_data.h")

#include <Arduino.h>

#include "detector.h"

bool detectorBegin() {
  Serial.println("no model installed: camera announcements off (ultrasonic + button still work)");
  return true;
}

bool detectorHasModel() { return false; }

bool detectFrame(camera_fb_t*, ts::Detection*, size_t, size_t* n, uint32_t* inferMs) {
  *n = 0;
  *inferMs = 0;
  return true;
}

#endif
