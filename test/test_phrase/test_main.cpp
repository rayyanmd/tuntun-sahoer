#include <string.h>
#include <unity.h>

#include <initializer_list>

#include "phrase.h"

using namespace ts;

void setUp() {}
void tearDown() {}

static void assertClips(const Phrase& p, std::initializer_list<const char*> want) {
  TEST_ASSERT_EQUAL_UINT32(want.size(), p.count);
  size_t i = 0;
  for (const char* w : want) TEST_ASSERT_EQUAL_STRING(w, p.clips[i++]);
}

static bool inClipList(const char* c) {
  for (size_t i = 0; i < kAllClipsCount; i++)
    if (strcmp(kAllClips[i], c) == 0) return true;
  return false;
}

static void assertAllKnown(const Phrase& p) {
  for (size_t i = 0; i < p.count; i++) TEST_ASSERT_TRUE_MESSAGE(inClipList(p.clips[i]), p.clips[i]);
}

void test_announce_classes() {
  assertClips(announcePhrase(Label::Human), {"depan_ada_orang"});
  assertClips(announcePhrase(Label::Car), {"awas_ada_mobil"});
  assertClips(announcePhrase(Label::Motorcycle), {"awas_ada_motor"});
  assertClips(announcePhrase(Label::StairsUp), {"tangga", "naik"});
  assertClips(announcePhrase(Label::StairsDown), {"tangga", "turun"});
  assertClips(announcePhrase(Label::Clear), {});
}

void test_force_scan_with_distance() {
  Detection d{Label::Human, 0.8f};
  assertClips(forceScanPhrase(&d, 1.2f), {"depan_ada_orang", "n1", "koma", "n2", "meter"});
}

void test_force_scan_clear_is_nothing() {
  Detection d{Label::Clear, 0.9f};
  assertClips(forceScanPhrase(&d, 2.0f), {"tidak_ada", "n2", "koma", "n0", "meter"});
}

void test_force_scan_nothing() { assertClips(forceScanPhrase(nullptr, 1.25f), {"tidak_ada", "n1", "koma", "n3", "meter"}); }

void test_force_scan_no_echo() { assertClips(forceScanPhrase(nullptr, -1.0f), {"tidak_ada", "jarak_tidak_terbaca"}); }

void test_distance_clamps() {
  Phrase p;
  appendDistance(p, 4.37f);
  assertClips(p, {"n4", "koma", "n0", "meter"});
  Phrase q;
  appendDistance(q, 0.04f);
  assertClips(q, {"n0", "koma", "n0", "meter"});
}

void test_all_outputs_in_clip_list() {
  TEST_ASSERT_EQUAL_UINT32(26, kAllClipsCount);
  for (int l = 0; l < (int)Label::Count; l++) {
    Detection d{(Label)l, 0.9f};
    assertAllKnown(announcePhrase((Label)l));
    assertAllKnown(forceScanPhrase(&d, 3.96f));
  }
  assertAllKnown(forceScanPhrase(nullptr, -1.0f));
  for (int i = 0; i <= 40; i++) {
    Phrase p;
    appendDistance(p, i / 10.0f);
    assertAllKnown(p);
  }
  const char* fixed[] = {"siap", "sensor_error", "awas", "turunan", "awas_halangan"};
  for (const char* c : fixed) TEST_ASSERT_TRUE_MESSAGE(inClipList(c), c);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_announce_classes);
  RUN_TEST(test_force_scan_with_distance);
  RUN_TEST(test_force_scan_clear_is_nothing);
  RUN_TEST(test_force_scan_nothing);
  RUN_TEST(test_force_scan_no_echo);
  RUN_TEST(test_distance_clamps);
  RUN_TEST(test_all_outputs_in_clip_list);
  return UNITY_END();
}
