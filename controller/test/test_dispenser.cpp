// Run: g++ -std=c++17 -Wall -Wextra -o test_dispenser test_dispenser.cpp && ./test_dispenser
#define PIN_ROUNDS 3
#include <cstdlib>
#include <random>
#include "fake_hw.h"

static int fails = 0, checks = 0;
#define CHECK(x) do { checks++; if (!(x)) { fails++; printf("FAIL line %d: %s\n", __LINE__, #x); } } while (0)
#define IS(got, want) do { checks++; int g_ = (got), w_ = (want); if (g_ != w_) { fails++; printf("FAIL line %d: got %s, wanted %s\n", __LINE__, codeName(g_), codeName(w_)); } } while (0)

enum { ADULT, TEEN, CHILD, OLDER, GUEST };
struct Rig {
  FakeHw hw;
  Dispenser d{hw};
  Rig() {
    d.begin(false, true);
    hw.door = true;
    d.setPerson(ADULT, 19850410, 0, 0, true); d.setPin(ADULT, "2468");
    d.setPerson(TEEN, 20120101, 0, 0, false); d.setPin(TEEN, "1357");
    d.setPerson(CHILD, 20180601, 0, 0, false); d.setPin(CHILD, "1111");
    d.setPerson(OLDER, 19580101, 0, 0, true); d.setPin(OLDER, "9753");
    for (int i = 1; i <= 8; i++) d.setStock(i, 6, 20280131);
    hw.door = false;
  }
  Request req(int person, int med, int approver = -1) {
    Request r;
    r.person = person; r.med = med; r.answered = Q_ALL; r.approver = approver;
    const char* pins[] = {"2468", "1357", "1111", "9753", ""};
    strcpy(r.pin, pins[person]);
    if (approver >= 0) strcpy(r.approverPin, pins[approver]);
    return r;
  }
  Code ask(int person, int med, int approver = -1) { return d.request(req(person, med, approver), hw.ms); }
  bool dose(int person, int med, int approver = -1) {  // the whole thing, then the tube is taken
    if (ask(person, med, approver) != OK) return false;
    d.button(hw.ms);
    hw.run(d, 9000);
    const bool ok = hw.last().rfind("DROPPED", 0) == 0;
    hw.tray = false; hw.fallAt.clear();
    hw.run(d, 100);
    return ok;
  }
  void hours(double h) { hw.t += uint32_t(h * 3600); }
};

static void testBasics() {
  uint8_t h[32];
  sha256(reinterpret_cast<const uint8_t*>("abc"), 3, h);
  CHECK(h[0] == 0xba && h[1] == 0x78 && h[31] == 0xad);
  uint8_t msg[56]; memcpy(msg, "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq", 56);
  sha256(msg, 56, h);
  CHECK(h[0] == 0x24 && h[1] == 0x8d && h[31] == 0xc1);
  CHECK(ymdFromEpoch(0) == 19700101); CHECK(ymdFromEpoch(1798329600) == 20261227); CHECK(ymdFromEpoch(1709164800) == 20240229);
  CHECK(ageOn(20081228, 20261227) == 17); CHECK(ageOn(20081227, 20261227) == 18);
  CHECK(crc16("123456789", 9) == 0x29B1);
}

static void testNormalDose() {
  Rig r;
  IS(r.ask(ADULT, 1), OK);
  CHECK(!r.hw.everPowered);  // nothing moves until the button
  r.d.button(r.hw.ms);
  CHECK(r.hw.stored.logCount == 1 && r.hw.stored.log[0].state == L_RESERVED);  // on record before it moved
  CHECK(r.hw.pos[1] == 0);
  r.hw.run(r.d, 9000);
  CHECK(r.hw.last() == "DROPPED 0 1");
  CHECK(r.d.s.lanes[0].count == 5); CHECK(!r.hw.power); CHECK(r.hw.stored.log[0].state == L_DROPPED); CHECK(r.d.s.fault == 0);
  CHECK(r.ask(ADULT, 1) == TOO_SOON);
}

