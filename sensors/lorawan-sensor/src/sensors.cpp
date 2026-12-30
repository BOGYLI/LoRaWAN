#include "sensors.h"
#include "config.h"
#include <DHT.h>
#include <math.h>

static DHT dht(DHTPIN, DHTTYPE);

void vextOn() {
  pinMode(VEXT_PIN, OUTPUT);
  digitalWrite(VEXT_PIN, LOW); // LOW = on
  delay(100);
}

void vextOff() {
  digitalWrite(VEXT_PIN, HIGH); // HIGH = off
  delay(20);
}

void sensorsInit() {
  dht.begin();
}

bool sensorsReadDHT(int16_t& tempTenths, uint16_t& humTenths) {
  float t = dht.readTemperature();
  float h = dht.readHumidity();
  if (isnan(t) || isnan(h)) {
    return false;
  }
  tempTenths = (int16_t)lroundf(t * 10.0f);
  float hh = h * 10.0f;
  if (hh < 0) hh = 0;
  if (hh > 1000) hh = 1000; // clamp 0..100.0 %
  humTenths = (uint16_t)lroundf(hh);
  return true;
}

uint16_t sensorsReadBatteryMv() {
  pinMode(BATTERY_CTRL_PIN, OUTPUT);
  digitalWrite(BATTERY_CTRL_PIN, HIGH); // enable divider
  delay(30);

  analogReadResolution(12);
  analogSetPinAttenuation(BATTERY_ADC_PIN, ADC_11db);

  const int samples = 10;
  uint32_t sumMv = 0;
  for (int i = 0; i < samples; i++) {
    sumMv += analogReadMilliVolts(BATTERY_ADC_PIN);
    delay(5);
  }

  digitalWrite(BATTERY_CTRL_PIN, LOW); // disable divider to save power

  uint32_t avgMv = sumMv / samples;
  uint32_t batteryMv = (uint32_t)((float)avgMv * BATTERY_DIVIDER_FACTOR);
  if (batteryMv > 65535) batteryMv = 65535;
  return (uint16_t)batteryMv;
}

int sensorsBatteryPercent(uint16_t mv) {
  float percent = ((float)mv - 3300.0f) / (4200.0f - 3300.0f) * 100.0f;
  if (percent < 0) percent = 0;
  if (percent > 100) percent = 100;
  return (int)(percent + 0.5f);
}