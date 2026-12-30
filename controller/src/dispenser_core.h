// The dispenser's rules and its state machine. No hardware calls here, so the tests and the demo run this same file.
//
// What it promises, whatever the touchscreen, the network or the AI asks for:
//   - one tube per request, only from a request that passes every check below
//   - the dose is written to the log before the wheel moves, so a power cut can't hide it
//   - any fault stops it, and it stays stopped until someone opens the locked door and clears it
#pragma once
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "medicines.h"
#include "sha256.h"

namespace kiosk {

// Lanes are numbered from 1, and only the first LANES_FITTED exist. platformio.ini sets both for each build.
#ifndef LANES_FITTED
#define LANES_FITTED 8
#endif
#ifndef TUBES_PER_LANE
#define TUBES_PER_LANE 6
#endif
static_assert(LANES_FITTED >= 1 && LANES_FITTED <= 8 && TUBES_PER_LANE >= 1 && TUBES_PER_LANE <= 6, "check the build settings");
constexpr int MAX_PEOPLE = 8, MAX_LOG = 400;
constexpr uint32_t DAY = 86400, CONFIRM_MS = 30000, MOVE_MS = 5000, DROP_MS = 3000, SETTLE_MS = 1200, TRAY_ALARM_MS = 120000;
constexpr uint32_t REVIEW_DAYS = 90, PIN_LOCK_SEC = 900, KEEP_DAYS = 16;
constexpr int PIN_TRIES = 5;
#ifndef PIN_ROUNDS
#define PIN_ROUNDS 2000  // the tests use fewer, to save time
#endif
constexpr float HOT_C = 30.0f, RUINED_C = 40.0f, COLD_C = 2.0f;

struct Person {
  uint8_t used = 0, adult = 0, pinSet = 0, fails = 0;
  uint32_t born = 0;  // yyyymmdd
  uint32_t flags = 0;
  uint16_t doctorOk = 0;  // one bit for each lane
  uint32_t reviewed = 0;  // when an adult last checked this profile
  uint32_t lockedUntil = 0;
  uint8_t salt[16] = {0}, pin[32] = {0};
};
struct Lane { uint8_t count = 0; uint32_t expires = 0; };  // expires: yyyymmdd
enum LogState : uint8_t { L_RESERVED = 1, L_DROPPED = 2, L_UNSURE = 3, L_ELSEWHERE = 4 };
struct Dose {
  uint32_t at = 0;
  uint8_t person = 0, med = 0, units = 0, state = 0, approver = 0xFF;
};
struct State {  // everything that has to survive a power cut
  uint32_t version = 2, lastTime = 0;
  uint8_t fault = 0;
  Person people[MAX_PEOPLE];
  Lane lanes[8];
  uint16_t logCount = 0;
  Dose log[MAX_LOG];
};

enum Code : uint8_t {
  OK = 0, BAD_REQUEST, BUSY, FAULTED, DOOR_OPEN, DOOR_CLOSED, CLOCK_BAD, WHO, PIN_NOT_SET, PIN_WRONG, PIN_LOCKED, REVIEW_DUE, TOO_YOUNG,
  NEED_ADULT, ADULT_PIN, NEVER, ASK_DOCTOR, ANSWERS_MISSING, ANSWERED_YES, TOO_SOON, DAY_LIMIT, TOO_MANY_DAYS, EMPTY_LANE, EXPIRED,
  TOO_HOT, TRAY_FULL, SENSOR_BAD, LOG_FULL, SAVE_FAILED, CONFIRM_TIMEOUT, CANCELLED
};
inline const char* codeName(int c) {
  static const char* const n[] = {"OK", "BAD_REQUEST", "BUSY", "FAULTED", "DOOR_OPEN", "DOOR_CLOSED", "CLOCK_BAD", "WHO", "PIN_NOT_SET",
    "PIN_WRONG", "PIN_LOCKED", "REVIEW_DUE", "TOO_YOUNG", "NEED_ADULT", "ADULT_PIN", "NEVER", "ASK_DOCTOR", "ANSWERS_MISSING",
    "ANSWERED_YES", "TOO_SOON", "DAY_LIMIT", "TOO_MANY_DAYS", "EMPTY_LANE", "EXPIRED", "TOO_HOT", "TRAY_FULL", "SENSOR_BAD", "LOG_FULL",
    "SAVE_FAILED", "CONFIRM_TIMEOUT", "CANCELLED"};
  return c >= 0 && c <= CANCELLED ? n[c] : "?";
}
enum Fault : uint8_t { NO_FAULT = 0, F_NO_DROP, F_ONE_BEAM, F_EXTRA_DROP, F_STRAY_DROP, F_JAM, F_SERVO, F_DOOR_MOVED, F_POWER_CUT,
  F_SAVE, F_HEAT, F_CLOCK_BACK, F_STATE_BAD, F_WHEEL_SLIP, F_WHEEL_MOVED };
inline const char* faultName(int f) {
  static const char* const n[] = {"NONE", "NO_DROP", "ONE_BEAM", "EXTRA_DROP", "STRAY_DROP", "JAM", "SERVO", "DOOR_MOVED", "POWER_CUT",
    "SAVE", "HEAT", "CLOCK_BACK", "STATE_BAD", "WHEEL_SLIP", "WHEEL_MOVED"};
  return f >= 0 && f <= F_WHEEL_MOVED ? n[f] : "?";
}

struct Hardware {
  virtual ~Hardware() {}
  virtual uint32_t now() = 0;       // seconds since 1970
  virtual bool clockOk() = 0;       // the battery clock kept time
  virtual bool doorOpen() = 0;
  virtual bool beamBlocked(int beam) = 0;  // 0 and 1 watch the drop, 2 the tray
  virtual bool beamsAlive() = 0;    // the senders were switched off for a moment, and every receiver noticed
  virtual bool wheelHome(int lane) = 0;  // a magnet in the wheel itself, so a wheel that slips on its servo is noticed
  virtual float tempC() = 0;
  virtual void servoPower(bool on) = 0;
  virtual bool servoGoto(int lane, int degrees) = 0;             // false if the servo didn't answer
  virtual bool servoRead(int lane, int& degrees, int& loadPct) = 0;  // false if the servo didn't answer
  virtual bool save(const State& s) = 0;  // must read back what it wrote
  virtual void randomBytes(uint8_t* out, int n) = 0;
  virtual void event(const char* text) = 0;  // sent to the screen
};

// ---- dates ----
inline uint32_t ymdFromEpoch(uint32_t t) {  // Howard Hinnant's civil_from_days
  int64_t z = int64_t(t / DAY) + 719468;
  const int64_t era = z / 146097;
  const unsigned doe = unsigned(z - era * 146097), yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153, d = doy - (153 * mp + 2) / 5 + 1;
  const unsigned m = mp < 10 ? mp + 3 : mp - 9;
  return uint32_t(yoe + era * 400 + (m <= 2)) * 10000 + m * 100 + d;
}
inline bool dateOk(uint32_t ymd) {
  const uint32_t m = ymd / 100 % 100, d = ymd % 100;
  return ymd >= 19000101 && ymd <= 21001231 && m >= 1 && m <= 12 && d >= 1 && d <= 31;
}
inline int ageOn(uint32_t born, uint32_t today) { return today < born ? -1 : int((today - born) / 10000); }

struct Request {
  int person = -1, med = 0, approver = -1;
  uint16_t answered = 0, yes = 0;
  char pin[9] = {0}, approverPin[9] = {0};
};

class Dispenser {
 public:
  enum Phase { IDLE, CONFIRM, TURNING, DROPPING, RETURNING };
  State s;