static void testLimits() {
  Rig r;
  int given = 0;
  for (int i = 0; i < 30; i++) { if (r.dose(ADULT, 1)) given++; r.hours(0.8); }  // hammer it for 24 h
  CHECK(given <= 6); CHECK(given >= 5);
  Rig a; int tabs = 0;
  for (int i = 0; i < 48; i++) { if (a.d.s.lanes[1].count == 0) { a.hw.door = true; a.d.setStock(2, 6, 20280131); a.hw.door = false; } if (a.dose(ADULT, 2)) tabs += 2; a.hours(0.49); }
  CHECK(tabs <= 10); CHECK(tabs >= 8);
  Rig n; CHECK(n.dose(ADULT, 3)); n.hours(7.9); IS(n.ask(ADULT, 3), TOO_SOON); n.hours(0.2); IS(n.ask(ADULT, 3), OK);
  Rig z; CHECK(z.dose(ADULT, 4)); z.hours(23); IS(z.ask(ADULT, 4), TOO_SOON); CHECK(z.d.waitSeconds() > 3000 && z.d.waitSeconds() <= 3600); z.hours(1.1); IS(z.ask(ADULT, 4), OK);
  // Ibuprofen and naproxen are one kind of medicine, and the longer gap counts.
  Rig x; CHECK(x.dose(ADULT, 1)); x.hours(5); IS(x.ask(ADULT, 3), TOO_SOON); IS(x.ask(ADULT, 2), OK);
  Rig y; CHECK(y.dose(ADULT, 3)); y.hours(5); IS(y.ask(ADULT, 1), TOO_SOON);
  // One person's doses don't limit another's.
  Rig o; CHECK(o.dose(ADULT, 1)); IS(o.ask(TEEN, 1, ADULT), OK);
}

static void testShares() {
  Rig r;
  IS(r.d.logElsewhere(ADULT, "2468", 3, 2, 9 * 3600), OK);   // two thirds of a day's naproxen, 9 h ago
  CHECK(r.dose(ADULT, 1));  // one sixth more
  r.hours(8.1);
  CHECK(r.dose(ADULT, 1) || r.d.s.logCount == 2);
  r.hours(4.1);
  CHECK(r.ask(ADULT, 1) == OK || r.ask(ADULT, 1) == DAY_LIMIT);
  Rig e;
  IS(e.d.logElsewhere(ADULT, "2468", 1, 6, 5 * 3600), OK);  // a day's worth from a bottle
  IS(e.ask(ADULT, 1), DAY_LIMIT); CHECK(e.d.waitSeconds() > 18 * 3600 && e.d.waitSeconds() <= 19 * 3600 + 300);
  IS(e.d.logElsewhere(ADULT, "0000", 1, 1, 0), PIN_WRONG);
  Rig a;
  IS(a.d.logElsewhere(ADULT, "2468", 2, 9, 5 * 3600), OK);  // 9 of 10, and a tube holds 2
  IS(a.ask(ADULT, 2), DAY_LIMIT);
}

static void testDays() {
  Rig r;
  for (int day = 0; day < 2; day++) { CHECK(r.dose(ADULT, 7)); r.hours(24); }
  IS(r.ask(ADULT, 7), TOO_MANY_DAYS);
  r.hours(48); IS(r.ask(ADULT, 7), OK);
  Rig p; int ok = 0;
  for (int day = 0; day < 14; day++) { p.hw.door = true; p.d.setStock(1, 6, 20280131); p.hw.door = false; if (p.dose(ADULT, 1)) ok++; else break; p.hours(24); }
  CHECK(ok == 10);
}

