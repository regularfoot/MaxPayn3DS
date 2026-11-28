#ifndef MP_NATIVE_GYRO_H
#define MP_NATIVE_GYRO_H
#include <stdbool.h>
#include <stdint.h>

// Dead zone is stored in half-degrees per second, before sensitivity scaling.
enum { GYRO_DEADZONE_DEFAULT=3, GYRO_DEADZONE_MAX=10 };
typedef struct { float yaw, pitch; } GyroLook;

void gyro_set_active(bool active);
// Sensor IPC may wait on hardware. Call while loading or resuming a menu.
void gyro_prepare(bool enabled);
GyroLook gyro_read(float seconds,unsigned horizontal_percent,unsigned vertical_percent,unsigned deadzone);
void gyro_set_bias(const int16_t bias[3]);
typedef enum { GYRO_CALIBRATING,GYRO_CALIBRATED,GYRO_CALIBRATION_MOVED,GYRO_CALIBRATION_UNAVAILABLE } GyroCalibration;
bool gyro_calibration_begin(void);
GyroCalibration gyro_calibration_tick(float seconds,int16_t bias[3]);
void gyro_init(void);
void gyro_close(void);
#endif
