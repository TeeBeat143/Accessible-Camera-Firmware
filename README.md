# Accessible Camera Mount Firmware (GNG 2101)

ESP32 firmware for a motorized, accessible smartphone camera rig developed for **GNG 2101**. It combines 2-axis pan/tilt servo control, linear actuator height adjustment, and Bluetooth Low Energy (BLE) HID smartphone camera control into a single non-blocking loop.

## Features

- **Dual-Mode Joystick Control:** Toggle between 2-axis pan/tilt positioning and vertical linear actuator adjustment with a single stick press.
- **BLE Smartphone Control:** Pairs as a standard BLE keyboard (`CamRig`) to wake the phone, launch the camera app, switch between Photo and Video modes, trigger the shutter, and start/stop recording.
- **Non-Blocking Execution:** BLE keystroke sequences run asynchronously so pan, tilt, and actuator movement remain responsive at all times.
- **Input Safety Guards:** Software debouncing, simultaneous-press rejection, boot-hold lockout, recording-close protection, and automatic BLE disconnect watchdog.
- **Live Serial Telemetry:** 115200-baud status output every 250 ms for calibration and debugging.

---

## Hardware & Pinout

Designed for an **ESP32** microcontroller connected to a 2-axis analog joystick (with push-button select), two external push buttons, two hobby servos, and an H-bridge motor driver for a linear actuator.

| Component | Signal / Net | ESP32 GPIO | Direction / Notes |
| :--- | :--- | :---: | :--- |
| **Joystick X (Horizontal)** | `JOY_X_PIN` | `34` | Analog input (12-bit ADC, `0–4095`) |
| **Joystick Y (Vertical)** | `JOY_Y_PIN` | `35` | Analog input (12-bit ADC, `0–4095`) |
| **Joystick Select** | `JOY_SEL_PIN` | `22` | `INPUT_PULLUP` (active-LOW) |
| **Power / Mode Button** | `PWR_BTN_PIN` (`J10 BTN_POWER`) | `26` | `INPUT_PULLUP` (active-LOW) |
| **Record / Shutter Button** | `REC_BTN_PIN` (`J11 BTN_RECORD`) | `33` | `INPUT_PULLUP` (active-LOW) |
| **Tilt Servo** | `TILT_SERVO_PIN` | `18` | 50 Hz PWM (`500–2400 µs`) |
| **Pan Servo** | `PAN_SERVO_PIN` | `32` | 50 Hz PWM (`500–2400 µs`) |
| **Actuator Up / Extend** | `L_PWM` | `27` | Digital output to H-bridge |
| **Actuator Down / Retract** | `R_PWM` | `14` | Digital output to H-bridge |

---

## Controls

### Movement (Joystick)

Pressing the joystick (`JOY_SEL_PIN`) toggles between **Pan/Tilt (`PT`)** mode (default on boot) and **Actuator (`ACT`)** mode.

- **Pan/Tilt Mode (`PT`):** Actuator outputs are held `LOW`. X-axis pans (`0°–180°`, starts at `90°`); Y-axis tilts (`45°–128°`, starts at `90°`).
- **Actuator Mode (`ACT`):** Y-axis drives the linear actuator up (`L_PWM = HIGH`) or down (`R_PWM = HIGH`). Returning the stick to center stops movement.

### Camera Control (BLE Buttons)

Long-press threshold is **1200 ms**. Pressing both buttons simultaneously is ignored as an accidental input.

| Current Phone State | Power Button (`Short`) | Power Button (`Long`) | Record Button (`Short`) | Record Button (`Long`) |
| :--- | :--- | :--- | :--- | :--- |
| **`OFF`** | Wake phone & open Camera (`→ PHOTO`) | — | Wake phone & open Camera (`→ PHOTO`) | **Resync:** Force state to `PHOTO` (no BLE keys sent) |
| **`PHOTO`** | Switch to Video (`→ VIDEO`) | Close Camera (`→ OFF`) | Take photo (shutter + 900 ms cooldown) | — |
| **`VIDEO`** | Switch to Photo (`→ PHOTO`) | Close Camera (`→ OFF`) | Start recording (`→ REC`) | — |
| **`REC`** | Ignored (locked while recording) | Ignored (protects active footage) | Stop recording (`→ VIDEO`) | — |

> **Open-Loop State Tracking:** Because BLE HID cannot read the phone's screen, the ESP32 tracks camera state internally (`OFF`, `PHOTO`, `VIDEO`, `REC`). If the ESP32 loses Bluetooth connection, any running macro aborts and the state resets to `OFF`. If the camera app is already open on your phone after reconnecting, hold **Record** for 1.2 s to resync the firmware to `PHOTO` without sending keystrokes.

---

## Setup & Installation

### 1. Required Libraries

Install the following in the Arduino IDE (or PlatformIO):

1. **ESP32 Board Package** (Espressif Systems)
2. **ESP32Servo** (`ESP32Servo.h`)
3. **ESP32 BLE Keyboard** by T-vK (`BleKeyboard.h`)

### 2. Flash & Pair

1. Open the firmware sketch in Arduino IDE, select your ESP32 board and COM port, and upload.
2. On your smartphone, open Bluetooth settings and pair with **`CamRig`**.
3. Ensure your phone's camera app is configured to use **Volume Up** as the shutter/record trigger.

---

## Configuration & Calibration

Key parameters at the top of the sketch can be adjusted for your hardware and phone:

| Constant | Default | Purpose |
| :--- | :---: | :--- |
| `DRY_RUN` | `false` | Set `true` to disable servo outputs for bench testing without hardware. |
| `DEBUG_STICK` | `true` | Appends normalized joystick values (`sx`, `sy`) to Serial output. |
| `centreX`, `centreY` | `2018`, `1968` | Measured resting ADC values for your joystick. |
| `DEAD_ZONE` | `550` | ADC dead zone around center to prevent drift. |
| `STICK_CURVE` | `1.0` | Response exponent (`1.0` = linear; `>1.0` = finer precision near center). |
| `PAN_SPEED`, `TILT_SPEED` | `80`, `80` | Maximum servo slew rate in degrees per second. |
| `PAN_MIN` / `PAN_MAX` | `0` / `180` | Software pan angle limits (degrees). |
| `TILT_MIN` / `TILT_MAX` | `45` / `128` | Software tilt angle limits (degrees). |
| `INVERT_TILT`, `INVERT_ACT` | `false` | Invert Y-axis direction for tilt servo or linear actuator. |
| `DEBOUNCE_MS`, `LONG_MS` | `30`, `1200` | Button debounce window and long-press threshold (ms). |

### Tuning Phone Macros

If your phone uses different launcher shortcuts or takes longer to open the camera, adjust the keycodes and wait durations (`waitMs`) in the `SEQ_*` arrays:

- `SEQ_WAKE_OPEN`: `Left Shift` (900 ms) → `Left GUI` (1000 ms) → type `"camera"` (1200 ms) → `Return` (2500 ms)
- `SEQ_TO_VIDEO` / `SEQ_TO_PHOTO`: `Right Arrow` / `Left Arrow` (800 ms)
- `SEQ_SHUTTER` / `SEQ_REC_START` / `SEQ_REC_STOP`: `KEY_MEDIA_VOLUME_UP` (900 / 700 / 1000 ms)
- `SEQ_CLOSE`: `KEY_HOME` (600 ms)

---

## Serial Debugging

Open the Serial Monitor at **`115200` baud** to view live telemetry printed every 250 ms:

```text
mode=PT X=2020 Y=1965 pan=90 tilt=90 act=0 phone=PHOTO ble=1  sx=0.00 sy=0.00
