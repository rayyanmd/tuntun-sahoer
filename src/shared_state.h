#pragma once
// State shared between tasks (written by the ultrasonic task, read by vision).
#include <atomic>
#include <stdint.h>

extern std::atomic<float> g_distanceM;  // filtered distance in metres, < 0 = no echo
extern std::atomic<uint8_t> g_hazard;   // ts::Hazard as uint8_t
extern std::atomic<float> g_floorM;          // learned floor distance
extern std::atomic<float> g_speedMps;        // closing speed
extern std::atomic<bool> g_baselineReady;
extern std::atomic<bool> g_sensorFailed;
extern std::atomic<uint32_t> g_loopMaxMs;    // max ultrasonic cycle over the last second
extern std::atomic<uint32_t> g_buttonMs;     // millis() of the last accepted button press, 0 = never
extern std::atomic<uint8_t> g_objectSeen;     // ts::Label confirmed by the camera (Human/Car/Motorcycle), Clear = none
extern std::atomic<uint32_t> g_objectSeenMs;  // millis() when g_objectSeen was last confirmed
extern std::atomic<uint8_t> g_earlySaid;      // ts::Label the camera announced early (hybrid mode), Clear = none
extern std::atomic<uint32_t> g_earlySaidMs;   // millis() of that early announcement
