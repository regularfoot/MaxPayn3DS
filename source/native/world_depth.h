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

// Keep the cast conservative through scope zooms and stereo eye offsets.
// The scripted lens may widen to 155 degrees. Distances are in camera space
// so the vertical test also works for rolled, overhead and death cameras.
#define CAMERA_NORMAL_FOV (62.f * (3.14159265f/180.f))
static inline float camera_fov(float scale){
    return fminf(155.f*(3.14159265f/180.f),CAMERA_NORMAL_FOV*scale);
}
static inline float cast_slope(float scale){
    return scale>1.f?tanf(.5f*camera_fov(scale)):.601f;
}
static inline bool cast_in_view(float depth,float side,float height,float slope){
    // Pad both the distance and the extent for limbs, props and floor shadows.
    // Some rooms park enabled actors more than 100 m above the action.
    float reach=fmaxf(0,depth)+3.f;
    return depth>=-3.f && fabsf(height)<=slope*reach+3.f &&
           fabsf(side)<=fmaxf(2.f*fmaxf(1,depth)+2.f,slope*reach*(400.f/240.f)+3.f);
}

// Project openings into camera slopes. Keep a wider window than the actual
// stencil for both eyes, including the small shift at the convergence plane.
typedef struct {float left,right,bottom,top;} CastWindow;
static inline CastWindow cast_window(float slope){
    float width=slope*(400.f/240.f);
    return (CastWindow){-width,width,-slope,slope};
}
static inline bool cast_project(CastWindow *bounds,float depth,float side,float height){
    // At a threshold the aperture can straddle the near plane, or contain
    // one eye. Use the full parent in that case, just like the draw pass.
    if(depth<=.25f)return false;
    float inv=1.f/depth,x=side*inv,y=height*inv,pad=.16f*inv+.04f;
    if(x-pad<bounds->left)bounds->left=x-pad;
    if(x+pad>bounds->right)bounds->right=x+pad;
    if(y-pad<bounds->bottom)bounds->bottom=y-pad;
    if(y+pad>bounds->top)bounds->top=y+pad;
    return true;
}
static inline bool cast_intersect(CastWindow *clip,CastWindow bounds){
    if(bounds.left>clip->left)clip->left=bounds.left;
    if(bounds.right<clip->right)clip->right=bounds.right;
    if(bounds.bottom>clip->bottom)clip->bottom=bounds.bottom;
    if(bounds.top<clip->top)clip->top=bounds.top;
    return clip->left<=clip->right && clip->bottom<=clip->top;
}
// Whether a body can show through what is left of the openings before it.
// The same three metres as above cover limbs, falls, weapons and shadows.
static inline bool cast_in_window(const CastWindow *clip,float depth,float side,float height){
    const float r=3.f;
    if(depth<=r+.25f)return true;
    float near=1.f/(depth-r),far=1.f/(depth+r);
    float left=side-r,right=side+r,bottom=height-r,top=height+r;
    return left*(left>0?far:near)<=clip->right && right*(right>0?near:far)>=clip->left &&
           bottom*(bottom>0?far:near)<=clip->top && top*(top>0?near:far)>=clip->bottom;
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
