#ifndef MP_NATIVE_SAMPLING_H
#define MP_NATIVE_SAMPLING_H
#include <stdbool.h>

// 400x480 is downsampled during scanout. Stereo uses 400x240 per eye.
// Only completed mono GPU intervals count. Waiting for vblank, decoding
// audio or preparing a new actor on the CPU cannot benefit from fewer pixels.
typedef struct { unsigned pressure,headroom;bool native,mono; } Sampling;
static inline bool sampling_double(Sampling *s,bool stereo,float gpu_ms){
    if(stereo){
        *s=(Sampling){0};
        return false;
    }
    if(s->mono && gpu_ms>0.f){
        if(s->native){
            // Allow time for twice the fill and for the final LCD transfer.
            if(gpu_ms>7.f)s->headroom=0;
            else if(++s->headroom>=120)*s=(Sampling){0};
        }else{
            if(gpu_ms>=14.f)s->pressure+=gpu_ms>=18.f?3:1;
            else if(s->pressure)s->pressure--;
            if(s->pressure>=3)*s=(Sampling){.native=true};
        }
    }
    s->mono=true;
    return !s->native;
}
#endif
