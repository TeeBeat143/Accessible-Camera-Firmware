#include <ESP32Servo.h>
#include <BleKeyboard.h>      // T-vK "ESP32 BLE Keyboard" library

#define L_PWM 27
#define R_PWM 14

const int JOY_X_PIN      = 34;   // HORZ
const int JOY_Y_PIN      = 35;   // VERT
const int JOY_SEL_PIN    = 22;   // stick press
const int PWR_BTN_PIN    = 26;   // J10 BTN_POWER  -> wake/open camera, photo<->video, long = close camera
const int REC_BTN_PIN    = 33;   // J11 BTN_RECORD -> shutter / start-stop recording
const int TILT_SERVO_PIN = 18;
const int PAN_SERVO_PIN  = 32;

// ===== Settings =====
const bool  DRY_RUN      = false;
const bool  DEBUG_STICK  = true;
const int   DEAD_ZONE    = 550;
const float STICK_CURVE  = 1.0;
const float PAN_SPEED    = 80;
const float TILT_SPEED   = 80;
const int   PAN_MIN = 0,   PAN_MAX = 180;
const int   TILT_MIN = 45, TILT_MAX = 128;
const bool  INVERT_TILT = false;
const bool  INVERT_ACT  = false;

const unsigned long DEBOUNCE_MS = 30;
const unsigned long LONG_MS     = 1200;   // long-press threshold

Servo panServo, tiltServo;
float panAngle = 90, tiltAngle = 90;
int centreX = 2018, centreY = 1968;
bool modePT = true;
int act = 0;                          // -1 down, 0 stop, 1 up
unsigned long lastMs, lastPrint = 0;

BleKeyboard ble("CamRig", "DIY", 100);

// ======================= Buttons =======================
enum Evt { EV_NONE, EV_SHORT, EV_LONG };

struct Btn {
  uint8_t pin;
  bool raw, stable, longFired;
  unsigned long tChange, tDown;
};

void btnInit(Btn &b, uint8_t pin) {
  b.pin = pin;
  b.raw = b.stable = digitalRead(pin);
  b.tChange = b.tDown = millis();
  b.longFired = (b.stable == LOW);   // held at boot -> ignore until released
}

// Debounced. SHORT fires on release (if not already a long press),
// LONG fires once while still held.
Evt btnPoll(Btn &b, unsigned long now) {
  bool r = digitalRead(b.pin);
  if (r != b.raw) { b.raw = r; b.tChange = now; }

  if (r != b.stable && now - b.tChange >= DEBOUNCE_MS) {
    b.stable = r;
    if (r == LOW) { b.tDown = now; b.longFired = false; }
    else if (!b.longFired) return EV_SHORT;
  }
  if (b.stable == LOW && !b.longFired && now - b.tDown >= LONG_MS) {
    b.longFired = true;
    return EV_LONG;
  }
  return EV_NONE;
}

// joystick select keeps the original simple debouncer
struct Button { int pin; bool last; unsigned long t; };
Button selBtn = {JOY_SEL_PIN, HIGH, 0};

bool pressed(struct Button &b, unsigned long now) {
  bool s = digitalRead(b.pin);
  if (s != b.last) {
    if (now - b.t > 25) {
      b.last = s;
      b.t = now;
      if (s == LOW) return true;
    }
  } else {
    b.t = now;
  }
  return false;
}

Btn pwrBtn, recBtn;

// ======================= Phone controller =======================
// The ESP32 can't see the phone, so this state is OPEN-LOOP (our best guess).
enum PhoneState : uint8_t { PH_OFF, PH_PHOTO, PH_VIDEO, PH_RECORDING };
PhoneState phone = PH_OFF;
const char* phoneName[] = {"OFF", "PHOTO", "VIDEO", "REC"};

enum StepKind : uint8_t { S_KEY, S_TEXT, S_SHUTTER, S_NONE };
struct Step { StepKind kind; uint8_t key; const char* text; uint16_t waitMs; };

