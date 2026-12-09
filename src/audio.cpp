#include "audio.h"

#include <Arduino.h>
#include <LittleFS.h>
#include <driver/i2s.h>
#include <math.h>

#include <atomic>

#include "audio_policy.h"
#include "config.h"
#include "telemetry.h"
#include "wav.h"

namespace {

constexpr i2s_port_t kPort = I2S_NUM_1;
constexpr size_t kChunk = 256;            // samples per i2s_write
constexpr size_t kHeaderBytes = 4608;     // afconvert adds a ~4 KB FLLR chunk before "data"
constexpr uint32_t kFadeSamples = AUDIO_SAMPLE_RATE * 5 / 1000;

struct Request {
  ts::PlayKind kind = ts::PlayKind::Idle;
  ts::Phrase phrase;
};

portMUX_TYPE gMux = portMUX_INITIALIZER_UNLOCKED;
Request gPending;
bool gHasPending = false;
std::atomic<ts::PlayKind> gNow{ts::PlayKind::Idle};
TaskHandle_t gTask = nullptr;
bool gFsOk = false;
char gLastPhrase[64] = "";
bool gMissing = false;  // a clip in the current phrase could not be played

int16_t gBuf[kChunk];
uint8_t gHeader[kHeaderBytes];

bool preemptRequested() {
  portENTER_CRITICAL(&gMux);
  bool p = gHasPending && ts::shouldPreempt(gNow.load(), gPending.kind);
  portEXIT_CRITICAL(&gMux);
  return p;
}

void writeSamples(size_t n) {
  size_t written = 0;
  i2s_write(kPort, gBuf, n * sizeof(int16_t), &written, portMAX_DELAY);
}

// Returns false if interrupted by a higher-priority request.
bool tone(uint32_t hz, uint32_t ms) {
  const uint32_t total = AUDIO_SAMPLE_RATE * ms / 1000;
  const float step = 2.0f * (float)M_PI * hz / AUDIO_SAMPLE_RATE;
  const float amp = 32767.0f * BEEP_VOLUME;
  uint32_t i = 0;
  while (i < total) {
    size_t n = 0;
    for (; n < kChunk && i < total; n++, i++) {
      float env = 1.0f;
      if (i < kFadeSamples) env = (float)i / kFadeSamples;
      else if (total - i < kFadeSamples) env = (float)(total - i) / kFadeSamples;
      gBuf[n] = (int16_t)(sinf(step * i) * amp * env);
    }
    writeSamples(n);
    if (preemptRequested()) return false;
  }
  return true;
}

bool silence(uint32_t ms) {
  uint32_t total = AUDIO_SAMPLE_RATE * ms / 1000;
  memset(gBuf, 0, sizeof gBuf);
  while (total) {
    size_t n = total < kChunk ? total : kChunk;
    writeSamples(n);
    total -= n;
    if (preemptRequested()) return false;
  }
  return true;
}

bool playClip(const char* name) {
  char path[48];
  snprintf(path, sizeof path, "/audio/%s.wav", name);
  if (!gFsOk || !LittleFS.exists(path)) {
    Serial.printf("clip missing: %s (run `pio run -t uploadfs`)\n", name);
    gMissing = true;
    return true;  // skip, keep going
  }
  File f = LittleFS.open(path, "r");
  if (!f) {
    Serial.printf("clip missing: %s\n", name);
    gMissing = true;
    return true;
  }
  size_t got = f.read(gHeader, sizeof gHeader);
  ts::WavInfo info{};
  if (!ts::parseWav(gHeader, got, &info)) {
    Serial.printf("clip invalid (need 16 kHz mono 16-bit PCM): %s\n", name);
    gMissing = true;
    f.close();
    return true;
  }
  f.seek(info.dataOffset);
  uint32_t remaining = info.dataSize;
  bool completed = true;
  while (remaining >= 2) {
    size_t want = remaining / 2 < kChunk ? remaining / 2 : kChunk;
    size_t bytes = f.read((uint8_t*)gBuf, want * 2);
    size_t n = bytes / 2;
    if (n == 0) break;
    for (size_t k = 0; k < n; k++) gBuf[k] = (int16_t)(gBuf[k] * VOICE_VOLUME);
    writeSamples(n);
    remaining -= n * 2;
    if (preemptRequested()) {
      completed = false;
      break;
    }
  }
  f.close();
  return completed;
}

bool playPhrase(const ts::Phrase& p) {
  for (size_t i = 0; i < p.count; i++)
    if (!playClip(p.clips[i])) return false;
  return true;
}

void rememberPhrase(const ts::Phrase& p) {
  char text[sizeof gLastPhrase];
  ts::phraseToText(p, text, sizeof text);
  portENTER_CRITICAL(&gMux);
  strcpy(gLastPhrase, text);
  portEXIT_CRITICAL(&gMux);
}

void play(const Request& r) {
  using K = ts::PlayKind;
  if (r.kind == K::CameraSpeech || r.kind == K::PrioritySpeech) rememberPhrase(r.phrase);
  switch (r.kind) {
    case K::ObstacleBeep:
      if (r.phrase.count > 0) {
        rememberPhrase(r.phrase);
        if (!tone(BEEP_OBSTACLE_HZ, BEEP_OBSTACLE_MS)) return;
        gMissing = false;
        if (playPhrase(r.phrase) && gMissing) {
          // Fallback if awas_halangan.wav wasn't uploaded to LittleFS yet
          tone(BEEP_OBSTACLE_HZ, BEEP_OBSTACLE_MS);
        }
      } else {
        tone(BEEP_OBSTACLE_HZ, BEEP_OBSTACLE_MS);
      }
      break;
    case K::FastBeep:
      for (int i = 0; i < BEEP_FAST_COUNT; i++) {
        if (!tone(BEEP_FAST_HZ, BEEP_FAST_MS)) return;
        if (i + 1 < BEEP_FAST_COUNT && !silence(BEEP_FAST_GAP_MS)) return;
      }
      break;
    case K::DropOffSeq: {
      if (!tone(BEEP_DROP_HZ_1, BEEP_DROP_MS)) return;
      if (!tone(BEEP_DROP_HZ_2, BEEP_DROP_MS)) return;
      ts::Phrase p;
      p.add("awas");
      p.add("turunan");
      rememberPhrase(p);
      playPhrase(p);
      break;
    }
    case K::CameraSpeech:
      playPhrase(r.phrase);
      break;
    case K::PrioritySpeech:
      // "siap", "sensor jarak bermasalah" and button answers must never be silent:
      // if a clip is missing or invalid, play a distinct low triple tone instead.
      gMissing = false;
      if (playPhrase(r.phrase) && gMissing) {
        for (int i = 0; i < 3; i++) {
          if (!tone(BEEP_MISSING_CLIP_HZ, BEEP_MISSING_CLIP_MS) || !silence(BEEP_MISSING_CLIP_MS)) return;
        }
      }
      break;
    case K::Idle:
      break;
  }
}

void audioTask(void*) {
  for (;;) {
    ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(100));
    Request r;
    portENTER_CRITICAL(&gMux);
    bool have = gHasPending;
    if (have) {
      r = gPending;
      gHasPending = false;
      gNow.store(r.kind);
    }
    portEXIT_CRITICAL(&gMux);
    if (!have) continue;

    play(r);

    portENTER_CRITICAL(&gMux);
    gNow.store(ts::PlayKind::Idle);
    bool next = gHasPending;
    portEXIT_CRITICAL(&gMux);
    if (!next) {
      // Flush all DMA buffers (4 * 16 ms = 64 ms) before zeroing, otherwise short 50-60 ms beeps
      // and trailing syllables get wiped out of DMA RAM before reaching the speaker.
      if (silence(80)) i2s_zero_dma_buffer(kPort);
    }
  }
}

}  // namespace