static void testWho() {
  Rig r;
  for (int m = 1; m <= 8; m++) { IS(r.ask(CHILD, m), TOO_YOUNG); IS(r.ask(CHILD, m, ADULT), TOO_YOUNG); }  // not even with an adult
  IS(r.ask(TEEN, 1), NEED_ADULT); IS(r.ask(TEEN, 1, TEEN), NEED_ADULT); IS(r.ask(TEEN, 1, CHILD), NEED_ADULT);
  Request q = r.req(TEEN, 1, ADULT); strcpy(q.approverPin, "1234"); IS(r.d.request(q, 1), ADULT_PIN);
  IS(r.ask(TEEN, 1, ADULT), OK); r.d.cancel();
  IS(r.ask(GUEST, 1), WHO);
  q = r.req(ADULT, 1); q.pin[0] = 0; IS(r.d.request(q, 1), PIN_WRONG);
  Rig l; q = l.req(ADULT, 1); strcpy(q.pin, "0000");
  for (int i = 0; i < 5; i++) IS(l.d.request(q, 1), PIN_WRONG);
  IS(l.ask(ADULT, 1), PIN_LOCKED); CHECK(l.hw.stored.people[ADULT].lockedUntil > l.hw.t);  // survives a power cut
  l.hours(0.26); IS(l.ask(ADULT, 1), OK);
  Rig v; v.hours(24 * 91); IS(v.ask(ADULT, 1), REVIEW_DUE);
}

static void flagsFor(Rig& r, uint32_t flags, uint16_t ok) { r.hw.door = true; r.d.setPerson(ADULT, 19850410, flags, ok, true); r.hw.door = false; }
static void testHealth() {
  Rig r;
  flagsFor(r, F_ALLERGY_NSAID, 0xFF); IS(r.ask(ADULT, 1), NEVER); IS(r.ask(ADULT, 3), NEVER); IS(r.ask(ADULT, 2), OK); r.d.cancel();
  flagsFor(r, F_PREGNANT, 0); for (int m : {1, 2, 3, 4, 5, 7, 8}) IS(r.ask(ADULT, m), ASK_DOCTOR);
  flagsFor(r, F_PREGNANT, 1 << 1); IS(r.ask(ADULT, 2), OK); r.d.cancel(); IS(r.ask(ADULT, 1), ASK_DOCTOR);
  flagsFor(r, F_THINNER, 0); IS(r.ask(ADULT, 1), ASK_DOCTOR); IS(r.ask(ADULT, 2), ASK_DOCTOR);
  IS(r.ask(OLDER, 1), ASK_DOCTOR); IS(r.ask(OLDER, 3), ASK_DOCTOR); IS(r.ask(OLDER, 4), ASK_DOCTOR); IS(r.ask(OLDER, 2), OK); r.d.cancel();
  flagsFor(r, 0, 0);
  Request q = r.req(ADULT, 1); q.answered = Q_NEW_HEALTH; IS(r.d.request(q, 1), ANSWERS_MISSING);
  q = r.req(ADULT, 1); q.yes = Q_WARNING_SIGN; IS(r.d.request(q, 1), ANSWERED_YES);
  // every "ask" flag of every medicine really refuses
  for (const Medicine& m : MEDICINES)
    for (int b = 0; b < 22; b++) {
      const uint32_t f = 1u << b;
      flagsFor(r, f, 0);
      const Code c = r.ask(ADULT, m.id);
      IS(c, m.neverFlags & f ? NEVER : m.askFlags & f ? ASK_DOCTOR : OK);
      r.d.cancel();
    }
}

