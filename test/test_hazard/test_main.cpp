#include <unity.h>

#include <vector>

#include "hazard.h"

using namespace ts;

void setUp() {}
void tearDown() {}

static const uint32_t kStep = 40;

// Feed a constant raw reading for durationMs (40 ms cycle). Advances t. Returns every status.
static std::vector<HazardStatus> feedAll(HazardDetector& det, float rawM, uint32_t durationMs, uint32_t& t) {
  std::vector<HazardStatus> out;
  for (uint32_t e = 0; e < durationMs; e += kStep) {
    out.push_back(det.update(rawM, t));
    t += kStep;
  }
  return out;
}

static HazardStatus feed(HazardDetector& det, float rawM, uint32_t durationMs, uint32_t& t) {
  return feedAll(det, rawM, durationMs, t).back();
}

// Detector with a learned 2.0 m floor.
static HazardDetector learned(uint32_t& t) {
  HazardDetector det;
  HazardStatus s = feed(det, 2.0f, 2100, t);
  TEST_ASSERT_TRUE(s.baselineReady);
  return det;
}

void test_not_ready_before_window() {
  HazardDetector det;
  uint32_t t = 0;
  HazardStatus s = feed(det, 2.0f, 1900, t);
  TEST_ASSERT_FALSE(s.baselineReady);
}

void test_baseline_learned_from_floor() {
  HazardDetector det;
  uint32_t t = 0;
  HazardStatus s = feed(det, 2.0f, 2100, t);
  TEST_ASSERT_TRUE(s.baselineReady);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 2.0f, s.floorM);
}

void test_baseline_rejects_wall_at_boot() {
  HazardDetector det;
  uint32_t t = 0;
  HazardStatus s = feed(det, 0.8f, 2100, t);
  TEST_ASSERT_FALSE(s.baselineReady);
  s = feed(det, 0.8f, 3000, t);
  TEST_ASSERT_TRUE(s.baselineReady);
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 2.0f, s.floorM);
}

void test_baseline_fallback_no_echo() {
  HazardDetector det;
  uint32_t t = 0;
  HazardStatus s = feed(det, -1.0f, 5100, t);
  TEST_ASSERT_TRUE(s.baselineReady);
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 2.0f, s.floorM);
}

void test_obstacle_close() {
  uint32_t t = 0;
  HazardDetector det = learned(t);
  HazardStatus s = feed(det, 1.0f, 200, t);
  TEST_ASSERT_EQUAL(Hazard::Obstacle, s.hazard);
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 1.0f, s.distanceM);
}

void test_no_obstacle_between_1_5_and_band() {
  uint32_t t = 0;
  HazardDetector det = learned(t);
  HazardStatus s = feed(det, 1.6f, 200, t);
  TEST_ASSERT_EQUAL(Hazard::None, s.hazard);
}

void test_fast_object() {
  uint32_t t = 0;
  HazardDetector det = learned(t);
  bool sawFast = false;
  for (float d = 1.95f; d > 1.0f; d -= 0.12f) {  // 0.12 m per 40 ms = 3 m/s
    HazardStatus s = det.update(d, t);
    t += kStep;
    if (s.hazard == Hazard::Fast) sawFast = true;
  }
  TEST_ASSERT_TRUE(sawFast);
}

void test_walking_speed_not_fast() {
  uint32_t t = 0;
  HazardDetector det = learned(t);
  for (float d = 1.95f; d > 0.5f; d -= 0.06f) {  // 1.5 m/s: brisk walk toward a wall
    HazardStatus s = det.update(d, t);
    t += kStep;
    TEST_ASSERT_NOT_EQUAL(Hazard::Fast, s.hazard);
  }
}

