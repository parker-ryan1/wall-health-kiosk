// A pretend box: beams, wheels, door and clock that behave like the real ones, plus ways to break each.
#pragma once
#include <cmath>
#include <string>
#include <vector>
#include "../src/dispenser_core.h"
using namespace kiosk;

struct FakeHw : Hardware {
  uint32_t t = 1798000000;  // late 2026
  uint32_t ms = 1000;
  bool clock = true, door = false, tray = false, beams[2] = {false, false}, alive = true, saveOk = true, servoAnswers = true;
  bool power = false, everPowered = false;
  float temp = 22;
  double pos[9] = {0};      // servo angle
  int target[9] = {0};
  bool slip = false;        // wheel doesn't follow its servo
  bool jam = false, slowServo = false;
  int tubesFall = 1;        // how many tubes drop on one turn
  bool beamDead[2] = {false, false};
  bool byHand = false;      // someone holds a wheel away from home
  bool dropped = false;
  int saves = 0;
  uint8_t rnd = 1;
  State stored;
  std::vector<std::string> events;

  uint32_t now() override { return t; }
  bool clockOk() override { return clock; }
  bool doorOpen() override { return door; }
  bool beamBlocked(int b) override { return b == 2 ? tray : beams[b]; }
  bool beamsAlive() override { return alive; }
  bool wheelHome(int lane) override { return slip || (!byHand && pos[lane] < 10); }
  float tempC() override { return temp; }
  void servoPower(bool on) override { power = on; everPowered |= on; }
  bool servoGoto(int lane, int deg) override { target[lane] = deg; dropped = false; return servoAnswers; }
  bool servoRead(int lane, int& deg, int& load) override { deg = int(pos[lane] + 0.5); load = jam ? 100 : 15; return servoAnswers; }
  bool save(const State& s) override { if (!saveOk) return false; stored = s; saves++; return true; }
  void randomBytes(uint8_t* o, int n) override { while (n--) *o++ = rnd++; }
  void event(const char* e) override { events.push_back(e); }
  std::string last() const { return events.empty() ? "" : events.back(); }

  void run(Dispenser& d, uint32_t forMs) {
    for (uint32_t end = ms + forMs; ms < end; ms += 10) {
      if (ms % 1000 == 0) t++;
      if (power && !jam && !slowServo)
        for (int i = 1; i <= 8; i++) {
          if (pos[i] < target[i]) pos[i] = pos[i] + 2.4 > target[i] ? target[i] : pos[i] + 2.4;
          if (pos[i] > target[i]) pos[i] = pos[i] - 2.4 < target[i] ? target[i] : pos[i] - 2.4;
          if (pos[i] >= 176 && target[i] == 180 && !dropped && !slip) {
            dropped = true;
            for (int k = 0; k < tubesFall; k++) fallAt.push_back(ms + 200 + 700 * k);
          }
        }
      for (size_t k = 0; k < fallAt.size(); k++) {
        if (fallAt[k] == ms && !beamDead[0]) d.beamHit(0, ms);
        if (fallAt[k] + 40 == ms && !beamDead[1]) d.beamHit(1, ms);
        if (fallAt[k] + 100 == ms) tray = true;
      }
      d.tick(ms);
    }
  }
  std::vector<uint32_t> fallAt;
};
