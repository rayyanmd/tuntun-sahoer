#include <stdio.h>
#include <string.h>
#include <unity.h>

#include <vector>

#include "audio_policy.h"
#include "wav.h"

using namespace ts;

void setUp() {}
void tearDown() {}

// ---------- WAV ----------
static void put32(std::vector<uint8_t>& b, uint32_t v) { for (int i = 0; i < 4; i++) b.push_back((v >> (8 * i)) & 0xff); }
static void put16(std::vector<uint8_t>& b, uint16_t v) { b.push_back(v & 0xff); b.push_back(v >> 8); }
static void tag(std::vector<uint8_t>& b, const char* t) { b.insert(b.end(), t, t + 4); }

static std::vector<uint8_t> makeWav(uint32_t rate, uint16_t ch, uint16_t bits, uint32_t dataBytes, uint32_t extraChunkBytes = 0) {
  std::vector<uint8_t> b;
  tag(b, "RIFF"); put32(b, 0); tag(b, "WAVE");
  tag(b, "fmt "); put32(b, 16); put16(b, 1); put16(b, ch); put32(b, rate);
  put32(b, rate * ch * bits / 8); put16(b, ch * bits / 8); put16(b, bits);
  if (extraChunkBytes) { tag(b, "FLLR"); put32(b, extraChunkBytes); b.insert(b.end(), extraChunkBytes, 0); }
  tag(b, "data"); put32(b, dataBytes); b.insert(b.end(), dataBytes, 0);
  return b;
}

void test_wav_basic() {
  std::vector<uint8_t> w = makeWav(16000, 1, 16, 100);
  WavInfo info{};
  TEST_ASSERT_TRUE(parseWav(w.data(), w.size(), &info));
  TEST_ASSERT_EQUAL_UINT32(16000, info.sampleRate);
  TEST_ASSERT_EQUAL_UINT32(44, info.dataOffset);
  TEST_ASSERT_EQUAL_UINT32(100, info.dataSize);
}

void test_wav_skips_unknown_chunks() {
  std::vector<uint8_t> w = makeWav(16000, 1, 16, 100, 12);
  WavInfo info{};
  TEST_ASSERT_TRUE(parseWav(w.data(), w.size(), &info));
  TEST_ASSERT_EQUAL_UINT32(44 + 8 + 12, info.dataOffset);
  TEST_ASSERT_EQUAL_UINT32(100, info.dataSize);
}

void test_wav_rejects_format() {
  WavInfo info{};
  std::vector<uint8_t> a = makeWav(44100, 1, 16, 10), b = makeWav(16000, 2, 16, 10), c = makeWav(16000, 1, 8, 10);
  TEST_ASSERT_FALSE(parseWav(a.data(), a.size(), &info));
  TEST_ASSERT_FALSE(parseWav(b.data(), b.size(), &info));
  TEST_ASSERT_FALSE(parseWav(c.data(), c.size(), &info));
}

void test_wav_truncated() {
  std::vector<uint8_t> w = makeWav(16000, 1, 16, 100);
  WavInfo info{};
  TEST_ASSERT_FALSE(parseWav(w.data(), 20, &info));
}

// Review fix: a chunk size that runs past the buffer must be rejected, not walked
// (on the 32-bit device 0xFFFFFFF8 wrapped pos back onto itself: infinite loop).
void test_wav_rejects_oversized_chunk() {
  std::vector<uint8_t> w = makeWav(16000, 1, 16, 10, 12);
  w[40] = 0xF8; w[41] = 0xFF; w[42] = 0xFF; w[43] = 0xFF;  // FLLR size = 0xFFFFFFF8
  WavInfo info{};
  TEST_ASSERT_FALSE(parseWav(w.data(), w.size(), &info));
  TEST_ASSERT_EQUAL_UINT32(0, info.dataOffset);  // out untouched
}

