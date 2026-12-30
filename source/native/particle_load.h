#pragma once
// How many of the large sprites stay when the GPU cannot draw them all in time.
// Smoke and fire cost fill rate once per eye, and a frame that is 1 ms late
// is shown for two refreshes. Thin them out only while that is about to happen.
typedef struct {float share;} ParticleLoad; // 1: everything, as always in 2D.
static inline void particle_load_update(ParticleLoad *l,bool stereo,float gpu_ms){
    if(!stereo){l->share=1;return;}
    if(!(gpu_ms>0))return;
    if(gpu_ms>15.6f)l->share-=fminf(.12f,.04f*(gpu_ms-15.f)); // Quickly: these frames are being lost.
    else if(gpu_ms<14.8f)l->share+=.01f; // Slowly, so that flames do not pump.
    l->share=fmaxf(.3f,fminf(1,l->share));
}
// What to multiply the alpha of one sprite by. The slot decides who goes first and never
// changes during a sprite's life; larger ones, which cost more, go earlier.
static inline float particle_load_opacity(const ParticleLoad *l,unsigned slot,float size,float depth){
    if(l->share>=1)return 1;
    float edge=300*size/depth,area=fminf(96000,edge*edge); // About pixels on the 400x240 screen.
    if(area<1200)return 1;
    unsigned r=slot*0x9e3779b1u;
    float rank=(r>>16)/65536.f,limit=l->share*1.1f-.1f*area/96000;
    float opacity=fmaxf(0,fminf(1,(limit-rank)*6+1));
    // The ones that stay stand in for the others, so that the haze keeps its density.
    float kept=fmaxf(.2f,fminf(1,limit+1/12.f));
    return opacity/kept;
}
