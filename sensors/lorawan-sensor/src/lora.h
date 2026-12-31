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

// --- Live frame monitoring -------------------------------------------------
// RAM-only ring buffer of recent LoRaWAN frames, surfaced by the web portal so
// the raw uplink/downlink payloads can be watched live. Not persisted.
const uint8_t LORA_FRAME_DATA_MAX = 32;
const uint8_t LORA_FRAME_LOG_SIZE = 12;

struct FrameInfo {
  uint32_t ts;       // millis() when the frame was logged
  bool     downlink; // false = uplink (device -> network), true = downlink
  uint8_t  len;      // payload bytes stored (capped at LORA_FRAME_DATA_MAX)
  uint8_t  data[LORA_FRAME_DATA_MAX];
  int16_t  result;   // sendReceive result for uplinks (0/1/2 or negative)
};

// Gate frame logging (per-profile 'monitor' toggle). Defaults to on.
void loraSetFrameLog(bool enabled);
// Record one frame (uplink or downlink) into the ring buffer.
void loraLogFrame(bool downlink, const uint8_t* data, size_t len, int16_t result);
// Frames currently logged; loraFrameGet(idx) with idx 0 = oldest.
size_t loraFrameCount();
bool   loraFrameGet(size_t idx, FrameInfo& out);
void   loraFrameClear();