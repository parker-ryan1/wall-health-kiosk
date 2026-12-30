// A pretend dispenser for the demo. It runs the real rules from dispenser_core.h and talks the same line protocol on
// standard input and output. Lines that start with "@" play the part of hands and hardware:
//   @button  @door 0|1  @take  @break jam|nodrop|two|beam|none  @hot 0|1  @skip SECONDS  @hand 0|1
#include <chrono>
#include <cmath>
#include <iostream>
#include <mutex>
#include <random>
#include <string>
#include <thread>
#include "../test/fake_hw.h"

static void say(const char* s) { printf("%s*%04X\n", s, crc16(s, strlen(s))); fflush(stdout); }
struct SimHw : FakeHw {
  void randomBytes(uint8_t* o, int n) override { std::random_device r; while (n--) *o++ = uint8_t(r()); }
  void event(const char* e) override { say((std::string("! ") + e).c_str()); }
};

int main() {
  static SimHw hw;
  static Dispenser d(hw);
  Protocol p(d, hw);
  std::mutex m;
  hw.t = uint32_t(time(nullptr));
  d.begin(false, true);
  say("! BOOT");
  std::thread([&] {
    const auto t0 = std::chrono::steady_clock::now();
    uint32_t done = 0;
    for (;;) {
      std::this_thread::sleep_for(std::chrono::milliseconds(20));
      const uint32_t want = uint32_t(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count());
      std::lock_guard<std::mutex> g(m);
      const uint32_t step = (want - done) / 10 * 10;
      hw.run(d, step);
      done += step;
    }
  }).detach();
  std::string l;
  while (std::getline(std::cin, l)) {
    if (!l.empty() && l.back() == '\r') l.pop_back();
    std::lock_guard<std::mutex> g(m);
    if (l.rfind("@", 0) == 0) {
      const size_t sp = l.find(' ');
      const std::string c = l.substr(0, sp), a = sp == std::string::npos ? "" : l.substr(sp + 1);
      if (c == "@button") d.button(hw.ms);
      else if (c == "@door") {
        hw.door = a == "1";
        if (hw.door) { hw.byHand = false; for (double& x : hw.pos) x = 0; }  // whoever opens it turns the wheels back
      } else if (c == "@take") { hw.tray = false; hw.fallAt.clear(); }
      else if (c == "@hot") hw.temp = a == "1" ? 33 : 22;
      else if (c == "@hand") hw.byHand = a == "1";
      else if (c == "@skip") hw.t += uint32_t(atoi(a.c_str()));
      else if (c == "@break") { hw.jam = a == "jam"; hw.tubesFall = a == "nodrop" ? 0 : a == "two" ? 2 : 1; hw.beamDead[1] = a == "beam"; }
      continue;
    }
    char out[220];
    if (p.handle(&l[0], hw.ms, out, sizeof out, [](void*, const char* s) { say(s); }, nullptr)) say(out);
  }
}
