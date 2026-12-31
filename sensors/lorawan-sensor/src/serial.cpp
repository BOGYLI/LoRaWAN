#include "serial.h"
#include "storage.h"
#include "lora.h"
#include "sensors.h"
#include "app.h"
#include "config.h"
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <ctype.h>

static char    lineBuf[160];
static uint8_t lineIdx = 0;

// --- Helpers ---------------------------------------------------------------
static void printHelp() {
  Serial.println(F("LoRaWAN sensor commands:"));
  Serial.println(F("  help                            show this help"));
  Serial.println(F("  status                          device + network status"));
  Serial.println(F("  send                            measure sensors + send one uplink"));
  Serial.println(F("  mode <dev|demo|production>      profile: dev=exhaustive, demo=portal, production=sleep"));
  Serial.println(F("  sleep                           deep sleep for the interval now"));
  Serial.println(F("  interval <seconds>              uplink interval (10..86400)"));
  Serial.println(F("  window <seconds>                boot config window (0..3600)"));
  Serial.println(F("  paoff <dB>                      amplifier TX offset (0..25); higher = lower antenna power"));
  Serial.println(F("  duty <on|off>                   enforce the EU868 1% duty cycle"));
  Serial.println(F("  oled <off|uplink|always>        OLED for the current profile: dark / uplink-only / always"));
  Serial.println(F("  wifipass [password]             show/set the portal WiFi password (8-63 chars)"));
  Serial.println(F("  prof <dev|demo|production> [feat] configure a profile's feature toggles"));
  Serial.println(F("      feat: oled <off|uplink|always>, portal <on|off>, sleep <on|off>, monitor <on|off>"));
  Serial.println(F("      e.g. prof production oled off portal off sleep on monitor off"));
  Serial.println(F("  net <ttn|cs>                    switch active network + join"));
  Serial.println(F("  oaa <net> <joinEUI> <devEUI> <appKey>"));
  Serial.println(F("      joinEUI/devEUI = 16 hex chars, appKey = 32 hex chars"));
  Serial.println(F("      e.g. oaa ttn 0011223344556677 0011223344556688 AABB..(32)"));
  Serial.println(F("  keys                            show stored device IDs (appKey hidden)"));
  Serial.println(F("  clear                           erase session + rejoin"));
}

// OLED mode name <-> value (off / uplink / always).
static const char* oledModeName(uint8_t m) {
  switch (m) {
    case OLED_UPLINK: return "uplink";
    case OLED_ALWAYS: return "always";
    default:          return "off";
  }
}
static bool oledModeFromName(const char* s, uint8_t& out) {
  if (strcasecmp(s, "off") == 0)    { out = OLED_OFF;    return true; }
  if (strcasecmp(s, "uplink") == 0) { out = OLED_UPLINK; return true; }
  if (strcasecmp(s, "always") == 0) { out = OLED_ALWAYS; return true; }
  return false;
}
static const char* onOff(bool b) { return b ? "on" : "off"; }

