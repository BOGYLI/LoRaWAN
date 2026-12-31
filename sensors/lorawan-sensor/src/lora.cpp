#include "lora.h"
#include "config.h"
#include <RadioLib.h>
#include <SPI.h>
#include <string.h>

// TTN's join server rejects a JoinRequest whose DevNonce is not greater than the
// last one it recorded for the device (LoRaWAN 1.0.x replay protection). After a
// session clear, beginOTAA() resets the nonce to 0, so the fresh join would send
// DevNonce=0000 and be rejected -> -1116 (NO_JOIN_ACCEPT). devNonce is protected
// inside RadioLib, so a thin subclass exposes seeding.
class LoRaWANNodeSeeded : public LoRaWANNode {
public:
  using LoRaWANNode::LoRaWANNode;
  // Assign a random DevNonce (1..0xFFFF) if none is set; return the value in use.
  uint16_t seedDevNonce() {
    if (devNonce == 0) {
      devNonce = (uint16_t)random(1, 0x10000);
    }
    return devNonce;
  }
  // On the session-restore path RadioLib never assigns a local uplink data rate:
  // createSession() (the only place that computes a default DR) runs on fresh joins
  // and merely sends it via a MAC command. channels[UPLINK].dr therefore stays
  // UNUSED(15), and transmitUplink()/getMaxPayloadLen() index band->dataRates[15],
  // out of bounds for EU868 -> garbage (zero) bandwidth -> IntegerDivideByZero.
  // Assign the mid-range DR RadioLib would otherwise pick at join time.
  void ensureUplinkDataRate() {
    if (channels[RADIOLIB_LORAWAN_UPLINK].dr != RADIOLIB_LORAWAN_DATA_RATE_UNUSED) {
      return;
    }
    uint8_t drUp;
    if (band->bandType == RADIOLIB_LORAWAN_BAND_DYNAMIC) {
      drUp = (band->txFreqs[0].drMin + band->txFreqs[0].drMax + 1) / 2;
    } else {
      drUp = (band->txSpans[0].drMin + band->txSpans[0].drMax + 1) / 2;
    }
    channels[RADIOLIB_LORAWAN_UPLINK].dr = drUp;
  }
};

// --- Radio objects ---------------------------------------------------------
// Use the Module(cs, irq, rst, gpio, SPIClass&) constructor so the HAL keeps
// initInterface=false; we begin SPI ourselves with the Heltec V4 pins below.
// (The default 4-arg constructor would reset SPI to default pins in spiBegin.)
static Module            loraModule(LORA_NSS, LORA_DIO1, LORA_RST, LORA_BUSY, SPI);
static SX1262            radio(&loraModule);
static LoRaWANNodeSeeded node(&radio, &EU868, LORAWAN_SUBBAND);

// RAM mirrors of the RadioLib persistence / session buffers. The store/restore
// callbacks move data between these and the node's internal buffers; NVS blob
// functions move data between these and flash.
static uint8_t persistBuf[RADIOLIB_LORAWAN_PERSISTENCE_BUF_SIZE];
static uint8_t sessionBuf[RADIOLIB_LORAWAN_SESSION_BUF_SIZE];

static NetworkId activeNet = NET_TTN;

// --- Persistence / session callbacks ---------------------------------------
static void storePersistCb(uint8_t* buf, size_t len) {
  if (len > sizeof(persistBuf)) len = sizeof(persistBuf);
  memcpy(persistBuf, buf, len);
}
static void restorePersistCb(uint8_t* buf, size_t len) {
  if (len > sizeof(persistBuf)) len = sizeof(persistBuf);
  memcpy(buf, persistBuf, len);
}
static void storeSessionCb(uint8_t* buf, size_t len) {
  if (len > sizeof(sessionBuf)) len = sizeof(sessionBuf);
  memcpy(sessionBuf, buf, len);
}
static void restoreSessionCb(uint8_t* buf, size_t len) {
  if (len > sizeof(sessionBuf)) len = sizeof(sessionBuf);
  memcpy(buf, sessionBuf, len);
}

