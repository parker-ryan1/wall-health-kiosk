// The two-lane prototype. Run: g++ -std=gnu++17 -Wall -Wextra -o test_prototype test_prototype.cpp && ./test_prototype
#define PIN_ROUNDS 3
#define LANES_FITTED 2
#define TUBES_PER_LANE 4
#include <random>
#include "fake_hw.h"

static int fails = 0, checks = 0;
#define CHECK(x) do { checks++; if (!(x)) { fails++; printf("FAIL line %d: %s\n", __LINE__, #x); } } while (0)

struct TwoLanes : FakeHw {  // the other six sensors aren't there, so they never see a magnet
  bool wheelHome(int lane) override { return lane <= 2 && FakeHw::wheelHome(lane); }
};
struct Rig {
  TwoLanes hw;
  Dispenser d{hw};
  Rig() {
    d.begin(false, true);
    hw.door = true;
    d.setPerson(0, 19850410, 0, 0, true); d.setPin(0, "2468");
    for (int i = 1; i <= 2; i++) CHECK(d.setStock(i, 4, 20280131) == OK);
  }
  Code ask(int med) {
    Request r;
    r.person = 0; r.med = med; r.answered = Q_ALL;
    strcpy(r.pin, "2468");
    return d.request(r, hw.ms);
  }
};

int main() {
  Rig r;
  for (int m = 3; m <= 8; m++) CHECK(r.d.setStock(m, 1, 20280131) == BAD_REQUEST);  // no such lane
  CHECK(r.d.setStock(1, 5, 20280131) == BAD_REQUEST);                                // more than fit
  r.hw.door = false;
  r.hw.run(r.d, 5000);
  CHECK(r.d.s.fault == NO_FAULT);  // sensors that aren't fitted don't lock it
  for (int m = 3; m <= 8; m++) CHECK(r.ask(m) == EMPTY_LANE);
  r.d.s.lanes[4].count = 3; r.d.s.lanes[4].expires = 20280131;  // stock left in memory by a full-size build
  CHECK(r.ask(5) == EMPTY_LANE);
  CHECK(!r.hw.everPowered);

  r.hw.byHand = true; r.hw.run(r.d, 1000);
  CHECK(r.d.s.fault == F_WHEEL_MOVED);  // but the two that are fitted still do
  r.hw.byHand = false; r.hw.door = true;
  CHECK(r.d.clearFault() == OK);
  r.hw.door = false;

  std::mt19937 g(3);
  struct Given { uint32_t t; int med, units; };
  std::vector<Given> given;
  for (int i = 0; i < 1500; i++) {
    const int med = 1 + int(g() % 2);
    if (!r.d.s.lanes[med - 1].count) { r.hw.door = true; CHECK(r.d.setStock(med, 4, 20290101) == OK); r.hw.door = false; }
    const uint32_t at = r.hw.t;
    if (r.ask(med) == OK) {
      r.d.button(r.hw.ms);
      r.hw.run(r.d, 9000);
      CHECK(r.hw.last().rfind("DROPPED", 0) == 0);
      r.hw.tray = false; r.hw.fallAt.clear(); r.hw.run(r.d, 100);
      given.push_back({at, med, MEDICINES[med - 1].unitsPerTube});
    }
    CHECK(r.d.s.fault == NO_FAULT);
    r.hw.t += g() % 9000;
  }
  for (size_t i = 0; i < given.size(); i++) {
    int units = 0;
    for (size_t j = 0; j <= i; j++)
      if (given[j].med == given[i].med && given[j].t + DAY > given[i].t) units += given[j].units;
    CHECK(units <= (given[i].med == 1 ? 6 : 10));
    for (size_t j = 0; j < i; j++) if (given[j].med == given[i].med) CHECK(given[i].t - given[j].t >= 4 * 3600 - 15);
  }
  CHECK(given.size() > 100);
  printf("  %d doses given, every one inside the label's limits\n%d checks, %d failed\n", int(given.size()), checks, fails);
  return fails ? 1 : 0;
}
