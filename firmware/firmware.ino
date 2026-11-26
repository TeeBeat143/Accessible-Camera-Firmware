#include <ESP32Servo.h>

#define L_PWM 27
#define R_PWM 14

const int JOY_X_PIN   = 34;   // HORZ
const int JOY_Y_PIN   = 35;   // VERT
const int JOY_SEL_PIN = 22;   // stick press
const int CAM_BTN_PIN = 26;   // camera on/off toggle
const int REC_BTN_PIN = 33;   // record start/stop toggle
const int TILT_SERVO_PIN = 18;
const int PAN_SERVO_PIN  = 19;

// ===== Settings =====
const bool  DRY_RUN      = false;
const bool  DEBUG_STICK  = true;
const int   DEAD_ZONE    = 550;
const float STICK_CURVE  = 1.0;
const float PAN_SPEED    = 80;
const float TILT_SPEED   = 80;
const int   PAN_MIN = 15,   PAN_MAX = 165;
const int   TILT_MIN = 45, TILT_MAX = 128;
const bool  INVERT_TILT = false;
const bool  INVERT_ACT  = false;

Servo panServo, tiltServo;
float panAngle = 90, tiltAngle = 90;
int centreX = 2018, centreY = 1968;
bool modePT = true;
int act = 0;                          // -1 down, 0 stop, 1 up
int camOn = 0, recOn = 0;
unsigned long lastMs, lastPrint = 0;

struct Button { int pin; bool last; unsigned long t; };
Button selBtn = {JOY_SEL_PIN, HIGH, 0};
Button camBtn = {CAM_BTN_PIN, HIGH, 0};
Button recBtn = {REC_BTN_PIN, HIGH, 0};

// debouncer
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
  pinMode(CAM_BTN_PIN, INPUT_PULLUP);
  pinMode(REC_BTN_PIN, INPUT_PULLUP);
  pinMode(L_PWM, OUTPUT);
  pinMode(R_PWM, OUTPUT);
  digitalWrite(L_PWM, LOW);
  digitalWrite(R_PWM, LOW);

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
  lastMs = millis();
}

void loop() {
  unsigned long now = millis();
  float dt = (now - lastMs) / 1000.0;
  lastMs = now;

  // buttons
  if (pressed(selBtn, now)) { modePT = !modePT; act = 0; }
  if (pressed(camBtn, now)) camOn = !camOn;
  if (pressed(recBtn, now)) recOn = !recOn;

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
    Serial.printf("mode=%s X=%d Y=%d pan=%d tilt=%d act=%d cam=%d rec=%d",
                  modePT ? "PT" : "ACT", rawX, rawY, (int)panAngle, (int)tiltAngle,
                  act, camOn, recOn);
    if (DEBUG_STICK) Serial.printf("  sx=%.2f sy=%.2f", x, y);
    Serial.println();
  }
  delay(10);
}