  explicit Dispenser(Hardware& hw) : hw_(hw) {}

  // Call once at power-up. `loaded` is false if the saved state was missing or failed its checksum.
  void begin(bool loaded, bool firstRun) {
    hw_.servoPower(false);
    phase_ = IDLE;
    if (!loaded) {
      s = State();
      if (!firstRun) setFault(F_STATE_BAD);
    }
    for (int i = 0; i < s.logCount; i++)
      if (s.log[i].state == L_RESERVED) {  // the power went while a dose was moving, so count it as taken
        s.log[i].state = L_UNSURE;
        setFault(F_POWER_CUT);
      }
    trayBlockedSince_ = 0;
  }

  Phase phase() const { return phase_; }
  uint32_t waitSeconds() const { return wait_; }  // set by TOO_SOON, DAY_LIMIT and PIN_LOCKED

  // Asks for one tube. OK means it now waits for the physical button.
  Code request(const Request& r, uint32_t ms) {
    wait_ = 0;
    const Code c = check(r, true);
    if (c != OK) {
      note("REFUSED", r.person, r.med, codeName(c));
      return c;
    }
    req_ = r;
    memset(req_.pin, 0, sizeof req_.pin);
    memset(req_.approverPin, 0, sizeof req_.approverPin);
    enter(CONFIRM, ms);
    note("CONFIRM", r.person, r.med, "");
    return OK;
  }

