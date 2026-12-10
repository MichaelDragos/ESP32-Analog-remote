// =============================================================================
// ESP32-S3 Analog Remote Shutter Trigger (Seeed Studio XIAO ESP32-S3 + SG-50)
// =============================================================================
// Automatically presses the UP / DOWN buttons on a rolling-shutter remote at
// predefined Eastern European Time (EET/EEST) hours using a Tower Pro SG-50
// micro servo mounted with a double-sided horn.
//
// Features:
//   - Zero external library dependencies (uses built-in ESP32 Wi-Fi, SNTP, LEDC)
//   - Compatible with both Arduino-ESP32 core v2.x and v3.x
//   - Automatic EET/EEST Daylight Saving Time via POSIX TZ + NTP re-sync on boot
//   - Detaches servo PWM when idle to prevent buzzing, jitter, and gear wear
//   - Serial Monitor calibration CLI (115200 baud) for tuning servo angles
// =============================================================================

#include <Arduino.h>
#include <WiFi.h>
#include <time.h>

#if __has_include(<esp_arduino_version.h>)
  #include <esp_arduino_version.h>
#endif

#include "config.h"

#if __has_include("secrets.h")
  #include "secrets.h"
#else
  #error "Missing secrets.h! Copy shutter_remote/secrets.example.h to shutter_remote/secrets.h and enter your Wi-Fi credentials."
#endif

// Tracks the calendar day (year * 1000 + day-of-year) each schedule entry last fired,
// guaranteeing every entry triggers at most once per day.
static int32_t lastTriggeredDay[SCHEDULE_COUNT];

static uint32_t lastScheduleCheckMs  = 0;
static uint32_t lastWifiReconnectMs  = 0;
static bool     timeIsSynced         = false;
static String   serialBuffer;

// =============================================================================
// Status LED Helpers
// =============================================================================
static void setStatusLed(bool on) {
  digitalWrite(STATUS_LED_PIN, (on ^ STATUS_LED_ACTIVE_LOW) ? HIGH : LOW);
}

static void blinkStatusLed(uint8_t count, uint16_t onMs = 100, uint16_t offMs = 100) {
  for (uint8_t i = 0; i < count; ++i) {
    setStatusLed(true);
    delay(onMs);
    setStatusLed(false);
    if (i + 1 < count) {
      delay(offMs);
    }
  }
}

// =============================================================================
// SG-50 Servo Control (Hardware LEDC PWM — no external libraries required)
// =============================================================================
static uint32_t angleToDuty(int angleDeg) {
  angleDeg = constrain(angleDeg, 0, 180);
  const uint32_t pulseUs = SERVO_MIN_PULSE_US +
    ((uint32_t)angleDeg * (SERVO_MAX_PULSE_US - SERVO_MIN_PULSE_US)) / 180UL;

  const uint32_t periodUs = 1000000UL / SERVO_PWM_FREQ_HZ;  // 20,000 us at 50 Hz
  const uint32_t maxDuty  = (1UL << SERVO_PWM_RES_BITS);    // 16,384 at 14-bit
  return (pulseUs * maxDuty) / periodUs;
}

static void servoAttachAndWrite(int angleDeg) {
  const uint32_t duty = angleToDuty(angleDeg);

#if defined(ESP_ARDUINO_VERSION_MAJOR) && (ESP_ARDUINO_VERSION_MAJOR >= 3)
  ledcAttach(SERVO_PIN, SERVO_PWM_FREQ_HZ, SERVO_PWM_RES_BITS);
  ledcWrite(SERVO_PIN, duty);
#else
  ledcSetup(SERVO_LEDC_CHANNEL, SERVO_PWM_FREQ_HZ, SERVO_PWM_RES_BITS);
  ledcAttachPin(SERVO_PIN, SERVO_LEDC_CHANNEL);
  ledcWrite(SERVO_LEDC_CHANNEL, duty);
#endif
}

static void servoWriteAngle(int angleDeg) {
  const uint32_t duty = angleToDuty(angleDeg);

#if defined(ESP_ARDUINO_VERSION_MAJOR) && (ESP_ARDUINO_VERSION_MAJOR >= 3)
  ledcWrite(SERVO_PIN, duty);
#else
  ledcWrite(SERVO_LEDC_CHANNEL, duty);
#endif
}

