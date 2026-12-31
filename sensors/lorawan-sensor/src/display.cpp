#include "display.h"
#include "config.h"
#include <Wire.h>
#include <U8g2lib.h>
#include <ctype.h>
#include <string.h>

static U8G2_SSD1306_128X64_NONAME_F_HW_I2C display(U8G2_R0, OLED_RST);

static void oledReset() {
  pinMode(OLED_RST, OUTPUT);
  digitalWrite(OLED_RST, LOW);
  delay(20);
  digitalWrite(OLED_RST, HIGH);
  delay(100);
}

void displayInit() {
  Wire.begin(OLED_SDA, OLED_SCL);
  oledReset();
  display.begin();
  display.setPowerSave(0);
  display.setContrast(180);
  display.clearBuffer();
  display.sendBuffer();
}

void displayOn() {
  display.setPowerSave(0);
}

void displayOff() {
  display.clearBuffer();
  display.sendBuffer();
  display.setPowerSave(1);
}

void displayShow(const char* l1, const char* l2, const char* l3, const char* l4) {
  display.setPowerSave(0);
  display.clearBuffer();
  display.setFont(u8g2_font_6x10_tf);
  display.drawStr(0, 10, l1);
  display.drawStr(0, 24, l2);
  display.drawStr(0, 38, l3);
  display.drawStr(0, 52, l4);
  display.sendBuffer();
}

// Distinct 14x14 badge drawn in the top-left corner so the active network is
// recognisable at a glance (paired with the network name text next to it).
static void drawNetworkIcon(NetworkId net) {
  if (net == NET_TTN) {
    // The Things Network: a globe / crosshair.
    display.drawCircle(7, 7, 5);
    display.drawCircle(7, 7, 2);
    display.drawLine(7, 0, 7, 14);
    display.drawLine(0, 7, 14, 7);
  } else {
    // ChirpStack: three stacked layers.
    display.drawBox(0, 1, 14, 3);
    display.drawBox(0, 6, 14, 3);
    display.drawBox(0, 11, 14, 3);
  }
}

void displayShowStatus(const AppStats& st) {
  display.setPowerSave(0);
  display.clearBuffer();

  // --- Header: network badge + name + joined indicator -------------------
  drawNetworkIcon(st.network);
  display.setFont(u8g2_font_helvB08_tf);
  char net[8];
  const char* nn = networkName(st.network);
  int nlen = 0;
  while (nn[nlen] && nlen < 7) {
    net[nlen] = (char)toupper((unsigned char)nn[nlen]);
    nlen++;
  }
  net[nlen] = '\0';
  display.drawStr(20, 10, net);
  // Filled disc = joined, hollow ring = not joined.
  if (st.joined) display.drawDisc(121, 7, 4);
  else           display.drawCircle(121, 7, 4);

  // --- Body ---------------------------------------------------------------
  display.setFont(u8g2_font_6x10_tf);
  char line[32];

  // Temperature + humidity.
  snprintf(line, sizeof(line), "%.1f C   %.1f %%",
           st.lastTempT / 10.0f, st.lastHumT / 10.0f);
  display.drawStr(0, 25, line);

  // Battery voltage + charge estimate.
  snprintf(line, sizeof(line), "Bat %umV  %d%%", (unsigned)st.lastBatMv, st.lastBatPct);
  display.drawStr(0, 37, line);

  // Uplink counters: this boot and lifetime.
  snprintf(line, sizeof(line), "Up %lu  Tot %lu",
           (unsigned long)st.bootUplinks, (unsigned long)st.totalUplinks);
  display.drawStr(0, 49, line);

  // Footer: mode + last uplink result (small font).
  display.setFont(u8g2_font_5x8_tf);
  const char* res;
  if (!st.sentOnce)            res = "idle";
  else if (st.lastResult == 0) res = "sent";
  else if (st.lastResult == 1) res = "RX1";
  else if (st.lastResult == 2) res = "RX2";
  else                         res = "err";
  snprintf(line, sizeof(line), "%s %s", modeName(st.mode), res);
  display.drawStr(0, 61, line);

  display.sendBuffer();
}

void displaySendAnimation(uint32_t uplinkNo) {
  display.setPowerSave(0);
  const int cx = 64;
  const int cy = 32;
  const int frames = 22;          // ~0.45 s at 20 ms/frame

  for (int f = 0; f < frames; f++) {
    display.clearBuffer();

    // Three staggered rings radiating from the centre (a "transmit burst").
    for (int r = 0; r < 3; r++) {
      int radius = (f * 3 + r * 12) % 40;
      if (radius > 2 && radius <= 34) {
        display.drawCircle(cx, cy, radius);
      }
    }

    // Pulsing transmitter node at the centre.
    int pulse = (f / 3) & 1;
    display.drawDisc(cx, cy, 3 + pulse);

    // Uplink number ticking up in the corner as feedback.
    display.setFont(u8g2_font_5x8_tf);
    char buf[16];
    snprintf(buf, sizeof(buf), "#%lu", (unsigned long)uplinkNo);
    display.drawStr(128 - display.getStrWidth(buf) - 2, 61, buf);

    display.sendBuffer();
    delay(20);
  }
}

void displayBootAnimation() {
  display.setPowerSave(0);

  const int cx = 64;
  const int cy = 32;
  const int maxRadius = 42;
  const int ringCount = 5;
  const int ringStep  = 10;   // radius spacing between successive rings
  const int frames    = 46;   // ~2 s at the frame rate below

  for (int f = 0; f < frames; f++) {
    display.clearBuffer();

    // Concentric "radio waves" radiating from the centre. Each ring's radius
    // grows 2 px/frame and wraps, staggered by ringStep so a new wave is born
    // as the previous one leaves the panel.
    for (int r = 0; r < ringCount; r++) {
      int radius = (f * 2 + r * ringStep) % (maxRadius + ringStep);
      if (radius > 3 && radius <= maxRadius) {
        display.drawCircle(cx, cy, radius);
      }
    }

    // Pulsing transmitter node at the centre.
    int pulse = (f / 4) & 1;
    display.drawDisc(cx, cy, 3 + pulse);
    display.drawCircle(cx, cy, 6);

    display.sendBuffer();
    delay(25);
  }
}