#pragma once

#include <Arduino.h>

// Start the WiFi access point + captive portal (DNS catch-all + web server).
// Call once when the device is awake and not in production mode. Returns true
// when the AP is up. The SSID is "LoRaWAN-<mac suffix>" and is WPA2-protected
// (password set over serial 'wifipass'); captive-portal detection still works
// once a client has joined.
bool portalInit();

// True while the portal (AP + web server) is running.
bool portalActive();

// Non-blocking: service pending DNS queries and HTTP clients. Call frequently
// from loop() while the portal is active.
void portalPoll();

// Tear the portal down (AP off, web server stopped). Call before deep sleep.
void portalStop();