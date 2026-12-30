// The dispenser controller's hardware layer. Every rule is in dispenser_core.h; this file only reads pins and moves servos.
#include <Arduino.h>
#include <LittleFS.h>
#include <Preferences.h>
#include <Wire.h>

#include "dispenser_core.h"
#include "scs_servo.h"
using namespace kiosk;

// ---- wiring, the same as the table in README.md ----
constexpr int PIN_BUTTON = 4, PIN_DOOR = 5, PIN_BEAM[3] = {6, 7, 15}, PIN_EMIT[3] = {10, 11, 12}, PIN_SDA = 8, PIN_SCL = 9;
constexpr int PIN_SERVO_EN = 16, PIN_SERVO_TX = 17, PIN_SERVO_RX = 18, PIN_LAMP = 42;
constexpr int PIN_HOME[8] = {1, 2, 13, 14, 21, 39, 40, 41};
constexpr uint8_t RTC = 0x68;  // DS3231

static volatile uint32_t beamAt[2] = {0, 0};
static volatile bool beamsBeingTested = false;
static void IRAM_ATTR beam0() { if (!beamsBeingTested && !beamAt[0]) beamAt[0] = millis() | 1; }
static void IRAM_ATTR beam1() { if (!beamsBeingTested && !beamAt[1]) beamAt[1] = millis() | 1; }

static void sendLine(const char* body) {
  char b[220];
  snprintf(b, sizeof b, "%s*%04X\n", body, crc16(body, strlen(body)));
  Serial.print(b);
}

class Box : public Hardware {
 public:
  void start() {
    pinMode(PIN_SERVO_EN, OUTPUT);
    digitalWrite(PIN_SERVO_EN, LOW);  // the wiring also pulls it low, so the servos have no power during a reset
    pinMode(PIN_BUTTON, INPUT_PULLUP);
    pinMode(PIN_DOOR, INPUT_PULLUP);
    pinMode(PIN_LAMP, OUTPUT);
    for (int p : PIN_BEAM) pinMode(p, INPUT_PULLUP);
    for (int p : PIN_EMIT) { pinMode(p, OUTPUT); digitalWrite(p, HIGH); }
    for (int p : PIN_HOME) pinMode(p, INPUT_PULLUP);
    Wire.begin(PIN_SDA, PIN_SCL);
    Wire.setTimeOut(20);
    servos_.begin(PIN_SERVO_RX, PIN_SERVO_TX);
    readClock();
    delay(5);
    attachInterrupt(digitalPinToInterrupt(PIN_BEAM[0]), beam0, FALLING);
    attachInterrupt(digitalPinToInterrupt(PIN_BEAM[1]), beam1, FALLING);
  }
  void refresh() { if (millis() - clockRead_ > 250) readClock(); }

  uint32_t now() override { return time_; }
  bool clockOk() override { return clockOk_; }
  bool doorOpen() override { return digitalRead(PIN_DOOR) == HIGH; }  // a broken wire also reads as open
  bool beamBlocked(int b) override { return digitalRead(PIN_BEAM[b]) == LOW; }
  bool beamsAlive() override {
    beamsBeingTested = true;
    bool ok = true;
    for (int p : PIN_EMIT) digitalWrite(p, LOW);
    delay(4);
    for (int p : PIN_BEAM) ok = ok && digitalRead(p) == LOW;  // no light, so each must report a blocked beam
    for (int p : PIN_EMIT) digitalWrite(p, HIGH);
    delay(4);
    beamsBeingTested = false;
    return ok;
  }
  bool wheelHome(int lane) override { return digitalRead(PIN_HOME[lane - 1]) == LOW; }
  float tempC() override { return temp_; }
  void servoPower(bool on) override {
    digitalWrite(PIN_SERVO_EN, on);
    if (on) delay(150);  // the regulator's soft start, then the servo's own start-up
  }
  bool servoGoto(int lane, int degrees) override { return servos_.go(lane, SERVO_HOME + int(degrees * 1023L / 300), 700); }
  bool servoRead(int lane, int& degrees, int& loadPct) override {
    int pos, load;
    for (int tries = 0; tries < 3; tries++)
      if (servos_.read(lane, pos, load)) {
        degrees = int((pos - SERVO_HOME) * 300L / 1023);
        loadPct = load / 10;
        return true;
      }
    return false;
  }
  // Two copies, written in turn, each with a counter and a checksum. A power cut can spoil only the one being written.
  bool save(const State& s) override {
    const uint32_t n = copy_ + 1;
    const char* name = n & 1 ? "/a" : "/b";
    const uint32_t head[2] = {n, checksum(s, n)};
    File f = LittleFS.open(name, "w");
    if (!f) return false;
    const bool wrote = f.write(reinterpret_cast<const uint8_t*>(head), 8) == 8 && f.write(reinterpret_cast<const uint8_t*>(&s), sizeof s) == sizeof s;
    f.close();
    uint32_t got;
    if (!wrote || !readCopy(name, scratch_, got) || got != n || memcmp(&scratch_, &s, sizeof s)) return false;
    copy_ = n;
    return true;
  }
  bool load(State& s, bool& firstRun) {
    Preferences flag;
    flag.begin("kiosk", false);
    firstRun = !flag.getBool("used", false);
    if (firstRun) flag.putBool("used", true);
    flag.end();
    uint32_t a = 0, b = 0;
    const bool okA = readCopy("/a", scratch_, a);
    if (okA) { s = scratch_; copy_ = a; }
    if (readCopy("/b", scratch_, b) && (!okA || b > a)) { s = scratch_; copy_ = b; return true; }
    return okA;
  }
  void randomBytes(uint8_t* out, int n) override { esp_fill_random(out, n); }
  void event(const char* text) override {
    char b[120];
    snprintf(b, sizeof b, "! %s", text);
    sendLine(b);
  }
  void setClock(uint32_t t) {
    const uint32_t ymd = ymdFromEpoch(t), s = t % DAY;
    const uint8_t v[7] = {bcd(s % 60), bcd(s / 60 % 60), bcd(s / 3600), uint8_t((t / DAY + 4) % 7 + 1), bcd(ymd % 100), bcd(ymd / 100 % 100), bcd(ymd / 10000 % 100)};
    Wire.beginTransmission(RTC);
    Wire.write(0);
    Wire.write(v, 7);
    Wire.endTransmission();
    Wire.beginTransmission(RTC);  // clear the "clock stopped" mark
    Wire.write(0x0F);
    Wire.write(0);
    Wire.endTransmission();
    readClock();
  }