  // The button on the box is wired to this controller, so no software on the computer can press it.
  void button(uint32_t ms) {
    if (phase_ != CONFIRM) return;
    const Code c = check(req_, false);  // anything may have changed while it waited
    if (c != OK) {
      phase_ = IDLE;
      note("REFUSED", req_.person, req_.med, codeName(c));
      return;
    }
    const Medicine& m = *medicineById(req_.med);
    pruneLog();
    Dose& d = s.log[s.logCount++];
    d.at = hw_.now(); d.person = uint8_t(req_.person); d.med = m.id; d.units = m.unitsPerTube; d.state = L_RESERVED;
    d.approver = req_.approver < 0 ? 0xFF : uint8_t(req_.approver);
    s.lanes[m.id - 1].count--;
    s.lastTime = d.at;
    if (!hw_.save(s)) {  // not on record, so it must not drop
      s.logCount--;
      s.lanes[m.id - 1].count++;
      phase_ = IDLE;
      fail(F_SAVE);
      return;
    }
    hits_[0] = hits_[1] = 0;
    lastHit_[0] = lastHit_[1] = 0;
    hw_.servoPower(true);
    if (!hw_.servoGoto(m.id, 180)) return fail(F_SERVO);
    enter(TURNING, ms);
    note("MOVING", req_.person, req_.med, "");
  }

  void cancel() {
    if (phase_ == CONFIRM) {
      phase_ = IDLE;
      note("REFUSED", req_.person, req_.med, codeName(CANCELLED));
    }
  }

  // Call when beam 0 or 1 goes from clear to blocked.
  void beamHit(int beam, uint32_t ms) {
    if (beam < 0 || beam > 1) return;
    if (phase_ == IDLE || phase_ == CONFIRM) {
      // A hand can reach the drop beams through the tray, so with the wheel still this only counts if a tube is left behind.
      if (!strayAt_) trayWasFull_ = trayBefore_;
      strayAt_ = ms ? ms : 1;
      return;
    }
    if (hits_[beam] == 0 || ms - lastHit_[beam] > 500) hits_[beam]++;  // a bounce within half a second is the same tube
    lastHit_[beam] = ms;
  }

