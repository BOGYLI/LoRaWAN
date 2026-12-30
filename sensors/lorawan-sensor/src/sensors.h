#pragma once

#include <Arduino.h>

// Vext power rail (OLED + DHT22 + radio accessories). LOW = on, HIGH = off.
void vextOn();
void vextOff();

// Initialize the DHT22 (call once after vextOn).
void sensorsInit();

// Read DHT22. Returns true on success.
// tempTenths = temperature in 0.1 degC (signed), humTenths = humidity in 0.1 %RH.
bool sensorsReadDHT(int16_t& tempTenths, uint16_t& humTenths);

// Read battery voltage via the on-board divider. Returns mV.
uint16_t sensorsReadBatteryMv();

// Coarse LiPo/Li-Ion charge estimate (3.30 V = 0 %, 4.20 V = 100 %).
int sensorsBatteryPercent(uint16_t mv);