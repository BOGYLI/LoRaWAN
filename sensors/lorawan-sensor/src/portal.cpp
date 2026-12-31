#include "portal.h"
#include "config.h"
#include "storage.h"
#include "app.h"
#include "lora.h"
#include "sensors.h"
#include <WiFi.h>
#include <WebServer.h>
#include <DNSServer.h>
#include <string.h>
#include <stdlib.h>
#include <ctype.h>

static WebServer  server(80);
static DNSServer  dnsServer;
static bool       portalOn = false;

// --- Hex parsing helpers (mirror the serial console's validators) ----------
static bool parseEui(const char* s, uint64_t& out) {
  if (strlen(s) != 16) return false;
  for (int i = 0; i < 16; i++) if (!isxdigit((unsigned char)s[i])) return false;
  out = strtoull(s, nullptr, 16);
  return true;
}

static bool parseAppKey(const char* s, uint8_t* out) {
  if (strlen(s) != 32) return false;
  for (int i = 0; i < 32; i++) if (!isxdigit((unsigned char)s[i])) return false;
  for (int i = 0; i < 16; i++) {
    char pair[3] = { s[2 * i], s[2 * i + 1], '\0' };
    out[i] = (uint8_t)strtol(pair, nullptr, 16);
  }
  return true;
}

// --- Page rendering --------------------------------------------------------
static void addStat(String& p, const char* label, const String& value) {
  p += "<div class='card'><div class='k'>";
  p += label;
  p += "</div><div class='v'>";
  p += value;
  p += "</div></div>";
}

static const char* resultText(const AppStats& st) {
  if (!st.sentOnce)            return "idle";
  if (st.lastResult == 0)      return "sent";
  if (st.lastResult == 1)      return "sent + RX1";
  if (st.lastResult == 2)      return "sent + RX2";
  return "error";
}

