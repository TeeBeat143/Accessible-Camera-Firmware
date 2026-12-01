# Accessible Camera Mount Firmware (GNG 2101)

ESP32 firmware for a motorized, accessible smartphone camera rig developed for **GNG 2101**. It combines 2-axis pan/tilt servo control, linear actuator height adjustment, and Bluetooth Low Energy (BLE) HID control of an iPhone's camera in a single non-blocking loop.

## Features

- **Dual-Mode Joystick Control:** Toggle between 2-axis pan/tilt positioning and vertical linear actuator adjustment with a single stick press.
- **BLE Smartphone Control:** Pairs as a standard BLE keyboard (`CamRig`). One button takes photos, the other starts/stops video, using the iPhone's volume-button camera shortcuts.
- **Stateless Photo Button:** The photo button just sends a volume-up tap, so there is no phone state to lose track of.
- **Input Safety Guards:** Software debouncing, simultaneous-press rejection, boot-hold lockout, minimum recording hold time, and an automatic BLE disconnect watchdog.
- **Live Serial Telemetry:** 115200-baud status output every 250 ms for calibration and debugging.

---

## Hardware & Pinout

Designed for an **ESP32** microcontroller connected to a 2-axis analog joystick (with push-button select), two external push buttons, two hobby servos, and an H-bridge motor driver for a linear actuator.

| Component | Signal / Net | ESP32 GPIO | Direction / Notes |
| :--- | :--- | :---: | :--- |
| **Joystick X (Horizontal)** | `JOY_X_PIN` | `34` | Analog input (12-bit ADC, `0-4095`) |
| **Joystick Y (Vertical)** | `JOY_Y_PIN` | `35` | Analog input (12-bit ADC, `0-4095`) |
| **Joystick Select** | `JOY_SEL_PIN` | `22` | `INPUT_PULLUP` (active-LOW) |
| **Video Button** | `VIDEO_BTN_PIN` (`J10 BTN_POWER`) | `26` | `INPUT_PULLUP` (active-LOW) |
| **Photo Button** | `SHUTTER_BTN_PIN` (`J11 BTN_RECORD`) | `33` | `INPUT_PULLUP` (active-LOW) |
| **Tilt Servo** | `TILT_SERVO_PIN` | `18` | 50 Hz PWM (`500-2400 us`) |
| **Pan Servo** | `PAN_SERVO_PIN` | `32` | 50 Hz PWM (`500-2400 us`) |
| **Actuator Up / Extend** | `L_PWM` | `27` | Digital output to H-bridge |
| **Actuator Down / Retract** | `R_PWM` | `14` | Digital output to H-bridge |

> **Note:** The pan servo was originally on GPIO 19. That pin was found stuck at 3.3 V, so the pan signal was moved to GPIO 32. Leave GPIO 19 unused, and update the schematic label on `J4 SERVO_PAN` to match.

---

## Controls

### Movement (Joystick)

Pressing the joystick (`JOY_SEL_PIN`) toggles between **Pan/Tilt (`PT`)** mode (default on boot) and **Actuator (`ACT`)** mode.

- **Pan/Tilt Mode (`PT`):** Actuator outputs are held `LOW`. X-axis pans (`15-165 deg`, starts at `90 deg`); Y-axis tilts (`45-128 deg`, starts at `90 deg`).
- **Actuator Mode (`ACT`):** Y-axis drives the linear actuator up (`L_PWM = HIGH`) or down (`R_PWM = HIGH`). Returning the stick to center stops movement.

### Camera Control (BLE Buttons)

The firmware assumes the iPhone is **already unlocked with the Camera app open in Photo mode**. It does not wake the phone, open the camera, or switch modes. A Bluetooth keyboard has no command for those.

| Button | Action | What is sent |
| :--- | :--- | :--- |
| **Photo** (`SHUTTER_BTN_PIN`, GPIO 33) | Tap = take a photo | Volume-up tap, then a 700 ms cooldown |
| **Video** (`VIDEO_BTN_PIN`, GPIO 26) | 1st press = start video | Volume-down is pressed and **held** (iPhone QuickTake) |
| | 2nd press = stop video | Volume-down is released |

Behaviour details:

- **QuickTake:** In Photo mode, holding a volume button records a QuickTake video and releasing it stops. The firmware holds the key until the Video button is pressed again, so it acts like click-to-start / click-to-stop.
- **Minimum hold:** A stop press within `1500 ms` of starting is ignored, so a quick double press can't turn into an accidental photo.
- **Restart gap:** A new recording can't start within `800 ms` of the last stop.
- **Photo during recording:** Ignored by default so it can't stop the video. Set `ALLOW_PHOTO_WHILE_REC = true` to experiment.
- **Simultaneous presses:** Pressing both buttons at the same moment is ignored.
- **Disconnect:** If Bluetooth drops while recording, the held key is cleared so nothing is left stuck on reconnect.
- **Boot:** A button held down at power-up does not fire when released.

