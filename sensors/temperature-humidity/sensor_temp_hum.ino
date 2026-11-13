#include <Arduino.h>
#include <SPI.h>
#include <Wire.h>
#include <RadioLib.h>
#include <DHT.h>
#include <U8g2lib.h>
#include "esp_sleep.h"

// ---------- DHT22 ----------
#define DHTPIN 6
#define DHTTYPE DHT22
DHT dht(DHTPIN, DHTTYPE);

// ---------- Heltec WiFi LoRa 32 V4 / SX1262 ----------
#define LORA_NSS   8
#define LORA_SCK   9
#define LORA_MOSI 10
#define LORA_MISO 11
#define LORA_RST  12
#define LORA_BUSY 13
#define LORA_DIO1 14

SX1262 radio = new Module(LORA_NSS, LORA_DIO1, LORA_RST, LORA_BUSY);

// ---------- OLED Heltec WiFi LoRa 32 V4 ----------
#define OLED_SDA 17
#define OLED_SCL 18
#define OLED_RST 21

// Vext beim Heltec: LOW = EIN, HIGH = AUS
#define VEXT_PIN 36

U8G2_SSD1306_128X64_NONAME_F_HW_I2C display(
  U8G2_R0,
  OLED_RST
);

// ---------- Akku-Messung Heltec WiFi LoRa 32 V4 ----------
// GPIO1 = ADC1_CH0 für Akkuspannung
// GPIO37 = ADC_CTRL, muss zum Messen HIGH sein
#define BATTERY_ADC_PIN   1
#define BATTERY_CTRL_PIN 37

// Spannungsteiler auf dem Heltec-Board:
// Akku -> 390k -> ADC -> 100k -> GND
// Faktor: (390k + 100k) / 100k = 4.90
const float BATTERY_DIVIDER_FACTOR = 4.90;

// ---------- Einstellungen ----------
const float LORA_FREQ = 868.0;

// Test: 10 Sekunden
// Für Akkubetrieb später besser z. B. 300000 = 5 Minuten
const int SEND_INTERVAL_MS = 300000;

const uint32_t DISPLAY_DAUER_MS = 2500;

// ---------- Werte bleiben im Deep Sleep erhalten ----------
RTC_DATA_ATTR int packetCounter = 0;
RTC_DATA_ATTR int bootCounter = 0;

// ---------- Vext / OLED ----------

void vextEin() {
  pinMode(VEXT_PIN, OUTPUT);
  digitalWrite(VEXT_PIN, LOW);   // wichtig: LOW = EIN
  delay(100);
}

void vextAus() {
  digitalWrite(VEXT_PIN, HIGH);  // wichtig: HIGH = AUS
  delay(20);
}

void oledReset() {
  pinMode(OLED_RST, OUTPUT);
  digitalWrite(OLED_RST, LOW);
  delay(20);
  digitalWrite(OLED_RST, HIGH);
  delay(100);
}

void displayAus() {
  display.clearDisplay();
  display.setPowerSave(1);       // OLED-Controller in Powersave
}

void displayZeigen(
  String zeile1,
  String zeile2 = "",
  String zeile3 = "",
  String zeile4 = "",
  uint32_t dauerMs = DISPLAY_DAUER_MS
) {
  display.setPowerSave(0);       // OLED an
  display.clearBuffer();

  display.setFont(u8g2_font_6x10_tf);

  display.drawStr(0, 10, zeile1.c_str());
  display.drawStr(0, 24, zeile2.c_str());
  display.drawStr(0, 38, zeile3.c_str());
  display.drawStr(0, 52, zeile4.c_str());

  display.sendBuffer();

  delay(dauerMs);

  displayAus();
}

// ---------- Akku-Funktionen ----------

float leseAkkuSpannung() {
  pinMode(BATTERY_CTRL_PIN, OUTPUT);

  // Akku-Messschaltung aktivieren
  digitalWrite(BATTERY_CTRL_PIN, HIGH);
  delay(30);

  analogReadResolution(12);
  analogSetPinAttenuation(BATTERY_ADC_PIN, ADC_11db);

  const int samples = 10;
  uint32_t sumMilliVolt = 0;

  for (int i = 0; i < samples; i++) {
    sumMilliVolt += analogReadMilliVolts(BATTERY_ADC_PIN);
    delay(5);
  }

  // Akku-Messschaltung wieder deaktivieren, spart Strom
  digitalWrite(BATTERY_CTRL_PIN, LOW);

  float adcVoltage = (sumMilliVolt / (float)samples) / 1000.0;
  float batteryVoltage = adcVoltage * BATTERY_DIVIDER_FACTOR;

  return batteryVoltage;
}

int akkuProzent(float voltage) {
  // Grobe Li-Ion/LiPo-Schätzung:
  // 4.20 V = voll
  // 3.30 V = praktisch leer / kritisch
  float percent = ((voltage - 3.30) / (4.20 - 3.30)) * 100.0;

  if (percent < 0) percent = 0;
  if (percent > 100) percent = 100;

  return (int)(percent + 0.5);
}

// ---------- Deep Sleep ----------

