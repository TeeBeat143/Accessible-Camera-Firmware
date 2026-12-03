#include <ESP32Servo.h>
#include <BleKeyboard.h>      // T-vK "ESP32 BLE Keyboard" library (needs esp32 core 2.0.17)

#define L_PWM 27
#define R_PWM 14

const int JOY_X_PIN   = 34;   // HORZ
const int JOY_Y_PIN   = 35;   // VERT
const int JOY_SEL_PIN = 22;   // stick press
const int VIDEO_BTN_PIN   = 26;   // J10 BTN_POWER  -> start/stop video (iPhone QuickTake, camera stays in PHOTO mode)
const int SHUTTER_BTN_PIN = 33;   // J11 BTN_RECORD -> take a photo
const int TILT_SERVO_PIN = 18;
const int PAN_SERVO_PIN  = 32;

// ===== Settings =====
const bool  DRY_RUN      = false;
const bool  DEBUG_STICK  = true;
const int   DEAD_ZONE    = 750;
const float STICK_CURVE  = 1.0;
const float PAN_SPEED    = 80;
const float TILT_SPEED   = 80;
const int   PAN_MIN = 15,   PAN_MAX = 165;
const int   TILT_MIN = 45, TILT_MAX = 128;
const bool  INVERT_PAN  = true;   // changed here
const bool  INVERT_TILT = false;
const bool  INVERT_ACT  = true;

const unsigned long SHUTTER_COOLDOWN_MS = 700;   // ignore extra presses right after a shutter press
const unsigned long VIDEO_MIN_HOLD_MS   = 1500;  // iPhone needs the key held a moment before QuickTake starts
const unsigned long VIDEO_RESTART_GAP_MS = 800;  // pause after stopping before a new recording can start
const bool ALLOW_PHOTO_WHILE_REC = false;        // EXPERIMENT: set true to test photo press during recording

// Types go above the first function (Arduino auto-inserts prototypes there).
struct Button { int pin; bool last; unsigned long t; };

Servo panServo, tiltServo;
float panAngle = 90, tiltAngle = 90;
int centreX = 2018, centreY = 1968;
bool modePT = true;
int act = 0;                          // -1 down, 0 stop, 1 up
unsigned long lastMs, lastPrint = 0;

BleKeyboard ble("CamRig", "DIY", 100);

Button selBtn  = {JOY_SEL_PIN,     HIGH, 0};
Button modeBtn = {VIDEO_BTN_PIN,   HIGH, 0};
Button shutBtn = {SHUTTER_BTN_PIN, HIGH, 0};

unsigned long lastShutter = 0;
int shots = 0;
bool videoHeld = false;                 // volume-down is being held down = QuickTake recording
unsigned long videoStart = 0, videoStop = 0;

// debouncer: true once per press (on the falling edge)
bool pressed(Button &b, unsigned long now) {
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

// ======================= Phone =======================
// Volume-up tap = take a photo (camera app kept in PHOTO mode).
void phoneShutter(unsigned long now) {
  if (!ble.isConnected()) { Serial.println("shutter ignored: BLE not connected"); return; }
  if (videoHeld && !ALLOW_PHOTO_WHILE_REC) { Serial.println("photo ignored: recording"); return; }
  if (now - lastShutter < SHUTTER_COOLDOWN_MS) return;
  lastShutter = now;
  ble.write(KEY_MEDIA_VOLUME_UP);
  shots++;
}

// iPhone trick: stay in PHOTO mode. Holding a volume button starts a QuickTake
// video, releasing it stops. We "hold" the key until the button is pressed again,
// so it behaves like click-to-start / click-to-stop.
// Volume DOWN is used because it works for QuickTake even if "Use Volume Up for Burst" is on.
void phoneToggleVideo(unsigned long now) {
  if (!ble.isConnected()) { Serial.println("video button ignored: BLE not connected"); return; }
  if (!videoHeld) {
    if (now - videoStop < VIDEO_RESTART_GAP_MS) return;
    ble.press(KEY_MEDIA_VOLUME_DOWN);          // key goes down and STAYS down
    videoHeld = true;
    videoStart = now;
    Serial.println("VIDEO: start (key held)");
  } else {
    if (now - videoStart < VIDEO_MIN_HOLD_MS) return;   // too soon: would be a photo, not a video
    ble.release(KEY_MEDIA_VOLUME_DOWN);        // key up = recording stops
    videoHeld = false;
    videoStop = now;
    Serial.println("VIDEO: stop (key released)");
  }
}

// Link lost while "holding": clear the key state so nothing is stuck on reconnect.
void phoneWatchdog(unsigned long now) {
  if (videoHeld && !ble.isConnected()) {
    ble.releaseAll();
    videoHeld = false;
    videoStop = now;
    Serial.println("BLE lost -> video state cleared");
  }
}

void handlePhoneButtons(unsigned long now) {
  bool m = pressed(modeBtn, now);   // always poll both so no press is lost
  bool s = pressed(shutBtn, now);
  if (m && s) return;               // simultaneous = accidental, ignore both
  if (s) phoneShutter(now);
  else if (m) phoneToggleVideo(now);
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
  pinMode(VIDEO_BTN_PIN, INPUT_PULLUP);
  pinMode(SHUTTER_BTN_PIN, INPUT_PULLUP);
  pinMode(L_PWM, OUTPUT);
  pinMode(R_PWM, OUTPUT);
  digitalWrite(L_PWM, LOW);
  digitalWrite(R_PWM, LOW);

  // a button held down at boot must not fire when released
  selBtn.last  = digitalRead(JOY_SEL_PIN);     selBtn.t  = millis();
  modeBtn.last = digitalRead(VIDEO_BTN_PIN);    modeBtn.t = millis();
  shutBtn.last = digitalRead(SHUTTER_BTN_PIN); shutBtn.t = millis();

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
  phoneWatchdog(now);
  handlePhoneButtons(now);

  int rawX = analogRead(JOY_X_PIN);
  int rawY = analogRead(JOY_Y_PIN);
  float x = stickValue(rawX, centreX);
  float y = stickValue(rawY, centreY);

  if (modePT) {
    // motor off
    digitalWrite(L_PWM, LOW);
    digitalWrite(R_PWM, LOW);
    act = 0;
    panAngle  += (INVERT_PAN ? -x : x) * PAN_SPEED * dt;   // changed here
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
    Serial.printf("mode=%s X=%d Y=%d pan=%d tilt=%d act=%d ble=%d shots=%d rec=%d",
                  modePT ? "PT" : "ACT", rawX, rawY, (int)panAngle, (int)tiltAngle,
                  act, ble.isConnected(), shots, videoHeld);
    if (DEBUG_STICK) Serial.printf("  sx=%.2f sy=%.2f", x, y);
    Serial.println();
  }
  delay(10);
}