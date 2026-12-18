#ifndef MP_LIGHTING_H
#define MP_LIGHTING_H

// Lift the lit midtones of baked RGB channels while keeping black, white
// and the order of intensities. The slope stays positive up to white.
static inline unsigned light_channel(unsigned v){
    return v+(v*v*(255u-v)*216u+8290687u)/16581375u;
}

// Increase haze in the middle of the authored interval only.
static inline float air_transmission(float clear){
    return clear-.48f*clear*(1-clear);
}
#endif
