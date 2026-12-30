# LoRaWAN Temperature / Humidity Sensor

Firmware for a **Heltec WiFi LoRa 32 V4** (ESP32-S3 + SX1262) that reads a
**DHT22** temperature/humidity sensor and the battery voltage, then sends a
compact binary LoRaWAN uplink. It can switch between **The Things Network (TTN)**
and a **self-hosted ChirpStack** instance, both over **OTAA**. Credentials are
entered over the serial terminal and stored in NVS — never in git.

Server-side configuration (device registration, payload decoders) is done in
your TTN / ChirpStack console; snippets are provided below.

## Hardware

| Component | Pin / note |
|-----------|------------|
| DHT22 data | GPIO 6 |
| SX1262 SPI | NSS 8, SCK 9, MOSI 10, MISO 11 |
| SX1262 control | RST 12, BUSY 13, DIO1 14 |
| RF amp power / enable | GPIO 7 / GPIO 2 (held HIGH when awake) |
| RF amp TX control | GPIO 46 (V4.2) / GPIO 5 (V4.3) |
| SSD1306 OLED (I2C) | SDA 17, SCL 18, RST 21 |
| Vext power rail (OLED + DHT) | GPIO 36 (LOW = on) |
| Battery divider | ADC GPIO 1, control GPIO 37 (HIGH while measuring) |

## RF front-end (external amplifier)

The Heltec V4 pairs the SX1262 with an external RF amplifier. Firmware drives
**GPIO 7** (power) and **GPIO 2** (enable) HIGH whenever the device is awake, and
lets RadioLib drive the TX-control line HIGH only while transmitting.

The TX-control pin differs by board revision — set `LORA_TX_CTRL` in
`src/config.h` to match your board:

| Board revision | Amplifier | TX control pin |
|----------------|-----------|----------------|
| V4.2 | GC1109 | GPIO 46 (default) |
| V4.3 | KCT8103L | GPIO 5 |

RadioLib compensates for the amplifier's gain with `setOutputPowerOffset(19)`
(called before `radio.begin()`): the SX1262 outputs ≈ −5 dBm and the amplifier
adds ≈ 19 dB, so the power at the antenna is ≈ `LORA_OUTPUT_POWER_DBM` (14 dBm),
within the EU868 limit.

## Build & flash

Requires [PlatformIO](https://platformio.org/) (the `heltec_wifi_lora_32_V4`
environment is already configured in `platformio.ini`).

```bash
pio run               # build
pio run -t upload     # build + flash over USB
pio device monitor    # serial monitor at 115200 baud
```

On first power-up (or after a USB reset) the device boots into **dev mode** and
stays awake so you can configure it over serial. Deep-sleep timer wakes use the
persisted mode.

## Serial commands

Open the monitor (`pio device monitor`) and type a command, then press Enter.

| Command | Description |
|---------|-------------|
| `help` | Show the command list |
| `status` | Network, join state, mode, interval, battery |
| `send` | Measure sensors and send one uplink now |
| `dev [on\|off]` | Dev mode: stay awake (`on`) or battery cycle (`off`) |
| `sleep` | Deep sleep for the interval immediately |
| `interval <s>` | Set the uplink interval (10–86400 s) |
| `window <s>` | Set the boot config window (0–3600 s) |
| `net <ttn\|cs>` | Switch the active network and join it |
| `oaa <net> <joinEUI> <devEUI> <appKey>` | Store OTAA keys for a network |
| `keys` | Show stored JoinEUI / DevEUI (AppKey is hidden) |
| `clear` | Erase the persisted session and re-join |

### Example

```text
oaa ttn 0011223344556677 0011223344556688 00112233445566778899AABBCCDDEEFF
net cs 0011223344556677 0011223344556688 00112233445566778899AABBCCDDEEFF
status
send
dev off
sleep
```

- `joinEUI` / `devEUI` are **16 hex characters** (parsed as big-endian integers,
  matching the LoRaWAN wire order).
- `appKey` is **32 hex characters** (the raw AES-128 key).
- Keys are stored per network (`ttn_keys` / `cs_keys` in NVS), so you can keep
  separate credentials for TTN and ChirpStack and switch with `net`.

## Operating modes

- **Dev mode** (`dev on`, default after a power-cycle): the device stays awake,
  sends an uplink after the boot `window`, then every `interval`. Fully
  responsive to serial commands.
- **Battery mode** (`dev off`): each wake measures, sends one uplink, then deep
  sleeps for `interval` seconds. Set `dev off` then `sleep` to switch over.
  Power-cycle the device to return to dev mode for reconfiguration.

The LoRaWAN session (keys, frame counters, channels) is persisted in NVS, so a
waking device resumes its session instead of re-joining every time.

## Uplink payload

fPort **1**, 6 bytes, big-endian:

| Bytes | Type | Value |
|-------|------|-------|
| 0–1 | int16 | temperature × 10 (°C) |
| 2–3 | uint16 | humidity × 10 (%RH) |
| 4–5 | uint16 | battery voltage (mV) |

### TTN v3 payload formatter

Paste into **Console → Application → Payload Formats → FPort 1 → custom
formatter**:

```js
// 6 bytes big-endian: int16 temp*10, uint16 hum*10, uint16 battery mV
var t = (bytes[0] << 8) | bytes[1];
if (t & 0x8000) t -= 0x10000;            // sign-extend int16
return {
  temperature: t / 10,
  humidity: ((bytes[2] << 8) | bytes[3]) / 10,
  battery_mV: (bytes[4] << 8) | bytes[5]
};
```

### ChirpStack v4 uplink decoder

Paste into **Device → Coding & Payload formats → JS**:

```js
function decodeUplink(input) {
  var b = input.bytes;
  var t = (b[0] << 8) | b[1];
  if (t & 0x8000) t -= 0x10000;          // sign-extend int16
  return {
    data: {
      temperature: t / 10,
      humidity: ((b[2] << 8) | b[3]) / 10,
      battery_mV: (b[4] << 8) | b[5]
    }
  };
}
```

## Registering the device (OTAA)

1. Create an OTAA end device in your TTN application or ChirpStack service
   provider and note the **JoinEUI (AppEUI)**, **DevEUI** and **AppKey**.
2. Enter them on the device with `oaa ttn ...` and/or `oaa cs ...`.
3. Select the network with `net ttn` or `net cs`. The device joins and the
   session is persisted.

## Security note

OTAA keys are written to NVS (namespace `lw`) and are **never committed to
git**. The `keys` command intentionally hides the AppKey. Before committing,
review the staged diff to make sure no credentials or local config are included.