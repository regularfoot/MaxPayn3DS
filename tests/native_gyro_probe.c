#include <assert.h>
#include <stdio.h>
#include <math.h>
#include <3ds.h>
typedef int APT_HookType;
typedef int aptHookCookie;
enum {APTHOOK_ONSUSPEND,APTHOOK_ONRESTORE,APTHOOK_ONSLEEP,APTHOOK_ONWAKEUP,APTHOOK_ONEXIT};
typedef struct {int x,y,z;} accelVector,angularRate;
#define R_SUCCEEDED(x) ((x)>=0)
#define R_FAILED(x) ((x)<0)
static unsigned enables,disables,coefficients,accel_enables,accel_disables;
static int enable_result;
static angularRate sample={100,0,100};
static accelVector gravity={0,-512,0};
static void aptHook(aptHookCookie *c,void (*f)(APT_HookType,void*),void *arg){(void)c;(void)f;(void)arg;}
static void aptUnhook(aptHookCookie *c){(void)c;}
static int HIDUSER_EnableGyroscope(void){enables++;return enable_result;}
static int HIDUSER_DisableGyroscope(void){disables++;return 0;}
static int HIDUSER_EnableAccelerometer(void){accel_enables++;return 0;}
static int HIDUSER_DisableAccelerometer(void){accel_disables++;return 0;}
static int HIDUSER_GetGyroscopeRawToDpsCoefficient(float *value){coefficients++;*value=14.375f;return 0;}
static void hidAccelRead(accelVector *v){*v=gravity;}
static void hidGyroRead(angularRate *v){*v=sample;}
#include "../source/native/gyro.c"
int main(void){
    gyro_init();gyro_set_active(true);assert(enables==0);assert(gyro_read(.02f,100,100,GYRO_DEADZONE_DEFAULT).yaw==0);
    gyro_set_active(false);gyro_prepare(true);assert(enables==1 && coefficients==1 && accel_enables==1);
    assert(gyro_read(.02f,100,100,GYRO_DEADZONE_DEFAULT).yaw==0); // Prepared hardware is not camera input during a movie.
    gyro_set_active(true);assert(gyro_read(.02f,100,100,GYRO_DEADZONE_DEFAULT).yaw==0); // First sample is discarded.
    GyroLook look=gyro_read(.02f,100,100,GYRO_DEADZONE_DEFAULT);assert(isfinite(look.yaw) && look.yaw!=0 && look.pitch!=0);
    // Both signs, threshold edges and sensitivity-independent dead zone.
    sample=(angularRate){14,0,14};
    look=gyro_read(.02f,200,25,3);assert(look.yaw==0 && look.pitch==0);
    sample=(angularRate){-14,0,-14};
    look=gyro_read(.02f,200,25,3);assert(look.yaw==0 && look.pitch==0);
    sample=(angularRate){23,0,23};
    look=gyro_read(.02f,100,100,3);assert(look.yaw<0 && look.pitch<0);
    look=gyro_read(.02f,100,100,4);assert(look.yaw==0 && look.pitch==0);
    look=gyro_read(.02f,100,100,0);assert(look.yaw<0 && look.pitch<0);
    assert(remove_drift(1.5f,3)==0 && remove_drift(-1.5f,3)==0);
    assert(fabsf(remove_drift(1.5001f,3))<.0002f);
    assert(remove_drift(8,100)==3); // Invalid external input is clamped.
    sample=(angularRate){100,0,100};
    // Explicit zero calibration compensates a steady raw sensor bias on all
    // axes, including after tilting the console. Ordinary aiming never learns
    // a slow intentional turn as a new zero.
    sample=(angularRate){43,-29,101};
    assert(gyro_calibration_begin());int16_t bias[3]={0};GyroCalibration result=GYRO_CALIBRATING;
    for(unsigned i=0;i<70 && result==GYRO_CALIBRATING;i++)result=gyro_calibration_tick(1.f/60,bias);
    assert(result==GYRO_CALIBRATED && bias[0]>2900 && bias[2]>7000);
    look=gyro_read(.02f,200,200,3);assert(look.yaw==0 && look.pitch==0);
    gravity=(accelVector){0,-362,-362};
    for(unsigned i=0;i<100;i++){look=gyro_read(.02f,200,200,3);assert(look.yaw==0 && look.pitch==0);}
    sample.z+=60;look=gyro_read(.02f,100,100,3);assert(look.yaw<0);
    int16_t before[3]={bias[0],bias[1],bias[2]};assert(gyro_calibration_begin());
    result=GYRO_CALIBRATING;
    for(unsigned i=0;i<70 && result==GYRO_CALIBRATING;i++){
        sample.x=i%2?0:100;result=gyro_calibration_tick(1.f/60,bias);
    }
    assert(result==GYRO_CALIBRATION_MOVED && bias[0]==before[0] && bias[2]==before[2]);
    int16_t reset[3]={0};gyro_set_bias(reset);gravity=(accelVector){0,-512,0};sample=(angularRate){100,0,100};
    for(unsigned frame=0;frame<120;frame++){
        gyro_set_active(false);assert(gyro_read(.02f,100,100,GYRO_DEADZONE_DEFAULT).yaw==0);gyro_set_active(true);
    }
    gyro_prepare(true);assert(enables==1 && disables==0 && coefficients==1 && accel_enables==1);
    suspend_motion(APTHOOK_ONSLEEP,NULL);suspend_motion(APTHOOK_ONSUSPEND,NULL);assert(disables==1 && accel_disables==1);
    suspend_motion(APTHOOK_ONWAKEUP,NULL);suspend_motion(APTHOOK_ONRESTORE,NULL);assert(enables==2 && gyro_on);
    gyro_set_active(true);gyro_read(.02f,100,100,GYRO_DEADZONE_DEFAULT);assert(gyro_read(.02f,100,100,GYRO_DEADZONE_DEFAULT).yaw!=0);
    gyro_prepare(false);assert(disables==2 && !gyro_on);gyro_set_active(true);assert(enables==2);
    gyro_set_active(false);enable_result=-1;gyro_prepare(true);assert(enables==3 && !gyro_on);gyro_set_active(true);
    for(unsigned frame=0;frame<120;frame++)assert(gyro_read(.02f,100,100,GYRO_DEADZONE_DEFAULT).yaw==0);
    assert(enables==3);enable_result=0;gyro_prepare(true);assert(enables==4 && gyro_on);gyro_close();
    puts("Gyro: loading-only IPC, cinematic input gate, resume, disable and failed sensor verified");return 0;
}