static String buildPage() {
  AppStats st = appGetStats();
  Settings s  = settingsLoad();

  String p;
  p.reserve(4500);
  p += "<!DOCTYPE html><html><head>";
  p += "<meta charset='utf-8'>";
  p += "<meta name='viewport' content='width=device-width, initial-scale=1'>";
  p += "<title>LoRaWAN Sensor</title>";
  p += "<style>";
  p += "body{font-family:system-ui,Segoe UI,Roboto,sans-serif;background:#0f172a;color:#e2e8f0;margin:0;padding:16px;}";
  p += "header{display:flex;align-items:center;gap:12px;margin-bottom:14px;flex-wrap:wrap;}";
  p += "h1{font-size:20px;margin:0;}";
  p += ".badge{background:#1e293b;border:1px solid #334155;border-radius:8px;padding:4px 10px;font-weight:600;}";
  p += ".dot{display:inline-block;width:10px;height:10px;border-radius:50%;margin-right:6px;}";
  p += ".on{background:#22c55e;}.off{background:#ef4444;}";
  p += ".grid{display:grid;grid-template-columns:repeat(auto-fill,minmax(130px,1fr));gap:10px;margin-bottom:18px;}";
  p += ".card{background:#1e293b;border:1px solid #334155;border-radius:10px;padding:10px;}";
  p += ".card .k{font-size:11px;color:#94a3b8;text-transform:uppercase;letter-spacing:.05em;}";
  p += ".card .v{font-size:17px;font-weight:600;margin-top:4px;word-break:break-word;}";
  p += "form{background:#1e293b;border:1px solid #334155;border-radius:10px;padding:16px;margin-bottom:16px;}";
  p += "h2{font-size:15px;margin:0 0 6px;}";
  p += ".hint{font-size:12px;color:#94a3b8;margin:0 0 10px;}";
  p += "label{display:block;font-size:12px;color:#94a3b8;margin:10px 0 4px;}";
  p += "input,select{width:100%;padding:8px;border-radius:8px;border:1px solid #334155;background:#0f172a;color:#e2e8f0;box-sizing:border-box;font-size:14px;}";
  p += ".row{display:flex;gap:10px;}.row>div{flex:1;}";
  p += "button{background:#2563eb;color:#fff;border:0;border-radius:8px;padding:10px 16px;font-weight:600;cursor:pointer;margin-top:14px;font-size:14px;}";
  p += "button.ghost{background:#334155;}";
  p += ".note{border-radius:8px;padding:10px;margin-bottom:14px;font-size:14px;}";
  p += ".note.ok{background:#14532d;border:1px solid #166534;}";
  p += ".note.err{background:#7f1d1d;border:1px solid #991b1b;}";
  p += "</style></head><body>";

  // Header: network + joined indicator.
  p += "<header><h1>LoRaWAN Sensor</h1>";
  p += "<span class='badge'>";
  p += st.joined ? "<span class='dot on'></span>" : "<span class='dot off'></span>";
  p += networkName(st.network);
  p += "</span>";
  p += "<span class='badge'>mode: ";
  p += modeName(st.mode);
  p += "</span>";
  p += "</header>";

  // Optional banner (set after save / send).
  if (server.hasArg("note")) {
    String note = server.arg("note");
    bool ok = (note != "keyerr" && note != "badargs");
    p += "<div class='note ";
    p += ok ? "ok" : "err";
    p += "'>";
    if (note == "saved")        p += "Settings saved.";
    else if (note == "joined")  p += "Settings saved and network re-joined.";
    else if (note == "sent")    p += "Uplink sent.";
    else if (note == "keyerr")  p += "OTAA keys rejected: joinEUI/devEUI must be 16 hex chars, appKey 32 hex chars.";
    else if (note == "badargs") p += "Some values were out of range and were not applied.";
    else                        p += note;
    p += "</div>";
  }

  // Live statistics.
  p += "<div class='grid'>";
  addStat(p, "Uplinks (boot)", String(st.bootUplinks));
  addStat(p, "Uplinks (total)", String(st.totalUplinks));
  addStat(p, "Battery", String(st.lastBatMv) + " mV / " + String(st.lastBatPct) + "%");
  addStat(p, "Temperature", String(st.lastTempT / 10.0f, 1) + " C");
  addStat(p, "Humidity", String(st.lastHumT / 10.0f, 1) + " %");
  addStat(p, "Last uplink", resultText(st));
  addStat(p, "Boots", String(st.bootCount));
  addStat(p, "Uptime", String(st.uptimeMs / 1000) + " s");
  addStat(p, "Free heap", String(st.freeHeap / 1024) + " KB");
  addStat(p, "Joined", st.joined ? "yes" : "no");
  p += "</div>";

  // Settings form.
  p += "<form method='POST' action='/save'>";
  p += "<h2>Configuration</h2>";
  p += "<p class='hint'>Changes are written to flash and applied immediately.</p>";

  p += "<div class='row'><div>";
  p += "<label>Operation mode</label>";
  p += "<select name='mode'>";
  p += "<option value='dev'"; if (s.mode == MODE_DEV)   p += " selected"; p += ">Dev (exhaustive)</option>";
  p += "<option value='demo'"; if (s.mode == MODE_DEMO)  p += " selected"; p += ">Demo (portal, screen off)</option>";
  p += "<option value='power'"; if (s.mode == MODE_POWER) p += " selected"; p += ">Power save (deep sleep)</option>";
  p += "</select>";
  p += "</div><div>";
  p += "<label>Network</label>";
  p += "<select name='network'>";
  p += "<option value='ttn'"; if (s.activeNetwork == NET_TTN) p += " selected"; p += ">The Things Network</option>";
  p += "<option value='cs'";  if (s.activeNetwork == NET_CS)  p += " selected"; p += ">ChirpStack</option>";
  p += "</select>";
  p += "</div></div>";

  p += "<div class='row'><div>";
  p += "<label>Interval (s)</label>";
  p += "<input type='number' name='interval' min='10' max='86400' value='" + String(s.intervalS) + "'>";
  p += "</div><div>";
  p += "<label>Boot window (s)</label>";
  p += "<input type='number' name='window' min='0' max='3600' value='" + String(s.windowS) + "'>";
  p += "</div></div>";

  p += "<div class='row'><div>";
  p += "<label>PA offset (dB)</label>";
  p += "<input type='number' name='paoff' min='0' max='25' value='" + String((int)s.paOffsetDb) + "'>";
  p += "</div><div>";
  p += "<label>Duty cycle</label>";
  p += "<select name='duty'>";
  p += "<option value='on'";  if (s.dutyCycle) p += " selected"; p += ">Enforce (1%)</option>";
  p += "<option value='off'"; if (!s.dutyCycle) p += " selected"; p += "Off</option>";
  p += "</select>";
  p += "</div></div>";

  p += "<label>OLED in power-save mode</label>";
  p += "<select name='oled'>";
  p += "<option value='off'";    if (s.oledMode == OLED_OFF)    p += " selected"; p += ">Dark</option>";
  p += "<option value='uplink'"; if (s.oledMode == OLED_UPLINK) p += " selected"; p += ">Light on uplink</option>";
  p += "</select>";

  p += "<label>OTAA keys (leave blank to keep current)</label>";
  p += "<div class='row'><div>";
  p += "<input type='text' name='joinEUI' placeholder='JoinEUI (16 hex)' maxlength='16' spellcheck='false'>";
  p += "</div><div>";
  p += "<input type='text' name='devEUI' placeholder='DevEUI (16 hex)' maxlength='16' spellcheck='false'>";
  p += "</div></div>";
  p += "<input type='text' name='appKey' placeholder='AppKey (32 hex)' maxlength='32' spellcheck='false' style='margin-top:8px'>";

  p += "<button type='submit'>Save settings</button>";
  p += "</form>";

  // Quick actions.
  p += "<form method='POST' action='/send' style='display:inline-block;margin-right:10px'>";
  p += "<button type='submit'>Send uplink now</button>";
  p += "</form>";

  p += "</body></html>";
  return p;
}

