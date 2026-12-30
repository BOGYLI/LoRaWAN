#include <Arduino.h>
#include <esp_sleep.h>
#include <driver/gpio.h>  // gpio_hold_en / gpio_deep_sleep_hold_en (deep-sleep pin hold)
#include "config.h"
#include "storage.h"
#include "sensors.h"
#include "display.h"
#include "lora.h"
#include "serial.h"
#include "app.h"

// Boot counter retained across deep sleep (RTC slow memory).
RTC_DATA_ATTR int bootCounter = 0;

static Settings settings;
static uint32_t lastSendMs   = 0;
static bool     firstSendDone = false;

// Whether the OLED draws anything this boot: always in dev mode, or in battery
// mode when the user picked the "uplink" OLED behaviour. In OLED_OFF battery mode
// the panel is brought up blank and left dark.
static bool oledUsed() {
  return settings.devMode || settings.oledMode == OLED_UPLINK;
}

// Measure sensors, build the 6-byte uplink, send it, update the display.
void appSendCycle() {
  int16_t  tempT = 0;
  uint16_t humT  = 0;
  bool dhtOk = sensorsReadDHT(tempT, humT);
  uint16_t batMv = sensorsReadBatteryMv();
  int batPct = sensorsBatteryPercent(batMv);

  Serial.printf("[app] T=%.1fC H=%.1f%% Bat=%umV(%d%%) DHT=%s\n",
                tempT / 10.0, humT / 10.0, (unsigned)batMv, batPct,
                dhtOk ? "ok" : "FAIL");

  if (!dhtOk) {
    Serial.println("[app] DHT read failed - skipping uplink");
    if (oledUsed()) displayShow("LoRaWAN sensor", "DHT22 ERROR", "check sensor", "");
    return;
  }

  // loraIsJoined() is the authoritative node state: serial commands (net/oaa/clear)
  // can join or clear the session without this module seeing it.
  if (!loraIsJoined()) {
    Serial.println("[app] not joined - attempting OTAA join");
    if (!loraJoin()) {
      Serial.println("[app] not joined - enter keys via 'oaa' (type 'help')");
      if (oledUsed()) displayShow("LoRaWAN sensor", "NOT JOINED", "enter keys:", "serial 'oaa'");
      return;
    }
  }

  // 6-byte big-endian payload (fPort 1):
  //   [0..1] int16  temperature * 10
  //   [2..3] uint16 humidity * 10
  //   [4..5] uint16 battery mV
  uint8_t payload[PAYLOAD_LEN];
  payload[0] = (uint8_t)((tempT >> 8) & 0xFF);
  payload[1] = (uint8_t)(tempT & 0xFF);
  payload[2] = (uint8_t)((humT >> 8) & 0xFF);
  payload[3] = (uint8_t)(humT & 0xFF);
  payload[4] = (uint8_t)((batMv >> 8) & 0xFF);
  payload[5] = (uint8_t)(batMv & 0xFF);

  int16_t st = loraSend(payload, PAYLOAD_LEN);
  if (st == 0) {
    Serial.println("[app] uplink sent (no downlink)");
  } else if (st > 0) {
    // RadioLib's sendReceive returns the RX window number, not a byte count:
    // 1 = RX1, 2 = RX2. Report which window the downlink arrived on.
    Serial.printf("[app] uplink sent, downlink received (%s)\n",
                  st == 1 ? "RX1" : (st == 2 ? "RX2" : "Rx window"));
  } else {
    Serial.printf("[app] send failed: %d\n", (int)st);
  }

  if (oledUsed()) {
    char l2[24], l3[24];
    snprintf(l2, sizeof(l2), "T %.1fC H %.1f%%", tempT / 10.0, humT / 10.0);
    snprintf(l3, sizeof(l3), "Bat %umV %d%%", (unsigned)batMv, batPct);
    displayShow("LoRaWAN sensor", l2, l3,
                st == 0 ? "uplink sent" : (st > 0 ? "sent + dl" : "send error"));
  }
}