static void printStatus() {
  AppStats   st = appGetStats();
  Settings   s  = settingsLoad();
  ProfileCfg pc = profileLoad(s.mode);

  // Fresh sensor read so the status reflects the current moment.
  int16_t  tempT = 0;
  uint16_t humT  = 0;
  sensorsReadDHT(tempT, humT);
  uint16_t batMv = sensorsReadBatteryMv();
  int batPct = sensorsBatteryPercent(batMv);

  Serial.println(F("---- status ----"));
  Serial.printf("network    : %s\n", networkName(st.network));
  Serial.printf("joined     : %s\n", st.joined ? "yes" : "no");
  Serial.printf("mode       : %s\n", modeName(st.mode));
  Serial.printf("interval   : %u s\n", (unsigned)s.intervalS);
  Serial.printf("window     : %u s\n", (unsigned)s.windowS);
  Serial.printf("paoff      : %d dB\n", (int)s.paOffsetDb);
  Serial.printf("duty       : %s\n", s.dutyCycle ? "on" : "off");
  Serial.printf("oled       : %s   portal=%s  sleep=%s  monitor=%s\n",
                oledModeName(pc.oledMode), onOff(pc.portal),
                onOff(pc.sleepCycle), onOff(pc.monitor));
  char apPass[64];
  bool apStored = portalPassLoad(apPass, sizeof(apPass));
  Serial.printf("wifi ap pw : %s%s\n", apPass, apStored ? "" : " (default)");
  Serial.printf("temperature: %.1f C\n", tempT / 10.0);
  Serial.printf("humidity   : %.1f %%\n", humT / 10.0);
  Serial.printf("battery    : %u mV (%d%%)\n", (unsigned)batMv, batPct);
  Serial.printf("boots      : %lu\n", (unsigned long)st.bootCount);
  Serial.printf("uplinks    : %lu this boot / %lu total\n",
                (unsigned long)st.bootUplinks, (unsigned long)st.totalUplinks);
  const char* res;
  if (!st.sentOnce)            res = "idle";
  else if (st.lastResult == 0) res = "sent";
  else if (st.lastResult == 1) res = "sent + RX1";
  else if (st.lastResult == 2) res = "sent + RX2";
  else                         res = "error";
  Serial.printf("last uplink: %s\n", res);
  Serial.printf("uptime     : %lu s\n", (unsigned long)(st.uptimeMs / 1000));
  Serial.printf("heap       : %lu KB free\n", (unsigned long)(st.freeHeap / 1024));
  Serial.println(F("---------------"));
}

// Parse a 16-hex-char EUI into a big-endian uint64 (matches RadioLib wire order).
static bool parseEui(const char* s, uint64_t& out) {
  if (strlen(s) != 16) return false;
  for (int i = 0; i < 16; i++) if (!isxdigit((unsigned char)s[i])) return false;
  out = strtoull(s, nullptr, 16);
  return true;
}

// Parse a 32-hex-char AppKey into 16 raw bytes (left-to-right).
static bool parseAppKey(const char* s, uint8_t* out) {
  if (strlen(s) != 32) return false;
  for (int i = 0; i < 32; i++) if (!isxdigit((unsigned char)s[i])) return false;
  for (int i = 0; i < 16; i++) {
    char pair[3] = { s[2 * i], s[2 * i + 1], '\0' };
    out[i] = (uint8_t)strtol(pair, nullptr, 16);
  }
  return true;
}

// --- Command handlers (strtok continues from the command token) ------------
static void cmdMode() {
  Settings s = settingsLoad();
  char* arg = strtok(nullptr, " ");
  if (!arg) {
    Serial.printf("mode = %s (usage: mode <dev|demo|production>)\n", modeName(s.mode));
    return;
  }
  uint8_t m;
  if (!modeFromName(arg, m)) {
    Serial.println(F("mode must be 'dev', 'demo' or 'production'"));
    return;
  }
  s.mode = m;
  settingsSave(s);
  appReloadSettings(); // apply to the running session

  // Warn before a sleep-enabled profile takes over, and give a grace window to
  // cancel by switching back to dev/demo.
  ProfileCfg pc = profileLoad(s.mode);
  if (pc.sleepCycle) {
    Serial.println(F("*** WARNING: production mode deep sleeps between uplinks, cuts the WiFi portal and blanks the OLED. ***"));
    Serial.printf("Deep sleep in %u s - send 'mode dev' or 'mode demo' within that window to cancel.\n",
                  (unsigned)(SLEEP_GRACE_MS / 1000));
    appRequestSleep();
  } else {
    appCancelSleep();
  }
  Serial.printf("mode = %s\n", modeName(s.mode));
}

static void cmdInterval() {
  char* arg = strtok(nullptr, " ");
  if (!arg) { Serial.println(F("usage: interval <seconds>")); return; }
  long v = strtol(arg, nullptr, 10);
  if (v < (long)MIN_INTERVAL_S || v > (long)MAX_INTERVAL_S) {
    Serial.printf("interval must be %u..%u seconds\n",
                  (unsigned)MIN_INTERVAL_S, (unsigned)MAX_INTERVAL_S);
    return;
  }
  Settings s = settingsLoad();
  s.intervalS = (uint32_t)v;
  settingsSave(s);
  appReloadSettings(); // apply to the running session
  Serial.printf("interval = %u s\n", (unsigned)s.intervalS);
}

