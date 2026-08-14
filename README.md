# 3D Mouse Project

Currently testing...

1. Trying to read raw data from dualshock 4 controller.
2. Using Dualshock 4 gyro and accelerometer data test how the mouse can link with it.

---

## 📁 Project Structure

```

3D-Mouse-Project/
├── tests/
│   └── dualshock/
│       ├── Calibration.ipynb                     # Calibration of DualShock Sensor Data
│       ├── Controller_SensorReading.ipynb        # Raw Sensor Data from DualShock 4
│       └── SensorReading_Calibrated.ipynb        # Sensor Data with Calibration
└── README.md                                     # This file

```
---

## 🧪 Notebooks Overview

| Notebook | Description |
| :--- | :--- |
| `Calibration.ipynb` | Calibrates gyro bias and accelerometer offsets (flat surface required) |
| `Controller_SensorReading.ipynb` | Reads raw gyro/accel data from DualShock 4 over Bluetooth |
| `SensorReading_Calibrated.ipynb` | Applies calibration offsets to sensor data for accurate orientation |

---

## 🚀 Quick Start

```bash
# Install dependencies
pip install hid pyautogui

# Run the calibrated version
python SensorReading_Calibrated.ipynb
