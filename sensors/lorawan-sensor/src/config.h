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
// Gain of the external amplifier (dB). RadioLib lowers the SX1262's own output by
// this much so the combined power at the antenna matches LORA_OUTPUT_POWER_DBM.
#define LORA_PA_OFFSET_DBM  19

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
// Heltec V4 SX1262 max output power (dBm)
const int8_t LORA_OUTPUT_POWER_DBM = 14;

// Seconds between uplinks when deep-sleeping (old sketch used 300 s)
const uint32_t DEFAULT_INTERVAL_S = 300;
// Seconds the device stays awake after boot to accept serial commands
const uint32_t DEFAULT_WINDOW_S = 60;

// Serial command validation bounds
const uint32_t MIN_INTERVAL_S = 10;
const uint32_t MAX_INTERVAL_S = 86400;
const uint32_t MAX_WINDOW_S = 3600;

// ---------- Uplink payload layout ----------
// 6 bytes, big-endian, fPort 1:
//   [0..1] int16   temperature  * 10   (0.1 degrees C)
//   [2..3] uint16  humidity     * 10   (0.1 %RH)
//   [4..5] uint16  battery voltage     (mV)
const uint8_t PAYLOAD_LEN = 6;