  // Call often.
  void tick(uint32_t ms) {
    const uint32_t t = hw_.now();
    if (!s.fault) {
      if (hw_.clockOk() && s.lastTime && t + 120 < s.lastTime) return fail(F_CLOCK_BACK);
      const float c = hw_.tempC();
      if (c > RUINED_C) return fail(F_HEAT);
    }
    trayWatch(ms);
    if ((phase_ == IDLE || phase_ == CONFIRM) && !s.fault && !hw_.doorOpen()) {  // someone turning a wheel by hand
      bool home = true;
      for (int i = 1; i <= LANES_FITTED; i++) home = home && hw_.wheelHome(i);
      if (home) wheelOffSince_ = 0;
      else if (!wheelOffSince_) wheelOffSince_ = ms ? ms : 1;
      else if (ms - wheelOffSince_ > 500) return fail(F_WHEEL_MOVED);
    }
    if (phase_ == IDLE) {
      if (strayAt_ && ms - strayAt_ > SETTLE_MS) {
        strayAt_ = 0;
        if (hw_.beamBlocked(2) && !trayWasFull_ && !hw_.doorOpen()) return fail(F_STRAY_DROP);
      }
      if (!strayAt_) trayBefore_ = hw_.beamBlocked(2);
      return;
    }
    if (phase_ == CONFIRM) {
      if (ms - since_ > CONFIRM_MS) {
        phase_ = IDLE;
        note("REFUSED", req_.person, req_.med, codeName(CONFIRM_TIMEOUT));
      }
      return;
    }
    if (hw_.doorOpen()) return fail(F_DOOR_MOVED);
    int deg = 0, load = 0;
    if (phase_ == TURNING || phase_ == RETURNING) {
      if (!hw_.servoRead(req_.med, deg, load)) return fail(F_SERVO);
      if (load > 80) {
        if (!overSince_) overSince_ = ms ? ms : 1;
        if (ms - overSince_ > 300) return fail(F_JAM);
      } else overSince_ = 0;
      if (ms - since_ > MOVE_MS) return fail(F_JAM);
    }
    if (phase_ == TURNING && deg >= 174) {
      if (hw_.wheelHome(req_.med)) return fail(F_WHEEL_SLIP);  // the servo turned but the wheel didn't
      return enter(DROPPING, ms);
    }
    if (phase_ == DROPPING) {
      const bool both = hits_[0] && hits_[1];
      if (both && ms - (lastHit_[0] > lastHit_[1] ? lastHit_[0] : lastHit_[1]) > SETTLE_MS) {
        if (!hw_.servoGoto(req_.med, 0)) return fail(F_SERVO);
        return enter(RETURNING, ms);
      }
      if (!both && ms - since_ > DROP_MS) return fail(hits_[0] || hits_[1] ? F_ONE_BEAM : F_NO_DROP);
    }
    if (phase_ == RETURNING && deg <= 6 && ms - since_ > SETTLE_MS) {
      if (hits_[0] > 1 || hits_[1] > 1) return fail(F_EXTRA_DROP);
      if (!hw_.wheelHome(req_.med)) return fail(F_WHEEL_SLIP);
      hw_.servoPower(false);
      s.log[s.logCount - 1].state = L_DROPPED;
      phase_ = IDLE;
      trayBefore_ = true;
      if (!hw_.save(s)) return fail(F_SAVE);
      note("DROPPED", req_.person, req_.med, "");
    }
  }

  // ---- service, all behind the locked door ----
  Code setTime(uint32_t t) {
    if (!hw_.doorOpen()) return DOOR_CLOSED;
    if (t < 1735689600u) return BAD_REQUEST;  // before 2025
    s.lastTime = newestDose() > t ? newestDose() : t;
    return newestDose() > t + 120 ? BAD_REQUEST : commit();
  }
  Code setPerson(int i, uint32_t born, uint32_t flags, uint16_t doctorOk, bool adult) {
    if (!hw_.doorOpen()) return DOOR_CLOSED;
    if (i < 0 || i >= MAX_PEOPLE || !dateOk(born) || (flags & ~uint32_t(F_ALL)) || (doctorOk & ~0xFFu)) return BAD_REQUEST;
    if (!hw_.clockOk()) return CLOCK_BAD;
    const int age = ageOn(born, ymdFromEpoch(hw_.now()));
    if (age < 0 || (adult && age < 18)) return BAD_REQUEST;
    Person& p = s.people[i];
    // A slot keeps its birth date and dose history, so a day's limit can't be reset by editing the profile.
    if (p.used && p.born != born && dosesSince(i, 24 * HOUR)) return BUSY;
    p.used = 1; p.born = born; p.flags = flags; p.doctorOk = doctorOk; p.adult = adult; p.reviewed = hw_.now();
    return commit();
  }
  Code setPin(int i, const char* pin) {
    if (!hw_.doorOpen()) return DOOR_CLOSED;
    if (i < 0 || i >= MAX_PEOPLE || !s.people[i].used || !pinShapeOk(pin)) return BAD_REQUEST;
    Person& p = s.people[i];
    hw_.randomBytes(p.salt, 16);
    hashPin(p.salt, pin, p.pin);
    p.pinSet = 1; p.fails = 0; p.lockedUntil = 0;
    return commit();
  }
  Code setStock(int med, int count, uint32_t expires) {
    if (!hw_.doorOpen()) return DOOR_CLOSED;
    if (!medicineById(med) || med > LANES_FITTED || count < 0 || count > TUBES_PER_LANE || (count && !dateOk(expires))) return BAD_REQUEST;
    s.lanes[med - 1].count = uint8_t(count);
    s.lanes[med - 1].expires = expires;
    return commit();
  }
  Code clearFault() {
    if (!hw_.doorOpen()) return DOOR_CLOSED;
    if (hw_.beamBlocked(2)) return TRAY_FULL;
    if (hw_.clockOk() && hw_.now() + 120 < s.lastTime) return CLOCK_BAD;
    if (hw_.tempC() > RUINED_C) return TOO_HOT;
    for (int i = 1; i <= LANES_FITTED; i++)
      if (!hw_.wheelHome(i)) return SENSOR_BAD;
    s.fault = NO_FAULT;
    phase_ = IDLE;
    return commit();
  }
  // Lets the screen open someone's private pages. Wrong tries count toward the same lock-out.
  Code login(int person, const char* pin) { wait_ = 0; return phase_ == IDLE ? checkPin(person, pin) : BUSY; }
  // A dose taken from a bottle at home. It can only use up allowance, never add any, so it needs just the person's PIN.
  Code logElsewhere(int person, const char* pin, int med, int units, uint32_t agoSec) {
    if (phase_ != IDLE) return BUSY;
    if (!medicineById(med) || units < 1 || units > 20 || agoSec > DAY) return BAD_REQUEST;
    if (!hw_.clockOk()) return CLOCK_BAD;
    const Code c = checkPin(person, pin);
    if (c != OK) return c;
    pruneLog();
    if (s.logCount >= MAX_LOG) return LOG_FULL;
    Dose& d = s.log[s.logCount++];
    d.at = hw_.now() - agoSec; d.person = uint8_t(person); d.med = uint8_t(med); d.units = uint8_t(units); d.state = L_ELSEWHERE; d.approver = 0xFF;
    return commit();
  }

