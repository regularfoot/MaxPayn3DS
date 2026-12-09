#include "../source/native/npc_ai.h"
#include <assert.h>
#include <stdio.h>

int main(void){
    assert(npc_waits_for_sight("idle","c4_out_jamn",true));
    assert(npc_waits_for_sight("idleuntilenemyseen","c4_out_jamn",true));
    assert(npc_waits_for_sight("","c4_out_jamn",true));
    assert(!npc_waits_for_sight("nonreactive","c4_out_jamn",true));
    assert(!npc_waits_for_sight("standandshootstatic","c4_out_jamn",true));
    assert(!npc_waits_for_sight("","enemy_max_payne",true));
    assert(!npc_waits_for_sight("","civilian",false));
    const float radians=.01745329252f;
    // A slow frame just outside the aiming cone used to spend all 50 ms
    // at the turn rate and jump straight past most of the aiming interval.
    float step=npc_yaw_step(31,30,520,10,.05f);
    assert(fabsf(step-(1+10*(.05f-1.f/520)))<.00001f);
    assert(fabsf(npc_yaw_step(-31,30,520,10,.05f)+step)<.00001f);
    float remaining=31;
    for(unsigned i=0;i<5;i++)remaining-=npc_yaw_step(remaining,30,520,10,.01f);
    assert(fabsf(remaining-(31-step))<.00001f);
    assert(npc_yaw_step(.1f,30,520,10,.05f)==.1f);
    float up=0,down=0;
    for(unsigned i=0;i<60;i++){
        up=npc_aim_pitch(up,60*radians,30,1.f/60);
        down=npc_aim_pitch(down,-60*radians,30,1.f/60);
    }
    assert(fabsf(up-30*radians)<.00001f && fabsf(down+30*radians)<.00001f);
    assert(npc_aim_pitch(up,60*radians,30,0)==up);
    assert(npc_aim_pitch(up,60*radians,30,5)==60*radians);
    assert(npc_aim_pitch(up,0,30,5)==0);
    puts("Idle perception and authored vertical aim speed remain distinct from scripted AI.");
    return 0;
}
