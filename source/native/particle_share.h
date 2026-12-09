#ifndef MP_PARTICLE_SHARE_H
#define MP_PARTICLE_SHARE_H

#include <stdbool.h>
#include <stdint.h>
#include <math.h>
#include <string.h>

typedef struct { float weight; uint16_t live, target; } ParticleShare;

// Some damage sources use the large standalone flame instead of a field.
static inline bool particle_fire_hazard(const char *name){
    return !strncmp(name,"fire_field_",11) || !strcmp(name,"fire_extra_large") ||
           !strncmp(name,"fire_extra_large_",17);
}

// Weight a field by its authored density and distance from its edge.
// Nearby large fires need more quads to cover the same fraction of the floor.
static inline float particle_field_weight(unsigned capacity,float width,float distance){
    float gap=fmaxf(0,distance-width*.5f);
    // A concentrated two-layer flame has a high authored cap but covers
    // less ground than a field. Do not let its smoke crowd out wide fires.
    float density=fminf((float)capacity,30.f*fmaxf(1,width*.25f));
    return density/(1.f+gap*gap/36.f);
}

// A target protects existing particles only under contention. Any emitter
// can use spare slots. Leave at least a quarter for short-lived effects.
static inline void particle_share_targets(ParticleShare *shares,unsigned count,unsigned slots){
    float total=0;
    unsigned active=0;
    for(unsigned i=0;i<count;i++){
        total+=shares[i].weight;
        active+=shares[i].weight>0;
    }
    unsigned budget=slots*3/4,minimum=active<=budget?1:0;
    float scale=total>0?(budget-minimum*active)/total:0;
    for(unsigned i=0;i<count;i++)
        shares[i].target=shares[i].weight>0?minimum+(unsigned)(shares[i].weight*scale):0;
}

// Only a field below its share can displace a burst. Prefer weather,
// then excess looping scenery. Never replace an emitter's protected share.
static inline int particle_reclaim_rank(ParticleShare held,bool weather,bool looping,
                                        bool needs_field,bool burst,bool anchored){
    if(held.live<=held.target && held.target)return 0;
    if(weather && (needs_field || anchored))return 3;
    if(looping && (needs_field || burst))return 2;
    return needs_field?1:0;
}

#endif
