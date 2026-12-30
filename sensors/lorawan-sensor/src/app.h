#pragma once

// Application-level actions owned by main.cpp, invoked by the serial handler.
// Kept in a leaf header to avoid a circular include between main and serial.

// Measure sensors, build the uplink payload, send it, and update the display.
void appSendCycle();

// Power down peripherals and enter deep sleep for the configured interval.
void appGoToSleep();