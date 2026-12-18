// Packed Xbox emitter curves, sampled at eight points in the emitter lifetime.
#ifndef MP_PARTICLE_LAYER_H
#define MP_PARTICLE_LAYER_H
#include <math.h>
#include <stdint.h>
#include "room.h"

typedef struct {uint16_t first,count,capacity,reserved;float period;} ParticleGroup;
typedef struct {float emitted,life[2],speed[2],radius[2];Point drift;} EmitterKey;
typedef struct {float strength;uint8_t size_mode,velocity_mode;uint16_t reserved;} ParticleDrag;
typedef struct {
    uint16_t frames[4];
    uint8_t shape[16],additive,sphere;
    uint16_t reserved;
    float gravity;
    Point spread,offset,box_first,box_last;
    float radius_first,radius_last;
    EmitterKey keys[8];
    uint16_t first_variant,variants;
    uint32_t flags;
    float angles[2],rotation[16],spin_scale[8][2];
} ParticleLayer;
_Static_assert(sizeof(ParticleLayer)==552 && sizeof(ParticleGroup)==12,"Xbox emitter bank layout");

static inline float particle_lerp(float a,float b,float t){return a+(b-a)*t;}
// RPS stores a gravity multiplier, like the projectile database, not m/s².
static inline float particle_vertical_step(float velocity,float gravity,float dt){return velocity-9.81f*gravity*dt;}
// Sample a large upright weather box around the viewer in emitter space.
// The volume is fixed to the map. Only new particles use these bounds.
static inline bool snow_span(float first,float last,float eye,float *lo,float *hi){
    *lo=fmaxf(fminf(first,last),eye-7.5f);
    *hi=fminf(fmaxf(first,last),eye+7.5f);
    return *hi>*lo;
}
// Slow snowfall uses quadratic drag scaled by diameter. Start partway
// through the fall after entering a room or restoring a checkpoint.
static inline float snow_fall(float gravity,float drag,float age,float *speed){
    float g=9.81f*gravity;
    if(drag<.0001f || g<=0){
        *speed=g*age;
        return .5f*g*age*age;
    }
    float rate=sqrtf(g*drag),t=rate*age;
    // log(cosh(t)) in a form that stays finite for long-lived flakes.
    float decay=expf(-2*t);
    *speed=g/rate*(1-decay)/(1+decay);
    return (t+logf(.5f*(1+decay)))/drag;
}
// Integrate dv/dt = -k*v^p analytically; explicit Euler reverses a fast smoke
// particle when its original resistance is high and the 3DS frame is long.
static inline float particle_drag_speed(float speed,float diameter,const ParticleDrag *drag,float dt){
    float k=drag->strength;
    if(drag->size_mode)k*=drag->size_mode==1?diameter:diameter*diameter;
    float factor;
    if(drag->velocity_mode==2)factor=expf(-k*dt);
    else if(drag->velocity_mode==1)factor=1/fmaxf(.01f,1+k*speed*dt);
    else factor=1/sqrtf(fmaxf(.0001f,1+2*k*speed*speed*dt));
    return speed*fminf(100,factor);
}

// The integral retains sub-frame emissions, including when a tick crosses a loop boundary.
static inline float particle_integral(const ParticleLayer *layer,float seconds,float period){
    float time=seconds/period,cycle=floorf(time),key=(time-cycle)*7.f;
    unsigned i=(unsigned)key;
    return cycle*layer->keys[7].emitted+
        particle_lerp(layer->keys[i].emitted,layer->keys[i<7?i+1:i].emitted,key-i);
}

static inline int particle_emission_count(const ParticleLayer *layer,float begin,float end,float period,
                                         float packed_period,float phase,int once){
    if(once){
        if(begin>=period)return 0;
        end=fminf(end,period);
    }
    float scale=period/packed_period;
    return (int)floorf(particle_integral(layer,end,period)*scale+phase)-
           (int)floorf(particle_integral(layer,begin,period)*scale+phase);
}

// Invert the cumulative emission curve. A whole burst can fit into one
// frame. Each emitted sprite must still sample its own drift and size.
static inline float particle_birth_key(const ParticleLayer *layer,float target){
    unsigned i=0;
    while(i<6 && layer->keys[i+1].emitted<=target)i++;
    float base=layer->keys[i].emitted,range=layer->keys[i+1].emitted-base;
    return i+(range>0?fminf(1,fmaxf(0,(target-base)/range)):0);
}
#endif
