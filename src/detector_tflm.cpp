// Local TinyML (TensorFlow Lite Micro) image classifier: <W>x<H> RGB int8 -> N classes.
// The class list comes from src/vision_model_data.h (kVisionModelLabels, written by
// tools/train/train_classifier.py), e.g. {"orang", "mobil", "motor", "lainnya"}. Older headers
// without a label list are the v4 person model: {"orang", "clear"}.
// Label names map to ts::Label: orang/human -> Human, mobil/car -> Car, motor/motorcycle -> Motorcycle,
// anything else (lainnya, clear, not_orang) -> Clear (never announced; the ultrasonic sensor says
// "awas, ada halangan" for those).
// Compiled when src/vision_model_data.h exists and no Edge Impulse library overrides it.
#if !__has_include(<tuntun-sahoer_inferencing.h>) && __has_include("vision_model_data.h")

#include <Arduino.h>
#include <TensorFlowLite_ESP32.h>
#include <img_converters.h>
#include <math.h>
#include <stdint.h>
#include <string.h>

#include "camera.h"
#include "detector.h"
#include "tensorflow/lite/micro/micro_error_reporter.h"
#include "tensorflow/lite/micro/micro_interpreter.h"
#include "tensorflow/lite/micro/micro_mutable_op_resolver.h"
#include "tensorflow/lite/schema/schema_generated.h"
#include "vision_model_data.h"

namespace {

#ifndef VISION_MODEL_HAS_LABELS
// v4 person model header (no label list): class 0 = orang, class 1 = not-orang.
constexpr int kVisionModelLabelCount = 2;
const char* const kVisionModelLabels[] = {"orang", "clear"};
#endif

constexpr int kMaxClasses = 8;
constexpr int kCamW = 320;
constexpr int kCamH = 240;
constexpr size_t kArenaSize = 256 * 1024;  // v4 uses ~30 KB; 256 KB in PSRAM leaves room for bigger models

uint8_t* gFrame = nullptr;  // kCamW * kCamH * 3 BGR in PSRAM
uint8_t* gArena = nullptr;  // kArenaSize in PSRAM
tflite::MicroInterpreter* gInterp = nullptr;
TfLiteTensor* gInput = nullptr;
TfLiteTensor* gOutput = nullptr;
int gInW = 0, gInH = 0, gInC = 0, gClasses = 0;
ts::Label gLabels[kMaxClasses];
int8_t gQuant[256];  // pixel 0..255 -> model int8 input
bool gReady = false;

ts::Label labelFromName(const char* s) {
  if (!strcmp(s, "orang") || !strcmp(s, "human") || !strcmp(s, "person")) return ts::Label::Human;
  if (!strcmp(s, "mobil") || !strcmp(s, "car")) return ts::Label::Car;
  if (!strcmp(s, "motor") || !strcmp(s, "motorcycle")) return ts::Label::Motorcycle;
  return ts::Label::Clear;
}

// "Fit shortest axis": centre-crop the 320x240 frame to 240x240, nearest-neighbour resize.
void fillQuantInput(int8_t* dst) {
  const int side = kCamH;
  const int x0 = (kCamW - side) / 2;
  for (int y = 0; y < gInH; y++) {
    int sy = y * side / gInH;
    for (int x = 0; x < gInW; x++) {
      int sx = x0 + x * side / gInW;
      const uint8_t* s = gFrame + (sy * kCamW + sx) * 3;  // BGR
      int8_t* d = dst + (y * gInW + x) * gInC;
      if (gInC == 3) {
        d[0] = gQuant[s[2]];
        d[1] = gQuant[s[1]];
        d[2] = gQuant[s[0]];
      } else {
        d[0] = gQuant[(s[2] * 77 + s[1] * 150 + s[0] * 29) >> 8];  // grayscale
      }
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
  static tflite::MicroMutableOpResolver<10> resolver;
  resolver.AddConv2D();
  resolver.AddDepthwiseConv2D();
  resolver.AddAdd();
  resolver.AddMean();
  resolver.AddMul();
  resolver.AddFullyConnected();
  resolver.AddSoftmax();
  resolver.AddQuantize();
  resolver.AddReshape();
  resolver.AddAveragePool2D();

  const tflite::Model* model = tflite::GetModel(g_vision_model_data);
  if (!model || model->version() != TFLITE_SCHEMA_VERSION) {
    Serial.println("TFLM schema mismatch");
    return false;
  }

  static tflite::MicroInterpreter interpreter(model, resolver, (uint8_t*)aligned, kArenaSize, &error_reporter);
  gInterp = &interpreter;
  if (gInterp->AllocateTensors() != kTfLiteOk) {
    Serial.println("TFLM AllocateTensors failed");
    return false;
  }

  gInput = gInterp->input(0);
  gOutput = gInterp->output(0);
  if (gInput->type != kTfLiteInt8 || gOutput->type != kTfLiteInt8 || gInput->dims->size != 4) {
    Serial.println("TFLM model must be int8 in/out with NHWC input");
    return false;
  }
  gInH = gInput->dims->data[1];
  gInW = gInput->dims->data[2];
  gInC = gInput->dims->data[3];
  gClasses = gOutput->dims->data[gOutput->dims->size - 1];
  if ((gInC != 1 && gInC != 3) || gClasses != kVisionModelLabelCount || gClasses > kMaxClasses) {
    Serial.printf("TFLM model/labels mismatch: input C=%d, outputs=%d, labels=%d\n", gInC, gClasses,
                  kVisionModelLabelCount);
    return false;
  }

  // Input quantisation: float pixel 0..255 (the model rescales internally) -> int8.
  const float inScale = gInput->params.scale;
  const int inZp = gInput->params.zero_point;
  for (int v = 0; v < 256; v++) {
    long q = lroundf(v / inScale) + inZp;
    gQuant[v] = (int8_t)(q < -128 ? -128 : q > 127 ? 127 : q);
  }

  Serial.printf("TFLM model ready: %dx%dx%d int8 (%u KB), arena used: %u / %u B, classes:", gInW, gInH, gInC,
                (unsigned)(g_vision_model_data_len / 1024), (unsigned)gInterp->arena_used_bytes(),
                (unsigned)kArenaSize);
  for (int i = 0; i < gClasses; i++) {
    gLabels[i] = labelFromName(kVisionModelLabels[i]);
    Serial.printf(" %s", kVisionModelLabels[i]);
  }
  Serial.println();
  gReady = true;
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
  for (int i = 0; i < gClasses && *n < max; i++) {
    out[(*n)++] = ts::Detection{gLabels[i], (q[i] - zp) * scale};
  }
  return true;
}

#endif