static void cmdWindow() {
  char* arg = strtok(nullptr, " ");
  if (!arg) { Serial.println(F("usage: window <seconds>")); return; }
  long v = strtol(arg, nullptr, 10);
  if (v < 0 || v > (long)MAX_WINDOW_S) {
    Serial.printf("window must be 0..%u seconds\n", (unsigned)MAX_WINDOW_S);
    return;
  }
  Settings s = settingsLoad();
  s.windowS = (uint32_t)v;
  settingsSave(s);
  appReloadSettings(); // apply to the running session
  Serial.printf("window = %u s\n", (unsigned)s.windowS);
}

static void cmdPaoff() {
  char* arg = strtok(nullptr, " ");
  if (!arg) { Serial.println(F("usage: paoff <dB>")); return; }
  long v = strtol(arg, nullptr, 10);
  if (v < MIN_PA_OFFSET_DBM || v > MAX_PA_OFFSET_DBM) {
    Serial.printf("paoff must be %d..%d dB\n", (int)MIN_PA_OFFSET_DBM, (int)MAX_PA_OFFSET_DBM);
    return;
  }
  Settings s = settingsLoad();
  s.paOffsetDb = (int8_t)v;
  settingsSave(s);
  loraSetPaOffset(s.paOffsetDb); // apply to the radio immediately
  Serial.printf("paoff = %d dB\n", (int)s.paOffsetDb);
}

static void cmdDuty() {
  char* arg = strtok(nullptr, " ");
  Settings s = settingsLoad();
  if (!arg) {
    Serial.printf("duty cycle = %s (usage: duty <on|off>)\n", s.dutyCycle ? "on" : "off");
    return;
  }
  if (strcasecmp(arg, "on") == 0)       s.dutyCycle = true;
  else if (strcasecmp(arg, "off") == 0) s.dutyCycle = false;
  else { Serial.println(F("usage: duty <on|off>")); return; }
  settingsSave(s);
  loraSetDutyCycle(s.dutyCycle); // apply to the node immediately
  Serial.printf("duty cycle = %s\n", s.dutyCycle ? "on" : "off");
}

static void cmdOled() {
  Settings s = settingsLoad();
  ProfileCfg c = profileLoad(s.mode);
  char* arg = strtok(nullptr, " ");
  if (!arg) {
    Serial.printf("oled = %s (usage: oled <off|uplink|always>)\n", oledModeName(c.oledMode));
    return;
  }
  uint8_t om;
  if (!oledModeFromName(arg, om)) {
    Serial.println(F("usage: oled <off|uplink|always>"));
    return;
  }
  c.oledMode = om;
  profileSave(s.mode, c);
  appReloadSettings(); // apply to the running session (refreshes the OLED)
  Serial.printf("oled = %s\n", oledModeName(om));
}

static void cmdWifipass() {
  char* arg = strtok(nullptr, " ");
  if (!arg) {
    char pass[64];
    bool stored = portalPassLoad(pass, sizeof(pass));
    Serial.printf("wifi password = %s%s (usage: wifipass <8-63 chars>)\n",
                  pass, stored ? "" : "  [default]");
    return;
  }
  size_t len = strlen(arg);
  if (len < PORTAL_PASS_MIN || len > PORTAL_PASS_MAX) {
    Serial.printf("password must be %u..%u characters\n",
                  (unsigned)PORTAL_PASS_MIN, (unsigned)PORTAL_PASS_MAX);
    return;
  }
  portalPassSave(arg);
  Serial.println(F("wifi password updated - the AP uses it the next time the portal starts"));
}