 private:
  Hardware& hw_;
  Phase phase_ = IDLE;
  Request req_;
  uint32_t since_ = 0, wait_ = 0, lastHit_[2] = {0, 0}, overSince_ = 0, strayAt_ = 0, trayBlockedSince_ = 0, wheelOffSince_ = 0;
  int hits_[2] = {0, 0};
  bool trayWasFull_ = false, trayBefore_ = false, trayAlarmed_ = false;

  void enter(Phase p, uint32_t ms) { phase_ = p; since_ = ms; overSince_ = 0; }

  Code check(const Request& r, bool withPins) {
    const Medicine* m = medicineById(r.med);
    if (!m || r.person < 0 || r.person >= MAX_PEOPLE || r.approver >= MAX_PEOPLE) return BAD_REQUEST;
    if (withPins && phase_ != IDLE) return BUSY;
    if (s.fault) return FAULTED;
    if (hw_.doorOpen()) return DOOR_OPEN;
    const uint32_t t = hw_.now();
    if (!hw_.clockOk() || t < 1735689600u || t + 120 < s.lastTime) return CLOCK_BAD;
    const Person& p = s.people[r.person];
    if (!p.used) return WHO;
    if (withPins) {
      const Code c = checkPin(r.person, r.pin);
      if (c != OK) return c;
    }
    if (t - p.reviewed > REVIEW_DAYS * DAY || p.reviewed > t) return REVIEW_DUE;
    const uint32_t today = ymdFromEpoch(t);
    const int age = ageOn(p.born, today);
    if (age < m->minAge) return TOO_YOUNG;
    if (age < 18) {
      if (r.approver < 0 || r.approver == r.person) return NEED_ADULT;
      const Person& a = s.people[r.approver];
      if (!a.used || !a.adult || ageOn(a.born, today) < 18) return NEED_ADULT;
      if (withPins && checkPin(r.approver, r.approverPin) != OK) return ADULT_PIN;
    }
    if (p.flags & m->neverFlags) return NEVER;
    const bool doctor = p.doctorOk & (1u << (m->id - 1));
    if (!doctor && ((p.flags & m->askFlags) || (m->askFromAge && age >= m->askFromAge))) return ASK_DOCTOR;
    if ((r.answered & m->questions) != m->questions) return ANSWERS_MISSING;
    if (r.yes) return ANSWERED_YES;
    const Code c = checkLimits(r.person, *m, t);
    if (c != OK) return c;
    const Lane& lane = s.lanes[m->id - 1];
    if (m->id > LANES_FITTED || !lane.count) return EMPTY_LANE;
    if (lane.expires < today) return EXPIRED;
    const float temp = hw_.tempC();
    if (!(temp > COLD_C && temp <= HOT_C)) return TOO_HOT;  // also refuses a sensor that reads nonsense
    if (!hw_.beamsAlive()) return SENSOR_BAD;
    if (hw_.beamBlocked(2)) return TRAY_FULL;
    if (hw_.beamBlocked(0) || hw_.beamBlocked(1) || !hw_.wheelHome(m->id)) return SENSOR_BAD;
    if (s.logCount >= MAX_LOG && !canPrune()) return LOG_FULL;
    return OK;
  }

