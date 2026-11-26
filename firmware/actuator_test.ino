// Joystick test: prints stick values to Serial and drives the actuator
// with BOTH axes. Either X or Y can move it up/down.
//   X right or Y up   -> actuator UP
//   X left  or Y down -> actuator DOWN
// If both axes are pushed, the one pushed further wins.

#define L_PWM 27
#define R_PWM 14

const int JOY_X_PIN = 34;
const int JOY_Y_PIN = 35;

const int  DEAD_ZONE  = 300;     // raw ADC counts (12-bit, 0-4095)
const bool INVERT_ACT = false;   // flip if actuator goes the wrong way
const bool INVERT_X   = false;   // flip if X feels backwards
const bool INVERT_Y   = false;   // flip if Y feels backwards

int centreX = 2048, centreY = 2048;

void setup() {
  Serial.begin(115200);
  pinMode(L_PWM, OUTPUT);
  pinMode(R_PWM, OUTPUT);
  digitalWrite(L_PWM, LOW);
  digitalWrite(R_PWM, LOW);

  // Auto-calibrate centre: DON'T touch the stick for the first second
  Serial.println("Calibrating centre - leave the stick alone...");
  delay(500);
  long sx = 0, sy = 0;
  for (int i = 0; i < 100; i++) {
    sx += analogRead(JOY_X_PIN);
    sy += analogRead(JOY_Y_PIN);
    delay(5);
  }
  centreX = sx / 100;
  centreY = sy / 100;
  Serial.printf("Centre: X=%d Y=%d\n", centreX, centreY);
}

void loop() {
  int rawX = analogRead(JOY_X_PIN);
  int rawY = analogRead(JOY_Y_PIN);

  int dx = rawX - centreX;
  int dy = rawY - centreY;
  if (INVERT_X) dx = -dx;
  if (INVERT_Y) dy = -dy;

  // Ignore anything inside the dead zone
  if (abs(dx) < DEAD_ZONE) dx = 0;
  if (abs(dy) < DEAD_ZONE) dy = 0;

  // Pick whichever axis is pushed further
  int drive = (abs(dx) >= abs(dy)) ? dx : dy;

  int act = 0;                       // 1 = up, -1 = down, 0 = stop
  if (drive > 0) act = 1;
  else if (drive < 0) act = -1;
  if (INVERT_ACT) act = -act;

  digitalWrite(L_PWM, act == 1  ? HIGH : LOW);
  digitalWrite(R_PWM, act == -1 ? HIGH : LOW);

  Serial.printf("rawX=%4d rawY=%4d | dx=%5d dy=%5d | actuator=%s\n",
                rawX, rawY, dx, dy,
                act == 1 ? "UP" : (act == -1 ? "DOWN" : "STOP"));

  delay(100);
}