static void servoDetach() {
#if defined(ESP_ARDUINO_VERSION_MAJOR) && (ESP_ARDUINO_VERSION_MAJOR >= 3)
  ledcDetach(SERVO_PIN);
#else
  ledcDetachPin(SERVO_PIN);
#endif
  // Hold the signal pin LOW when idle so electrical noise cannot twitch the servo
  pinMode(SERVO_PIN, OUTPUT);
  digitalWrite(SERVO_PIN, LOW);
}

static void moveServoToNeutral() {
  servoAttachAndWrite(SERVO_ANGLE_NEUTRAL);
  delay(SERVO_SETTLE_MS);
  servoDetach();
}

static const char* actionName(ShutterAction action) {
  return (action == ShutterAction::UP) ? "UP" : "DOWN";
}

static void pressButton(ShutterAction action) {
  const int targetAngle = (action == ShutterAction::UP)
                            ? SERVO_ANGLE_UP
                            : SERVO_ANGLE_DOWN;

  Serial.printf("[SERVO] Pressing %s (neutral=%d -> target=%d deg, hold=%lu ms)\n",
                actionName(action),
                SERVO_ANGLE_NEUTRAL,
                targetAngle,
                (unsigned long)BUTTON_PRESS_MS);

  setStatusLed(true);

  servoAttachAndWrite(SERVO_ANGLE_NEUTRAL);
  delay(SERVO_PRE_SETTLE_MS);

  servoWriteAngle(targetAngle);
  delay(BUTTON_PRESS_MS);

  servoWriteAngle(SERVO_ANGLE_NEUTRAL);
  delay(SERVO_SETTLE_MS);

  servoDetach();
  setStatusLed(false);

  Serial.printf("[SERVO] %s press complete (PWM detached)\n", actionName(action));
}

// =============================================================================
// Wi-Fi & NTP Time Synchronization (Eastern European Time)
// =============================================================================
static bool connectWiFi(uint32_t timeoutMs) {
  if (WiFi.status() == WL_CONNECTED) {
    return true;
  }

  Serial.printf("[WIFI] Connecting to \"%s\"", WIFI_SSID);
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.persistent(false);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

  const uint32_t startMs = millis();
  bool ledState = false;

  while (WiFi.status() != WL_CONNECTED && (millis() - startMs) < timeoutMs) {
    ledState = !ledState;
    setStatusLed(ledState);
    delay(250);
    Serial.print('.');
  }

  setStatusLed(false);
  Serial.println();

  if (WiFi.status() == WL_CONNECTED) {
    Serial.printf("[WIFI] Connected! IP: %s, RSSI: %d dBm\n",
                  WiFi.localIP().toString().c_str(),
                  WiFi.RSSI());
    return true;
  }

  Serial.println("[WIFI] Connection timed out — will keep retrying.");
  return false;
}

static bool isTimeValid(const struct tm& timeinfo) {
  // tm_year is years since 1900; >= 124 means year >= 2024
  return (timeinfo.tm_year + 1900) >= 2024;
}

static void printLocalTime(const struct tm& timeinfo) {
  char buf[48];
  strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S %Z", &timeinfo);
  Serial.printf("[TIME] %s\n", buf);
}

static bool syncNtpTime(uint32_t timeoutMs) {
  Serial.printf("[NTP] Syncing time (TZ=%s)...\n", TIMEZONE_POSIX);
  configTzTime(TIMEZONE_POSIX, NTP_SERVER_1, NTP_SERVER_2, NTP_SERVER_3);

  struct tm timeinfo;
  const uint32_t startMs = millis();

  while ((millis() - startMs) < timeoutMs) {
    if (getLocalTime(&timeinfo, 500) && isTimeValid(timeinfo)) {
      timeIsSynced = true;
      Serial.print("[NTP] Synced successfully -> ");
      printLocalTime(timeinfo);
      blinkStatusLed(3, 80, 80);
      return true;
    }
    setStatusLed(true);
    delay(150);
    setStatusLed(false);
    delay(150);
  }

  Serial.println("[NTP] Sync timed out — will retry automatically once online.");
  return false;
}

