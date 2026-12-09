// Local TinyML (TensorFlow Lite Micro) fast person detector: 64x64 RGB int8 -> orang vs clear.
// All non-person physical obstacles (< OBSTACLE_DIST_M) are handled by the ultrasonic sensor
// as "awas, ada halangan". Compiled when src/vision_model_data.h exists and no EI lib overrides it.
#if !__has_include(<tuntun-sahoer_inferencing.h>) && __has_include("vision_model_data.h")

#include <Arduino.h>
#include <TensorFlowLite_ESP32.h>
#include <img_converters.h>
#include <stdint.h>

#include "camera.h"
#include "detector.h"
#include "tensorflow/lite/micro/micro_error_reporter.h"
#include "tensorflow/lite/micro/micro_interpreter.h"
#include "tensorflow/lite/micro/micro_mutable_op_resolver.h"
#include "tensorflow/lite/schema/schema_generated.h"
#include "vision_model_data.h"

namespace {

constexpr int kCamW = 320;
constexpr int kCamH = 240;
constexpr int kInW = kVisionModelW;
constexpr int kInH = kVisionModelH;
constexpr size_t kArenaSize = 256 * 1024;  // ~70-120 KB needed at 64x64; 256 KB in PSRAM gives >2x margin

uint8_t* gFrame = nullptr;  // kCamW * kCamH * 3 BGR in PSRAM
uint8_t* gArena = nullptr;  // kArenaSize in PSRAM
const tflite::Model* gModel = nullptr;
tflite::MicroInterpreter* gInterp = nullptr;
TfLiteTensor* gInput = nullptr;
TfLiteTensor* gOutput = nullptr;
bool gReady = false;

void fillQuantInput(int8_t* dst) {
  const int side = kCamH;
  const int x0 = (kCamW - side) / 2;
  for (int y = 0; y < kInH; y++) {
    int sy = y * side / kInH;
    for (int x = 0; x < kInW; x++) {
      int sx = x0 + x * side / kInW;
      const uint8_t* s = gFrame + (sy * kCamW + sx) * 3;  // BGR
      int idx = (y * kInW + x) * 3;
      // Model input quant: scale=1.0, zp=-128 -> int8 = uint8 - 128 (RGB order)
      dst[idx + 0] = (int8_t)((int)s[2] - 128);
      dst[idx + 1] = (int8_t)((int)s[1] - 128);
      dst[idx + 2] = (int8_t)((int)s[0] - 128);
    }
  }
}

}  // namespace

bool detectorBegin() {
  if (!cameraBegin()) return false;
  gFrame = (uint8_t*)ps_malloc(kCamW * kCamH * 3);
  gArena = (uint8_t*)ps_malloc(kArenaSize + 16);
  if (!gFrame || !gArena) {
    Serial.println("TFLM PSRAM allocation failed");
    return false;
  }
  uintptr_t aligned = ((uintptr_t)gArena + 15) & ~(uintptr_t)15;

  static tflite::MicroErrorReporter error_reporter;
  static tflite::MicroMutableOpResolver<8> resolver;
  resolver.AddConv2D();
  resolver.AddDepthwiseConv2D();
  resolver.AddAdd();
  resolver.AddMean();
  resolver.AddMul();
  resolver.AddFullyConnected();
  resolver.AddSoftmax();
  resolver.AddQuantize();

  gModel = tflite::GetModel(g_vision_model_data);
  if (!gModel || gModel->version() != TFLITE_SCHEMA_VERSION) {
    Serial.println("TFLM schema mismatch");
    return false;
  }

  static tflite::MicroInterpreter interpreter(gModel, resolver, (uint8_t*)aligned, kArenaSize, &error_reporter);
  gInterp = &interpreter;
  if (gInterp->AllocateTensors() != kTfLiteOk) {
    Serial.println("TFLM AllocateTensors failed");
    return false;
  }

  gInput = gInterp->input(0);
  gOutput = gInterp->output(0);
  gReady = true;
  Serial.printf("TFLM person model ready: %dx%d int8 RGB (%u KB), arena used: %u / %u B\n",
                kInW, kInH, g_vision_model_data_len / 1024, (unsigned)gInterp->arena_used_bytes(),
                (unsigned)kArenaSize);
  return true;
}

bool detectorHasModel() { return gReady; }

bool detectFrame(camera_fb_t* fb, ts::Detection* out, size_t max, size_t* n, uint32_t* inferMs) {
  *n = 0;
  *inferMs = 0;
  if (!gReady || !fb) return false;
  uint32_t t0 = millis();
  if (fb->width != kCamW || fb->height != kCamH || !fmt2rgb888(fb->buf, fb->len, PIXFORMAT_JPEG, gFrame)) return false;

  fillQuantInput(gInput->data.int8);
  if (gInterp->Invoke() != kTfLiteOk) return false;
  *inferMs = millis() - t0;

  const float scale = gOutput->params.scale;
  const int zp = gOutput->params.zero_point;
  const int8_t* q = gOutput->data.int8;
  float pOrang = (q[0] - zp) * scale;
  float pClear = (q[1] - zp) * scale;

  // Class 0 = orang (Label::Human), Class 1 = not-orang (Label::Clear, never announced).
  if (max >= 1) out[(*n)++] = ts::Detection{ts::Label::Human, pOrang};
  if (max >= 2) out[(*n)++] = ts::Detection{ts::Label::Clear, pClear};
  return true;
}

#endif