// --- Request handlers ------------------------------------------------------
static void handleRoot() {
  server.send(200, "text/html", buildPage());
}

static void handleStatus() {
  AppStats st = appGetStats();
  String j;
  j += "{\"network\":\""; j += networkName(st.network);
  j += "\",\"joined\":";  j += st.joined ? "true" : "false";
  j += ",\"mode\":\"";    j += modeName(st.mode);
  j += "\",\"bootCount\":";   j += st.bootCount;
  j += ",\"bootUplinks\":";   j += st.bootUplinks;
  j += ",\"totalUplinks\":";  j += st.totalUplinks;
  j += ",\"sentOnce\":";      j += st.sentOnce ? "true" : "false";
  j += ",\"lastResult\":";    j += st.lastResult;
  j += ",\"tempC\":";         j += String(st.lastTempT / 10.0f, 1);
  j += ",\"humPct\":";        j += String(st.lastHumT / 10.0f, 1);
  j += ",\"batMv\":";         j += st.lastBatMv;
  j += ",\"batPct\":";        j += st.lastBatPct;
  j += ",\"uptimeMs\":";      j += st.uptimeMs;
  j += ",\"freeHeap\":";      j += st.freeHeap;
  j += "}";
  server.send(200, "application/json", j);
}

static void handleSave() {
  Settings s = settingsLoad();
  bool anyBad = false;
  bool netChanged = false;
  bool keysUpdated = false;

  if (server.hasArg("mode")) {
    uint8_t m;
    if (modeFromName(server.arg("mode").c_str(), m)) s.mode = m; else anyBad = true;
  }
  if (server.hasArg("network")) {
    NetworkId n;
    if (networkFromName(server.arg("network").c_str(), n)) {
      if (n != s.activeNetwork) { s.activeNetwork = n; netChanged = true; }
    } else anyBad = true;
  }
  if (server.hasArg("interval")) {
    long v = server.arg("interval").toInt();
    if (v >= (long)MIN_INTERVAL_S && v <= (long)MAX_INTERVAL_S) s.intervalS = (uint32_t)v;
    else anyBad = true;
  }
  if (server.hasArg("window")) {
    long v = server.arg("window").toInt();
    if (v >= 0 && v <= (long)MAX_WINDOW_S) s.windowS = (uint32_t)v;
    else anyBad = true;
  }
  if (server.hasArg("paoff")) {
    long v = server.arg("paoff").toInt();
    if (v >= MIN_PA_OFFSET_DBM && v <= MAX_PA_OFFSET_DBM) {
      s.paOffsetDb = (int8_t)v;
      loraSetPaOffset(s.paOffsetDb);
    } else anyBad = true;
  }
  if (server.hasArg("duty")) {
    s.dutyCycle = (server.arg("duty") == "on");
    loraSetDutyCycle(s.dutyCycle);
  }
  if (server.hasArg("oled")) {
    s.oledMode = (server.arg("oled") == "uplink") ? OLED_UPLINK : OLED_OFF;
  }

  // Optional OTAA key update (only when all three fields are filled).
  String j = server.arg("joinEUI");
  String d = server.arg("devEUI");
  String a = server.arg("appKey");
  if (j.length() || d.length() || a.length()) {
    if (j.length() == 16 && d.length() == 16 && a.length() == 32) {
      NetworkId net = (NetworkId)s.activeNetwork;
      NetworkKeys k;
      memset(&k, 0, sizeof(k));
      if (parseEui(j.c_str(), k.joinEUI) && parseEui(d.c_str(), k.devEUI) &&
          parseAppKey(a.c_str(), k.appKey)) {
        k.hasKeys = true;
        keysSave(net, k);
        keysUpdated = true;
      } else anyBad = true;
    } else anyBad = true;
  }

  settingsSave(s);
  appReloadSettings(); // apply interval/window/mode/oled to the running session

  const char* note;
  if (keysUpdated || netChanged) {
    note = "joined";
    Serial.println("[portal] re-joining after settings change");
    loraJoin();
  } else if (anyBad) {
    note = "badargs";
  } else {
    note = "saved";
  }

  server.sendHeader("Location", String("/?note=") + note);
  server.send(303, "text/plain", "");
}

