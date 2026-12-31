#pragma once

#include <Arduino.h>
#include "config.h"

// Active network selection. Credentials + LoRaWAN session state are stored
// per network so the device can switch between TTN and self-hosted ChirpStack.
enum NetworkId : uint8_t {
  NET_TTN = 0,
  NET_CS  = 1,
};

// Runtime settings (persisted in NVS).
struct Settings {
  uint8_t  activeNetwork; // NetworkId
  uint32_t intervalS;     // uplink interval in seconds
  uint32_t windowS;       // seconds to stay awake after boot for serial config
  uint8_t  mode;          // DeviceMode: dev / demo / production profile
  int8_t   paOffsetDb;    // amplifier TX compensation (higher = lower antenna power)
  bool     dutyCycle;     // enforce the band duty cycle (EU868 = 1%)
};

// OTAA credentials for one network. EUIs are passed to RadioLib as uint64_t
// (big-endian hex string parsed to an integer); AppKey is the raw AES-128 key.
struct NetworkKeys {
  uint64_t joinEUI;      // JoinEUI / AppEUI (16 hex chars)
  uint64_t devEUI;       // DevEUI (16 hex chars)
  uint8_t  appKey[16];   // AES-128 AppKey (32 hex chars)
  bool     hasKeys;
};

// Open the NVS namespace. Returns false if NVS could not be opened.
bool storageInit();

// Settings
Settings settingsLoad();
void     settingsSave(const Settings& s);

// Per-profile feature configuration. profileLoad returns the stored record for
// the given DeviceMode, or its built-in default (see config.h) when nothing was
// saved yet. profileSave persists it.
ProfileCfg profileLoad(uint8_t mode);
void       profileSave(uint8_t mode, const ProfileCfg& c);

// Captive-portal WiFi password (WPA2). portalPassLoad fills out with the stored
// password or the default; returns false when the default is in use.
bool portalPassLoad(char* out, size_t outLen);
void portalPassSave(const char* pass);

// Per-network OTAA keys
NetworkKeys keysLoad(NetworkId net);
void        keysSave(NetworkId net, const NetworkKeys& k);

// Per-network opaque blobs (LoRaWAN persistence + session buffers).
// Sizes are supplied by the caller (lora.cpp owns the RadioLib-sized buffers).
bool blobLoad(NetworkId net, const char* tag, uint8_t* buf, size_t maxLen, size_t& outLen);
bool blobSave(NetworkId net, const char* tag, const uint8_t* buf, size_t len);
void blobErase(NetworkId net, const char* tag);

// Lifetime uplink counter (persisted across boots and deep sleep).
uint32_t uplinkTotalLoad();
void     uplinkTotalSave(uint32_t total);

// Helpers
const char* networkName(NetworkId net);            // "ttn" / "cs"
bool        networkFromName(const char* name, NetworkId& out);
bool        keysValid(const NetworkKeys& k);
const char* modeName(uint8_t mode);                // "dev" / "demo" / "production"
bool        modeFromName(const char* name, uint8_t& out);