// --- Live frame monitor ----------------------------------------------------
// RAM-only ring buffer of recent uplink/downlink frames, surfaced by the web
// portal's /frames endpoint. Gated by the per-profile 'monitor' toggle.
static FrameInfo frameLog[LORA_FRAME_LOG_SIZE];
static size_t    frameCount = 0;
static size_t    frameHead  = 0;
static bool      frameLogOn = true;
// Scratch buffer for a captured downlink payload (max LoRaWAN payload + NUL).
static uint8_t   downBuf[RADIOLIB_LORAWAN_MAX_PAYLOAD_SIZE + 1];

void loraSetFrameLog(bool enabled) { frameLogOn = enabled; }

void loraLogFrame(bool downlink, const uint8_t* data, size_t len, int16_t result) {
  if (!frameLogOn || !data) return;
  FrameInfo& f = frameLog[frameHead];
  f.ts       = millis();
  f.downlink = downlink;
  f.len      = (len > LORA_FRAME_DATA_MAX) ? LORA_FRAME_DATA_MAX : (uint8_t)len;
  memcpy(f.data, data, f.len);
  f.result   = result;
  frameHead  = (frameHead + 1) % LORA_FRAME_LOG_SIZE;
  if (frameCount < LORA_FRAME_LOG_SIZE) frameCount++;
}

size_t loraFrameCount() { return frameCount; }

bool loraFrameGet(size_t idx, FrameInfo& out) {
  if (idx >= frameCount) return false;
  // frameHead points at the next write slot; idx 0 is the oldest retained frame.
  size_t pos = (frameHead + LORA_FRAME_LOG_SIZE - frameCount + idx) % LORA_FRAME_LOG_SIZE;
  out = frameLog[pos];
  return true;
}

void loraFrameClear() { frameCount = 0; frameHead = 0; }

// --- Public API ------------------------------------------------------------
bool loraInit() {
  // Begin SPI on the Heltec V4 LoRa pins BEFORE radio.begin().
  SPI.begin(LORA_SCK, LORA_MISO, LORA_MOSI, LORA_NSS);

  // Power and enable the external amplifier. Both lines stay HIGH while awake.
  pinMode(LORA_AMP_POWER, OUTPUT);
  pinMode(LORA_AMP_ENABLE, OUTPUT);
  digitalWrite(LORA_AMP_POWER, HIGH);
  digitalWrite(LORA_AMP_ENABLE, HIGH);

  // Heltec V4 uses a 1.8 V TCXO (RadioLib default is 1.6 V).
  radio.tcxoVoltage = RadioLibTCXOVoltage_t::Voltage1V8;

  // Compensate for the external amplifier's gain. RadioLib's LoRaWAN stack always
  // requests the band maximum (16 dBm for EU868), so this offset is also the safety
  // margin that keeps the antenna under the EU868 14 dBm EIRP limit. Persisted and
  // tunable via the serial 'paoff' command.
  Settings s = settingsLoad();
  radio.setOutputPowerOffset(s.paOffsetDb);

  ConfigLoRa_t cfg;
  cfg.frequency       = RADIOLIB_UNIT_MEGA(868);
  cfg.bandwidth       = RADIOLIB_UNIT_KILO(125);
  cfg.spreadingFactor = 7;
  cfg.codingRate      = 5;
  cfg.syncWord        = 0x12;
  cfg.preambleLength  = 8;
  cfg.power           = LORA_OUTPUT_POWER_DBM;

  int16_t st = radio.begin(cfg);
  if (st != RADIOLIB_ERR_NONE) {
    Serial.printf("[lora] radio.begin failed: %d\n", (int)st);
    return false;
  }

  // Let the radio drive the amplifier TX-enable line: RadioLib pulls it HIGH only
  // during transmission (Module::setRfSwitchState). The RX-enable line is unused.
  radio.setRfSwitchPins(RADIOLIB_NC, LORA_TX_CTRL);

  Serial.println("[lora] SX1262 ready");
  return true;
}