---

## Setup & Installation

### 1. Required Software

| Item | Version / Notes |
| :--- | :--- |
| **ESP32 board package** (Espressif) | **2.0.17**. Newer cores (3.x/4.x) change the BLE API and the BLE Keyboard library does not compile on them. |
| **ESP32Servo** | Install from the Library Manager. |
| **ESP32 BLE Keyboard** by T-vK (`BleKeyboard.h`) | Install from GitHub: `https://github.com/T-vK/ESP32-BLE-Keyboard` |

Using the Arduino CLI:

```bash
arduino-cli core install esp32:esp32@2.0.17
arduino-cli config set library.enable_unsafe_install true
arduino-cli lib install --git-url https://github.com/T-vK/ESP32-BLE-Keyboard
```

### 2. Build & Flash

The BLE sketch needs the larger partition scheme (`huge_app`). Use the same board option for compile and upload:

```bash
arduino-cli compile --fqbn esp32:esp32:esp32:PartitionScheme=huge_app firmware
arduino-cli upload -p /dev/cu.usbserial-0001 --fqbn esp32:esp32:esp32:PartitionScheme=huge_app firmware
arduino-cli monitor -p /dev/cu.usbserial-0001 -c baudrate=115200
```

Replace the port with yours (`arduino-cli board list`). If the upload hangs on "Connecting...", hold the **BOOT** button on the ESP32.

> **Arduino build note:** the build tool auto-generates function prototypes above the first function, so all `struct`/`enum` types must be defined above the first function in `firmware.ino`.

### 3. Pair the iPhone

1. Open **Settings > Bluetooth** and tap **`CamRig`**. The Serial Monitor should show `ble=1`.
2. Open the Camera app and stay in **Photo** mode.
3. In **Settings > Camera**, leave **Use Volume Up for Burst** turned off.

---

## Configuration & Calibration

Key parameters at the top of the sketch:

| Constant | Default | Purpose |
| :--- | :---: | :--- |
| `DRY_RUN` | `false` | Set `true` to disable servo outputs for bench testing without hardware. |
| `DEBUG_STICK` | `true` | Appends normalized joystick values (`sx`, `sy`) to Serial output. |
| `centreX`, `centreY` | `2018`, `1968` | Measured resting ADC values for your joystick. |
| `DEAD_ZONE` | `750` | ADC dead zone around center to prevent drift. |
| `STICK_CURVE` | `1.0` | Response exponent (`1.0` = linear; `>1.0` = finer precision near center). |
| `PAN_SPEED`, `TILT_SPEED` | `80`, `80` | Maximum servo slew rate in degrees per second. |
| `PAN_MIN` / `PAN_MAX` | `15` / `165` | Software pan angle limits (degrees). |
| `TILT_MIN` / `TILT_MAX` | `45` / `128` | Software tilt angle limits (degrees). |
| `INVERT_TILT`, `INVERT_ACT` | `false` | Invert Y-axis direction for tilt servo or linear actuator. |
| `SHUTTER_COOLDOWN_MS` | `700` | Minimum time between photo presses. |
| `VIDEO_MIN_HOLD_MS` | `1500` | Minimum time before a recording can be stopped. |
| `VIDEO_RESTART_GAP_MS` | `800` | Pause after stopping before a new recording can start. |
| `ALLOW_PHOTO_WHILE_REC` | `false` | Experimental: allow a photo press while recording. |

---

## Serial Debugging

Open the Serial Monitor at **`115200` baud** to view live telemetry printed every 250 ms:

```text
mode=PT X=2020 Y=1965 pan=90 tilt=90 act=0 ble=1 shots=0 rec=0  sx=0.00 sy=0.00
```

`ble` is the Bluetooth connection (1 = connected), `shots` counts photo presses sent, and `rec` is 1 while the video key is being held.

---

## Known Limitations

- **iPhone only.** The photo/video approach relies on iOS volume-button camera shortcuts. Other phones were not tested.
- **Phone must already be unlocked, with the Camera app open in Photo mode.** A Bluetooth keyboard cannot wake a phone, open an app, or switch camera modes.
- **QuickTake hold is the part to verify on your phone.** Whether the iPhone treats a Bluetooth key held down as a physical volume-button hold should be confirmed by testing.
- **Taking a still during a recording** and **switching Photo/Video** are on-screen taps, so they are not available over a Bluetooth keyboard.