 private:
  static constexpr int SERVO_HOME = 205;  // of 1023. Set this so the pocket faces straight up.
  ScsServos servos_;
  State scratch_;
  uint32_t time_ = 0, copy_ = 0, clockRead_ = 0;
  bool clockOk_ = false;
  float temp_ = NAN;

  static uint8_t bcd(uint32_t n) { return uint8_t(n / 10 << 4 | n % 10); }
  static uint32_t bin(uint8_t b) { return (b >> 4) * 10 + (b & 15); }
  static uint32_t checksum(const State& s, uint32_t n) {
    uint8_t h[32];
    sha256(reinterpret_cast<const uint8_t*>(&s), sizeof s, h);
    uint32_t c;
    memcpy(&c, h, 4);
    return c ^ n * 2654435761u;
  }
  bool readCopy(const char* name, State& s, uint32_t& n) {
    uint32_t head[2];
    File f = LittleFS.open(name, "r");
    if (!f) return false;
    const bool ok = f.size() == 8 + sizeof s && f.read(reinterpret_cast<uint8_t*>(head), 8) == 8 && f.read(reinterpret_cast<uint8_t*>(&s), sizeof s) == sizeof s;
    f.close();
    n = head[0];
    return ok && s.version == State().version && s.logCount <= MAX_LOG && head[1] == checksum(s, n);
  }
  bool regs(uint8_t from, uint8_t* out, int n) {
    Wire.beginTransmission(RTC);
    Wire.write(from);
    if (Wire.endTransmission(false) || Wire.requestFrom(int(RTC), n) != n) return false;
    while (n--) *out++ = uint8_t(Wire.read());
    return true;
  }
  void readClock() {
    clockRead_ = millis();
    uint8_t r[19];
    if (!regs(0, r, 19)) { clockOk_ = false; temp_ = NAN; return; }
    temp_ = int8_t(r[17]) + (r[18] >> 6) * 0.25f;
    // Days since 1970, from Howard Hinnant's days_from_civil
    const int m = int(bin(r[5] & 0x1F)), d = int(bin(r[4] & 0x3F)), y = 2000 + int(bin(r[6])) - (m <= 2);
    const int era = y / 400, yoe = y - era * 400, doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1, doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    time_ = uint32_t(era * 146097 + doe - 719468) * DAY + bin(r[2] & 0x3F) * 3600 + bin(r[1] & 0x7F) * 60 + bin(r[0] & 0x7F);
    clockOk_ = !(r[15] & 0x80) && m >= 1 && m <= 12 && time_ > 1735689600u;
  }
};

static Box box;
static Dispenser dispenser(box);
static Protocol protocol(dispenser, box);

void setup() {
  box.start();
  Serial.setTxBufferSize(4096);
  Serial.begin(115200);
  const bool fs = LittleFS.begin(true);
  bool firstRun = false;
  const bool loaded = fs && box.load(dispenser.s, firstRun);
  dispenser.begin(loaded, firstRun);
  enableLoopWDT();  // if this program ever hangs, the chip restarts with the servos off
  box.event("BOOT");
}

void loop() {
  static char line[200];
  static size_t n = 0;
  static uint32_t lastTick = 0, buttonDown = 0;
  static bool pressed = true;  // a button held down or stuck at power-up doesn't count as a press
  static char out[220];

  box.refresh();
  while (Serial.available()) {
    const char c = char(Serial.read());
    if (c == '\n' || c == '\r') {
      line[n] = 0;
      if (n && protocol.handle(line, millis(), out, sizeof out, [](void*, const char* s) { sendLine(s); }, nullptr)) {
        const uint32_t t = protocol.takeClock();
        if (t) box.setClock(t);
        sendLine(out);
      }
      n = 0;
    } else if (n < sizeof line - 1) line[n++] = c;
    else n = 0;
  }

  for (int i = 0; i < 2; i++)
    if (beamAt[i]) { const uint32_t at = beamAt[i]; beamAt[i] = 0; dispenser.beamHit(i, at); }

  const uint32_t ms = millis();
  if (digitalRead(PIN_BUTTON) == LOW) {
    if (!buttonDown) buttonDown = ms | 1;
    if (!pressed && ms - buttonDown > 40) { pressed = true; dispenser.button(ms); }
  } else { buttonDown = 0; pressed = false; }
  digitalWrite(PIN_LAMP, dispenser.phase() == Dispenser::CONFIRM ? ms / 400 % 2 : LOW);

  if (millis() - lastTick >= 10) { lastTick = millis(); dispenser.tick(lastTick); }
  delay(1);
}