bool loraJoin() {
  Settings s = settingsLoad();
  activeNet = (NetworkId)s.activeNetwork;

  NetworkKeys k = keysLoad(activeNet);
  if (!keysValid(k)) {
    Serial.println("[lora] no valid OTAA keys for active network");
    return false;
  }

  // Load any persisted LoRaWAN state from NVS into the RAM buffers first.
  size_t n;
  bool hasPersist = blobLoad(activeNet, "persist", persistBuf, sizeof(persistBuf), n);
  bool hasSession = blobLoad(activeNet, "session", sessionBuf, sizeof(sessionBuf), n);

  // Wire persistence callbacks before touching the node buffers.
  node.setCallbackStorePersistence(storePersistCb);
  node.setCallbackStoreSession(storeSessionCb);
  node.setCallbackRestorePersistence(restorePersistCb);
  node.setCallbackRestoreSession(restoreSessionCb);

  // beginOTAA clears the internal buffers and installs the keys (rev=0: nwkKey=nullptr).
  node.beginOTAA(k.joinEUI, k.devEUI, nullptr, k.appKey);

  // Enforce the band duty cycle (EU868 = 1%) unless disabled via settings. The node
  // is rebuilt on every wake, so this is re-applied after each join/restore.
  node.setDutyCycle(s.dutyCycle);

  // Try to restore a persisted session so we do not have to re-join every wake.
  if (hasPersist && hasSession) {
    node.loadBuffers();
    // loadBuffers() leaves the session PENDING; activateOTAA() promotes it to
    // ACTIVE and returns SESSION_RESTORED (-1117). That is a successful restore,
    // not an error. The old code checked isActivated() before activating and
    // only accepted NEW_SESSION, so a valid restore was reported as failure.
    int16_t rst = node.activateOTAA();
    if (node.isActivated()) {
      Serial.println("[lora] session restored from NVS");
      return true;
    }
    Serial.printf("[lora] session restore failed (%d), re-joining\n", (int)rst);
  }

  // Fresh OTAA join. On success RadioLib saves both buffers via the store
  // callbacks, so persistBuf/sessionBuf hold the new session state.
  uint16_t nonce = node.seedDevNonce();
  Serial.printf("[lora] fresh OTAA join (DevNonce=%u)\n", (unsigned)nonce);
  int16_t st = node.activateOTAA();
  if (node.isActivated()) {
    Serial.println("[lora] joined via OTAA");
    blobSave(activeNet, "persist", persistBuf, sizeof(persistBuf));
    blobSave(activeNet, "session", sessionBuf, sizeof(sessionBuf));
    return true;
  }
  Serial.printf("[lora] join failed: %d\n", (int)st);
  return false;
}

int16_t loraSend(const uint8_t* payload, size_t len) {
  if (!node.isActivated()) return RADIOLIB_ERR_NETWORK_NOT_JOINED;
  // Guard against the restore-path UNUSED data rate before RadioLib indexes the
  // band data-rate table (see ensureUplinkDataRate()).
  node.ensureUplinkDataRate();

  // Capture any downlink payload so it can be shown in the live frame monitor.
  size_t   downLen = 0;
  int16_t  st = node.sendReceive(payload, len, LORAWAN_FPORT, downBuf, &downLen, false);

  // Record the uplink we sent (and the downlink, if one came back).
  loraLogFrame(false, payload, len, st);
  if (st > 0 && downLen > 0) {
    loraLogFrame(true, downBuf, downLen, 0);
  }

  if (st >= 0) {
    // sendReceive updated the session buffer (frame counters) via the store
    // callback; persist it so the next wake resumes from the right counters.
    blobSave(activeNet, "session", sessionBuf, sizeof(sessionBuf));
  }
  return st;
}

bool loraIsJoined() {
  return node.isActivated();
}

bool loraSetNetwork(NetworkId net) {
  Settings s = settingsLoad();
  s.activeNetwork = net;
  settingsSave(s);
  return loraJoin();
}

void loraClearSession() {
  blobErase(activeNet, "persist");
  blobErase(activeNet, "session");
  loraJoin();
}

// Update the amplifier TX compensation at runtime; applies to the next uplink.
void loraSetPaOffset(int8_t offset) {
  radio.setOutputPowerOffset(offset);
}

// Enable/disable band duty-cycle enforcement at runtime.
void loraSetDutyCycle(bool enable) {
  node.setDutyCycle(enable);
}

void loraPowerDown() {
  radio.sleep();
}

NetworkId loraActiveNetwork() {
  return activeNet;
}