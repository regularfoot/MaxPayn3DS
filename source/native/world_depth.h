#ifndef MP_WORLD_DEPTH_H
#define MP_WORLD_DEPTH_H
#include <stdbool.h>
#include <math.h>

// Stencil-only projections for the part of an opening between the eye and
// the normal near plane. Each maps clip Z to scale * (Z + offset * W).
typedef struct {float scale,offset;} ApertureDepth;
#define APERTURE_DEPTH_RANGES {{.25f,.998f},{.0001f,1.f}}

// Keep the near rectangle inside the camera sweep when scripts widen the
// lens. Citro3D's stereo translation is also scaled by tan(fov/2) in world
// space, so use the same correction for eye spacing, preserving convergence.
static inline float camera_lens_scale(float normal,float fov){
    return fov>normal?tanf(normal*.5f)/tanf(fov*.5f):1.f;
}

// The fog table has just 128 intervals. With an 8 cm near plane,
// perspective depth packs everything beyond about 10 m into one interval.
// Use linear eye depth for finite geometry when it samples the fog ramp better.
static inline float fog_clear(float z,float start,float end){
    return fminf(1,fmaxf(0,(end-z)/fmaxf(.001f,end-start)));
}
static inline float fog_distance(float d,float n,float f,bool linear){
    return linear?d*f:f*n/(d*(f-n)+n);
}
static inline bool fog_use_linear(float n,float f,float start,float end){
    if(end<=start || start>=f || end<=n)return false;
    float z=fminf(f,(fmaxf(n,start)+fminf(f,end))*.5f);
    float d=n*(f-z)/(z*(f-n))*128.f;
    float i=floorf(d);
    float a=fog_clear(fog_distance(i/128,n,f,false),start,end);
    float b=fog_clear(fog_distance((i+1)/128,n,f,false),start,end);
    float error=fabsf(a+(b-a)*(d-i)-fog_clear(z,start,end));
    // Even an interval straddling a ramp endpoint has interpolation error
    // at most one quarter of its width relative to the ramp.
    return error>fmaxf(1.f/255,f/(512.f*(end-start)));
}
#ifdef __3DS__
#include <citro3d.h>
typedef struct {float near_clip,far_clip;C3D_FogLut *linear_fog;} WorldDepth;
extern WorldDepth world_depth;
static inline GPU_TESTFUNC world_compare(void){
    return world_depth.linear_fog?GPU_LEQUAL:GPU_GEQUAL;
}
static inline float world_distance_depth(float z,float w){
    return world_depth.linear_fog?w/world_depth.far_clip:-z/w;
}
static inline void world_map(float bias){
    if(!world_depth.linear_fog){C3D_DepthMap(true,-1,bias);return;}
    // In W mode the hardware multiplies the viewport result by clip W.
    // clip Z = n*(W-f)/(f-n), so these coefficients give W/f - bias.
    float n=world_depth.near_clip,f=world_depth.far_clip;
    C3D_DepthMap(false,bias*(f-n)/(n*f),(1.f-bias)/f);
}
#endif
#endif
