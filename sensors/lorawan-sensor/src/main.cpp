#include <Arduino.h>
#include <esp_sleep.h>
#include <driver/gpio.h>  // gpio_hold_en / gpio_deep_sleep_hold_en (deep-sleep pin hold)
#include "config.h"
#include "storage.h"
#include "sensors.h"
#include "display.h"
#include "lora.h"
#include "serial.h"
#include "portal.h"
#include "app.h"

// Boot counter retained across deep sleep (RTC slow memory). Counts setup()
// calls within one power-on session, i.e. "boots since last power-on".
RTC_DATA_ATTR int bootCounter = 0;
// Uplinks sent within the current power-on session (RTC, survives deep sleep).
RTC_DATA_ATTR uint32_t bootUplinks = 0;

static Settings   settings;
static ProfileCfg profile;               // active profile's feature configuration
static uint32_t   lastSendMs     = 0;
static bool       firstSendDone  = false;
static bool       coldBoot       = false; // true on power-on / USB / reset (not a timer wake)
static bool       pendingSleep   = false; // serial/portal asked to deep sleep (deferred by the grace period)
static uint32_t   pendingSleepMs = 0;

// Lifetime statistics, refreshed from NVS at boot and updated on each uplink.
static uint32_t totalUplinks = 0;
static bool     sentOnce     = false;
static int16_t  lastResult   = 0;
static int16_t  lastTempT    = 0;
static uint16_t lastHumT     = 0;
static uint16_t lastBatMv    = 0;
static int      lastBatPct   = 0;

// Whether the active profile uses the OLED at all (OLED_ALWAYS or OLED_UPLINK).
// OLED_OFF keeps the panel dark. The uplink-only vs always-on timing is handled
// separately in setup(), appSendCycle() and appRefreshDisplay().
static bool oledUsed() {
  return profile.oledMode != OLED_OFF;
}

// Refresh the runtime settings from NVS (called after serial/portal changes so
// interval/window/mode/profile features apply to the running session, not just
// the next boot).
void appReloadSettings() {
  settings = settingsLoad();
  if (settings.mode > MODE_PRODUCTION) settings.mode = DEFAULT_MODE;
  profile  = profileLoad(settings.mode);
  loraSetFrameLog(profile.monitor);
  appRefreshDisplay();
  // Bring the portal up if the active profile wants it and it isn't running yet
  // (e.g. switched from production to dev over serial). It is never torn down here;
  // appGoToSleep() stops it before deep sleep.
  if (profile.portal && !portalActive()) portalInit();
}

// Redraw the OLED status screen so portal/serial changes are visible immediately.
// Only the always-on profile refreshes here; uplink-only stays dark until the
// next uplink and off stays dark.
void appRefreshDisplay() {
  if (profile.oledMode != OLED_ALWAYS) return;
  displayShowStatus(appGetStats());
}

// Request a deferred deep sleep (serial 'mode production' or the portal). The
// sleep waits out the grace period so the user can switch back to cancel, and
// any pending HTTP response reaches the browser before the AP is cut.
void appRequestSleep() {
  pendingSleep   = true;
  pendingSleepMs = millis();
}

// Cancel a pending deferred deep sleep (switching back to a non-sleep profile).
void appCancelSleep() {
  pendingSleep   = false;
  pendingSleepMs = 0;
}

AppStats appGetStats() {
  AppStats st;
  st.bootCount   = (uint32_t)bootCounter;
  st.bootUplinks = bootUplinks;
  st.totalUplinks = totalUplinks;
  st.sentOnce    = sentOnce;
  st.lastResult  = lastResult;
  st.lastTempT   = lastTempT;
  st.lastHumT    = lastHumT;
  st.lastBatMv   = lastBatMv;
  st.lastBatPct  = lastBatPct;
  st.uptimeMs    = millis();
  st.freeHeap    = ESP.getFreeHeap();
  st.mode        = settings.mode;
  st.joined      = loraIsJoined();
  st.network     = loraActiveNetwork();
  return st;
}