// ---------- Preempt policy ----------
void test_preempt_table() {
  using K = PlayKind;
  const K all[] = {K::Idle, K::CameraSpeech, K::PrioritySpeech, K::ObstacleBeep, K::DropOffSeq, K::FastBeep};
  auto expect = [](K playing, K incoming) -> bool {
    if (incoming == K::Idle) return false;
    switch (playing) {
      case K::Idle: return true;
      case K::CameraSpeech: return incoming != K::CameraSpeech;
      case K::PrioritySpeech: return incoming == K::DropOffSeq || incoming == K::FastBeep;
      case K::ObstacleBeep: return incoming == K::DropOffSeq || incoming == K::FastBeep || incoming == K::PrioritySpeech;
      case K::DropOffSeq: return incoming == K::FastBeep;
      case K::FastBeep: return false;
    }
    return false;
  };
  for (K p : all)
    for (K i : all) {
      char msg[32];
      snprintf(msg, sizeof msg, "playing=%d incoming=%d", (int)p, (int)i);
      TEST_ASSERT_EQUAL_MESSAGE(expect(p, i), shouldPreempt(p, i), msg);
    }
}

// ---------- Alert scheduler ----------
static HazardStatus st(Hazard h, float d, bool event = false, bool failed = false) {
  HazardStatus s{};
  s.hazard = h; s.distanceM = d; s.dropOffEvent = event; s.sensorFailed = failed; s.baselineReady = true; s.floorM = 2.0f;
  return s;
}

void test_sched_obstacle_cadence() {
  AlertScheduler a;
  TEST_ASSERT_EQUAL(AlertAction::ObstacleBeep, a.update(st(Hazard::Obstacle, 0.3f), 0));
  TEST_ASSERT_EQUAL(AlertAction::None, a.update(st(Hazard::Obstacle, 0.3f), 40));
  TEST_ASSERT_EQUAL(AlertAction::None, a.update(st(Hazard::Obstacle, 0.3f), 80));
  TEST_ASSERT_EQUAL(AlertAction::ObstacleBeep, a.update(st(Hazard::Obstacle, 0.3f), 120));
}

void test_sched_fast_cadence() {
  AlertScheduler a;
  for (uint32_t t = 0; t <= 680; t += 40) {
    AlertAction want = (t == 0 || t == 320 || t == 640) ? AlertAction::FastBeep : AlertAction::None;
    TEST_ASSERT_EQUAL(want, a.update(st(Hazard::Fast, 1.0f), t));
  }
}

void test_sched_dropoff_once() {
  AlertScheduler a;
  TEST_ASSERT_EQUAL(AlertAction::DropOffSeq, a.update(st(Hazard::DropOff, 2.6f, true), 0));
  TEST_ASSERT_EQUAL(AlertAction::None, a.update(st(Hazard::DropOff, 2.6f, false), 40));
}

void test_sched_sensor_error_repeat() {
  AlertScheduler a;
  TEST_ASSERT_EQUAL(AlertAction::SensorError, a.update(st(Hazard::None, -1.0f, false, true), 0));
  TEST_ASSERT_EQUAL(AlertAction::None, a.update(st(Hazard::None, -1.0f, false, true), 30000));
  TEST_ASSERT_EQUAL(AlertAction::SensorError, a.update(st(Hazard::None, -1.0f, false, true), 60000));
}

void test_sched_obstacle_voice_cadence() {
  AlertConfig cfg{};
  cfg.obstacleVoiceRepeatMs = 3500;
  AlertScheduler a(cfg);
  TEST_ASSERT_EQUAL(AlertAction::ObstacleVoice, a.update(st(Hazard::Obstacle, 1.0f), 1000));
  TEST_ASSERT_EQUAL(AlertAction::None, a.update(st(Hazard::Obstacle, 0.9f), 2000));
  TEST_ASSERT_EQUAL(AlertAction::None, a.update(st(Hazard::Obstacle, 0.9f), 4499));
  TEST_ASSERT_EQUAL(AlertAction::ObstacleVoice, a.update(st(Hazard::Obstacle, 0.9f), 4500));
}