  // Counts every medicine that shares a class. Each is measured against its own daily maximum, and the shares add up:
  // three ibuprofen (half its limit) and two naproxen (two thirds) is already over one day's worth of NSAIDs.
  Code checkLimits(int person, const Medicine& m, uint32_t t) {
    uint32_t newest = 0, gap = 0;
    // Shares are in 1/3600ths, which every limit in the table divides exactly.
    uint32_t used = 0;
    const uint32_t whole = 3600, mine = whole / m.maxUnits24h * m.unitsPerTube;
    for (int i = 0; i < s.logCount; i++) {
      const Dose& d = s.log[i];
      const Medicine* o = medicineById(d.med);
      if (d.person != person || !o || !(o->classes & m.classes)) continue;
      if (d.at + DAY > t) used += whole / o->maxUnits24h * d.units;
      const uint32_t need = o->minGapSec > m.minGapSec ? o->minGapSec : m.minGapSec;  // the longer of the two gaps
      if (d.at + need > newest + gap) { newest = d.at; gap = need; }
    }
    if (newest && newest + gap > t) { wait_ = newest + gap - t; return TOO_SOON; }
    if (used + mine > whole) { wait_ = waitForRoom(person, m, t, whole - mine); return DAY_LIMIT; }
    if (m.maxDays && daysInARow(person, m, t) >= m.maxDays) return TOO_MANY_DAYS;
    return OK;
  }
  uint32_t waitForRoom(int person, const Medicine& m, uint32_t t, uint32_t room) {
    for (uint32_t w = 300; w <= DAY; w += 300) {
      uint32_t used = 0;
      for (int i = 0; i < s.logCount; i++) {
        const Dose& d = s.log[i];
        const Medicine* o = medicineById(d.med);
        if (d.person == person && o && (o->classes & m.classes) && d.at + DAY > t + w) used += 3600u / o->maxUnits24h * d.units;
      }
      if (used <= room) return w;
    }
    return DAY;
  }
  // How many of the days just before now each had a dose, with no day off between them.
  int daysInARow(int person, const Medicine& m, uint32_t t) {
    int days = 0;
    for (uint32_t back = 1; back <= KEEP_DAYS; back++) {
      bool any = false;
      for (int i = 0; i < s.logCount && !any; i++) {
        const Dose& d = s.log[i];
        const Medicine* o = medicineById(d.med);
        any = d.person == person && o && (o->classes & m.classes) && d.at + back * DAY > t && d.at + (back - 1) * DAY <= t;
      }
      if (any) days++;
      else if (back > 1) break;  // nothing yet in the last 24 h is no day off
    }
    return days;
  }

  static bool pinShapeOk(const char* p) {
    const size_t n = strlen(p);
    if (n < 4 || n > 8) return false;
    for (size_t i = 0; i < n; i++)
      if (p[i] < '0' || p[i] > '9') return false;
    return true;
  }
  static void hashPin(const uint8_t salt[16], const char* pin, uint8_t out[32]) {
    uint8_t buf[56] = {0};
    memcpy(buf, salt, 16);
    memcpy(buf + 16, pin, strlen(pin));
    sha256(buf, 24, out);
    for (int i = 0; i < PIN_ROUNDS; i++) {
      memcpy(buf + 24, out, 32);
      sha256(buf, 56, out);
    }
  }
  Code checkPin(int i, const char* pin) {
    if (i < 0 || i >= MAX_PEOPLE || !s.people[i].used) return WHO;
    Person& p = s.people[i];
    if (!p.pinSet) return PIN_NOT_SET;
    const uint32_t t = hw_.now();
    if (p.lockedUntil > t) { wait_ = p.lockedUntil - t; return PIN_LOCKED; }
    uint8_t h[32];
    if (!pinShapeOk(pin)) return PIN_WRONG;
    hashPin(p.salt, pin, h);
    uint8_t diff = 0;
    for (int k = 0; k < 32; k++) diff |= h[k] ^ p.pin[k];
    if (diff == 0) {
      if (p.fails) { p.fails = 0; hw_.save(s); }
      return OK;
    }
    if (++p.fails >= PIN_TRIES) { p.fails = 0; p.lockedUntil = t + PIN_LOCK_SEC; }
    hw_.save(s);  // so pulling the plug doesn't give five more tries
    return PIN_WRONG;
  }

