#ifndef MP_NPC_AI_H
#define MP_NPC_AI_H
#include <stdbool.h>
#include <math.h>
#include <string.h>

static inline bool npc_waits_for_sight(const char *ai,const char *model,bool armed){
    return !strcmp(ai,"idle") || !strcmp(ai,"idleuntilenemyseen") ||
        (!*ai && armed && strncmp(model,"enemy_max",9));
}
// A long frame may cross the boundary between turning and fine aiming.
// Spend only the time up to that boundary at the faster turn speed.
static inline float npc_yaw_step(float delta,float cone,float turn,float aim,float dt){
    float distance=fabsf(delta),outside=fmaxf(0,distance-cone);
    float fast=fminf(outside,turn*dt);
    float remaining=turn>0?fmaxf(0,dt-fast/turn):dt;
    return copysignf(fminf(distance,fast+aim*remaining),delta);
}
static inline float npc_aim_pitch(float current,float target,float degrees_per_second,float dt){
    float limit=degrees_per_second*.01745329252f*fmaxf(0,dt);
    return current+fmaxf(-limit,fminf(limit,target-current));
}
#endif