static void cmdProf() {
  Settings s = settingsLoad();
  char* profArg = strtok(nullptr, " ");
  if (!profArg) {
    Serial.println(F("usage: prof <dev|demo|production> [oled <off|uplink|always>] [portal <on|off>]"));
    Serial.println(F("       [sleep <on|off>] [monitor <on|off>]"));
    return;
  }
  uint8_t m;
  if (!modeFromName(profArg, m)) {
    Serial.println(F("profile must be 'dev', 'demo' or 'production'"));
    return;
  }
  ProfileCfg c = profileLoad(m);
  bool changed = false;
  char* feat;
  while ((feat = strtok(nullptr, " ")) != nullptr) {
    char* val = strtok(nullptr, " ");
    if (!val) { Serial.println(F("each feature needs a value")); return; }
    if (strcasecmp(feat, "oled") == 0) {
      uint8_t om;
      if (oledModeFromName(val, om)) { c.oledMode = om; changed = true; }
      else Serial.println(F("oled must be off/uplink/always"));
    } else if (strcasecmp(feat, "portal") == 0) {
      if (strcasecmp(val, "on") == 0)       { c.portal = true;  changed = true; }
      else if (strcasecmp(val, "off") == 0) { c.portal = false; changed = true; }
      else Serial.println(F("portal must be on/off"));
    } else if (strcasecmp(feat, "sleep") == 0) {
      if (strcasecmp(val, "on") == 0)       { c.sleepCycle = true;  changed = true; }
      else if (strcasecmp(val, "off") == 0) { c.sleepCycle = false; changed = true; }
      else Serial.println(F("sleep must be on/off"));
    } else if (strcasecmp(feat, "monitor") == 0) {
      if (strcasecmp(val, "on") == 0)       { c.monitor = true;  changed = true; }
      else if (strcasecmp(val, "off") == 0) { c.monitor = false; changed = true; }
      else Serial.println(F("monitor must be on/off"));
    } else {
      Serial.printf("unknown feature '%s'\n", feat);
    }
  }
  if (!changed) {
    Serial.printf("profile '%s': oled=%s portal=%s sleep=%s monitor=%s\n",
                  modeName(m), oledModeName(c.oledMode), onOff(c.portal),
                  onOff(c.sleepCycle), onOff(c.monitor));
    return;
  }
  profileSave(m, c);
  if (m == s.mode) appReloadSettings(); // apply to the running session
  Serial.printf("profile '%s' saved: oled=%s portal=%s sleep=%s monitor=%s\n",
                modeName(m), oledModeName(c.oledMode), onOff(c.portal),
                onOff(c.sleepCycle), onOff(c.monitor));
}

static void cmdNet() {
  char* arg = strtok(nullptr, " ");
  if (!arg) { Serial.println(F("usage: net <ttn|cs>")); return; }
  NetworkId net;
  if (!networkFromName(arg, net)) {
    Serial.println(F("network must be 'ttn' or 'cs'"));
    return;
  }
  NetworkKeys k = keysLoad(net);
  if (!keysValid(k)) {
    Serial.printf("no valid OTAA keys for %s - use 'oaa %s ...' first\n",
                  networkName(net), networkName(net));
    return;
  }
  Serial.printf("switching to %s and joining...\n", networkName(net));
  Serial.println(loraSetNetwork(net) ? "joined" : "join failed");
  appReloadSettings(); // refresh the OLED with the new network/session
}

static void cmdOaa() {
  char* netArg = strtok(nullptr, " ");
  char* joinArg = strtok(nullptr, " ");
  char* devArg  = strtok(nullptr, " ");
  char* appArg  = strtok(nullptr, " ");
  if (!netArg || !joinArg || !devArg || !appArg) {
    Serial.println(F("usage: oaa <ttn|cs> <joinEUI:16hex> <devEUI:16hex> <appKey:32hex>"));
    return;
  }
  NetworkId net;
  if (!networkFromName(netArg, net)) {
    Serial.println(F("network must be 'ttn' or 'cs'"));
    return;
  }
  NetworkKeys k;
  memset(&k, 0, sizeof(k));
  if (!parseEui(joinArg, k.joinEUI))  { Serial.println(F("joinEUI must be 16 hex chars")); return; }
  if (!parseEui(devArg, k.devEUI))    { Serial.println(F("devEUI must be 16 hex chars")); return; }
  if (!parseAppKey(appArg, k.appKey)) { Serial.println(F("appKey must be 32 hex chars")); return; }
  k.hasKeys = true;
  keysSave(net, k);
  Serial.printf("stored OTAA keys for %s\n", networkName(net));

  // If this is the active network, re-join immediately.
  Settings s = settingsLoad();
  if (s.activeNetwork == net) {
    Serial.println("re-joining active network...");
    Serial.println(loraJoin() ? "joined" : "join failed");
  }
  appReloadSettings(); // refresh the OLED
}