void geheInDeepSleep() {
  Serial.println("Bereite Deep Sleep vor...");

  displayAus();

  // Sicherheitshalber Akku-Messschaltung aus
  pinMode(BATTERY_CTRL_PIN, OUTPUT);
  digitalWrite(BATTERY_CTRL_PIN, LOW);

  // LoRa-Modul schlafen legen
  radio.sleep();

  // Optional: Vext abschalten.
  // Wenn DHT22 und OLED an Vext hängen, werden sie stromlos geschaltet.
  vextAus();

  uint64_t sleepTimeUs = (uint64_t)SEND_INTERVAL_MS * 1000ULL;

  esp_sleep_enable_timer_wakeup(sleepTimeUs);

  Serial.print("Gehe schlafen fuer ");
  Serial.print(SEND_INTERVAL_MS / 1000.0);
  Serial.println(" Sekunden.");

  Serial.flush();
  delay(100);

  esp_deep_sleep_start();
}

void setup() {
  Serial.begin(115200);
  delay(500);

  bootCounter++;

  Serial.println();
  Serial.println("DHT22 LoRa Sensor startet...");
  Serial.print("Wake-Zyklus: ");
  Serial.println(bootCounter);

  // ---------- Vext einschalten ----------
  vextEin();

  // ---------- OLED starten ----------
  Wire.begin(OLED_SDA, OLED_SCL);
  oledReset();
  display.begin();
  display.setPowerSave(0);
  display.setContrast(180);

  displayZeigen(
    "DHT22 LoRa Sensor",
    "Wake: " + String(bootCounter),
    "Starte Messung",
    "",
    1500
  );

  // ---------- DHT starten ----------
  dht.begin();

  // DHT22 braucht nach dem Einschalten etwas Zeit
  delay(2000);

  // ---------- Akku messen ----------
  float batteryVoltage = leseAkkuSpannung();
  int batteryPercent = akkuProzent(batteryVoltage);

  Serial.print("Akku: ");
  Serial.print(batteryVoltage, 2);
  Serial.print(" V / ");
  Serial.print(batteryPercent);
  Serial.println(" %");

  // ---------- LoRa starten ----------
  SPI.begin(LORA_SCK, LORA_MISO, LORA_MOSI, LORA_NSS);

  Serial.print("Initialisiere LoRa... ");

  displayZeigen(
    "Initialisiere",
    "LoRa SX1262",
    "Akku: " + String(batteryVoltage, 2) + " V",
    "",
    1500
  );

  int state = radio.begin(
    LORA_FREQ,
    125.0,
    7,
    5,
    0x12,
    10,
    8,
    1.8
  );

  if (state == RADIOLIB_ERR_NONE) {
    Serial.println("OK");

    displayZeigen(
      "LoRa bereit",
      "SX1262 OK",
      "Starte Messung",
      "",
      1500
    );
  } else {
    Serial.print("LoRa Fehler, Code: ");
    Serial.println(state);

    displayZeigen(
      "LoRa Fehler",
      "Code: " + String(state),
      "Akku: " + String(batteryVoltage, 2) + " V",
      "Deep Sleep...",
      5000
    );

    geheInDeepSleep();
  }

  // ---------- Sensor lesen ----------
  float temperature = dht.readTemperature();
  float humidity = dht.readHumidity();

  if (isnan(temperature) || isnan(humidity)) {
    Serial.println("Fehler beim Lesen des DHT22.");

    displayZeigen(
      "DHT22 Fehler",
      "Sensor nicht gelesen",
      "Akku: " + String(batteryVoltage, 2) + " V",
      "Deep Sleep...",
      5000
    );

    geheInDeepSleep();
  }

  packetCounter++;

  // ---------- Payload bauen ----------
  String payload = "";
  payload += "id=1";
  payload += ";cnt=" + String(packetCounter);
  payload += ";temp=" + String(temperature, 1);
  payload += ";hum=" + String(humidity, 1);
  payload += ";bat=" + String(batteryVoltage, 2);
  payload += ";batp=" + String(batteryPercent);

  Serial.print("Sende: ");
  Serial.println(payload);

  displayZeigen(
    "Messung",
    "T:" + String(temperature, 1) + "C H:" + String(humidity, 1) + "%",
    "Akku: " + String(batteryVoltage, 2) + " V",
    "Bat:" + String(batteryPercent) + "% Pkt:" + String(packetCounter),
    2500
  );

  // ---------- LoRa senden ----------
  state = radio.transmit(payload);

  if (state == RADIOLIB_ERR_NONE) {
    Serial.println("Senden erfolgreich.");

    displayZeigen(
      "LoRa gesendet",
      "Paket: " + String(packetCounter),
      "Akku: " + String(batteryVoltage, 2) + " V",
      "Bytes: " + String(payload.length()),
      2500
    );
  } else {
    Serial.print("Senden fehlgeschlagen, Code: ");
    Serial.println(state);

    displayZeigen(
      "Sendefehler",
      "Code: " + String(state),
      "Akku: " + String(batteryVoltage, 2) + " V",
      "Deep Sleep...",
      5000
    );
  }

  // ---------- Danach schlafen ----------
  geheInDeepSleep();
}

void loop() {
  // Wird nicht verwendet, da der ESP32 nach setup() in Deep Sleep geht.
}