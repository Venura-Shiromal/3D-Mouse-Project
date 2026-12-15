# 3D Mouse Project

An experimental 3D hand/mouse prototype that combines an MPU-6500 inertial
measurement unit, finger-input GPIOs, and an ESP32-S3. Live roll, pitch, and yaw
data is streamed over USB serial or Wi-Fi to a browser-based Three.js hand
visualizer.

The repository also contains DualShock 4 sensor experiments and several ESP-IDF
hardware/Wi-Fi test projects used while developing the current implementation.

## What It Does

- Reads accelerometer and gyroscope data from an MPU-6500 over I2C.
- Calibrates the gyro bias automatically at startup.
- Estimates roll and pitch with a complementary filter.
- Estimates yaw from the Z-axis gyro with a deadband.
- Reads three active-low finger inputs with software debouncing.
- Streams orientation and finger state as text frames over:
  - USB serial at 115200 baud
  - a WebSocket hosted by the ESP32-S3
- Displays a live, interactive hand model in the browser.
- Includes manual 3D control when no sensor is connected.

## Current Sensor Application

The primary application is [apps/Sensor/main/main.c](apps/Sensor/main/main.c).

### ESP32-S3 and MPU-6500 Wiring

| MPU-6500 | ESP32-S3 |
| --- | --- |
| VCC | 3.3 V |
| GND | GND |
| SDA | GPIO 5 |
| SCL | GPIO 4 |

The MPU-6500 I2C address is `0x68`, the I2C speed is 100 kHz, and the application
uses the `±250 dps` and `±2 g` sensor ranges.

### Finger Inputs

The three finger inputs in the current application are active-low inputs with
internal pull-ups.

| Finger | ESP32-S3 GPIO |
| --- | --- |
| Index | GPIO 1 |
| Middle | GPIO 42 |
| Pinky | GPIO 2 |

Connect a normally-open button or switch between each GPIO and GND (currently using wires with exposed copper). The frame
maps the states in this order: `F:<index><middle><pinky>`.

Each input is sampled every 5 ms and requires a stable 25 ms state change.

### Wi-Fi Access Point

The current firmware creates a soft access point:

- **SSID:** `MPU-6500-Test`
- **Password:** `esp32s3_test`
- **WebSocket:** `ws://192.168.4.1/ws`

The ESP32 listens for one or more browser WebSocket clients and sends the
following text frame about every 50 ms:

```text
RPY:roll,pitch,yaw,F:<index><middle><pinky>
```

For example:

```text
RPY:12.34,-4.56,78.90,F:101
```

The visualizer also accepts:

- JSON such as `{"roll":12.34,"pitch":-4.56,"yaw":78.90,"fingers":"101"}`
- CSV or whitespace-separated orientation values
- Labeled values such as `R:12.34 P:-4.56 Y:78.90`

## Browser Visualizer

The visualizer is in [apps/Visualizer/](apps/Visualizer/) and uses local vendored
Three.js files, so it does not require an npm install or CDN access.

Run it with any local HTTP server. For example:

```powershell
cd apps\Visualizer
python -m http.server 8080
```

Then open `http://localhost:8080/`.

### Connect by USB Serial

1. Flash and power the ESP32-S3.
2. Open the visualizer in Chrome or Edge.
3. Click **Connect Serial**.
4. Select the ESP32 serial/USB port.
5. The visualizer opens it at 115200 baud.

Web Serial is not available in every browser or over HTTPS. The local HTTP server
is recommended for USB serial use.

### Connect over Wi-Fi

1. Join the `MPU-6500-Test` Wi-Fi network.
2. Open the visualizer over HTTP.
3. Keep the WebSocket URL as `ws://192.168.4.1/ws`.
4. Click **Connect Wi-Fi**.

The visualizer cannot connect to a non-secure `ws://` endpoint from an HTTPS
page. Host or open it over HTTP instead.

### Controls

- **Calibrate:** sets the current live orientation as the visualizer zero point.
- **Reset Manual / Zero:** resets manual offsets and roll adjustments.
- **Manual roll slider:** adjusts roll while disconnected.
- **Pointer drag:** tilts/yaws the model when disconnected.
- **Shift + pointer drag:** rolls the model when disconnected.

## Build the ESP32 Firmware

### Requirements

- ESP32-S3 board
- ESP-IDF
- CMake
- VS Code with the Espressif IDF extension, or the ESP-IDF command-line tools

The code uses the ESP-IDF I2C master API and WebSocket HTTP server support. The
project defaults enable WebSocket support in [apps/Sensor/sdkconfig.defaults](apps/Sensor/sdkconfig.defaults).

### ESP-IDF CLI

From the repository root:

```powershell
cd apps\Sensor
idf.py set-target esp32s3
idf.py build
idf.py -p COM<number> flash monitor
```

Keep the sensor still during startup. The firmware collects 800 samples to
calculate its gyro bias before starting the live stream.

## Project Structure

```text
3D-Mouse-Project/
├── apps/
│   ├── Sensor/
│   │   ├── main/main.c          # Current ESP32-S3 firmware
│   │   ├── CMakeLists.txt
│   │   └── sdkconfig.defaults   # WebSocket server features
│   └── Visualizer/
│       ├── index.html           # Browser UI
│       ├── app.js               # Serial, WebSocket, and Three.js logic
│       ├── style.css
│       └── model/               # Vendored Three.js modules
├── tests/
│   ├── dualshock/               # DualShock 4 HID and sensor experiments
│   ├── esp_wifi_test/           # ESP32-S3 soft AP test
│   ├── mpu6500_test_vscode/     # Raw MPU-6500 VS Code test
│   ├── mpu6500_browser_integration/
│   │                            # USB serial RPY streaming test
│   └── hand_tracking_wifi/      # MPU-6500 and Wi-Fi test variant
├── documents/datasheets/        # MPU-6500 and ESP32-S3 datasheets
└── README.md
```

## Test Projects

### DualShock 4 Notebooks

[tests/dualshock/](tests/dualshock/) contains Windows HID experiments for reading
a Bluetooth DualShock 4 with Python.

- `Controller_SensorReading.ipynb` discovers the controller and reads raw gyro
  and accelerometer reports.
- `Calibration.ipynb` measures gyro and accelerometer offsets while the
  controller is flat and still.
- `SensorReading_Calibrated.ipynb` combines calibration and sensor reading.

Install the notebook dependency:

```powershell
python -m pip install hid
```

The notebooks contain a device-specific Windows HID path. Pair the controller
and replace the `path` value with the matching path from `hid.enumerate()`.

### ESP-IDF Tests

- [tests/mpu6500_test_vscode/](tests/mpu6500_test_vscode/) verifies MPU-6500 I2C
  communication and prints raw acceleration, gyro, and temperature data.
- [tests/mpu6500_browser_integration/](tests/mpu6500_browser_integration/)
  streams startup-calibrated roll, pitch, and yaw over USB serial for browser
  testing.
- [tests/hand_tracking_wifi/](tests/hand_tracking_wifi/) integrates MPU-6500
  orientation streaming over a WebSocket.
- [tests/esp_wifi_test/](tests/esp_wifi_test/) verifies ESP32-S3 soft AP startup
  and Wi-Fi connectivity.

Build directories are ignored and should not be committed. Several test folders
also contain generated SDK configuration and Eclipse/VS Code metadata.
