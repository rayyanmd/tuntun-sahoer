#pragma once
// Shared types for Tuntun Sahoer core logic. No Arduino/ESP-IDF headers here.
#include <stddef.h>
#include <stdint.h>

namespace ts {

// Image classification classes. Declaration order is the announcement priority
// (stairs going down is the most dangerous, then vehicles). Clear is never announced.
enum class Label : uint8_t { StairsDown, StairsUp, Motorcycle, Car, Human, Obstacle, Clear, Count };

// Objects the camera names when the ultrasonic sensor sees something close ("awas, ada <x>").
inline bool isNamedObject(Label l) { return l == Label::Human || l == Label::Car || l == Label::Motorcycle; }

struct Detection {
  Label label;
  float confidence;  // class probability 0..1
};

enum class Hazard : uint8_t { None, Obstacle, DropOff, Fast };

enum class PlayKind : uint8_t { Idle, CameraSpeech, PrioritySpeech, ObstacleBeep, DropOffSeq, FastBeep };

}  // namespace ts
