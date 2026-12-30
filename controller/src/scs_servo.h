// The few commands this needs from Feetech SCS-series bus servos (Waveshare SC09).
#pragma once
#include <Arduino.h>

class ScsServos {
 public:
  void begin(int rx, int tx) { Serial1.begin(1000000, SERIAL_8N1, rx, tx); }
  bool go(int id, int position, int speed) {
    const uint8_t p[7] = {42, uint8_t(position >> 8), uint8_t(position), 0, 0, uint8_t(speed >> 8), uint8_t(speed)};  // goal, time, speed
    uint8_t none[1];
    return ask(id, 3, p, 7, none, 0);
  }
  bool read(int id, int& position, int& load) {  // load is in tenths of a percent, either direction
    const uint8_t p[2] = {56, 6};
    uint8_t r[6];
    if (!ask(id, 2, p, 2, r, 6)) return false;
    position = r[0] << 8 | r[1];
    load = (r[4] << 8 | r[5]) & 0x3FF;
    return true;
  }

 private:
  bool ask(int id, uint8_t cmd, const uint8_t* p, int n, uint8_t* out, int want) {
    while (Serial1.available()) Serial1.read();
    uint8_t b[16] = {0xFF, 0xFF, uint8_t(id), uint8_t(n + 2), cmd};
    uint8_t sum = uint8_t(id + n + 2 + cmd);
    for (int i = 0; i < n; i++) { b[5 + i] = p[i]; sum = uint8_t(sum + p[i]); }
    b[5 + n] = uint8_t(~sum);
    Serial1.write(b, size_t(n + 6));
    Serial1.flush();
    // The adapter may echo what was sent, so look for a reply of the right length and checksum.
    uint8_t w[14];
    const int size = want + 6;
    int have = 0;
    const uint32_t t = millis();
    while (millis() - t < 8) {
      if (!Serial1.available()) continue;
      if (have == size) { memmove(w, w + 1, size_t(size - 1)); have--; }
      w[have++] = uint8_t(Serial1.read());
      if (have < size || w[0] != 0xFF || w[1] != 0xFF || w[2] != id || w[3] != want + 2) continue;
      uint8_t s = 0;
      for (int i = 2; i < size - 1; i++) s = uint8_t(s + w[i]);
      if (uint8_t(~s) != w[size - 1]) continue;
      for (int i = 0; i < want; i++) out[i] = w[5 + i];
      return true;
    }
    return false;
  }
};
