#ifndef IMU_TRACKER_H
#define IMU_TRACKER_H

void imu_request_calibration(const char *source);
void serial_command_task(void *arg);
void imu_stream_task(void *arg);

#endif