static void testBox() {
  { Rig r; r.hw.door = true; IS(r.ask(ADULT, 1), DOOR_OPEN); }
  { Rig r; r.hw.clock = false; IS(r.ask(ADULT, 1), CLOCK_BAD); }
  { Rig r; r.hw.temp = 31; IS(r.ask(ADULT, 1), TOO_HOT); r.hw.temp = NAN; IS(r.ask(ADULT, 1), TOO_HOT); r.hw.temp = -127; IS(r.ask(ADULT, 1), TOO_HOT); }
  { Rig r; r.hw.alive = false; IS(r.ask(ADULT, 1), SENSOR_BAD); }
  { Rig r; r.hw.beams[0] = true; IS(r.ask(ADULT, 1), SENSOR_BAD); }
  { Rig r; r.hw.tray = true; IS(r.ask(ADULT, 1), TRAY_FULL); }
  { Rig r; r.hw.door = true; r.d.setStock(1, 0, 0); r.d.setStock(2, 3, 20250101); r.hw.door = false; IS(r.ask(ADULT, 1), EMPTY_LANE); IS(r.ask(ADULT, 2), EXPIRED); }
  { Rig r; IS(r.ask(ADULT, 1), OK); IS(r.ask(ADULT, 2), BUSY); r.hw.run(r.d, 31000); CHECK(r.hw.last() == "REFUSED 0 1 CONFIRM_TIMEOUT"); r.d.button(r.hw.ms); CHECK(!r.hw.everPowered); }
  { Rig r; IS(r.ask(ADULT, 1), OK); r.hw.door = true; r.d.button(r.hw.ms); CHECK(!r.hw.everPowered); CHECK(r.d.s.logCount == 0); }
  { Rig r; r.d.button(5); CHECK(!r.hw.everPowered); }
  { Rig r; IS(r.d.setPerson(5, 19900101, 0, 0, true), DOOR_CLOSED); IS(r.d.setPin(ADULT, "0000"), DOOR_CLOSED); IS(r.d.setStock(1, 6, 20290101), DOOR_CLOSED);
    IS(r.d.setTime(1799000000), DOOR_CLOSED); IS(r.d.clearFault(), DOOR_CLOSED); }
  { Rig r; r.dose(ADULT, 1); r.hw.door = true; IS(r.d.setPerson(ADULT, 19700101, 0, 0, true), BUSY); IS(r.d.setPerson(6, 20150101, 0, 0, true), BAD_REQUEST); }
  // Moving the clock forward and back again can't free up doses.
  { Rig r; r.dose(ADULT, 1); r.hw.t -= 7200; r.hw.run(r.d, 50); CHECK(r.d.s.fault == F_CLOCK_BACK); IS(r.ask(ADULT, 2), FAULTED); }
}

