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
#include "presentation.h"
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
static unsigned npc_order_recipient;
static void record_npc_order(unsigned id,const char *op,const char *const *args,unsigned count){
    (void)args;(void)count;
    if(!strcmp(op,"c_setstatemachine") || !strcmp(op,"c_goto") ||
       !strcmp(op,"c_gotoplayer") || !strcmp(op,"c_gotoandshoot"))npc_order_recipient=id;
}
static bool npc_order_contact(unsigned trigger,unsigned actor,const Event *e){
    reset();
    Point center;director_pose(trigger,&center,NULL,NULL);
    unsigned home=director.state[trigger].room;
    for(unsigned i=1;i<director.count;i++)director.state[i].enabled=false;
    director.state[trigger].enabled=true;
    if(e->condition!=DIRECTOR_NONE)director.state[trigger].state=e->condition;
    Player max={.position=center};max.position.y-=.9f;
    npc_order_recipient=DIRECTOR_NONE;
    prog.external=record_npc_order;
    director_player(&max,home,false);
    bool armed=director.state[trigger].enabled && npc_order_recipient==DIRECTOR_NONE;
    EntityState *npc=director.state+actor;
    npc->dead=false;npc->enabled=true;npc->room=home;npc->position=max.position;
    director_character_contacts();
    prog.external=record_tip;
    return armed && npc_order_recipient==actor;
}
// Cameras attached for a while without taking control away. They must show
// for that long on the game clock, and then give the picture back.
static int timed_cameras(const char *stage){
    unsigned checked=0;
    for(unsigned i=0;i<prog.h.messages;i++){
        const Message *m=prog.messages+i;
        unsigned id=lookup(m->target);float seconds=strtof(director_text(m->args[0]),NULL);
        if(strcmp(director_text(m->op),"cam_attachtodo") || seconds<=0 || seconds>12)continue;
        reset();director.controls=true;execute(m,id);
        if(!director_camera_live() || director_view_room()!=director.state[id].room)return 9;
        camera_clock(seconds*.9f);if(!director_camera_live())return 9;
        camera_clock(seconds*.2f);if(director_cut() || director.camera!=DIRECTOR_NONE || director_view_room()!=director.state[0].room)return 9;
        director.controls=false;execute(m,id);camera_clock(seconds*2);
        if(!director_camera_live())return 9;
        checked++;
    }
    reset();
    if(!strcmp(stage,"part1_level1") || !strcmp(stage,"p1_l1-1")){
        // Killing the guard behind the gate cuts to a close-up of him.
        unsigned guard=director_find("::gate::enemy"),lens=director_find("::gate::cam_01"),live=0;bool slow=false;
        if(guard>=director.count || lens>=director.count)return 9;
        director.controls=true;dispatch(guard,EV_DEATH,0);
        for(unsigned tick=0;tick<120;tick++){
            director_tick(1/30.f);
            if(!director.controls)return 9;
            if(director_camera_live()){live++;if(director.camera!=lens)return 9;slow|=director.speed<.3f;}
        }
        if(live<28 || live>32 || !slow || director_cut())return 9;
    }
    reset();printf("TIMED_CAMERAS\t%s\t%u\n",stage,checked);return 0;
}
// Inspect every command table, including scenes entered without locking input.
// Runtime actor selection still needs the native simulation; the camera and
// clip resources here are the same ones opened by the game.
static int cast_and_cameras(const char *stage){
    unsigned cues=0,cameras=0,markers=0;
    if(!strcmp(stage,"p3_l2b-3")){
        unsigned guard=director_find("::shaft::ct1"),lift=director_find("::shaft::trigger");
        if(guard>=director.count || lift>=director.count || !prog.npc_order_contacts[guard] || prog.npc_order_contacts[lift])
            return 8;
    }
    for(unsigned id=0;id<director.count;id++){
        if(!prog.npc_order_contacts[id])continue;
        const EntityDef *d=director.def+id;
        unsigned actor=0;
        for(unsigned j=0;j<prog.character_count;j++){
            unsigned candidate=prog.characters[j];
            const Combatant *body=director.by_actor[candidate];
            if(body && body->top-body->bottom>=1.65f){actor=candidate;break;}
        }
        if(!actor)return 8;
        for(unsigned row=d->first_event;row<d->first_event+d->events;row++){
            const Event *e=prog.events+row;
            if(e->type!=EV_ENTITY || e->key!=text_id("t_activate") || !e->count)continue;
            bool orders=false;
            for(unsigned k=e->first;k<e->first+e->count;k++)
                if(prog.messages[k].target==prog.activator_name)orders=true;
            if(orders && !npc_order_contact(id,actor,e)){
                fprintf(stderr,"%s: marker %s did not deliver the order to the entering NPC\n",stage,director_text(d->name));
                return 8;
            }
        }
        markers++;
    }
    printf("NPC_MARKERS\t%s\t%u\n",stage,markers);
    for(unsigned i=0;i<prog.h.messages;i++){
        const Message *m=prog.messages+i;
        const char *op=director_text(m->op),*arg=director_text(m->args[0]);
        unsigned actor=lookup(m->target);
        bool valid=true;
        if(!strcmp(op,"cam_attachtodo") && strtof(arg,NULL)>0){
            valid=actor<director.count && director.def[actor].prop<CAMPAIGN_PROPS;
            cameras++;
        }else if(!strcmp(op,"cam_animateparented") || !strcmp(op,"cam_animateinplace")){
            int track=camera_path_id(arg);
            valid=track>=0 && (!strcmp(op,"cam_animateinplace") || actor<director.count);
            if(valid){
                float seconds=camera_path_duration(track);
                for(unsigned frame=0;frame<3;frame++){
                    Camera view={.right={1,0,0},.up={0,1,0},.forward={0,0,1}};
                    camera_path_view(&view,track,seconds*.5f*frame,NULL);
                    float norm=view.forward.x*view.forward.x+view.forward.y*view.forward.y+view.forward.z*view.forward.z;
                    valid=valid && isfinite(view.eye.x) && isfinite(view.eye.y) &&
                          isfinite(view.eye.z) && fabsf(norm-1)<.01f;
                }
            }
            cameras++;
        }else{
            bool route=!strcmp(op,"c_goto") || !strcmp(op,"c_gotoandshoot") || !strcmp(op,"c_patrol") || !strcmp(op,"c_teleport");
            bool single=!strcmp(op,"c_setstatemachine") && !strncmp(arg,"single",6);
            bool idle=!strcmp(op,"c_setidle") && atoi(arg)>0;
            if(!route && !single && !idle)continue;
            valid=actor<director.count;
            if(route){
                unsigned places=!strcmp(op,"c_patrol") && m->count>1?m->count-1:1;
                for(unsigned j=0;j<places;j++)valid=valid && lookup(m->args[j])<director.count;
            }else if(valid && m->target!=prog.activator_name){
                const char *model=director_text(director.def[actor].model);
                if(single)valid=pose_motion_action(pose_bank_skin(model),arg+6)!=0;
                else{
                    unsigned slot=atoi(arg)-1+(strchr(arg,'w')?4:0);
                    valid=pose_bank_find(model,slot) || pose_bank_find(model,slot+8);
                }
            }
            cues++;
        }
        if(!valid){
            fprintf(stderr,"%s message %u: %s -> %s(%s) lacks its actor, destination, clip or camera\n",
                    stage,i,director_text(m->target),op,arg);
            return 7;
        }
    }
    printf("CAST_CAMERAS\t%s\t%u\t%u\n",stage,cues,cameras);
    return timed_cameras(stage);
}
static bool sees(unsigned exit,bool controls){
    director.controls=controls;director_open_views();return director.view_exits[exit];
}
// A script closes the side of an opening it names. The other side still shows
// the room behind it: always in a cutscene, in play only if it is no door.
static int one_sided_exits(const char *stage){
    if(strcmp(stage,"p1_l2-1") && strcmp(stage,"part1_level2"))return 0;
    reset();
    unsigned id=director_find("::finito::exit_to_street");if(id>=director.count)return 9;
    unsigned near=prog.def[id].exit,far=prog.def[id].pair;
    director.exits[near]=director.exits[far]=false;
    bool right=!sees(near,false) && sees(far,false) && !sees(far,true);
    reset();return right?0:9;
}
static bool begins_movie(const Event *e){
    for(unsigned j=e->first;j<e->first+e->count;j++){
        const Message *m=prog.messages+j;
        if(!strcmp(director_text(m->op),"gm_setplayercontrols") && m->count && !truth(director_text(m->args[0])))return true;
    }
    return false;
}
// A missing static sender is diagnostic only. An activator can address
// different entities at runtime, so count it as a possible caller.
static bool has_send_caller(unsigned id,uint16_t key){
    for(unsigned i=0;i<prog.h.messages;i++){
        const Message *m=prog.messages+i;
        if(!m->count || m->args[0]!=key || strcmp(director_text(m->op),"fsm_send"))continue;
        if(m->target==prog.activator_name || lookup(m->target)==id)return true;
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
            if(!strcmp(result,"WAITING") && e->type==EV_SEND && !has_send_caller(id,e->key))
                result="NO_PACKED_CALLER";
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
static void boot_action(unsigned owner,const char *op,const char *const *args,unsigned count){
    record_tip(owner,op,args,count);
    presentation_event(op,args,count,false);
}
static int boot(const char *stage){
    reset();
    char chapter[64];
    if(!presentation_open(stage,chapter))return 2;
    prog.external=boot_action;
    char path[96];snprintf(path,sizeof path,"%s.mpc",stage);FILE *file=campaign_file(path);
    if(!file || fseek(file,12,SEEK_SET) || fread(&room,4,1,file)!=1)return 2;
    fseek(file,4,SEEK_CUR);fread(&director.state[0].position,sizeof(Point),1,file);fclose(file);
    director.state[0].room=room;track_start=true;director_start();
    // A black frame can hide a camera relay or the actual player placement.
    // Reproduce the controls=true state stored in an old entry checkpoint.
    bool placement=!strcmp(stage,"p3_l3-2");
    bool staged=placement || !strcmp(stage,"p1_l6") || !strcmp(stage,"p3_l5-1") || !strcmp(stage,"p1_l1-1");
    bool had_controls=director.controls;
    if(presentation.fade_from==0x000000ff && presentation.fade_to==0x000000ff)
        director_hold_opening_controls();
    if(staged && (!had_controls || director.controls)){
        fprintf(stderr,"Unprotected staging area on %s\n",stage);
        return 6;
    }
    bool held_for_opening=had_controls && !director.controls;
    if(held_for_opening)printf("OPENING_HOLD\t%s\n",stage);
    unsigned tick;
    for(tick=0;tick<9000;tick++){
        advance(1);
        if(director.failed || director.next_level || director.finished || director.reload ||
           (director.controls && (saw_start || tick>=30)))break;
    }
    printf("BOOT\t%s\t%s\t%u\n",stage,director.failed?"FAILED":tick==9000?"WAITING":saw_start?"COMPLETE":"GAMEPLAY",tick);
    if(held_for_opening){
        if((!placement && !saw_start) || !director.controls || director.state[0].dead || director.reload){
            fprintf(stderr,"Opening on %s did not return control to a living player\n",stage);
            return 6;
        }
        director_hold_opening_controls();
        if(!director.controls)return 6;
        if(placement){
            unsigned landing=director_find("::startroom::startpoint");
            if(landing>=director.count || tick<73 || tick>77 ||
               director.state[0].room!=director.state[landing].room ||
               memcmp(&director.state[0].position,&director.state[landing].position,sizeof(Point)))return 6;
        }
        if(!strcmp(stage,"p3_l5-1")){
            unsigned landing=director_find("::newroom::wp03");
            if(landing>=director.count || director.state[0].room!=director.state[landing].room)return 6;
        }
    }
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
    int result=!strcmp(argv[3],"--cast")?cast_and_cameras(stage):!strcmp(argv[3],"--endpoints")?endpoints(stage):!strcmp(argv[3],"--boot")?boot(stage):chains(stage);
    if(!result && !strcmp(argv[3],"--cast"))result=one_sided_exits(stage);
    free(visited_messages);free(base.states);free(agents);free(support);campaign_nav_close();campaign_bounds_close();director_close();return result;
}
