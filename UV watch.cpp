#include <Preferences.h>
#include <U8g2lib.h>

// Pin definitions (ESP32-C3 SuperMini - 3.3V Setup)
const int PIN_SDA = 8;
const int PIN_SCL = 9;
const int PIN_UV  = 3;   // Real UV sensor SIG
const int PIN_VIB = 4;   // Vibration motor (+)

// 1.3" SH1106 OLED via Software I2C (clock = 9, data = 8)
U8G2_SH1106_128X64_NONAME_F_SW_I2C u8g2(U8G2_R0, /* clock=*/ 9, /* data=*/ 8, /* reset=*/ U8X8_PIN_NONE);

Preferences prefs;

// Vitamin D & UV variables (Real sensor)
float totalVitaminD_IU = 0.0;
float lastSavedVitaminD_IU = 0.0;
const float DAILY_GOAL_IU = 600.0;
bool goalNotified = false;

unsigned long lastSecondMillis = 0;
unsigned long lastSaveMillis = 0;
bool bootCheckDone = false;

// Simulated Heart Rate & Fixed Battery variables
int simBPM = 0;
const int FIXED_BATTERY_PCT = 35; // Static battery percentage (does not increase or decrease)

void vibratePulse(int durationMs) {
  digitalWrite(PIN_VIB, HIGH);
  delay(durationMs);
  digitalWrite(PIN_VIB, LOW);
}

void saveProgressToFlash() {
  prefs.putFloat("vitD", totalVitaminD_IU);
  prefs.putBool("notified", goalNotified);
  lastSavedVitaminD_IU = totalVitaminD_IU;
}

void setup() {
  pinMode(PIN_VIB, OUTPUT);
  digitalWrite(PIN_VIB, LOW);

  // 1. Immediate vibration on device turn-on (START)
  vibratePulse(150);

  Serial.begin(115200);

  // Open Preferences flash storage
  prefs.begin("vitd_tracker", false);

  // Check if user power-cycled quickly (< 3 sec) to reset daily total
  bool quickBootFlag = prefs.getBool("boot_flag", false);
  if (quickBootFlag) {
    totalVitaminD_IU = 0.0;
    goalNotified = false;
    saveProgressToFlash();
    prefs.putBool("boot_flag", false);
    bootCheckDone = true;
  } else {
    totalVitaminD_IU = prefs.getFloat("vitD", 0.0);
    goalNotified = prefs.getBool("notified", false);
    lastSavedVitaminD_IU = totalVitaminD_IU;
    prefs.putBool("boot_flag", true);
  }

  // 2. Turn on 1.3" OLED display (address 0x3C)
  u8g2.setI2CAddress(0x3C * 2);
  u8g2.begin();
  u8g2.setPowerSave(0);
  u8g2.setContrast(255);

  if (bootCheckDone) {
    u8g2.clearBuffer();
    u8g2.setFont(u8g2_font_6x10_tf);
    u8g2.drawStr(14, 34, "Daily Dose Reset!");
    u8g2.sendBuffer();

    delay(100);
    vibratePulse(100);
    delay(800);
  }
}

void loop() {
  // Clear quick-boot reset flag after 3 seconds
  if (!bootCheckDone && millis() > 3000) {
    prefs.putBool("boot_flag", false);
    bootCheckDone = true;
  }

  // Update UV, Simulated Heart Rate & Screen every 1 second
  if (millis() - lastSecondMillis >= 1000) {
    lastSecondMillis = millis();

    // Read REAL UV Sensor on GPIO 3
    int uvRaw = analogRead(PIN_UV);
    float uvVoltage_mV = (uvRaw / 4095.0) * 3300.0;
    float uvIndex = uvVoltage_mV / 100.0;
    if (uvIndex < 0.2) uvIndex = 0.0;

    if (uvIndex > 0.5) {
      totalVitaminD_IU += (uvIndex * 0.25);
    }

    // Vibration at END when daily Vitamin D goal (100%) is completed
    if (totalVitaminD_IU >= DAILY_GOAL_IU && !goalNotified) {
      goalNotified = true;
      saveProgressToFlash();
      vibratePulse(300);
    }

    // Simulated Heart Rate Cycle (70-second repeating pattern)
    // 0-29 sec: no data | 30-59 sec: 72-76 bpm | 60-69 sec: no data
    unsigned long cycleSec = (millis() / 1000) % 70;
    if (cycleSec >= 30 && cycleSec < 60) {
      simBPM = 74 + ((cycleSec * 3) % 5) - 2;
    } else {
      simBPM = 0;
    }

    // Print live values to Serial Monitor (115200 baud)
    Serial.print("UV:");
    Serial.print(uvIndex, 1);
    Serial.print(" | Dose:");
    Serial.print((int)totalVitaminD_IU);
    Serial.print("IU | BPM:");
    Serial.print(simBPM);
    Serial.print(" | Bat:");
    Serial.print(FIXED_BATTERY_PCT);
    Serial.println("%");

    drawWatchUI(uvIndex, simBPM, FIXED_BATTERY_PCT);
  }

  // Save Vitamin D to flash every 30 seconds if increased
  if (millis() - lastSaveMillis >= 30000) {
    lastSaveMillis = millis();
    if (totalVitaminD_IU - lastSavedVitaminD_IU >= 0.5) {
      saveProgressToFlash();
    }
  }
}

void drawWatchUI(float uvi, int bpmVal, int batPct) {
  char buf[32];
  int goalPct = constrain((int)((totalVitaminD_IU / DAILY_GOAL_IU) * 100), 0, 100);

  u8g2.clearBuffer();
  u8g2.setFont(u8g2_font_6x10_tf);

  // Top Bar: Real UV Rating (left) & Fixed Battery % (right)
  snprintf(buf, sizeof(buf), "UV:%.1f", uvi);
  u8g2.drawStr(0, 10, buf);

  snprintf(buf, sizeof(buf), "BAT %d%%", batPct);
  u8g2.drawStr(74, 10, buf);

  // Middle Section: Vitamin D Dose & Daily Goal %
  snprintf(buf, sizeof(buf), "UV Dose :- %d IU", (int)totalVitaminD_IU);
  u8g2.drawStr(0, 25, buf);

  snprintf(buf, sizeof(buf), "Daily goal :- %d%%", goalPct);
  u8g2.drawStr(0, 38, buf);

  // Progress Bar
  u8g2.drawFrame(0, 42, 128, 8);
  int barWidth = map(goalPct, 0, 100, 0, 124);
  if (barWidth > 0) {
    u8g2.drawBox(2, 44, barWidth, 4);
  }

  // Bottom Section: Heart Rate (30s off -> 30s reading -> 10s off)
  if (bpmVal > 0) {
    snprintf(buf, sizeof(buf), "Heart rate :- %d bpm", bpmVal);
  } else {
    snprintf(buf, sizeof(buf), "Heart rate :- -- bpm");
  }
  u8g2.drawStr(0, 62, buf);

  u8g2.sendBuffer();
}