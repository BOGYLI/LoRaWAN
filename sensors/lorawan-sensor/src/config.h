#pragma once

#include <Arduino.h>

// ---------- Heltec WiFi LoRa 32 V4 board pins ----------
// (ported from sensors/temperature-humidity/sensor_temp_hum.ino)

// DHT22
#define DHTPIN 6
#define DHTTYPE DHT22

// SX1262 LoRa radio (SPI)
#define LORA_NSS   8
#define LORA_SCK   9
#define LORA_MOSI 10
#define LORA_MISO 11
#define LORA_RST  12
#define LORA_BUSY 13
#define LORA_DIO1 14

// ---------- RF front-end (external PA/LNA amplifier) ----------
// The Heltec V4 pairs the SX1262 with an external amplifier. GPIO7 powers it and
// GPIO2 enables it; both are held HIGH whenever the device is awake. The TX
// control line (driven HIGH only while transmitting) differs by board revision:
//   V4.2  GC1109 amplifier   -> TX control on GPIO46
//   V4.3  KCT8103L amplifier -> TX control on GPIO5
#define LORA_AMP_POWER      7
#define LORA_AMP_ENABLE     2
#define LORA_TX_CTRL        46  // V4.2; set to 5 for a V4.3 board
// External amplifier TX compensation (dB) subtracted from the SX1262's own output.
// RadioLib's LoRaWAN stack always requests the EU868 band maximum (16 dBm) and
// ignores cfg.power, while the Heltec V4 amplifier adds roughly 19 dB of gain.
// Uncompensated that would put ~16 dBm at the antenna - over the EU868 14 dBm
// EIRP limit. An offset of 23 dB brings the antenna to ~12 dBm (safe margin).
// Tune with the serial 'paoff' command once you can measure actual output.
#define LORA_PA_OFFSET_DBM  23

// SSD1306 OLED (I2C)
#define OLED_SDA 17
#define OLED_SCL 18
#define OLED_RST 21

// Vext power rail (OLED + DHT22): LOW = on, HIGH = off
#define VEXT_PIN 36

// Battery voltage divider: battery -> 390k -> ADC -> 100k -> GND
// GPIO1 = ADC1_CH0, GPIO37 = ADC_CTRL (must be HIGH while measuring)
#define BATTERY_ADC_PIN   1
#define BATTERY_CTRL_PIN 37
const float BATTERY_DIVIDER_FACTOR = 4.90;

// ---------- LoRaWAN defaults ----------
// EU868 band, subband 0 (single-channel plan for EU868)
const uint8_t LORAWAN_SUBBAND = 0;
const uint8_t LORAWAN_FPORT = 1;
// Nominal output power handed to radio.begin(). The LoRaWAN stack overrides it
// per uplink with the band maximum, so real TX power is set by LORA_PA_OFFSET_DBM.
const int8_t LORA_OUTPUT_POWER_DBM = 14;

// Seconds between uplinks when deep-sleeping (old sketch used 300 s)
const uint32_t DEFAULT_INTERVAL_S = 300;
// Seconds the device stays awake after boot to accept serial commands
const uint32_t DEFAULT_WINDOW_S = 60;

// OLED behaviour, configured per profile (see ProfileCfg below).
enum OledMode : uint8_t {
  OLED_OFF    = 0,  // panel stays dark
  OLED_UPLINK = 1,  // lights up only while an uplink is in flight
  OLED_ALWAYS = 2,  // panel stays on (status screen + send feedback)
};
const bool    DEFAULT_DUTY_CYCLE = true;  // enforce the EU868 1% duty cycle

// Operation mode / profile. Chosen over serial ('mode') or the web portal.
enum DeviceMode : uint8_t {
  MODE_DEV   = 0,  // exhaustive dev mode (default): OLED on, portal up, full stats, stays awake
  MODE_DEMO  = 1,  // demo: portal up, OLED off, serial toggles, stays awake
  MODE_PRODUCTION = 2,  // production: deep sleep between uplinks, portal off, OLED per oledMode
};
const uint8_t DEFAULT_MODE = MODE_DEV;

// ---------- Per-profile feature configuration ----------
// Each profile independently configures four features: OLED behaviour, captive
// portal, deep-sleep cycle and live frame monitoring. Defaults: dev = everything
// on, demo = portal + monitoring (OLED off), production = sleep only. Tuned over the
// web portal ("Profile features") or serial ('prof').
struct ProfileCfg {
  uint8_t oledMode;  // OledMode
  bool    portal;    // bring up the captive portal AP
  bool    sleepCycle;// deep sleep between uplinks
  bool    monitor;   // log + expose live LoRa frames
};
// Built-in defaults (implemented in storage.cpp profileLoad()):
//   dev   = OLED always-on, portal on,  sleep off, monitor on
//   demo  = OLED off,       portal on,  sleep off, monitor on
//   production = OLED off,  portal off, sleep on,  monitor off

// ---------- Web portal WiFi ----------
// The captive-portal AP is protected with WPA2 so only people who know the
// password can join and tamper with it; captive-portal detection still works
// (after joining, the DNS catch-all + redirect auto-open the config page).
// Managed over serial ('wifipass'); WPA2 requires 8..63 characters.
#define PORTAL_AP_PASS_DEFAULT "lora-sensor"
const uint8_t PORTAL_PASS_MIN = 8;
const uint8_t PORTAL_PASS_MAX = 63;
// Grace period before a requested deep sleep (serial 'mode production' or the
// portal) cuts power. Gives the user a window to switch back to dev/demo and
// cancel, and lets any pending HTTP response reach the browser first.
const uint32_t SLEEP_GRACE_MS = 30000;

// Serial command validation bounds
const uint32_t MIN_INTERVAL_S = 10;
const uint32_t MAX_INTERVAL_S = 86400;
const uint32_t MAX_WINDOW_S = 3600;
// Amplifier TX offset bounds (SX1262 output = 16 dBm request - offset, floor -9 dBm).
const int8_t MIN_PA_OFFSET_DBM = 0;
const int8_t MAX_PA_OFFSET_DBM = 25;

// ---------- Uplink payload layout ----------
// 6 bytes, big-endian, fPort 1:
//   [0..1] int16   temperature  * 10   (0.1 degrees C)
//   [2..3] uint16  humidity     * 10   (0.1 %RH)
//   [4..5] uint16  battery voltage     (mV)
const uint8_t PAYLOAD_LEN = 6;