void test_sched_obstacle_voice_and_progressive_beeps() {
  AlertConfig cfg{};
  cfg.obstacleVoiceRepeatMs = 5000;
  cfg.obstacleBeepMaxM = 2.0f;
  cfg.obstacleBeepMaxMs = 900;
  cfg.obstacleVoiceMaxM = 1.5f;
  cfg.obstacleVoiceQuietMs = 2100;
  AlertScheduler a(cfg);
  // At 1.9 m (between 1.5 and 2.0 m): slow beep (~853 ms), no voice yet
  TEST_ASSERT_EQUAL(AlertAction::ObstacleBeep, a.update(st(Hazard::Obstacle, 1.9f), 1000));
  TEST_ASSERT_EQUAL(AlertAction::None, a.update(st(Hazard::Obstacle, 1.9f), 1500));
  TEST_ASSERT_EQUAL(AlertAction::ObstacleBeep, a.update(st(Hazard::Obstacle, 1.9f), 1900));
  // Moves closer to 1.0 m (<= 1.5 m): triggers "awas, ada halangan" voice once, quiet during clip
  TEST_ASSERT_EQUAL(AlertAction::ObstacleVoice, a.update(st(Hazard::Obstacle, 1.0f), 2000));
  TEST_ASSERT_EQUAL(AlertAction::None, a.update(st(Hazard::Obstacle, 0.5f), 3000));
  // After 2100 ms voice finishes, rapid proximity beeps resume at 0.3 m (100 ms interval)
  TEST_ASSERT_EQUAL(AlertAction::ObstacleBeep, a.update(st(Hazard::Obstacle, 0.3f), 4120));
  TEST_ASSERT_EQUAL(AlertAction::ObstacleBeep, a.update(st(Hazard::Obstacle, 0.3f), 4240));
  // After 5000 ms cooldown, voice repeats
  TEST_ASSERT_EQUAL(AlertAction::ObstacleVoice, a.update(st(Hazard::Obstacle, 1.0f), 7000));
}

void test_sched_obstacle_voice_once_until_clear() {
  AlertConfig cfg{};
  cfg.obstacleVoiceRepeatMs = 3000;
  cfg.obstacleBeepMaxM = 2.0f;
  cfg.obstacleBeepMaxMs = 900;
  cfg.obstacleVoiceMaxM = 1.2f;
  cfg.obstacleVoiceQuietMs = 2000;
  cfg.obstacleVoiceOnce = true;
  cfg.obstacleVoiceRearmM = 1.6f;
  AlertScheduler a(cfg);
  // 1.8 m: slow beep only, no speech
  TEST_ASSERT_EQUAL(AlertAction::ObstacleBeep, a.update(st(Hazard::Obstacle, 1.8f), 1000));
  // 1.1 m (<= 1.2 m): speaks ONCE
  TEST_ASSERT_EQUAL(AlertAction::ObstacleVoice, a.update(st(Hazard::Obstacle, 1.1f), 2000));
  // Staying <= 1.2 m even after 10 seconds: NEVER repeats speech, only progressive beeps!
  TEST_ASSERT_EQUAL(AlertAction::ObstacleBeep, a.update(st(Hazard::Obstacle, 0.4f), 4200));
  TEST_ASSERT_EQUAL(AlertAction::ObstacleBeep, a.update(st(Hazard::Obstacle, 0.4f), 12000));
  // Moving back only to 1.4 m (inside hysteresis <= 1.6 m) does NOT re-arm speech
  a.update(st(Hazard::Obstacle, 1.4f), 13000);
  TEST_ASSERT_NOT_EQUAL(AlertAction::ObstacleVoice, a.update(st(Hazard::Obstacle, 1.0f), 15000));
  // Clearing past 1.6 m (e.g. 2.5 m) re-arms speech for the NEXT object
  a.update(st(Hazard::None, 2.5f), 16000);
  TEST_ASSERT_EQUAL(AlertAction::ObstacleVoice, a.update(st(Hazard::Obstacle, 1.0f), 17000));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_wav_basic);
  RUN_TEST(test_wav_skips_unknown_chunks);
  RUN_TEST(test_wav_rejects_format);
  RUN_TEST(test_wav_truncated);
  RUN_TEST(test_wav_rejects_oversized_chunk);
  RUN_TEST(test_preempt_table);
  RUN_TEST(test_sched_obstacle_cadence);
  RUN_TEST(test_sched_fast_cadence);
  RUN_TEST(test_sched_dropoff_once);
  RUN_TEST(test_sched_sensor_error_repeat);
  RUN_TEST(test_sched_obstacle_voice_cadence);
  RUN_TEST(test_sched_obstacle_voice_and_progressive_beeps);
  RUN_TEST(test_sched_obstacle_voice_once_until_clear);
  return UNITY_END();
}