static void handleSend() {
  appSendCycle();
  server.sendHeader("Location", "/?note=sent");
  server.send(303, "text/plain", "");
}

// Captive-portal behaviour: any unknown host/path (OS portal-detection probes)
// is redirected to the config page so the interface pops up automatically.
static void handleNotFound() {
  server.sendHeader("Location", String("http://") + WiFi.softAPIP().toString() + "/");
  server.send(302, "text/plain", "");
}

// --- Public API ------------------------------------------------------------
bool portalInit() {
  if (portalOn) return true;

  // Unique SSID derived from the MAC so several sensors stay distinguishable.
  uint64_t mac = ESP.getEfuseMac();
  char ssid[24];
  snprintf(ssid, sizeof(ssid), "LoRaWAN-%06llX", (unsigned long long)(mac & 0xFFFFFF));

  WiFi.mode(WIFI_AP);
  if (!WiFi.softAP(ssid)) {
    Serial.println("[portal] WiFi softAP failed");
    return false;
  }
  WiFi.softAPConfig(IPAddress(192, 168, 4, 1), IPAddress(192, 168, 4, 1), IPAddress(255, 255, 255, 0));

  // DNS catch-all: every hostname resolves to the AP IP, so captive-portal
  // detection probes are answered by the web server.
  dnsServer.start(53, "*", WiFi.softAPIP());

  server.on("/", HTTP_GET, handleRoot);
  server.on("/save", HTTP_POST, handleSave);
  server.on("/send", HTTP_POST, handleSend);
  server.on("/status", HTTP_GET, handleStatus);
  server.on("/favicon.ico", HTTP_GET, []() { server.send(204, "image/x-icon", ""); });
  server.onNotFound(handleNotFound);

  server.begin();
  portalOn = true;
  Serial.printf("[portal] AP '%s' up at %s\n", ssid, WiFi.softAPIP().toString().c_str());
  return true;
}

bool portalActive() {
  return portalOn;
}

void portalPoll() {
  if (!portalOn) return;
  dnsServer.processNextRequest();
  server.handleClient();
}

void portalStop() {
  if (!portalOn) return;
  server.close();
  dnsServer.stop();
  WiFi.softAPdisconnect(true);
  WiFi.mode(WIFI_OFF);
  portalOn = false;
  Serial.println("[portal] stopped");
}