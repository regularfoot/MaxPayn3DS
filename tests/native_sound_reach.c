#include "campaign_world.h"
#include "director.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

/* Sounds that a level plays from behind closed doors and beyond the next room. */
FILE *campaign_file(const char *name){return fopen(name,"rb");}
static void hear(unsigned room,Point ear,const char *speaker,bool near){
    unsigned id=director_find(speaker);assert(id<director.count);
    const EntityState *s=director.state+id;
    Point from={0};float far=0;
    assert(campaign_sound_path(room,ear,s->room,s->position,director.exits,&from,&far)==near);
    assert(campaign_sound_reach(room,ear,s->room,s->position,director.exits,40,&from,&far));
    printf("%-24s room %u -> %u, %.1f m\n",speaker,room,s->room,far);
    assert(far>0 && far<30);
    assert(!campaign_sound_reach(room,ear,s->room,s->position,director.exits,far-.5f,&from,&far));
}
int main(void){
    assert(campaign_open("part0_level1",false) && director_open("part0_level1",NULL,stderr));
    assert(campaign_enter(9));
    director_start();
    // Michelle screams in the bedroom while Max reaches the top of the stairs.
    hear(9,(Point){.75f,1,.25f},"::bedroom::speaker",false);
    // The two men in the study and the storage room, heard muffled.
    hear(4,(Point){.5f,-.5f,2},"::workroom::e2",false);
    hear(1,(Point){-.25f,0,2.25f},"::storage::e3",false);
    Point from;float far;const EntityState *s=director.state+director_find("::bedroom::speaker");
    assert(campaign_sound_reach(s->room,s->position,s->room,s->position,director.exits,40,&from,&far) && far==0);
    static bool shut[4096];
    assert(campaign_sound_reach(9,(Point){.75f,1,.25f},s->room,s->position,shut,40,&from,&far) && far<30);
    puts("scripted sounds reach through the house");return 0;
}
