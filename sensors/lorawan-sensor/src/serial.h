#pragma once

#include <Arduino.h>

// Open the serial port and print the banner. Call first in setup().
void serialInit();

// Non-blocking: read any complete line from the serial port and dispatch it.
// Call frequently from loop().
void serialPoll();