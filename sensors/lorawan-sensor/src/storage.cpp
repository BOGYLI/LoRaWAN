#include "storage.h"
#include "config.h"
#include <Preferences.h>
#include <string.h>
#include <stdio.h>

static Preferences prefs;
static bool prefsReady = false;

bool storageInit() {
  if (prefsReady) return true;
  prefsReady = prefs.begin("lw", false); // read/write
  if (!prefsReady) {
    Serial.println("[storage] FAILED to open NVS namespace 'lw'");
  }
  return prefsReady;
}

Settings settingsLoad() {
  Settings s;
  if (!prefsReady) {
    s.activeNetwork = NET_TTN;
    s.intervalS = DEFAULT_INTERVAL_S;
    s.windowS = DEFAULT_WINDOW_S;
    s.mode = DEFAULT_MODE;
    s.paOffsetDb = (int8_t)LORA_PA_OFFSET_DBM;
    s.dutyCycle = DEFAULT_DUTY_CYCLE;
    return s;
  }
  s.activeNetwork = prefs.getUChar("net", NET_TTN);
  s.intervalS     = prefs.getUInt("interval", DEFAULT_INTERVAL_S);
  s.windowS       = prefs.getUInt("window", DEFAULT_WINDOW_S);
  s.mode          = prefs.getUChar("mode", DEFAULT_MODE);
  s.paOffsetDb    = prefs.getChar("paoff", (char)LORA_PA_OFFSET_DBM);
  s.dutyCycle     = prefs.getBool("duty", DEFAULT_DUTY_CYCLE);
  return s;
}

void settingsSave(const Settings& s) {
  if (!prefsReady) return;
  prefs.putUChar("net", s.activeNetwork);
  prefs.putUInt("interval", s.intervalS);
  prefs.putUInt("window", s.windowS);
  prefs.putUChar("mode", s.mode);
  prefs.putChar("paoff", (char)s.paOffsetDb);
  prefs.putBool("duty", s.dutyCycle);
}

ProfileCfg profileLoad(uint8_t mode) {
  ProfileCfg c;
  if (mode > MODE_PRODUCTION) mode = MODE_DEV;
  if (prefsReady) {
    char key[16];
    snprintf(key, sizeof(key), "prof%d", (int)mode);
    if (prefs.getBytes(key, &c, sizeof(c)) == sizeof(c)) return c;
  }
  // Built-in defaults (see config.h).
  switch (mode) {
    case MODE_DEMO:
      c.oledMode = OLED_OFF;    c.portal = true;  c.sleepCycle = false; c.monitor = true;
      break;
    case MODE_PRODUCTION:
      c.oledMode = OLED_OFF;    c.portal = false; c.sleepCycle = true;  c.monitor = false;
      break;
    default:
      c.oledMode = OLED_ALWAYS; c.portal = true;  c.sleepCycle = false; c.monitor = true;
      break;
  }
  return c;
}

void profileSave(uint8_t mode, const ProfileCfg& c) {
  if (!prefsReady) return;
  char key[16];
  snprintf(key, sizeof(key), "prof%d", (int)mode);
  prefs.putBytes(key, &c, sizeof(c));
}

bool portalPassLoad(char* out, size_t outLen) {
  uint8_t buf[80];
  if (!prefsReady) {
    snprintf(out, outLen, "%s", PORTAL_AP_PASS_DEFAULT);
    return false;
  }
  size_t n = prefs.getBytes("apPass", buf, sizeof(buf) - 1);
  if (n == 0) {
    snprintf(out, outLen, "%s", PORTAL_AP_PASS_DEFAULT);
    return false;
  }
  buf[n] = '\0';
  snprintf(out, outLen, "%s", (char*)buf);
  return true;
}

void portalPassSave(const char* pass) {
  if (!prefsReady) return;
  prefs.putBytes("apPass", pass, strlen(pass));
}

uint32_t uplinkTotalLoad() {
  if (!prefsReady) return 0;
  return prefs.getUInt("uplTotal", 0);
}

void uplinkTotalSave(uint32_t total) {
  if (!prefsReady) return;
  prefs.putUInt("uplTotal", total);
}

static void netKey(NetworkId net, const char* suffix, char* out, size_t outLen) {
  snprintf(out, outLen, "%s_%s", networkName(net), suffix);
}

NetworkKeys keysLoad(NetworkId net) {
  NetworkKeys k;
  memset(&k, 0, sizeof(k));
  if (!prefsReady) return k;

  char key[16];
  netKey(net, "keys", key, sizeof(key));
  size_t n = prefs.getBytes(key, &k, sizeof(k));
  // getBytes returns bytes read, or 0 when the key is missing / buffer too small.
  if (n == sizeof(k)) k.hasKeys = true;
  return k;
}

void keysSave(NetworkId net, const NetworkKeys& k) {
  if (!prefsReady) return;
  char key[16];
  netKey(net, "keys", key, sizeof(key));
  prefs.putBytes(key, &k, sizeof(k));
}

bool blobLoad(NetworkId net, const char* tag, uint8_t* buf, size_t maxLen, size_t& outLen) {
  outLen = 0;
  if (!prefsReady) return false;
  char key[16];
  netKey(net, tag, key, sizeof(key));
  size_t n = prefs.getBytes(key, buf, maxLen);
  if (n > 0 && n <= maxLen) {
    outLen = n;
    return true;
  }
  return false;
}

bool blobSave(NetworkId net, const char* tag, const uint8_t* buf, size_t len) {
  if (!prefsReady) return false;
  char key[16];
  netKey(net, tag, key, sizeof(key));
  return prefs.putBytes(key, buf, len) == len;
}

void blobErase(NetworkId net, const char* tag) {
  if (!prefsReady) return;
  char key[16];
  netKey(net, tag, key, sizeof(key));
  prefs.remove(key);
}

const char* networkName(NetworkId net) {
  return (net == NET_CS) ? "cs" : "ttn";
}

bool networkFromName(const char* name, NetworkId& out) {
  if (strcasecmp(name, "ttn") == 0) { out = NET_TTN; return true; }
  if (strcasecmp(name, "cs") == 0 || strcasecmp(name, "chirpstack") == 0) { out = NET_CS; return true; }
  return false;
}

const char* modeName(uint8_t mode) {
  switch (mode) {
    case MODE_DEMO:  return "demo";
    case MODE_PRODUCTION: return "production";
    default:         return "dev";
  }
}

bool modeFromName(const char* name, uint8_t& out) {
  if (strcasecmp(name, "dev") == 0)   { out = MODE_DEV;   return true; }
  if (strcasecmp(name, "demo") == 0)  { out = MODE_DEMO;  return true; }
  if (strcasecmp(name, "production") == 0 || strcasecmp(name, "power") == 0 ||
      strcasecmp(name, "powersave") == 0) {
    out = MODE_PRODUCTION; return true;
  }
  return false;
}

bool keysValid(const NetworkKeys& k) {
  if (!k.hasKeys) return false;
  // AppKey must be non-zero, and at least one EUI must be set.
  bool appZero = true;
  for (int i = 0; i < 16; i++) if (k.appKey[i]) { appZero = false; break; }
  if (appZero) return false;
  if (k.joinEUI == 0 && k.devEUI == 0) return false;
  return true;
}