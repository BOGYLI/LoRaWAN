#pragma once

#include <Arduino.h>
#include "app.h"

// Initialize the SSD1306 OLED (I2C, HW reset). Call after vextOn().
void displayInit();

// Turn the panel back on / into power-save (blank).
void displayOn();
void displayOff();

// Draw up to 4 text lines (empty string = blank line). Non-blocking.
void displayShow(const char* l1, const char* l2 = "", const char* l3 = "", const char* l4 = "");

// Rich status screen: network badge/logo, joined indicator, temperature,
// humidity, battery and uplink counters (this boot + lifetime).
void displayShowStatus(const AppStats& st);

// Smooth "transmitting" feedback animation (~0.5 s): concentric radio rings
// burst from a pulsing centre while the uplink number ticks up. Call after a
// successful send; the caller then draws displayShowStatus().
void displaySendAnimation(uint32_t uplinkNo);

// Play a short "radio wave" boot animation (~2 s): concentric signal rings
// radiate from a pulsing centre node. Call after displayInit(). Intended for
// dev-mode boots; main.cpp skips it on battery wakes to save power.
void displayBootAnimation();