static void cmdKeys() {
  Settings s = settingsLoad();
  NetworkId net = (NetworkId)s.activeNetwork;
  NetworkKeys k = keysLoad(net);
  if (!keysValid(k)) {
    Serial.printf("no valid keys for %s\n", networkName(net));
    return;
  }
  char j[24], d[24];
  snprintf(j, sizeof(j), "%016llX", (unsigned long long)k.joinEUI);
  snprintf(d, sizeof(d), "%016llX", (unsigned long long)k.devEUI);
  Serial.printf("network : %s\n", networkName(net));
  Serial.printf("joinEUI : %s\n", j);
  Serial.printf("devEUI  : %s\n", d);
  Serial.println(F("appKey  : (stored, hidden)"));
}

static void cmdClear() {
  Serial.println(F("clearing persisted session..."));
  loraClearSession();
  Serial.println(loraIsJoined() ? "re-joined" : "re-join failed");
  appReloadSettings(); // refresh the OLED
}

static void handleCommand(char* line) {
  char* cmd = strtok(line, " ");
  if (!cmd) return;
  if (strcasecmp(cmd, "help") == 0 || strcmp(cmd, "?") == 0) { printHelp(); return; }
  if (strcasecmp(cmd, "status") == 0)   { printStatus(); return; }
  if (strcasecmp(cmd, "send") == 0)     { appSendCycle(); return; }
  if (strcasecmp(cmd, "sleep") == 0)    { appGoToSleep(); return; }
  if (strcasecmp(cmd, "mode") == 0)    { cmdMode(); return; }
  if (strcasecmp(cmd, "interval") == 0) { cmdInterval(); return; }
  if (strcasecmp(cmd, "window") == 0)   { cmdWindow(); return; }
  if (strcasecmp(cmd, "paoff") == 0)    { cmdPaoff(); return; }
  if (strcasecmp(cmd, "duty") == 0)     { cmdDuty(); return; }
  if (strcasecmp(cmd, "oled") == 0)     { cmdOled(); return; }
  if (strcasecmp(cmd, "wifipass") == 0) { cmdWifipass(); return; }
  if (strcasecmp(cmd, "prof") == 0)     { cmdProf(); return; }
  if (strcasecmp(cmd, "net") == 0)      { cmdNet(); return; }
  if (strcasecmp(cmd, "oaa") == 0)      { cmdOaa(); return; }
  if (strcasecmp(cmd, "keys") == 0)     { cmdKeys(); return; }
  if (strcasecmp(cmd, "clear") == 0)    { cmdClear(); return; }
  Serial.printf("unknown command '%s' - type 'help'\n", cmd);
}

// --- Public API ------------------------------------------------------------
void serialInit() {
  Serial.begin(115200);
  delay(300);
  Serial.println();
  Serial.println(F("=== LoRaWAN sensor ==="));
  Serial.println(F("type 'help' for commands"));
}

void serialPoll() {
  while (Serial.available()) {
    char c = (char)Serial.read();
    if (c == '\n' || c == '\r') {
      if (lineIdx > 0) {
        lineBuf[lineIdx] = '\0';
        handleCommand(lineBuf);
        lineIdx = 0;
      }
    } else if (lineIdx < sizeof(lineBuf) - 1) {
      lineBuf[lineIdx++] = c;
    }
    // Over-long lines are truncated (no crash).
  }
}