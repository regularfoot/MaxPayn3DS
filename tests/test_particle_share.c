#include "../source/native/particle_share.h"
#include <assert.h>
#include <stdio.h>

enum { SLOTS=152, FIELDS=8 };

// Fill the same budget as the restaurant at the first bend. Weather and
// bursts occupied almost every slot before the later fields could draw.
static void restaurant(void){
    ParticleShare shares[FIELDS+1]={0};
    for(unsigned i=1;i<=FIELDS;i++){
        bool wide=i==4 || i==8;
        shares[i].weight=particle_field_weight(wide?60:30,wide?8:4,i==5?1:8);
    }
    particle_share_targets(shares,FIELDS+1,SLOTS);
    assert(shares[5].target>shares[1].target);
    assert(shares[4].target>shares[1].target);
    unsigned snow=137,bursts=12;
    shares[1].live=2;shares[2].live=1;
    for(unsigned i=1;i<=FIELDS;i++){
        while(shares[i].live<shares[i].target){
            assert(snow && particle_reclaim_rank(shares[0],true,true,true,false,false)>
                           particle_reclaim_rank(shares[0],false,false,true,false,false));
            snow--;shares[i].live++;
        }
    }
    unsigned protected=0;
    for(unsigned i=1;i<=FIELDS;i++){
        assert(shares[i].live>0);
        protected+=shares[i].live;
        assert(!particle_reclaim_rank(shares[i],false,true,false,true,false));
        assert(!particle_reclaim_rank(shares[i],false,true,true,false,false));
    }
    assert(protected<=SLOTS*3/4 && protected+bursts+snow==SLOTS);

    // Crossing into the next room frees the obsolete reservation immediately.
    shares[5].weight=0;
    particle_share_targets(shares,FIELDS+1,SLOTS);
    assert(shares[5].target==0 && particle_reclaim_rank(shares[5],false,true,false,true,false));
}

int main(void){
    assert(particle_fire_hazard("fire_field_4x4_instant"));
    assert(particle_fire_hazard("fire_field_8x8"));
    assert(particle_fire_hazard("fire_extra_large"));
    assert(particle_fire_hazard("fire_extra_large_tall"));
    assert(particle_fire_hazard("fire_extra_large_instant"));
    assert(!particle_fire_hazard("fire_fireplace"));
    assert(particle_field_weight(95,1.5f,0)<=particle_field_weight(30,4,0));
    restaurant();
    ParticleShare spare={.live=9,.target=8};
    assert(particle_reclaim_rank(spare,false,true,false,true,false));
    assert(!particle_reclaim_rank(spare,false,true,false,false,false));
    assert(particle_reclaim_rank(spare,false,true,true,false,false)>
           particle_reclaim_rank(spare,false,false,true,false,false));
    assert(!particle_reclaim_rank(spare,false,false,false,true,false));
    assert(particle_reclaim_rank(spare,true,true,false,false,true));
    assert(!particle_reclaim_rank(spare,false,true,false,false,true));
    ParticleShare off={0};
    particle_share_targets(&off,1,SLOTS);
    assert(!off.target);
    puts("Crowded fire fields share the existing sprite budget and retain transient effect capacity.");
    return 0;
}