// Measure sensors, build the 6-byte uplink, send it, update the display.
void appSendCycle() {
  int16_t  tempT = 0;
  uint16_t humT  = 0;
  bool dhtOk = sensorsReadDHT(tempT, humT);
  uint16_t batMv = sensorsReadBatteryMv();
  int batPct = sensorsBatteryPercent(batMv);

  lastTempT  = tempT;
  lastHumT   = humT;
  lastBatMv  = batMv;
  lastBatPct = batPct;

  Serial.printf("[app] T=%.1fC H=%.1f%% Bat=%umV(%d%%) DHT=%s\n",
                tempT / 10.0, humT / 10.0, (unsigned)batMv, batPct,
                dhtOk ? "ok" : "FAIL");

  if (!dhtOk) {
    Serial.println("[app] DHT read failed - skipping uplink");
    if (oledUsed()) displayShow("DHT22 ERROR", "check sensor", "", "");
    return;
  }

  // loraIsJoined() is the authoritative node state: serial commands (net/oaa/clear)
  // and the portal can join or clear the session without this module seeing it.
  if (!loraIsJoined()) {
    Serial.println("[app] not joined - attempting OTAA join");
    if (!loraJoin()) {
      Serial.println("[app] not joined - enter keys via serial 'oaa' or the web portal");
      if (oledUsed()) displayShow("NOT JOINED", "enter keys:", "serial 'oaa'", "or portal");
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
  sentOnce   = true;
  lastResult = st;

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

  // Count every transmitted uplink (st >= 0: sent, with or without a downlink).
  if (st >= 0) {
    bootUplinks++;
    totalUplinks++;
    uplinkTotalSave(totalUplinks);
  }

  if (oledUsed()) {
    if (st >= 0) {
      displaySendAnimation(bootUplinks);  // smooth "transmitting" feedback
      displayShowStatus(appGetStats());   // settle on the rich status screen
    } else {
      displayShow("SEND ERROR", "", "", "");
    }
  }
}

// Power down peripherals and enter deep sleep for the configured interval.
void appGoToSleep() {
  Serial.printf("[app] deep sleep for %u s\n", (unsigned)settings.intervalS);
  portalStop();                         // WiFi off to save power
  displayOff();                         // blank the panel + SSD1306 power-save
  digitalWrite(BATTERY_CTRL_PIN, LOW);  // battery divider off
  loraPowerDown();                      // radio.sleep()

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
  if (settings.mode > MODE_PRODUCTION) settings.mode = DEFAULT_MODE;
  profile  = profileLoad(settings.mode);
  loraSetFrameLog(profile.monitor);

  // Guard against uninitialized RTC data on a cold boot.
  if (bootCounter < 0 || bootCounter > 100000) bootCounter = 0;
  bootCounter++;

  // A timer wake means we are continuing a deep-sleep (production) cycle; any
  // other cause is a fresh power-on / USB / reset, which gets a config window.
  esp_sleep_wakeup_cause_t cause = esp_sleep_get_wakeup_cause();
  coldBoot = (cause != ESP_SLEEP_WAKEUP_TIMER);

  // Load the lifetime uplink counter from NVS.
  totalUplinks = uplinkTotalLoad();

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
  }

  bool joined = radioReady && loraJoin();
  if (!joined) {
    Serial.println("[main] not joined - configure via serial ('help') or the web portal");
  }

  // Bring up the captive portal when the active profile enables it. The WiFi AP
  // is password-protected (serial 'wifipass'); captive-portal detection still
  // works once a client has joined.
  if (profile.portal) {
    portalInit();
  }

  // Bring the panel up blank so it is guaranteed dark, then draw only when the
  // profile's OLED setting allows it. always-on shows the boot animation +
  // status; uplink-only and off stay dark until an uplink (or never).
  displayInit();
  if (profile.oledMode == OLED_ALWAYS) {
    displayBootAnimation();
    displayShowStatus(appGetStats());
  }

  Serial.printf("[main] boot #%d net=%s joined=%s mode=%s uplinks=%lu/%lu\n",
                bootCounter, networkName(loraActiveNetwork()),
                joined ? "yes" : "no", modeName(settings.mode),
                (unsigned long)bootUplinks, (unsigned long)totalUplinks);

  lastSendMs    = millis();
  firstSendDone = false;
}

void loop() {
  serialPoll();
  if (portalActive()) portalPoll();

  // A deferred sleep (switching to a sleep profile) waits out the grace period so
  // the user can switch back to cancel and the HTTP response reaches the browser.
  if (pendingSleep) {
    if ((uint32_t)(millis() - pendingSleepMs) >= SLEEP_GRACE_MS) {
      pendingSleep = false;
      appGoToSleep(); // never returns
    }
    return;
  }

  if (profile.sleepCycle) {
    // Deep-sleep cycle. On a cold boot (USB/reset) stay awake for the config
    // window so the device is always recoverable; on a timer wake, go straight
    // to the uplink + sleep to conserve power.
    if (coldBoot && settings.windowS > 0) {
      uint32_t winMs = settings.windowS * 1000UL;
      if ((uint32_t)(millis() - lastSendMs) < winMs) {
        delay(10);
        return;
      }
    }
    appSendCycle();
    appGoToSleep(); // never returns
  } else {
    // DEV / DEMO: stay awake. First uplink after the boot window, then every
    // interval. The portal (if active) is serviced every iteration.
    uint32_t delayS  = firstSendDone ? settings.intervalS : settings.windowS;
    uint32_t delayMs = delayS * 1000;
    uint32_t now = millis();
    if ((uint32_t)(now - lastSendMs) >= delayMs) {
      lastSendMs     = now;
      firstSendDone  = true;
      appSendCycle();
    }
    delay(10);
  }
}