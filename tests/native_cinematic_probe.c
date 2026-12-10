/* Exercise original camera/DO event chains, not just chapter transitions.
   This is a headless script/navigation probe; it does not validate rendered
   poses, combat projectiles, or airborne stunt trajectories. */
static unsigned expected_message,endpoint_deliveries,expected_start;
static void audit_message(unsigned index);
#define MP_AUDIT_MESSAGE(index) audit_message(index)
#include "../source/native/director.c"
#define main progression_main
#include "native_campaign_story.c"
#undef main
static bool saw_start,track_start;
static unsigned char *visited_messages;
static void audit_message(unsigned index){
    if(visited_messages)visited_messages[index]=1;
    if(index==expected_message)endpoint_deliveries++;
    if(index==expected_start)saw_start=true;
    if(track_start){
        const Message *m=prog.messages+index;
        if(!strcmp(director_text(m->op),"gm_setplayercontrols") && m->count && !truth(director_text(m->args[0])))saw_start=true;
    }
}

typedef struct {
    Director director;
    EntityState *states;
    PropMotion motion[CAMPAIGN_PROPS];
    CampaignProp props[CAMPAIGN_PROPS];
    unsigned stamp;
} Snapshot;
static Snapshot base;
static void reset(void){
    director=base.director;
    memcpy(director.state,base.states,director.count*sizeof *director.state);
    memcpy(motion,base.motion,sizeof motion);memcpy(campaign_props,base.props,sizeof campaign_props);
    prog.stamp=base.stamp;prog.depth=prog.delivered=prog.activator=0;
    memset(prog.pose_started,0,director.count*sizeof *prog.pose_started);
    if(prog.contacts)memset(prog.contacts,0,(prog.trigger_count*prog.character_count+7)/8+1);
    memset(agents,0,director.count*sizeof *agents);
    for(unsigned i=0;i<director.count;i++)campaign_nav_reset(agents+i);
    expected_message=expected_start=~0u;endpoint_deliveries=0;saw_start=track_start=false;
    if(visited_messages)memset(visited_messages,0,prog.h.messages);
}
static int endpoints(const char *stage){
    unsigned checked=0,callbacks=0;
    unsigned previews=0,teleports=0;
    for(unsigned id=0;id<director.count;id++){
        const EntityDef *d=prog.def+id;
        if(d->prop==DIRECTOR_NONE)continue;
        for(unsigned j=d->first_event;j<d->first_event+d->events;j++){
            const Event *e=prog.events+j;
            if(e->type!=EV_ARRIVE)continue;
            for(unsigned k=e->first;k<e->first+e->count;k++){
                const Message *m=prog.messages+k;
                unsigned item=lookup(m->target);
                if(strcmp(director_text(m->op),"li_activatelevelitem") || !m->count ||
                   !truth(director_text(m->args[0])) || item>=director.count || !(prog.def[item].flags&2))continue;
                for(unsigned clip=d->first_clip;clip<d->first_clip+d->clips;clip++){
                    if(prog.clips[clip].name!=e->key)continue;
                    reset();EntityState *s=director.state+id;
                    s->clip=s->pose_clip=clip;s->reverse=false;
                    if(e->condition!=DIRECTOR_NONE)s->state=e->condition;
                    director.state[item].enabled=false;
                    if(director_item_preview(item)!=motion[d->prop].panel || director.state[item].enabled)return 5;
                    s->reverse=true;if(director_item_preview(item))return 5;
                    s->clip=DIRECTOR_NONE;if(director_item_preview(item))return 5;
                    previews++;
                }
            }
        }
    }
    for(unsigned k=0;k<prog.h.messages;k++){
        const Message *m=prog.messages+k;
        if(strcmp(director_text(m->op),"c_teleport") || !m->count)continue;
        reset();unsigned id=lookup(m->target),dest=lookup(m->args[0]);
        if(id>=director.count || dest>=director.count)continue;
        director.state[id].target=0;
        execute(m,id);
        if(director.state[id].target!=DIRECTOR_NONE)return 6;
        teleports++;
    }
    printf("ITEM_PREVIEWS\t%s\t%u\tTELEPORT_ORDERS\t%u\n",stage,previews,teleports);
    for(unsigned id=0;id<director.count;id++){
        const EntityDef *d=director.def+id;
        if(d->prop==DIRECTOR_NONE)continue;
        for(unsigned clip=d->first_clip;clip<d->first_clip+d->clips;clip++){
            const AnimationClip *a=prog.clips+clip;
            if(!isfinite(a->seconds) || a->seconds<0)return 2;
            for(unsigned reverse=0;reverse<2;reverse++){
                bool matched=false;
                for(unsigned row=d->first_event;row<=d->first_event+d->events;row++){
                    const Event *e=row<d->first_event+d->events?prog.events+row:NULL;
                    if(e && (e->type!=(reverse?EV_RETURN:EV_ARRIVE) || e->key!=a->name))continue;
                    if(!e && matched)break;
                    matched=true;reset();
                    EntityState *s=director.state+id;
                    if(e && e->condition!=DIRECTOR_NONE)s->state=e->condition;
                    s->clip=s->pose_clip=clip;s->reverse=reverse;s->paused=false;
                    s->time=reverse?a->seconds:0;
                    if(e && e->count)expected_message=e->first;
                    if(a->seconds>0){
                        float held=s->time;
                        s->paused=true;director.pause_remaining[d->prop]=.125f;
                        director_tick(.0625f);
                        if(!s->paused || s->time!=held || endpoint_deliveries)return 3;
                        director_tick(.0625f);
                        if(s->paused || s->time!=held || endpoint_deliveries)return 3;
                    }
                    // Check the actual clock at a partial step and at overshoot.
                    if(a->seconds>0){
                        director_tick(a->seconds*.5f);
                        if(endpoint_deliveries){fprintf(stderr,"EARLY %s %s %s\n",stage,director_text(d->name),director_text(a->name));return 3;}
                    }
                    director_tick(a->seconds+.05f);
                    Affine end=clip_transform(clip,reverse?0:1);
                    bool ok=!director.failed;
                    for(unsigned k=0;k<12;k++)if(fabsf(motion[d->prop].local.v[k]-end.v[k])>.0001f)ok=false;
                    if(e && e->count){ok=ok && endpoint_deliveries>0;callbacks++;}
                    else ok=ok && s->clip==DIRECTOR_NONE;
                    if(!ok){
                        fprintf(stderr,"ENDPOINT %s %s %s seconds=%.9g reverse=%u deliveries=%u playing=%u time=%.9g\n",
                            stage,director_text(d->name),director_text(a->name),a->seconds,reverse,endpoint_deliveries,s->clip,s->time);
                        return 4;
                    }
                    checked++;
                }
            }
        }
    }
    printf("ENDPOINTS\t%s\t%u\t%u\n",stage,checked,callbacks);return 0;
}
static bool begins_movie(const Event *e){
    for(unsigned j=e->first;j<e->first+e->count;j++){
        const Message *m=prog.messages+j;
        if(!strcmp(director_text(m->op),"gm_setplayercontrols") && m->count && !truth(director_text(m->args[0])))return true;
    }
    return false;
}
static int chains(const char *stage){
    unsigned passed=0,waiting=0;
    for(unsigned id=0;id<director.count;id++){
        const EntityDef *d=director.def+id;
        for(unsigned row=d->first_event;row<d->first_event+d->events;row++){
            const Event *e=prog.events+row;
            if(!begins_movie(e))continue;
            reset();
            // Preserve the level's authored background controllers (lifts,
            // helicopters, parent cameras). Stopping them can strand a scene
            // that correctly waits for their arrival or collision event.
            director_start();
            for(unsigned warmup=0;warmup<9000;warmup++){
                advance(1);
                if(director.failed || director.next_level || director.finished || director.reload ||
                   (director.controls && warmup>=30))break;
            }
            director.controls=true;director.next_level=0;director.finished=director.failed=director.reload=director.novel=false;
            director.state[0].room=d->room;room=d->room;
            director.state[0].position=d->position;director.state[0].position.y-=.9f;
            if(e->condition!=DIRECTOR_NONE)director.state[id].state=e->condition;
            for(unsigned j=e->first;j<e->first+e->count;j++){
                const Message *m=prog.messages+j;
                if(!strcmp(director_text(m->op),"gm_setplayercontrols") && m->count && !truth(director_text(m->args[0])))expected_start=j;
            }
            if(e->type==EV_CAMERA){
                int path=camera_path_id(director_text(e->key));
                if(path<0)return 5;
                director.path=(CameraPath){.path=path,.key=e->key,.owner=id,.parented=true};
                camera_events(e->key,-1,0,false);
            }else if(e->type==EV_LEAVE || e->type==EV_ARRIVE || e->type==EV_RETURN){
                unsigned clip=d->first_clip;
                while(clip<d->first_clip+d->clips && prog.clips[clip].name!=e->key)clip++;
                if(clip==d->first_clip+d->clips)continue;
                EntityState *s=director.state+id;s->clip=s->pose_clip=clip;
                s->reverse=e->type==EV_RETURN;s->time=s->reverse?prog.clips[clip].seconds:0;
                if(e->type==EV_LEAVE)dispatch(id,EV_LEAVE,e->key);
            }else dispatch(id,e->type,e->key);
            unsigned tick;
            for(tick=0;tick<9000;tick++){
                advance(1);
                if(director.failed || director.next_level || director.finished || director.reload || (saw_start && director.controls))break;
            }
            const char *result=director.failed?"FAILED":!saw_start?"NOT_STARTED":tick==9000?"WAITING":"COMPLETE";
            if(!saw_start || tick==9000 || director.failed)waiting++;else passed++;
            printf("CHAIN\t%s\t%s\t%u\t%s\t%s\t%u\n",stage,director_text(d->name),e->type,director_text(e->key),result,tick);
            if(tick==9000)for(unsigned i=0;i<director.count;i++){
                const EntityState *s=director.state+i;
                if(s->clip!=DIRECTOR_NONE || ((prog.def[i].flags&4) && (s->target<director.count || s->idle)))
                    fprintf(stderr,"WAITING %s %s clip=%s time=%.3f target=%s idle=%u\n",stage,director_text(prog.def[i].name),
                        s->clip==DIRECTOR_NONE?"-":director_text(prog.clips[s->clip].name),s->time,director_text(s->target<director.count?prog.def[s->target].name:DIRECTOR_NONE),s->idle);
            }
        }
    }
    printf("CHAINS\t%s\t%u\t%u\n",stage,passed,waiting);return 0;
}
static int boot(const char *stage){
    reset();
    char path[96];snprintf(path,sizeof path,"%s.mpc",stage);FILE *file=campaign_file(path);
    if(!file || fseek(file,12,SEEK_SET) || fread(&room,4,1,file)!=1)return 2;
    fseek(file,4,SEEK_CUR);fread(&director.state[0].position,sizeof(Point),1,file);fclose(file);
    director.state[0].room=room;track_start=true;director_start();
    unsigned tick;
    for(tick=0;tick<9000;tick++){
        advance(1);
        if(director.failed || director.next_level || director.finished || director.reload ||
           (director.controls && (saw_start || tick>=30)))break;
    }
    printf("BOOT\t%s\t%s\t%u\n",stage,director.failed?"FAILED":tick==9000?"WAITING":saw_start?"COMPLETE":"GAMEPLAY",tick);
    for(unsigned i=0;i<director.count;i++){
        const EntityDef *d=director.def+i;
        for(unsigned j=d->first_event;j<d->first_event+d->events;j++){
            const Event *e=prog.events+j;
            for(unsigned k=e->first;k<e->first+e->count;k++){
                const Message *m=prog.messages+k;
                if(visited_messages[k] && !strcmp(director_text(m->op),"gm_setplayercontrols") && m->count && !truth(director_text(m->args[0])))
                    printf("COVERED\t%s\t%s\t%u\t%s\n",stage,director_text(d->name),e->type,director_text(e->key));
            }
        }
    }
    return 0;
}
int main(int argc,char **argv){
    if(argc!=4)return 1;
    root=argv[1];const char *stage=argv[2];
    if(!director_open(stage,record_tip,NULL) || !campaign_bounds_open(stage) || !campaign_nav_open(stage))return 2;
    agents=calloc(director.count,sizeof *agents);support=calloc(director.count,sizeof *support);
    base.states=malloc(director.count*sizeof *base.states);
    visited_messages=calloc(prog.h.messages,1);
    if(!agents || !support || !base.states || !visited_messages)return 2;
    base.director=director;memcpy(base.states,director.state,director.count*sizeof *base.states);
    memcpy(base.motion,motion,sizeof motion);memcpy(base.props,campaign_props,sizeof campaign_props);base.stamp=prog.stamp;
    int result=!strcmp(argv[3],"--endpoints")?endpoints(stage):!strcmp(argv[3],"--boot")?boot(stage):chains(stage);
    free(visited_messages);free(base.states);free(agents);free(support);campaign_nav_close();campaign_bounds_close();director_close();return result;
}
