#ifndef MP_COMBATANTS_H
#define MP_COMBATANTS_H
#include "director.h"
#include "campaign_file.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

// The director owns the model table for the lifetime of a level. Contacts and
// combat must agree on which dimensions belong to each actor.
static inline void free_combatants(void){
    free(director.by_actor);director.by_actor=NULL;
    free(director.combatants);director.combatants=NULL;
}
static inline bool read_combatants(void){
    FILE *f=campaign_file("combatants.bin");if(!f)return true;
    struct {char tag[4];uint32_t count;} h;
    bool ok=fread(&h,sizeof h,1,f)==1 && !memcmp(h.tag,"NPC1",4) && h.count && h.count<=128;
    if(ok){
        director.combatants=calloc(h.count,sizeof *director.combatants);director.by_actor=calloc(director.count,sizeof *director.by_actor);
        ok=director.combatants && director.by_actor && fread(director.combatants,sizeof *director.combatants,h.count,f)==h.count && fgetc(f)==EOF;
    }
    fclose(f);
    for(unsigned k=0;ok && k<h.count;k++){
        const Combatant *c=director.combatants+k;
        ok=memchr(c->skin,0,sizeof c->skin) && isfinite(c->top) && isfinite(c->bottom) && c->top>c->bottom &&
           c->radius>0 && c->radius<=2 && c->health>=0 && isfinite(c->health) && c->slow>=0 && c->slow<=1 && c->autoaim<=1 && c->timed<=1;
    }
    for(unsigned i=0;ok && i<director.count;i++)if(!i || (director.def[i].flags&4)){
        const char *name=director_text(director.def[i].model);
        for(unsigned k=0;k<h.count;k++)if(!strcmp(director.combatants[k].skin,name)){director.by_actor[i]=director.combatants+k;break;}
    }
    return ok;
}
#endif