  bool old(const Dose& d) const { return d.at + KEEP_DAYS * DAY < hw_.now(); }
  bool canPrune() const {
    for (int i = 0; i < s.logCount; i++)
      if (old(s.log[i])) return true;
    return false;
  }
  void pruneLog() {
    int n = 0;
    for (int i = 0; i < s.logCount; i++)
      if (!old(s.log[i])) s.log[n++] = s.log[i];
    s.logCount = uint16_t(n);
  }
  uint32_t newestDose() const {
    uint32_t t = 0;
    for (int i = 0; i < s.logCount; i++)
      if (s.log[i].at > t) t = s.log[i].at;
    return t;
  }
  bool dosesSince(int person, uint32_t sec) const {
    for (int i = 0; i < s.logCount; i++)
      if (s.log[i].person == person && s.log[i].at + sec > hw_.now()) return true;
    return false;
  }

  void trayWatch(uint32_t ms) {  // a tube left out where a child can reach it
    if (!hw_.beamBlocked(2) || phase_ != IDLE) { trayBlockedSince_ = 0; trayAlarmed_ = false; return; }
    if (!trayBlockedSince_) trayBlockedSince_ = ms ? ms : 1;
    if (!trayAlarmed_ && ms - trayBlockedSince_ > TRAY_ALARM_MS) { trayAlarmed_ = true; hw_.event("TRAY_LEFT"); }
  }