void test_dropoff_far_reading_event_once() {
  uint32_t t = 0;
  HazardDetector det = learned(t);
  std::vector<HazardStatus> run = feedAll(det, 2.6f, 400, t);
  int events = 0;
  bool sawDrop = false;
  for (const HazardStatus& s : run) {
    if (s.hazard == Hazard::DropOff) sawDrop = true;
    if (s.dropOffEvent) {
      events++;
      TEST_ASSERT_EQUAL(Hazard::DropOff, s.hazard);
    }
  }
  TEST_ASSERT_TRUE(sawDrop);
  TEST_ASSERT_EQUAL_INT(1, events);

  feed(det, 2.0f, 200, t);  // back on floor: re-arm
  run = feedAll(det, 2.6f, 400, t);
  events = 0;
  for (const HazardStatus& s : run) events += s.dropOffEvent ? 1 : 0;
  TEST_ASSERT_EQUAL_INT(1, events);
}

void test_dropoff_no_echo_sustained() {
  uint32_t t = 0;
  HazardDetector det = learned(t);
  HazardStatus s = feed(det, -1.0f, 240, t);
  TEST_ASSERT_EQUAL(Hazard::DropOff, s.hazard);
}

void test_single_spike_ignored() {
  uint32_t t = 0;
  HazardDetector det = learned(t);
  const float seq[] = {-1.0f, 2.0f, 2.0f, 2.0f, 0.5f, 2.0f, 2.0f, 2.0f};
  for (float d : seq) {
    HazardStatus s = det.update(d, t);
    t += kStep;
    TEST_ASSERT_EQUAL(Hazard::None, s.hazard);
  }
}

void test_sensor_fail() {
  HazardDetector det;
  uint32_t t = 0;
  HazardStatus s = feed(det, -1.0f, 9900, t);
  TEST_ASSERT_FALSE(s.sensorFailed);
  s = feed(det, -1.0f, 200, t);
  TEST_ASSERT_TRUE(s.sensorFailed);
}

void test_beep_interval() {
  TEST_ASSERT_EQUAL_UINT32(100, obstacleBeepIntervalMs(0.3f));
  TEST_ASSERT_EQUAL_UINT32(600, obstacleBeepIntervalMs(1.5f));
  TEST_ASSERT_EQUAL_UINT32(350, obstacleBeepIntervalMs(0.9f));
  TEST_ASSERT_EQUAL_UINT32(100, obstacleBeepIntervalMs(0.1f));
  TEST_ASSERT_EQUAL_UINT32(600, obstacleBeepIntervalMs(3.0f));
}

void test_fast_object_reports_speed() {
  uint32_t t = 0;
  HazardDetector det = learned(t);
  bool sawSpeed = false;
  for (float d = 1.95f; d > 1.0f; d -= 0.12f) {
    HazardStatus s = det.update(d, t);
    t += kStep;
    if (s.speedMps > 2.7f && s.speedMps < 3.3f) sawSpeed = true;
  }
  TEST_ASSERT_TRUE(sawSpeed);
}

void test_echo_zero_is_no_echo() { TEST_ASSERT_EQUAL_FLOAT(-1.0f, echoUsToMeters(0)); }

void test_echo_conversion() { TEST_ASSERT_FLOAT_WITHIN(0.005f, 1.0f, echoUsToMeters(5831)); }

// Review fix: a wrong boot baseline (e.g. a person 1.5 m away) must not lock the device in DropOff.
void test_relearns_floor_after_bad_boot_baseline() {
  HazardDetector det;
  uint32_t t = 0;
  HazardStatus s = feed(det, 1.5f, 2100, t);  // accepted: 1.5 is inside 1.0-3.5
  TEST_ASSERT_TRUE(s.baselineReady);
  s = feed(det, 2.0f, 4000, t);  // real floor, steady
  TEST_ASSERT_EQUAL(Hazard::None, s.hazard);
  TEST_ASSERT_FLOAT_WITHIN(0.1f, 2.0f, s.floorM);
  // A real drop-off afterwards still raises a new event.
  std::vector<HazardStatus> run = feedAll(det, -1.0f, 400, t);
  int events = 0;
  for (const HazardStatus& r : run) events += r.dropOffEvent ? 1 : 0;
  TEST_ASSERT_EQUAL_INT(1, events);
}

void test_close_obstacle_is_never_learned_as_floor() {
  uint32_t t = 0;
  HazardDetector det = learned(t);
  HazardStatus s = feed(det, 1.0f, 10000, t);  // standing in front of a wall
  TEST_ASSERT_EQUAL(Hazard::Obstacle, s.hazard);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 2.0f, s.floorM);
}