bool audioBegin() {
  // Retry LittleFS mount briefly in case power/flash is still settling right after boot.
  for (int attempt = 0; attempt < 3 && !gFsOk; attempt++) {
    if (attempt > 0) delay(50);
    gFsOk = LittleFS.begin(false);
  }
  if (!gFsOk) Serial.println("LittleFS mount failed: run `pio run -t uploadfs` (beeps still work)");

  i2s_config_t cfg = {};
  cfg.mode = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_TX);
  cfg.sample_rate = AUDIO_SAMPLE_RATE;
  cfg.bits_per_sample = I2S_BITS_PER_SAMPLE_16BIT;
  cfg.channel_format = I2S_CHANNEL_FMT_ONLY_LEFT;
  cfg.communication_format = I2S_COMM_FORMAT_STAND_I2S;
  cfg.dma_buf_count = 4;
  cfg.dma_buf_len = kChunk;
  cfg.use_apll = false;
  cfg.tx_desc_auto_clear = true;

  i2s_pin_config_t pins = {};
  pins.mck_io_num = I2S_PIN_NO_CHANGE;
  pins.bck_io_num = PIN_I2S_BCLK;
  pins.ws_io_num = PIN_I2S_LRC;
  pins.data_out_num = PIN_I2S_DIN;
  pins.data_in_num = I2S_PIN_NO_CHANGE;

  if (i2s_driver_install(kPort, &cfg, 0, nullptr) != ESP_OK || i2s_set_pin(kPort, &pins) != ESP_OK) {
    log_e("I2S init failed");
    return false;
  }
  i2s_zero_dma_buffer(kPort);
  xTaskCreatePinnedToCore(audioTask, "audio", 4096, nullptr, 4, &gTask, 0);
  return true;
}

void audioRequest(ts::PlayKind kind, const ts::Phrase* phrase) {
  if (kind == ts::PlayKind::Idle) return;
  portENTER_CRITICAL(&gMux);
  if (!gHasPending || ts::shouldPreempt(gPending.kind, kind)) {
    gPending.kind = kind;
    gPending.phrase = phrase ? *phrase : ts::Phrase{};
    gHasPending = true;
  }
  portEXIT_CRITICAL(&gMux);
  if (gTask) xTaskNotifyGive(gTask);
}

ts::PlayKind audioNowPlaying() { return gNow.load(); }

void audioLastPhrase(char* buf, size_t len) {
  if (len == 0) return;
  portENTER_CRITICAL(&gMux);
  strncpy(buf, gLastPhrase, len - 1);
  portEXIT_CRITICAL(&gMux);
  buf[len - 1] = '\0';
}
