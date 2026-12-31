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

// Decode the 6-byte sensor uplink payload (layout documented in config.h) into a
// human-readable string. Returns false for anything that is not the expected
// sensor frame (e.g. a downlink or a differently-sized payload).
static bool decodeSensorPayload(const uint8_t* d, uint8_t len, String& out) {
  if (len != PAYLOAD_LEN) return false;
  int16_t  tempT = (int16_t)(((uint16_t)d[0] << 8) | d[1]);
  uint16_t humT  = ((uint16_t)d[2] << 8) | d[3];
  uint16_t batMv = ((uint16_t)d[4] << 8) | d[5];
  out  = String(tempT / 10.0f, 1); out += " C  ";
  out += String(humT / 10.0f, 1);  out += " %  ";
  out += String(batMv);            out += " mV";
  return true;
}

static String buildPage() {
  AppStats   st = appGetStats();
  Settings   s  = settingsLoad();
  ProfileCfg pc = profileLoad(s.mode);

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
  p += ".frames{background:#1e293b;border:1px solid #334155;border-radius:10px;padding:12px;margin-bottom:16px;}";
  p += ".frame{font-family:ui-monospace,Consolas,monospace;font-size:12px;padding:4px 6px;border-radius:6px;margin-top:4px;background:#0f172a;display:flex;gap:8px;align-items:center;flex-wrap:wrap;}";
  p += ".frame .dir{font-weight:700;min-width:26px;}";
  p += ".frame.tx .dir{color:#22c55e;}.frame.rx .dir{color:#38bdf8;}";
  p += ".frame .hex{color:#e2e8f0;word-break:break-all;flex:1;}";
  p += ".frame .meta{color:#94a3b8;font-size:11px;}";
  p += ".frame .dec{color:#fbbf24;font-weight:600;}";
  p += "table{width:100%;border-collapse:collapse;}";
  p += "th,td{padding:6px;text-align:left;font-size:13px;border-bottom:1px solid #334155;}";
  p += "th{color:#94a3b8;font-size:11px;text-transform:uppercase;letter-spacing:.05em;}";
  p += "td select{margin:0;}";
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
    else if (note == "sleeping") p += "Production mode saved. The device deep sleeps in ~30 s - switch back to dev or demo to cancel.";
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

  // Live LoRa frame monitor (gated by the active profile's 'monitor' toggle).
  p += "<div class='frames'><h2>Live LoRa frames</h2>";
  if (pc.monitor) {
    p += "<p class='hint'>Uplink (TX) and downlink (RX) frames, newest first. Uplinks are decoded (temperature / humidity / battery). Refreshes every 2 s.</p>";
    p += "<div id='frameList'><div class='hint'>Loading...</div></div>";
  } else {
    p += "<p class='hint'>Frame monitoring is off for the active profile - enable it under Profile features below.</p>";
  }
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
  p += "<option value='production'"; if (s.mode == MODE_PRODUCTION) p += " selected"; p += ">Production (deep sleep)</option>";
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

  p += "<label>OTAA keys (leave blank to keep current)</label>";
  p += "<div class='row'><div>";
  p += "<input type='text' name='joinEUI' placeholder='JoinEUI (16 hex)' maxlength='16' spellcheck='false'>";
  p += "</div><div>";
  p += "<input type='text' name='devEUI' placeholder='DevEUI (16 hex)' maxlength='16' spellcheck='false'>";
  p += "</div></div>";
  p += "<input type='text' name='appKey' placeholder='AppKey (32 hex)' maxlength='32' spellcheck='false' style='margin-top:8px'>";

  p += "<button type='submit'>Save settings</button>";
  p += "</form>";

  // Per-profile feature configuration (OLED / portal / sleep / monitor).
  p += "<form method='POST' action='/profsave'>";
  p += "<h2>Profile features</h2>";
  p += "<p class='hint'>Feature toggles per profile. The active profile applies immediately; others take effect when selected.</p>";
  p += "<table>";
  p += "<tr><th>Profile</th><th>OLED</th><th>Portal</th><th>Sleep cycle</th><th>Frame monitor</th></tr>";
  const uint8_t profModes[3] = { MODE_DEV, MODE_DEMO, MODE_PRODUCTION };
  const char*   profNames[3] = { "dev", "demo", "production" };
  const char*   profLabels[3] = { "Dev (exhaustive)", "Demo (portal)", "Production (deep sleep)" };
  for (int i = 0; i < 3; i++) {
    ProfileCfg c = profileLoad(profModes[i]);
    p += "<tr><td>"; p += profLabels[i]; p += "</td>";
    p += "<td><select name='"; p += profNames[i]; p += "_oled'>";
    p += "<option value='off'";    if (c.oledMode == OLED_OFF)    p += " selected"; p += ">off</option>";
    p += "<option value='uplink'"; if (c.oledMode == OLED_UPLINK) p += " selected"; p += ">uplink</option>";
    p += "<option value='always'"; if (c.oledMode == OLED_ALWAYS) p += " selected"; p += ">always</option>";
    p += "</select></td>";
    p += "<td><select name='"; p += profNames[i]; p += "_portal'>";
    p += "<option value='on'";  if (c.portal)     p += " selected"; p += ">on</option>";
    p += "<option value='off'"; if (!c.portal)    p += " selected"; p += ">off</option>";
    p += "</select></td>";
    p += "<td><select name='"; p += profNames[i]; p += "_sleep'>";
    p += "<option value='on'";  if (c.sleepCycle) p += " selected"; p += ">on</option>";
    p += "<option value='off'"; if (!c.sleepCycle) p += " selected"; p += ">off</option>";
    p += "</select></td>";
    p += "<td><select name='"; p += profNames[i]; p += "_monitor'>";
    p += "<option value='on'";  if (c.monitor)    p += " selected"; p += ">on</option>";
    p += "<option value='off'"; if (!c.monitor)   p += " selected"; p += ">off</option>";
    p += "</select></td></tr>";
  }
  p += "</table>";
  p += "<button type='submit'>Save profiles</button>";
  p += "</form>";

  // Quick actions.
  p += "<form method='POST' action='/send' style='display:inline-block;margin-right:10px'>";
  p += "<button type='submit'>Send uplink now</button>";
  p += "</form>";

  // Deep-sleep confirmation + live frame polling.
  p += "<script>";
  p += "var curMode='"; p += modeName(s.mode); p += "';";
  p += "var monOn=";    p += pc.monitor ? "true" : "false"; p += ";";
  p += "var saveForm=document.querySelector(\"form[action='/save']\");";
  p += "if(saveForm){saveForm.addEventListener('submit',function(e){";
  p += "  var m=saveForm.querySelector(\"select[name='mode']\").value;";
  p += "  if(m==='production'&&m!==curMode&&!confirm('Production mode: after a 30 s grace period the device deep sleeps, cuts the WiFi portal and blanks the OLED. Switch back to dev/demo within 30 s to cancel. Continue?')){e.preventDefault();}";
  p += "});}";
  p += "function pollFrames(){if(!monOn)return;";
  p += "  fetch('/frames').then(function(r){return r.json();}).then(function(d){";
  p += "    var el=document.getElementById('frameList');if(!el)return;";
  p += "    var fs=d.frames||[];var html='';";
  p += "    if(!fs.length){html='<div class=\"hint\">No frames logged yet.</div>';}";
  p += "    else{for(var i=fs.length-1;i>=0;i--){var f=fs[i];";
  p += "      var dir=(f.dir==='tx')?'TX':'RX';var cls=(f.dir==='tx')?'tx':'rx';";
  p += "      var meta=f.len+'B'+((f.res>0)?(' RX'+f.res):'')+((typeof f.age==='number')?(' - '+f.age+'s ago'):'');";
  p += "      html+='<div class=\"frame '+cls+'\"><span class=\"dir\">'+dir+'</span>';";
  p += "      if(f.decoded){html+='<span class=\"dec\">'+f.decoded+'</span>';}";
  p += "      html+='<span class=\"hex\">'+f.data+'</span>'";
  p += "        +'<span class=\"meta\">'+meta+'</span></div>';}}";
  p += "    el.innerHTML=html;}).catch(function(){});}";
  p += "pollFrames();setInterval(pollFrames,2000);";
  p += "</script>";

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

// Live LoRa frame log as JSON, for the portal's monitor (gated by profile.monitor).
static void handleFrames() {
  Settings s = settingsLoad();
  ProfileCfg pc = profileLoad(s.mode);
  String j;
  j += "{\"monitor\":"; j += pc.monitor ? "true" : "false";
  j += ",\"frames\":[";
  size_t n = loraFrameCount();
  for (size_t i = 0; i < n; i++) {
    FrameInfo f;
    if (!loraFrameGet(i, f)) continue;
    if (i) j += ",";
    j += "{\"ts\":"; j += f.ts;
    j += ",\"dir\":\""; j += f.downlink ? "rx" : "tx";
    j += "\",\"len\":"; j += f.len;
    j += ",\"res\":";  j += f.result;
    uint32_t ageMs = (f.ts <= millis()) ? (millis() - f.ts) : 0;
    j += ",\"age\":";  j += (uint32_t)(ageMs / 1000);
    if (!f.downlink) {
      String dec;
      if (decodeSensorPayload(f.data, f.len, dec)) { j += ",\"decoded\":\""; j += dec; j += "\""; }
    }
    j += ",\"data\":\"";
    for (uint8_t k = 0; k < f.len; k++) {
      char hex[3];
      snprintf(hex, sizeof(hex), "%02X", f.data[k]);
      j += hex;
    }
    j += "\"}";
  }
  j += "]}";
  server.send(200, "application/json", j);
}

static void handleSave() {
  Settings s = settingsLoad();
  bool anyBad = false;
  bool netChanged = false;
  bool keysUpdated = false;
  bool modeChanged = false;

  if (server.hasArg("mode")) {
    uint8_t m;
    if (modeFromName(server.arg("mode").c_str(), m)) {
      if (m != s.mode) { s.mode = m; modeChanged = true; }
    } else anyBad = true;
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
  appReloadSettings(); // apply interval/window/mode/profile features to the running session

  ProfileCfg pc = profileLoad(s.mode);
  const char* note;
  if (modeChanged && pc.sleepCycle) {
    // Switched into a sleep profile: defer the deep sleep by the grace period so
    // this redirect reaches the browser and the user can still switch back.
    note = "sleeping";
    appRequestSleep();
  } else {
    if (modeChanged) appCancelSleep(); // switched away from a sleep profile: cancel a pending sleep
    if (keysUpdated || netChanged) {
      note = "joined";
      Serial.println("[portal] re-joining after settings change");
      loraJoin();
    } else if (anyBad) {
      note = "badargs";
    } else {
      note = "saved";
    }
  }

  server.sendHeader("Location", String("/?note=") + note);
  server.send(303, "text/plain", "");
}

static void handleSend() {
  appSendCycle();
  server.sendHeader("Location", "/?note=sent");
  server.send(303, "text/plain", "");
}

static bool parseOnOff(const String& v, bool& out) {
  if (v == "on")  { out = true;  return true; }
  if (v == "off") { out = false; return true; }
  return false;
}
static bool parseOledMode(const String& v, uint8_t& out) {
  if (v == "off")    { out = OLED_OFF;    return true; }
  if (v == "uplink") { out = OLED_UPLINK; return true; }
  if (v == "always") { out = OLED_ALWAYS; return true; }
  return false;
}

// Save the four feature toggles for each profile (dev / demo / production).
static void handleProfSave() {
  const uint8_t modes[3] = { MODE_DEV, MODE_DEMO, MODE_PRODUCTION };
  const char*   names[3] = { "dev", "demo", "production" };
  bool anyBad = false;
  for (int i = 0; i < 3; i++) {
    ProfileCfg c = profileLoad(modes[i]);
    bool changed = false;
    uint8_t om;
    bool b;
    String key = String(names[i]) + "_oled";
    if (server.hasArg(key) && parseOledMode(server.arg(key), om)) { c.oledMode = om; changed = true; }
    key = String(names[i]) + "_portal";
    if (server.hasArg(key) && parseOnOff(server.arg(key), b)) { c.portal = b; changed = true; }
    key = String(names[i]) + "_sleep";
    if (server.hasArg(key) && parseOnOff(server.arg(key), b)) { c.sleepCycle = b; changed = true; }
    key = String(names[i]) + "_monitor";
    if (server.hasArg(key) && parseOnOff(server.arg(key), b)) { c.monitor = b; changed = true; }
    if (changed) profileSave(modes[i], c); else anyBad = true;
  }
  appReloadSettings(); // apply to the running session if the active profile changed
  server.sendHeader("Location", anyBad ? "/?note=badargs" : "/?note=saved");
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
  // WPA2-protect the AP so only someone who knows the password (set over serial
  // 'wifipass') can join and tamper with it. Captive-portal detection still works.
  char apPass[64];
  portalPassLoad(apPass, sizeof(apPass));
  if (!WiFi.softAP(ssid, apPass)) {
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
  server.on("/frames", HTTP_GET, handleFrames);
  server.on("/profsave", HTTP_POST, handleProfSave);
  server.on("/favicon.ico", HTTP_GET, []() { server.send(204, "image/x-icon", ""); });
  server.onNotFound(handleNotFound);

  server.begin();
  portalOn = true;
  Serial.printf("[portal] AP '%s' up at %s (WPA2)\n", ssid, WiFi.softAPIP().toString().c_str());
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