#pragma once

#include <Arduino.h>

// =============================================================================
// Hardware Pin Configuration — Seeed Studio XIAO ESP32-C6 (also works on S3)
// =============================================================================
// SG-50 wiring (identical physical edge pads on XIAO ESP32-C6 and ESP32-S3):
//   Red    (VCC)    -> 5V  pad on XIAO (powered via USB-C)
//   Brown  (GND)    -> GND pad on XIAO
//   Orange (Signal) -> D0  pad on XIAO (GPIO0 on ESP32-C6, GPIO1 on ESP32-S3)
//
#ifdef D0
constexpr uint8_t SERVO_PIN = D0;
#elif defined(CONFIG_IDF_TARGET_ESP32C6)
constexpr uint8_t SERVO_PIN = 0;  // GPIO0 = D0 on XIAO ESP32-C6
#else
constexpr uint8_t SERVO_PIN = 1;  // GPIO1 = D0 on XIAO ESP32-S3
#endif

// Onboard user LED (GPIO15 on XIAO ESP32-C6, GPIO21 on XIAO ESP32-S3; active LOW)
#ifdef LED_BUILTIN
constexpr uint8_t STATUS_LED_PIN = LED_BUILTIN;
#elif defined(CONFIG_IDF_TARGET_ESP32C6)
constexpr uint8_t STATUS_LED_PIN = 15;
#else
constexpr uint8_t STATUS_LED_PIN = 21;
#endif
constexpr bool STATUS_LED_ACTIVE_LOW = true;

// XIAO ESP32-C6 antenna RF switch:
//   true  -> External U.FL antenna (recommended when an external antenna is attached)
//   false -> Built-in onboard ceramic antenna
constexpr bool USE_EXTERNAL_ANTENNA = true;

// =============================================================================
// SG-50 Micro Servo Calibration
// =============================================================================
// Use the Serial Monitor (115200 baud) commands (`a <deg>`, `u`, `d`, `n`) to
// find the exact angles for your 3D-printed mount without stalling the servo.
//
// If UP and DOWN are reversed on your mount, simply swap SERVO_ANGLE_UP and
// SERVO_ANGLE_DOWN below.
//
constexpr int SERVO_ANGLE_NEUTRAL = 90;   // Resting horizontal position (no button pressed)
constexpr int SERVO_ANGLE_UP      = 60;   // Angle that presses the UP (^) button
constexpr int SERVO_ANGLE_DOWN    = 120;  // Angle that presses the DOWN (v) button

// Standard RC servo PWM timing (Tower Pro SG-50: 50 Hz, 500–2500 us)
constexpr uint32_t SERVO_PWM_FREQ_HZ  = 50;
constexpr uint8_t  SERVO_PWM_RES_BITS = 14;   // ESP32-S3 LEDC max resolution is 14-bit
constexpr uint8_t  SERVO_LEDC_CHANNEL = 0;    // Used only on Arduino-ESP32 core v2.x
constexpr uint32_t SERVO_MIN_PULSE_US = 500;  // Pulse width for 0 degrees
constexpr uint32_t SERVO_MAX_PULSE_US = 2500; // Pulse width for 180 degrees

// Button press timing
constexpr uint32_t SERVO_PRE_SETTLE_MS = 150; // Brief settle at neutral before pressing
constexpr uint32_t BUTTON_PRESS_MS     = 600; // How long to hold the remote button pressed
constexpr uint32_t SERVO_SETTLE_MS     = 400; // Wait after returning to neutral before detaching PWM

// =============================================================================
// Timezone & NTP Configuration (Eastern European Time)
// =============================================================================
// POSIX TZ rule for EET (UTC+2) / EEST (UTC+3) with automatic EU DST:
//   - Summer time (EEST) starts last Sunday of March at 03:00
//   - Winter time (EET)  starts last Sunday of October at 04:00
// Covers Romania, Bulgaria, Greece, Finland, Estonia, Latvia, Lithuania,
// Moldova, Ukraine, and Cyprus.
//
constexpr const char* TIMEZONE_POSIX = "EET-2EEST,M3.5.0/3,M10.5.0/4";

constexpr const char* NTP_SERVER_1 = "pool.ntp.org";
constexpr const char* NTP_SERVER_2 = "time.google.com";
constexpr const char* NTP_SERVER_3 = "time.cloudflare.com";

// =============================================================================
// Daily Shutter Schedule (24-hour local EET/EEST time)
// =============================================================================
enum class ShutterAction : uint8_t {
  UP,
  DOWN
};

struct ScheduleEntry {
  uint8_t       hour;      // 0–23 (local EET/EEST time)
  uint8_t       minute;    // 0–59
  ShutterAction action;    // ShutterAction::UP or ShutterAction::DOWN
  bool          enabled;   // Set false to temporarily disable an entry
};

// Edit these times to match when you want your rolling shutters to move.
// You can add more entries if needed.
constexpr ScheduleEntry SCHEDULE[] = {
  {  7, 30, ShutterAction::UP,   true },  // 07:30 — Press UP (open shutters)
  { 21, 30, ShutterAction::DOWN, true },  // 21:30 — Press DOWN (close shutters)
};

constexpr size_t SCHEDULE_COUNT = sizeof(SCHEDULE) / sizeof(SCHEDULE[0]);

// =============================================================================
// Network Maintenance Intervals
// =============================================================================
constexpr uint32_t WIFI_CONNECT_TIMEOUT_MS   = 20000; // Per boot/retry attempt
constexpr uint32_t WIFI_RECONNECT_INTERVAL_MS = 30000; // Retry interval if Wi-Fi drops
constexpr uint32_t NTP_SYNC_TIMEOUT_MS       = 15000; // Wait per NTP sync attempt on boot
constexpr uint32_t SCHEDULE_CHECK_INTERVAL_MS = 1000; // Check clock once per second