static void expectFault(Rig& r, Fault f) {
  if (r.d.s.fault != f) printf("  got fault %s\n", faultName(r.d.s.fault));
  CHECK(r.d.s.fault == f); CHECK(!r.hw.power); CHECK(r.hw.stored.fault == f || !r.hw.saveOk);
  r.hw.tray = false;
  IS(r.ask(ADULT, 6), FAULTED);
}
static void testFaults() {
  auto go = [](Rig& r) { IS(r.ask(ADULT, 1), OK); r.d.button(r.hw.ms); r.hw.run(r.d, 12000); };
  { Rig r; r.hw.tubesFall = 0; go(r); expectFault(r, F_NO_DROP); CHECK(r.d.s.log[0].state == L_UNSURE); r.hw.door = true; IS(r.d.clearFault(), SENSOR_BAD); r.hw.pos[1] = 0; IS(r.d.clearFault(), OK); r.hw.door = false; IS(r.ask(ADULT, 1), TOO_SOON); }
  { Rig r; r.hw.beamDead[1] = true; go(r); expectFault(r, F_ONE_BEAM); }
  { Rig r; r.hw.tubesFall = 2; go(r); expectFault(r, F_EXTRA_DROP); }
  { Rig r; r.hw.jam = true; go(r); expectFault(r, F_JAM); }
  { Rig r; r.hw.slowServo = true; go(r); expectFault(r, F_JAM); }
  { Rig r; r.hw.servoAnswers = false; go(r); expectFault(r, F_SERVO); }
  { Rig r; r.hw.slip = true; go(r); expectFault(r, F_WHEEL_SLIP); }
  { Rig r; r.hw.byHand = true; r.hw.run(r.d, 1000); expectFault(r, F_WHEEL_MOVED); r.hw.door = true; IS(r.d.clearFault(), SENSOR_BAD); }
  { Rig r; IS(r.ask(ADULT, 1), OK); r.d.button(r.hw.ms); r.hw.run(r.d, 300); r.hw.door = true; r.hw.run(r.d, 50); CHECK(r.d.s.fault == F_DOOR_MOVED); CHECK(!r.hw.power); }
  { Rig r; IS(r.ask(ADULT, 1), OK); r.hw.saveOk = false; r.d.button(r.hw.ms); CHECK(!r.hw.everPowered); expectFault(r, F_SAVE); CHECK(r.d.s.logCount == 0); }
  { Rig r; r.hw.temp = 45; r.hw.run(r.d, 50); expectFault(r, F_HEAT); }
  // A tube that turns up with no request
  { Rig r; r.hw.run(r.d, 100); r.d.beamHit(0, r.hw.ms); r.hw.tray = true; r.hw.run(r.d, 2000); expectFault(r, F_STRAY_DROP); }
  // A hand waved through the beams that leaves nothing behind isn't a fault
  { Rig r; r.hw.run(r.d, 100); r.d.beamHit(0, r.hw.ms); r.hw.run(r.d, 2000); CHECK(r.d.s.fault == 0); }
  // Power cut while a dose is moving: counted as taken, and locked
  { Rig r; IS(r.ask(ADULT, 1), OK); r.d.button(r.hw.ms); r.hw.run(r.d, 300);
    FakeHw h2; h2.t = r.hw.t; Dispenser d2(h2); d2.s = r.hw.stored; d2.begin(true, false);
    CHECK(d2.s.fault == F_POWER_CUT); CHECK(d2.s.log[0].state == L_UNSURE); CHECK(!h2.power); }
  { FakeHw h; Dispenser d(h); d.begin(false, false); CHECK(d.s.fault == F_STATE_BAD); }
  { Rig r; r.dose(ADULT, 1); r.hw.tray = true; r.hw.run(r.d, 125000); CHECK(r.hw.last() == "TRAY_LEFT"); }
}

static void testLogFull() {
  Rig r;
  for (int i = 0; i < 1000; i++) r.d.logElsewhere(ADULT, "2468", 6, 1, 0);
  CHECK(r.d.s.logCount <= MAX_LOG); IS(r.ask(ADULT, 1), LOG_FULL);
  r.hours(24 * 17); IS(r.ask(ADULT, 1), OK); r.d.button(r.hw.ms); r.hw.run(r.d, 9000); CHECK(r.hw.last() == "DROPPED 0 1"); CHECK(r.d.s.logCount == 1);
}