void test_forward_mode_no_false_dropoff_and_wide_obstacle() {
  HazardConfig cfg{};
  cfg.forwardMode = true;
  cfg.obstacleM = 1.8f;
  HazardDetector det(cfg);
  uint32_t t = 0;
  // Ready quickly even when facing open space (no echo)
  HazardStatus s = feed(det, -1.0f, 900, t);
  TEST_ASSERT_TRUE(s.baselineReady);
  TEST_ASSERT_EQUAL(Hazard::None, s.hazard);
  TEST_ASSERT_FALSE(s.dropOffEvent);
  // Far wall (3.0 m) is clear, not a drop-off
  s = feed(det, 3.0f, 400, t);
  TEST_ASSERT_EQUAL(Hazard::None, s.hazard);
  TEST_ASSERT_FALSE(s.dropOffEvent);
  // Object at 1.6 m triggers Obstacle (inside 1.8 m range)
  s = feed(det, 1.6f, 200, t);
  TEST_ASSERT_EQUAL(Hazard::Obstacle, s.hazard);
  // Open hallway (>4 m -> no-echo) after seeing valid echo must NOT flag sensorFailed
  s = feed(det, -1.0f, 12000, t);
  TEST_ASSERT_EQUAL(Hazard::None, s.hazard);
  TEST_ASSERT_FALSE(s.sensorFailed);
}

void test_forward_mode_disconnected_sensor_fails() {
  HazardConfig cfg{};
  cfg.forwardMode = true;
  HazardDetector det(cfg);
  uint32_t t = 0;
  HazardStatus s = feed(det, -1.0f, 10200, t);
  TEST_ASSERT_TRUE(s.sensorFailed);
}

void test_dropoff_cooldown_and_hysteresis_prevent_spam() {
  HazardConfig cfg{};
  cfg.dropCooldownMs = 4000;
  HazardDetector det(cfg);
  uint32_t t = 0;
  feed(det, 2.0f, 2100, t);  // learn 2.0 m floor
  // First real drop-off fires once
  std::vector<HazardStatus> run = feedAll(det, 2.6f, 400, t);
  int events = 0;
  for (const HazardStatus& r : run) events += r.dropOffEvent ? 1 : 0;
  TEST_ASSERT_EQUAL_INT(1, events);
  // Chatter right at boundary (2.22 m <-> 2.30 m) inside cooldown must NOT re-trigger
  for (int i = 0; i < 10; i++) {
    HazardStatus a = det.update(2.22f, t); t += kStep;
    HazardStatus b = det.update(2.30f, t); t += kStep;
    TEST_ASSERT_FALSE(a.dropOffEvent);
    TEST_ASSERT_FALSE(b.dropOffEvent);
  }
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_not_ready_before_window);
  RUN_TEST(test_baseline_learned_from_floor);
  RUN_TEST(test_baseline_rejects_wall_at_boot);
  RUN_TEST(test_baseline_fallback_no_echo);
  RUN_TEST(test_obstacle_close);
  RUN_TEST(test_no_obstacle_between_1_5_and_band);
  RUN_TEST(test_fast_object);
  RUN_TEST(test_walking_speed_not_fast);
  RUN_TEST(test_dropoff_far_reading_event_once);
  RUN_TEST(test_dropoff_no_echo_sustained);
  RUN_TEST(test_single_spike_ignored);
  RUN_TEST(test_sensor_fail);
  RUN_TEST(test_beep_interval);
  RUN_TEST(test_fast_object_reports_speed);
  RUN_TEST(test_echo_zero_is_no_echo);
  RUN_TEST(test_echo_conversion);
  RUN_TEST(test_relearns_floor_after_bad_boot_baseline);
  RUN_TEST(test_close_obstacle_is_never_learned_as_floor);
  RUN_TEST(test_forward_mode_no_false_dropoff_and_wide_obstacle);
  RUN_TEST(test_forward_mode_disconnected_sensor_fails);
  RUN_TEST(test_dropoff_cooldown_and_hysteresis_prevent_spam);
  return UNITY_END();
}