// ---- Sequences (TUNE the waits/keys for your phone) ----
static const Step SEQ_WAKE_OPEN[] = {
  {S_KEY,  KEY_LEFT_SHIFT, nullptr,  900},   // harmless key to wake screen
  {S_KEY,  KEY_LEFT_GUI,   nullptr, 1000},   // open search/launcher
  {S_TEXT, 0,              "camera", 1200},
  {S_KEY,  KEY_RETURN,     nullptr, 2500},   // launch, wait for camera to load
};
static const Step SEQ_TO_VIDEO[]   = { {S_KEY, KEY_RIGHT_ARROW, nullptr, 800} };
static const Step SEQ_TO_PHOTO[]   = { {S_KEY, KEY_LEFT_ARROW,  nullptr, 800} };
static const Step SEQ_SHUTTER[]    = { {S_SHUTTER, 0, nullptr, 900} };   // photo + cooldown
static const Step SEQ_REC_START[]  = { {S_SHUTTER, 0, nullptr, 700} };
static const Step SEQ_REC_STOP[]   = { {S_SHUTTER, 0, nullptr, 1000} };
static const Step SEQ_CLOSE[]      = { {S_KEY, KEY_HOME, nullptr, 600} };

#define COUNT(a) (sizeof(a) / sizeof((a)[0]))

const Step* seq = nullptr;
uint8_t seqLen = 0, seqIdx = 0;
unsigned long seqNext = 0;
PhoneState seqResult = PH_OFF;

bool phoneBusy() { return seq != nullptr; }

void startSeq(const struct Step* s, uint8_t n, PhoneState result);
void startSeq(const struct Step* s, uint8_t n, PhoneState result) {
  seq = s; seqLen = n; seqIdx = 0; seqNext = millis(); seqResult = result;
}

void abortSeq() { seq = nullptr; }

// Non-blocking: servos/joystick keep running while a sequence plays.
void runSeq(unsigned long now) {
  if (!seq || (long)(now - seqNext) < 0) return;

  if (seqIdx >= seqLen) {          // last wait finished -> commit new state
    phone = seqResult;
    seq = nullptr;
    return;
  }
  const Step &st = seq[seqIdx++];
  switch (st.kind) {
    case S_KEY:     ble.write(st.key); break;
    case S_TEXT:    ble.print(st.text); break;
    case S_SHUTTER: ble.write(KEY_MEDIA_VOLUME_UP); break;
    default: break;
  }
  seqNext = now + st.waitMs;
}

void phoneWatchdog() {
  // Link lost: abort anything in flight, state becomes unknown -> OFF.
  if (!ble.isConnected() && (phone != PH_OFF || seq)) {
    abortSeq();
    phone = PH_OFF;
    Serial.println("BLE lost -> phone state reset");
  }
}

void wakeAndOpen() { startSeq(SEQ_WAKE_OPEN, COUNT(SEQ_WAKE_OPEN), PH_PHOTO); }

void onPowerShort() {
  switch (phone) {
    case PH_OFF:       wakeAndOpen(); break;
    case PH_PHOTO:     startSeq(SEQ_TO_VIDEO, COUNT(SEQ_TO_VIDEO), PH_VIDEO); break;
    case PH_VIDEO:     startSeq(SEQ_TO_PHOTO, COUNT(SEQ_TO_PHOTO), PH_PHOTO); break;
    case PH_RECORDING: break;   // can't switch modes while recording
  }
}

void onPowerLong() {
  // close camera; refused while recording so footage can't be lost by accident
  if (phone == PH_PHOTO || phone == PH_VIDEO)
    startSeq(SEQ_CLOSE, COUNT(SEQ_CLOSE), PH_OFF);
}

void onRecShort() {
  switch (phone) {
    case PH_OFF:       wakeAndOpen(); break;
    case PH_PHOTO:     startSeq(SEQ_SHUTTER,   COUNT(SEQ_SHUTTER),   PH_PHOTO); break;
    case PH_VIDEO:     startSeq(SEQ_REC_START, COUNT(SEQ_REC_START), PH_RECORDING); break;
    case PH_RECORDING: startSeq(SEQ_REC_STOP,  COUNT(SEQ_REC_STOP),  PH_VIDEO); break;
  }
}

void onRecLong() {
  // RESYNC: camera already open on the phone (e.g. after a reconnect)
  // -> tell the ESP32 "assume camera open in photo mode", send nothing.
  if (phone == PH_OFF) phone = PH_PHOTO;
}