// Power down peripherals and enter deep sleep for the configured interval.
void appGoToSleep() {
  Serial.printf("[app] deep sleep for %u s\n", (unsigned)settings.intervalS);
  displayOff();                        // blank the panel + SSD1306 power-save
  digitalWrite(BATTERY_CTRL_PIN, LOW); // battery divider off
  loraPowerDown();                     // radio.sleep()

  // External amplifier off before sleep.
  digitalWrite(LORA_AMP_POWER, LOW);
  digitalWrite(LORA_AMP_ENABLE, LOW);

  // Cut the Vext rail (OLED + DHT) and HOLD the pins through deep sleep. On
  // ESP32-S3 a digital GPIO reverts to its default (floating) state during deep
  // sleep, and the Vext circuit then powers back up - which is why the OLED used
  // to stay lit while "asleep". gpio_hold_en latches the pad and
  // gpio_deep_sleep_hold_en keeps that latch alive across deep sleep, so Vext
  // stays HIGH (off) and the amplifier stays off until the next boot. The timer
  // wake resets the chip, which clears the holds; setup() also releases them.
  vextOff();
  gpio_hold_en((gpio_num_t)VEXT_PIN);
  gpio_hold_en((gpio_num_t)LORA_AMP_POWER);
  gpio_hold_en((gpio_num_t)LORA_AMP_ENABLE);
  gpio_deep_sleep_hold_en();

  Serial.flush();
  delay(100);
  esp_sleep_enable_timer_wakeup((uint64_t)settings.intervalS * 1000000ULL);
  esp_deep_sleep_start();
  // execution never resumes here
}

void setup() {
  serialInit();
  storageInit();
  settings = settingsLoad();

  // Guard against uninitialized RTC data on a cold boot.
  if (bootCounter < 0 || bootCounter > 100000) bootCounter = 0;
  bootCounter++;

  // A fresh boot (power-on / USB / reset) forces dev mode so the device is
  // always configurable over serial. Deep-sleep timer wakes keep the
  // persisted devMode (battery cycle).
  esp_sleep_wakeup_cause_t cause = esp_sleep_get_wakeup_cause();
  if (cause != ESP_SLEEP_WAKEUP_TIMER) {
    settings.devMode = true; // runtime override (not persisted)
  }

  // Release the deep-sleep pin holds set by appGoToSleep() so Vext can come back
  // on and the amplifier control lines can be driven again. (The timer wake also
  // resets the chip, which clears the holds; these calls are defensive.)
  gpio_deep_sleep_hold_dis();
  gpio_hold_dis((gpio_num_t)VEXT_PIN);
  gpio_hold_dis((gpio_num_t)LORA_AMP_POWER);
  gpio_hold_dis((gpio_num_t)LORA_AMP_ENABLE);

  vextOn();
  sensorsInit();

  bool radioReady = loraInit();
  if (!radioReady) {
    Serial.println("[main] radio init failed");
    settings.devMode = true; // stay awake for diagnosis
  }

  bool joined = radioReady && loraJoin();
  if (!joined) {
    Serial.println("[main] not joined - configure via serial ('help')");
    settings.devMode = true; // stay awake to allow configuration
  }

  // Bring the panel up blank so it is guaranteed dark, then draw only when the
  // mode allows it. Dev mode shows the boot animation + status; OLED_UPLINK stays
  // dark until an uplink (drawn in appSendCycle); OLED_OFF stays dark all cycle.
  displayInit();
  if (settings.devMode) {
    displayBootAnimation();
    char l1[24], l2[24];
    snprintf(l1, sizeof(l1), "Net: %s", networkName(loraActiveNetwork()));
    snprintf(l2, sizeof(l2), "Joined: %s", joined ? "yes" : "no");
    displayShow("LoRaWAN sensor", l1, l2, "dev mode");
  }

  Serial.printf("[main] boot #%d net=%s joined=%s devMode=%s oled=%s\n",
                bootCounter, networkName(loraActiveNetwork()),
                joined ? "yes" : "no", settings.devMode ? "on" : "off",
                settings.oledMode == OLED_UPLINK ? "uplink" : "off");

  lastSendMs    = millis();
  firstSendDone = false;
}

void loop() {
  serialPoll();

  if (settings.devMode) {
    // Stay awake: first uplink after the boot window, then every interval.
    uint32_t delayS  = firstSendDone ? settings.intervalS : settings.windowS;
    uint32_t delayMs = delayS * 1000;
    uint32_t now = millis();
    if (now - lastSendMs >= delayMs) {
      lastSendMs     = now;
      firstSendDone  = true;
      appSendCycle();
    }
    delay(10);
  } else {
    // Battery cycle: measure, send once, then deep sleep.
    appSendCycle();
    appGoToSleep(); // never returns
  }
}