#include "display.h"
#include "config.h"
#include <Wire.h>
#include <U8g2lib.h>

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