void handlePhoneButtons(unsigned long now) {
  Evt pe = btnPoll(pwrBtn, now);
  Evt re = btnPoll(recBtn, now);

  if (pe == EV_NONE && re == EV_NONE) return;
  if (pe != EV_NONE && re != EV_NONE) return;          // simultaneous = accidental, ignore both
  if (phoneBusy()) return;                              // ignore presses mid-sequence
  if (!ble.isConnected() && !(re == EV_LONG)) {         // no link: nothing to send
    Serial.println("button ignored: BLE not connected");
    return;
  }

  if      (pe == EV_SHORT) onPowerShort();
  else if (pe == EV_LONG)  onPowerLong();
  else if (re == EV_SHORT) onRecShort();
  else if (re == EV_LONG)  onRecLong();
}

// ======================= Joystick =======================
float stickValue(int raw, int centre) {
  int d = raw - centre;
  if (abs(d) < DEAD_ZONE) return 0;
  float range = (d > 0 ? 4095 - centre : centre) - DEAD_ZONE;
  float v = constrain((abs(d) - DEAD_ZONE) / range, 0.0f, 1.0f);
  v = pow(v, STICK_CURVE);
  return d > 0 ? v : -v;
}

void setup() {
  Serial.begin(115200);
  pinMode(JOY_SEL_PIN, INPUT_PULLUP);
  pinMode(PWR_BTN_PIN, INPUT_PULLUP);
  pinMode(REC_BTN_PIN, INPUT_PULLUP);
  pinMode(L_PWM, OUTPUT);
  pinMode(R_PWM, OUTPUT);
  digitalWrite(L_PWM, LOW);
  digitalWrite(R_PWM, LOW);
  btnInit(pwrBtn, PWR_BTN_PIN);
  btnInit(recBtn, REC_BTN_PIN);

  if (!DRY_RUN) {
    ESP32PWM::allocateTimer(0);
    ESP32PWM::allocateTimer(1);
    panServo.setPeriodHertz(50);
    tiltServo.setPeriodHertz(50);
    panServo.attach(PAN_SERVO_PIN, 500, 2400);
    tiltServo.attach(TILT_SERVO_PIN, 500, 2400);
    panServo.write(90);
    tiltServo.write(90);
  }
  ble.begin();
  lastMs = millis();
}

void loop() {
  unsigned long now = millis();
  float dt = (now - lastMs) / 1000.0;
  lastMs = now;

  // buttons
  if (pressed(selBtn, now)) { modePT = !modePT; act = 0; }
  phoneWatchdog();
  handlePhoneButtons(now);
  runSeq(now);

  int rawX = analogRead(JOY_X_PIN);
  int rawY = analogRead(JOY_Y_PIN);
  float x = stickValue(rawX, centreX);
  float y = stickValue(rawY, centreY);

  if (modePT) {
    // motor off
    digitalWrite(L_PWM, LOW);
    digitalWrite(R_PWM, LOW);
    act = 0;
    panAngle  += x * PAN_SPEED * dt;
    tiltAngle += (INVERT_TILT ? -y : y) * TILT_SPEED * dt;
    panAngle  = constrain(panAngle, PAN_MIN, PAN_MAX);
    tiltAngle = constrain(tiltAngle, TILT_MIN, TILT_MAX);
    if (!DRY_RUN) {
      panServo.write((int)panAngle);
      tiltServo.write((int)tiltAngle);
    }
  } else {
    if (y == 0) act = 0;
    else act = ((y > 0) != INVERT_ACT) ? 1 : -1;

    // act sets direction
    digitalWrite(L_PWM, act == 1 ? HIGH : LOW);
    digitalWrite(R_PWM, act == -1 ? HIGH : LOW);
  }

  if (now - lastPrint >= 250) {
    lastPrint = now;
    Serial.printf("mode=%s X=%d Y=%d pan=%d tilt=%d act=%d phone=%s%s ble=%d",
                  modePT ? "PT" : "ACT", rawX, rawY, (int)panAngle, (int)tiltAngle,
                  act, phoneName[phone], phoneBusy() ? "(busy)" : "", ble.isConnected());
    if (DEBUG_STICK) Serial.printf("  sx=%.2f sy=%.2f", x, y);
    Serial.println();
  }
  delay(10);
}