// =============================================================================
// Daily Schedule Processing
// =============================================================================
static void printSchedule() {
  Serial.println("[SCHED] Configured daily schedule (EET/EEST):");
  for (size_t i = 0; i < SCHEDULE_COUNT; ++i) {
    Serial.printf("  #%u  %02u:%02u -> %-4s (%s)\n",
                  (unsigned)(i + 1),
                  SCHEDULE[i].hour,
                  SCHEDULE[i].minute,
                  actionName(SCHEDULE[i].action),
                  SCHEDULE[i].enabled ? "enabled" : "disabled");
  }
}

static void checkSchedule() {
  struct tm now;
  if (!getLocalTime(&now, 50) || !isTimeValid(now)) {
    return;
  }

  if (!timeIsSynced) {
    timeIsSynced = true;
    Serial.print("[NTP] Background time sync completed -> ");
    printLocalTime(now);
  }

  const int32_t todayKey = (int32_t)(now.tm_year + 1900) * 1000 + now.tm_yday;

  for (size_t i = 0; i < SCHEDULE_COUNT; ++i) {
    const ScheduleEntry& entry = SCHEDULE[i];
    if (!entry.enabled) {
      continue;
    }

    if (now.tm_hour == entry.hour &&
        now.tm_min  == entry.minute &&
        lastTriggeredDay[i] != todayKey) {
      lastTriggeredDay[i] = todayKey;
      Serial.printf("[SCHED] Triggering #%u (%02u:%02u -> %s)\n",
                    (unsigned)(i + 1),
                    entry.hour,
                    entry.minute,
                    actionName(entry.action));
      pressButton(entry.action);
    }
  }
}

// =============================================================================
// Serial Calibration CLI (115200 baud over USB-C)
// =============================================================================
static void printHelp() {
  Serial.println("\n--- Serial Commands (115200 baud) ---");
  Serial.println("  u         : Test UP button press");
  Serial.println("  d         : Test DOWN button press");
  Serial.println("  n         : Move servo to NEUTRAL angle and detach");
  Serial.println("  a <0-180> : Move servo to angle (e.g. 'a 65') for 1.5s then detach");
  Serial.println("  t         : Show current EET/EEST time and schedule");
  Serial.println("  h         : Show this help");
  Serial.println("-------------------------------------\n");
}

static void handleSerialCommand(String cmd) {
  cmd.trim();
  if (cmd.isEmpty()) {
    return;
  }

  const char c = tolower(cmd.charAt(0));
  if (c == 'u') {
    pressButton(ShutterAction::UP);
  } else if (c == 'd') {
    pressButton(ShutterAction::DOWN);
  } else if (c == 'n') {
    Serial.printf("[SERVO] Moving to neutral (%d deg)\n", SERVO_ANGLE_NEUTRAL);
    moveServoToNeutral();
  } else if (c == 'a') {
    String arg = cmd.substring(1);
    arg.trim();
    if (arg.isEmpty() || !isdigit((unsigned char)arg.charAt(0))) {
      Serial.println("[CAL] Usage: a <0-180> (e.g. 'a 90')");
      return;
    }
    const int angle = arg.toInt();
    if (angle < 0 || angle > 180) {
      Serial.println("[CAL] Angle must be between 0 and 180.");
      return;
    }
    Serial.printf("[CAL] Moving servo to %d deg (holding 1500 ms, then detaching)...\n", angle);
    servoAttachAndWrite(angle);
    delay(1500);
    servoDetach();
    Serial.println("[CAL] Detached. Send 'n' to return to neutral.");
  } else if (c == 't') {
    struct tm now;
    if (getLocalTime(&now, 100) && isTimeValid(now)) {
      printLocalTime(now);
    } else {
      Serial.println("[TIME] Not synced yet.");
    }
    printSchedule();
  } else if (c == 'h' || c == '?') {
    printHelp();
  } else {
    Serial.printf("[CLI] Unknown command: \"%s\" (send 'h' for help)\n", cmd.c_str());
  }
}

static void pollSerial() {
  while (Serial.available() > 0) {
    const char ch = (char)Serial.read();
    if (ch == '\n' || ch == '\r') {
      if (!serialBuffer.isEmpty()) {
        handleSerialCommand(serialBuffer);
        serialBuffer = "";
      }
    } else if (serialBuffer.length() < 32) {
      serialBuffer += ch;
    }
  }
}