static void sinkRow(void* v, const char* s) { static_cast<std::vector<std::string>*>(v)->push_back(s); }
static std::string wire(const char* body) { char b[200]; snprintf(b, sizeof b, "%s*%04X", body, crc16(body, strlen(body))); return b; }
static void testWire() {
  Rig r; Protocol p(r.d, r.hw); char out[200]; std::vector<std::string> rows;
  auto say = [&](std::string s) { out[0] = 0; const bool ok = p.handle(&s[0], r.hw.ms, out, sizeof out, sinkRow, &rows); return ok ? std::string(out) : std::string("-"); };
  CHECK(say(wire("7 REQ 0 1 15 0 2468")) == "7 OK"); CHECK(say(wire("8 CANCEL")) == "8 OK");
  CHECK(say("7 REQ 0 1 15 0 2468*0000") == "-"); CHECK(say("garbage") == "-"); CHECK(say("") == "-"); CHECK(say(wire("9")) == "-");
  CHECK(say(wire("9 REQ 0 1 15 0 9999")) == "9 NO PIN_WRONG 0"); CHECK(say(wire("9 REQ 0 1 15")) == "9 NO BAD_REQUEST 0");
  CHECK(say(wire("9 REQ 0 99 15 0 2468")) == "9 NO BAD_REQUEST 0"); CHECK(say(wire("9 REQ 77 1 15 0 2468")) == "9 NO BAD_REQUEST 0");
  CHECK(say(wire("9 DISPENSE 1")) == "9 NO BAD_REQUEST 0"); CHECK(say(wire("9 STOCK 1 6 20290101")) == "9 NO DOOR_CLOSED 0");
  CHECK(say(wire("9 LOGIN 0 2468")) == "9 OK"); CHECK(say(wire("9 LOGIN 0 1")) == "9 NO PIN_WRONG 0"); CHECK(say(wire("9 LOGIN 6 2468")) == "9 NO WHO 0");
  rows.clear(); say(wire("10 PEOPLE")); CHECK(rows.size() == 4);
  std::mt19937 g(1);
  for (int i = 0; i < 20000; i++) {  // noise with a good checksum must never crash it or move a wheel
    std::string b = std::to_string(g() % 99);
    static const char* w[] = {"REQ", "STOCK", "PIN", "PERSON", "TIME", "CLEAR", "LOG", "TAKEN", "STATUS", "CANCEL", "PEOPLE", "%s%n"};
    b += " "; b += w[g() % 12];
    for (unsigned k = g() % 9; k; k--) { b += " "; b += std::to_string(int(g() % 200000) - 1000); }
    say(wire(b.c_str())); r.hw.tray = false;
  }
  CHECK(!r.hw.everPowered);
}

// Random people pressing random things for months. Afterwards, an independent count checks the label's limits.
static void testFuzz() {
  std::mt19937 g(7);
  const int cap[9] = {0, 6, 10, 3, 1, 2, 6, 4, 6};
  int total = 0;
  for (int run = 0; run < 25; run++) {
    Rig r;
    struct Given { uint32_t t; int who, med, units; };
    std::vector<Given> given;
    for (int i = 0; i < 260; i++) {
      const int who = int(g() % 4), med = int(g() % 8) + 1, ap = int(g() % 5) - 1;
      if (r.d.s.lanes[med - 1].count == 0) { r.hw.door = true; r.d.setStock(med, 6, 20290101); r.hw.door = false; }
      const uint32_t at = r.hw.t;
      if (r.dose(who, med, ap == who ? -1 : ap)) given.push_back({at, who, med, MEDICINES[med - 1].unitsPerTube});
      CHECK(r.d.s.fault == 0);
      r.hw.t += g() % 9000;
    }
    total += int(given.size());
    for (size_t i = 0; i < given.size(); i++) {
      CHECK(given[i].who != CHILD);
      int units = 0, nsaid12 = 0;
      for (size_t j = 0; j <= i; j++)
        if (given[j].who == given[i].who && given[j].t + DAY > given[i].t) {
          if (given[j].med == given[i].med) units += given[j].units;
          if (given[j].med == 1) nsaid12 += 1;  // sixths
          if (given[j].med == 3) nsaid12 += 2;
        }
      CHECK(units <= cap[given[i].med]); CHECK(nsaid12 <= 6);
      for (size_t j = 0; j < i; j++)
        if (given[j].who == given[i].who && given[j].med == given[i].med) CHECK(given[i].t - given[j].t >= MEDICINES[given[i].med - 1].minGapSec - 15);
    }
  }
  printf("  random months: %d doses given, every one inside the label's limits\n", total);
  CHECK(total > 500);
}

int main() {
  testBasics(); testNormalDose(); testLimits(); testShares(); testDays(); testWho(); testHealth(); testBox(); testFaults(); testLogFull(); testWire(); testFuzz();
  printf("%d checks, %d failed\n", checks, fails);
  return fails ? 1 : 0;
}
