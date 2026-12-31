#pragma once

#include <Arduino.h>
#include "storage.h"

// Application-level actions owned by main.cpp, invoked by the serial handler.
// Kept in a leaf header to avoid a circular include between main and serial.

// Measure sensors, build the uplink payload, send it, and update the display.
void appSendCycle();

// Power down peripherals and enter deep sleep for the configured interval.
void appGoToSleep();

// Refresh the runtime settings from NVS so serial/portal changes (interval,
// window, mode, profile features) apply to the running session instead of the
// next boot.
void appReloadSettings();

// Redraw the OLED status screen from current settings + stats, so portal/serial
// changes are visible on the panel immediately. No-op unless the active profile
// keeps the panel always-on.
void appRefreshDisplay();

// Ask main.cpp to defer a deep sleep by the grace period (used by the serial
// 'mode production' command and the portal, so the HTTP response is delivered
// and the user can still switch back to cancel).
void appRequestSleep();

// Cancel a pending deferred deep sleep (switching back to a non-sleep profile).
void appCancelSleep();

// Snapshot of runtime statistics, shared by the serial console and the web portal.
struct AppStats {
  uint32_t  bootCount;     // boots since power-on (RTC counter)
  uint32_t  bootUplinks;   // uplinks sent this boot
  uint32_t  totalUplinks;  // lifetime uplinks (persisted)
  bool      sentOnce;      // at least one uplink attempted this session
  int16_t   lastResult;    // last sendReceive result (0/1/2 or negative error)
  int16_t   lastTempT;     // last temperature * 10 (0.1 degC)
  uint16_t  lastHumT;      // last humidity * 10 (0.1 %RH)
  uint16_t  lastBatMv;     // last battery reading (mV)
  int       lastBatPct;    // last battery charge estimate (%)
  uint32_t  uptimeMs;      // millis() since boot
  uint32_t  freeHeap;      // free heap bytes
  uint8_t   mode;          // DeviceMode
  bool      joined;        // LoRaWAN session active
  NetworkId network;       // active network
};

// Collect a fresh statistics snapshot.
AppStats appGetStats();