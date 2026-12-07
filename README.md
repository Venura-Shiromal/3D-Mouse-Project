# 3D Mouse Project

Currently testing...

Stage 1: Dualshock 4
1. Trying to read raw data from dualshock 4 controller.
2. Using Dualshock 4 gyro and accelerometer data test how the mouse can link with it.

Stage 2: MPU-6500 Sensor
1. Testing the sensor to read data correctly.

---

## 📁 Project Structure

```

3D-Mouse-Project/
├── tests/
│   └── dualshock/
│       ├── Calibration.ipynb                     # Calibration of DualShock Sensor Data
│       ├── Controller_SensorReading.ipynb        # Raw Sensor Data from DualShock 4
│       └── SensorReading_Calibrated.ipynb        # Sensor Data with Calibration
│   └── mpu6500_test/                             
│       └── main/
│           └── main.c                            # MPU-6500 Data Reading and Calibration 
└── README.md                                     # This file

```
---

## 🧪 Notebooks Overview

| Code | Description |
| :--- | :--- |
| `Calibration.ipynb` | Calibrates gyro bias and accelerometer offsets (flat surface required) |
| `Controller_SensorReading.ipynb` | Reads raw gyro/accel data from DualShock 4 over Bluetooth |
| `SensorReading_Calibrated.ipynb` | Applies calibration offsets to sensor data for accurate orientation |
| `mpu6500_test/main/main.c` | Reads raw data from the sensor and apply calibrations |

---

## 🔴 Note

This is still an ongoing project done by me, so not much is available yet.
