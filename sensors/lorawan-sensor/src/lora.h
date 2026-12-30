#pragma once

#include <Arduino.h>
#include "storage.h"

// Initialize the SX1262 radio (SPI + LoRaWAN config). Call once after vextOn().
bool loraInit();

// Join the active network via OTAA, restoring a persisted session when possible.
// Returns true when the node is activated (joined).
bool loraJoin();

// Send a binary uplink on fPort 1. Returns RadioLib's sendReceive status:
//   0    = sent, no downlink received
//   1/2  = sent, downlink received on RX1 / RX2 (value is the window, not bytes)
//   <0   = error (e.g. RADIOLIB_ERR_NETWORK_NOT_JOINED)
int16_t loraSend(const uint8_t* payload, size_t len);

// True when the node currently holds a valid LoRaWAN session.
bool loraIsJoined();

// Persistently switch the active network and (re-)join it.
bool loraSetNetwork(NetworkId net);

// Erase the persisted session + persistence buffers and re-join.
void loraClearSession();

// Update the amplifier TX compensation (dB) at runtime; applies to the next uplink.
void loraSetPaOffset(int8_t offset);

// Enable/disable band duty-cycle enforcement at runtime.
void loraSetDutyCycle(bool enable);

// Put the radio to sleep (call before deep sleep).
void loraPowerDown();

// The network currently selected in settings.
NetworkId loraActiveNetwork();