  Code commit() { return hw_.save(s) ? OK : (setFault(F_SAVE), SAVE_FAILED); }
  void setFault(Fault f) { if (!s.fault) s.fault = f; }
  void fail(Fault f) {
    hw_.servoPower(false);
    phase_ = IDLE;
    if (s.logCount && s.log[s.logCount - 1].state == L_RESERVED) s.log[s.logCount - 1].state = L_UNSURE;  // still counts as taken
    if (!s.fault) {
      s.fault = f;
      hw_.save(s);
      char b[48];
      snprintf(b, sizeof b, "FAULT %s", faultName(f));
      hw_.event(b);
    }
  }
  void note(const char* what, int person, int med, const char* why) {
    char b[80];
    snprintf(b, sizeof b, "%s %d %d%s%s", what, person, med, *why ? " " : "", why);
    hw_.event(b);
  }
};

// ---- the line protocol: "body*CRC", where CRC is CRC-16/CCITT-FALSE of body as four hex digits ----
inline uint16_t crc16(const char* p, size_t n) {
  uint16_t c = 0xFFFF;
  while (n--) {
    c ^= uint16_t(uint8_t(*p++)) << 8;
    for (int i = 0; i < 8; i++) c = c & 0x8000 ? uint16_t(c << 1) ^ 0x1021 : uint16_t(c << 1);
  }
  return c;
}

class Protocol {
 public:
  Protocol(Dispenser& d, Hardware& hw) : d_(d), hw_(hw) {}
  // Handles one line, without its newline. Writes the reply, also without a newline or CRC, or nothing if the line is damaged.
  bool handle(char* line, uint32_t ms, char* out, size_t cap, void (*emit)(void*, const char*), void* ctx) {
    char* star = strrchr(line, '*');
    if (!star || strlen(star + 1) != 4 || strtoul(star + 1, nullptr, 16) != crc16(line, size_t(star - line))) return false;
    *star = 0;
    char* a[12];
    int n = 0;
    for (char* t = strtok(line, " "); t && n < 12; t = strtok(nullptr, " ")) a[n++] = t;
    if (n < 2) return false;
    const unsigned long seq = strtoul(a[0], nullptr, 10);
    auto num = [&](int i) -> long { return i < n ? strtol(a[i], nullptr, 10) : -1; };
    auto u32 = [&](int i) -> uint32_t { return i < n ? uint32_t(strtoul(a[i], nullptr, 10)) : 0; };
    Code c = BAD_REQUEST;
    const char* cmd = a[1];
    if (!strcmp(cmd, "STATUS")) {
      snprintf(out, cap, "%lu OK %u %d %s %d %d %d %.1f %d %d %d %d %d %d %d %d", seq, unsigned(hw_.now()), int(d_.phase()), faultName(d_.s.fault),
               hw_.doorOpen(), hw_.clockOk(), hw_.beamBlocked(2), double(hw_.tempC()), d_.s.lanes[0].count, d_.s.lanes[1].count, d_.s.lanes[2].count,
               d_.s.lanes[3].count, d_.s.lanes[4].count, d_.s.lanes[5].count, d_.s.lanes[6].count, d_.s.lanes[7].count);
      return true;
    }
    if (!strcmp(cmd, "LOG") && n == 3) {
      const int person = int(num(2));
      for (int i = 0; i < d_.s.logCount; i++) {
        const Dose& x = d_.s.log[i];
        if (person >= 0 && x.person != person) continue;
        snprintf(out, cap, "%lu ROW %u %d %d %d %d %d", seq, unsigned(x.at), x.person, x.med, x.units, x.state, x.approver == 0xFF ? -1 : x.approver);
        emit(ctx, out);
      }
      c = OK;
    } else if (!strcmp(cmd, "PEOPLE") && n == 2) {
      for (int i = 0; i < MAX_PEOPLE; i++) {
        const Person& p = d_.s.people[i];
        if (!p.used) continue;
        snprintf(out, cap, "%lu ROW %d %u %u %d %d %d %u", seq, i, unsigned(p.born), unsigned(p.flags), p.doctorOk, p.adult, p.pinSet, unsigned(p.reviewed));
        emit(ctx, out);
      }
      c = OK;
    } else if (!strcmp(cmd, "REQ") && (n == 7 || n == 9)) {  // REQ person med answered yes pin [approver approverPin]
      Request r;
      r.person = int(num(2)); r.med = int(num(3)); r.answered = uint16_t(num(4)); r.yes = uint16_t(num(5));
      copyPin(r.pin, a[6]);
      if (n == 9) { r.approver = int(num(7)); copyPin(r.approverPin, a[8]); }
      c = d_.request(r, ms);
    } else if (!strcmp(cmd, "CANCEL")) { d_.cancel(); c = OK;
    } else if (!strcmp(cmd, "LOGIN") && n == 4) {
      char pin[9] = {0};
      copyPin(pin, a[3]);
      c = d_.login(int(num(2)), pin);
    } else if (!strcmp(cmd, "TAKEN") && n == 7) {  // TAKEN person pin med units agoSeconds
      char pin[9] = {0};
      copyPin(pin, a[3]);
      c = d_.logElsewhere(int(num(2)), pin, int(num(4)), int(num(5)), u32(6));
    } else if (!strcmp(cmd, "PERSON") && n == 7) c = d_.setPerson(int(num(2)), u32(3), u32(4), uint16_t(num(5)), num(6) == 1);
    else if (!strcmp(cmd, "PIN") && n == 4) c = d_.setPin(int(num(2)), a[3]);
    else if (!strcmp(cmd, "STOCK") && n == 5) c = d_.setStock(int(num(2)), int(num(3)), u32(4));
    else if (!strcmp(cmd, "CLEAR") && n == 2) c = d_.clearFault();
    else if (!strcmp(cmd, "TIME") && n == 3) {
      c = d_.setTime(u32(2));
      if (c == OK) setClock_ = u32(2);
    }
    if (c == OK) snprintf(out, cap, "%lu OK", seq);
    else snprintf(out, cap, "%lu NO %s %u", seq, codeName(c), unsigned(d_.waitSeconds()));
    return true;
  }
  uint32_t takeClock() { const uint32_t t = setClock_; setClock_ = 0; return t; }  // new time for the battery clock, or 0

 private:
  Dispenser& d_;
  Hardware& hw_;
  uint32_t setClock_ = 0;
  static void copyPin(char out[9], const char* in) { snprintf(out, 9, "%s", strlen(in) <= 8 ? in : ""); }
};

}  // namespace kiosk
