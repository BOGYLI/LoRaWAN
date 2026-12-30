#pragma once

#include <Arduino.h>

// Initialize the SSD1306 OLED (I2C, HW reset). Call after vextOn().
void displayInit();

// Turn the panel back on / into power-save (blank).
void displayOn();
void displayOff();

// Draw up to 4 text lines (empty string = blank line). Non-blocking.
void displayShow(const char* l1, const char* l2 = "", const char* l3 = "", const char* l4 = "");

// Play a short "radio wave" boot animation (~2 s): concentric signal rings
// radiate from a pulsing centre node. Call after displayInit(). Intended for
// dev-mode boots; main.cpp skips it on battery wakes to save power.
void displayBootAnimation();