// =============================================================================
// XIAO ESP32-C6 RF Antenna Switch Helper
// =============================================================================
static void configureAntennaSwitch() {
#if defined(ARDUINO_XIAO_ESP32C6) || defined(CONFIG_IDF_TARGET_ESP32C6)
  #ifdef WIFI_ENABLE
    constexpr uint8_t RF_SWITCH_ENABLE_PIN = WIFI_ENABLE;
  #else
    constexpr uint8_t RF_SWITCH_ENABLE_PIN = 3;   // GPIO3 enables RF switch on XIAO ESP32-C6
  #endif
  #ifdef WIFI_ANT_CONFIG
    constexpr uint8_t RF_ANT_SELECT_PIN = WIFI_ANT_CONFIG;
  #else
    constexpr uint8_t RF_ANT_SELECT_PIN = 14;     // GPIO14 selects antenna (HIGH=external, LOW=internal)
  #endif

  pinMode(RF_SWITCH_ENABLE_PIN, OUTPUT);
  digitalWrite(RF_SWITCH_ENABLE_PIN, LOW);        // Activate RF switch power
  delay(100);
  pinMode(RF_ANT_SELECT_PIN, OUTPUT);
  digitalWrite(RF_ANT_SELECT_PIN, USE_EXTERNAL_ANTENNA ? HIGH : LOW);

  Serial.printf("[RF] XIAO ESP32-C6 antenna set to: %s\n",
                USE_EXTERNAL_ANTENNA ? "EXTERNAL (U.FL)" : "INTERNAL (ceramic)");
#endif
}

// =============================================================================
// Arduino Entry Points (Auto-run on every power-up / reboot)
// =============================================================================
void setup() {
  pinMode(STATUS_LED_PIN, OUTPUT);
  setStatusLed(false);

  for (size_t i = 0; i < SCHEDULE_COUNT; ++i) {
    lastTriggeredDay[i] = -1;
  }

  Serial.begin(115200);
  // Brief non-blocking wait so USB CDC Serial Monitor catches boot logs when plugged into a PC,
  // without stalling standalone operation when powered from a wall USB charger.
  const uint32_t serialStart = millis();
  while (!Serial && (millis() - serialStart) < 2000) {
    delay(10);
  }

  Serial.println("\n=== XIAO ESP32 Rolling Shutter Remote Trigger ===");

  // Select external/internal antenna on XIAO ESP32-C6 before starting Wi-Fi
  configureAntennaSwitch();

  // Center servo immediately on boot and detach PWM
  moveServoToNeutral();
  Serial.printf("[SERVO] Ready on GPIO%u (neutral=%d, UP=%d, DOWN=%d)\n",
                SERVO_PIN, SERVO_ANGLE_NEUTRAL, SERVO_ANGLE_UP, SERVO_ANGLE_DOWN);

  // Connect to Wi-Fi and sync Eastern European Time (EET/EEST) via NTP
  if (connectWiFi(WIFI_CONNECT_TIMEOUT_MS)) {
    syncNtpTime(NTP_SYNC_TIMEOUT_MS);
  }

  printSchedule();
  printHelp();
}

void loop() {
  pollSerial();

  const uint32_t nowMs = millis();

  // Keep Wi-Fi alive across router reboots or power outages
  if (WiFi.status() != WL_CONNECTED) {
    if (nowMs - lastWifiReconnectMs >= WIFI_RECONNECT_INTERVAL_MS) {
      lastWifiReconnectMs = nowMs;
      Serial.println("[WIFI] Disconnected — attempting reconnect...");
      if (connectWiFi(WIFI_CONNECT_TIMEOUT_MS) && !timeIsSynced) {
        syncNtpTime(NTP_SYNC_TIMEOUT_MS);
      }
    }
  } else if (!timeIsSynced && (nowMs - lastWifiReconnectMs >= WIFI_RECONNECT_INTERVAL_MS)) {
    lastWifiReconnectMs = nowMs;
    syncNtpTime(NTP_SYNC_TIMEOUT_MS);
  }

  // Evaluate daily schedule once per second
  if (nowMs - lastScheduleCheckMs >= SCHEDULE_CHECK_INTERVAL_MS) {
    lastScheduleCheckMs = nowMs;
    checkSchedule();
  }

  delay(20);
}
