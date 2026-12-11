#include <unity.h>

#include "announce.h"

using namespace ts;

void setUp() {}
void tearDown() {}

// One classification frame: probabilities for all four classes.
static bool frame(AnnounceFilter& f, float human, float up, float down, float clear, uint32_t t, Detection* out) {
  Detection d[] = {{Label::Human, human}, {Label::StairsUp, up}, {Label::StairsDown, down}, {Label::Clear, clear}};
  return f.update(d, 4, t, out);
}

void test_needs_three_frames() {
  AnnounceFilter f;
  Detection out{};
  TEST_ASSERT_FALSE(frame(f, 0.8f, 0.1f, 0.05f, 0.05f, 0, &out));
  TEST_ASSERT_FALSE(frame(f, 0.8f, 0.1f, 0.05f, 0.05f, 200, &out));
  TEST_ASSERT_TRUE(frame(f, 0.8f, 0.1f, 0.05f, 0.05f, 400, &out));
  TEST_ASSERT_EQUAL(Label::Human, out.label);
}

void test_low_conf_resets() {
  AnnounceFilter f;
  Detection out{};
  const float h[] = {0.8f, 0.8f, 0.6f, 0.8f};
  uint32_t t = 0;
  for (float c : h) {
    TEST_ASSERT_FALSE(frame(f, c, 0.1f, 0.05f, 1.0f - c, t, &out));
    t += 200;
  }
}

void test_clear_is_never_announced() {
  AnnounceFilter f;
  Detection out{};
  for (uint32_t t = 0; t < 2000; t += 200) TEST_ASSERT_FALSE(frame(f, 0.0f, 0.0f, 0.0f, 0.99f, t, &out));
}

void test_cooldown() {
  AnnounceFilter f;
  Detection out{};
  frame(f, 0.9f, 0, 0, 0.1f, 0, &out);
  frame(f, 0.9f, 0, 0, 0.1f, 200, &out);
  TEST_ASSERT_TRUE(frame(f, 0.9f, 0, 0, 0.1f, 400, &out));
  for (uint32_t t = 600; t < 5400; t += 200) TEST_ASSERT_FALSE(frame(f, 0.9f, 0, 0, 0.1f, t, &out));
  TEST_ASSERT_TRUE(frame(f, 0.9f, 0, 0, 0.1f, 5400, &out));
}

void test_priority_stairs_down_first() {
  // Probabilities can't both exceed 0.7 in one frame, so alternate frames would never streak;
  // priority matters when two labels are eligible on the same frame (e.g. one in cooldown expires).
  AnnounceFilter f;
  Detection out{};
  Detection d[] = {{Label::Human, 0.75f}, {Label::StairsDown, 0.72f}};  // synthetic: both above 0.7
  f.update(d, 2, 0, &out);
  f.update(d, 2, 200, &out);
  TEST_ASSERT_TRUE(f.update(d, 2, 400, &out));
  TEST_ASSERT_EQUAL(Label::StairsDown, out.label);
}

void test_force_scan_pick() {
  Detection out{};
  Detection probs[] = {{Label::Human, 0.55f}, {Label::StairsUp, 0.2f}, {Label::StairsDown, 0.05f}, {Label::Clear, 0.2f}};
  TEST_ASSERT_TRUE(pickForceScan(probs, 4, 0.5f, &out));
  TEST_ASSERT_EQUAL(Label::Human, out.label);
  Detection flat[] = {{Label::Human, 0.4f}, {Label::Clear, 0.45f}};
  TEST_ASSERT_FALSE(pickForceScan(flat, 2, 0.5f, &out));
  TEST_ASSERT_FALSE(pickForceScan(nullptr, 0, 0.5f, &out));
}

void test_debounce() {
  Debouncer d(400);
  TEST_ASSERT_TRUE(d.onPress(0));
  TEST_ASSERT_FALSE(d.onPress(100));
  TEST_ASSERT_FALSE(d.onPress(399));
  TEST_ASSERT_TRUE(d.onPress(400));
  TEST_ASSERT_FALSE(d.onPress(500));
}

void test_early_speak_needs_streak_and_conf() {
  EarlySpeaker e(EarlySpeakConfig{0.8f, 2, 10000, 4000});
  TEST_ASSERT_FALSE(e.update(Label::Car, 0.9f, 0));      // 1st frame
  TEST_ASSERT_TRUE(e.update(Label::Car, 0.85f, 2000));   // 2nd frame -> speak
  TEST_ASSERT_FALSE(e.update(Label::Car, 0.9f, 4000));   // same label in cooldown
  TEST_ASSERT_FALSE(e.update(Label::Car, 0.79f, 6000));  // below minConf resets
  TEST_ASSERT_FALSE(e.update(Label::Car, 0.9f, 12000));  // streak restarted
  TEST_ASSERT_TRUE(e.update(Label::Car, 0.9f, 14000));   // cooldown over + streak 2
}

void test_early_speak_label_change_and_gap() {
  EarlySpeaker e(EarlySpeakConfig{0.8f, 2, 10000, 4000});
  TEST_ASSERT_FALSE(e.update(Label::Human, 0.9f, 0));
  TEST_ASSERT_TRUE(e.update(Label::Human, 0.9f, 1000));
  TEST_ASSERT_FALSE(e.update(Label::Motorcycle, 0.9f, 2000));  // new label restarts streak
  TEST_ASSERT_FALSE(e.update(Label::Motorcycle, 0.9f, 3000));  // streak ok but < 4 s global gap
  TEST_ASSERT_TRUE(e.update(Label::Motorcycle, 0.9f, 5000));
  TEST_ASSERT_FALSE(e.update(Label::Clear, 0.99f, 6000));      // lainnya / clear never spoken
}

void test_early_speak_cancel_keeps_it_due() {
  EarlySpeaker e(EarlySpeakConfig{0.8f, 2, 10000, 4000});
  e.update(Label::Car, 0.9f, 0);
  TEST_ASSERT_TRUE(e.update(Label::Car, 0.9f, 1000));
  e.cancel(Label::Car);                                  // speaker was busy
  TEST_ASSERT_TRUE(e.update(Label::Car, 0.9f, 2000));    // fires again on the next frame
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_needs_three_frames);
  RUN_TEST(test_low_conf_resets);
  RUN_TEST(test_clear_is_never_announced);
  RUN_TEST(test_cooldown);
  RUN_TEST(test_priority_stairs_down_first);
  RUN_TEST(test_force_scan_pick);
  RUN_TEST(test_debounce);
  RUN_TEST(test_early_speak_needs_streak_and_conf);
  RUN_TEST(test_early_speak_label_change_and_gap);
  RUN_TEST(test_early_speak_cancel_keeps_it_due);
  return UNITY_END();
}
