/* Exercise each authored event in isolation. Script coverage includes nested sends.
   The ordinary story driver separately checks which sequences reach the next map. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static unsigned char *visited;
#define MP_AUDIT_MESSAGE(index) (visited[index]=1)
#include "../source/native/director.c"
#include "campaign_bounds.h"

CampaignProp campaign_props[CAMPAIGN_PROPS];
static unsigned room;
unsigned campaign_room_id(void){return room;}
FILE *campaign_file(const char *name){return fopen(name,"rb");}

static unsigned clock_cues;
static bool restart_clock;
static void clock_message(unsigned id,const char *op,const char *const *args,unsigned count){
    (void)op;(void)args;(void)count;
    clock_cues++;
    if(restart_clock){restart_clock=false;select_pose(id,true);}
}
// Use real Xbox clips and the real director dispatcher. The synthetic frame
// messages count deliveries without starting audio, combat or level changes.
static bool verify_script_clock(void){
    unsigned clip=pose_bank_find(director_text(prog.def[0].model),3);
    unsigned use=pose_bank_action(pose_bank_skin(director_text(prog.def[0].model)),"use");
    float duration=pose_bank_duration(clip),loop=pose_bank_loop_start(clip),rate=pose_bank_rate(clip);
    if(!clip || !use || !pose_bank_loops(clip) || pose_bank_loops(use) || loop<=0 || duration<=loop)return false;
    unsigned sound=0;while(sound<prog.h.messages && strcmp(director_text(prog.messages[sound].op),"a_play3dsound"))sound++;
    if(sound==prog.h.messages)return false;
    Event *saved_events=prog.events;Message saved_message=prog.messages[sound];
    EntityDef def=prog.def[0];EntityState state=director.state[0];DirectorAction external=prog.external;
    Event rows[3]={{EV_POSE,prog.pose_key[3],0,1,sound},
                   {EV_POSE,prog.pose_key[3],(unsigned)lroundf(loop*rate),1,sound},
                   {EV_POSE,prog.pose_key[3],(unsigned)lroundf(duration*rate)-1,1,sound}};
    prog.events=rows;prog.def[0].first_event=0;prog.def[0].events=3;
    prog.messages[sound].target=def.name;prog.external=clock_message;
    director.state[0].dead=false;director.state[0].idle=4;select_pose(0,true);
    clock_cues=0;restart_clock=false;bool ok=true;
    pose_tick(0,.5f/rate);ok=ok && clock_cues==1;
    pose_tick(0,0);ok=ok && clock_cues==1;
    float remaining=duration-director.state[0].pose_seconds+.25f/rate;
    pose_tick(0,remaining);
    ok=ok && clock_cues==4 && fabsf(director.state[0].pose_seconds-loop-.25f/rate)<.00001f;
    unsigned before=clock_cues;
    pose_tick(0,3*(duration-loop));
    ok=ok && clock_cues==before+6 && fabsf(director.state[0].pose_seconds-loop-.25f/rate)<.00001f;
    // A non-looping interaction must finish and hold, including after dt=0.
    director.state[0].custom_pose=use;director.state[0].pose_seconds=0;
    float seconds=pose_bank_duration(use),fps=pose_bank_rate(use);
    rows[1].condition=(unsigned)lroundf(seconds*fps)-1;prog.def[0].events=2;
    before=clock_cues;pose_tick(0,seconds+.1f);pose_tick(0,1);pose_tick(0,0);
    ok=ok && clock_cues==before+2 && director.state[0].pose_seconds==seconds;
    // Restarting this same clip in its first cue cancels the outgoing interval.
    prog.def[0].events=3;rows[1].condition=(unsigned)lroundf(loop*rate);
    select_pose(0,true);before=clock_cues;restart_clock=true;pose_tick(0,duration);
    ok=ok && clock_cues==before+1 && director.state[0].pose_seconds==0;
    // Its replacement starts on the next update and emits frame zero once.
    pose_tick(0,.5f/rate);pose_tick(0,0);ok=ok && clock_cues==before+2;
    prog.events=saved_events;prog.messages[sound]=saved_message;prog.def[0]=def;
    director.state[0].idle=0;select_pose(0,true);
    director.state[0]=state;prog.external=external;restart_clock=false;
    if(ok)fprintf(stderr,"Scripted animation loop starts, holds, overshoot and same-clip restarts verified.\n");
    return ok;
}

static bool verify_saved_objectives(const char *stage){
    if(!strcmp(stage,"part0_level1")){
        const char *keys[3]={0};
        director_recover_objectives(0,3,keys);
        return keys[0] && !strcmp(keys[0],"obj_house_danger0") &&
               keys[1] && !strcmp(keys[1],"obj_house_danger1") && !keys[2];
    }
    if(!strcmp(stage,"p1_l1b-1")){
        const char *keys[3]={0};
        director_recover_objectives(text_id("obj_subway_rats"),5,keys);
        return keys[0] && !strcmp(keys[0],"obj_subway_find_alex") &&
               !keys[1] && keys[2] && !strcmp(keys[2],"obj_subway_rats");
    }
    if(!strcmp(stage,"p2_l2b-2")){
        const char *keys[3]={0};
        director_recover_objectives(0,1,keys);
        return keys[0] && !keys[0][0] && !keys[1] && !keys[2];
    }
    return true;
}
static bool verify_particle_bindings(void){
    unsigned count=0;
    for(unsigned i=0;i<prog.h.messages;i++){
        const Message *m=prog.messages+i;
        if(strcmp(director_text(m->op),"ps_starteffect") || m->count<2 || !*director_text(m->args[1]))continue;
        unsigned owner=prog.by_name[m->target];
        if(owner>=director.count || strcmp(director_particle_bone(owner,director_text(m->args[0])),director_text(m->args[1])))return false;
        count++;
    }
    if(count)fprintf(stderr,"Restored %u authored particle bone bindings.\n",count);
    return true;
}
static bool verify_window_activation(const char *stage){
    if(strcmp(stage,"p1_l3b-4"))return true;
    director_start();
    unsigned vinnie=director_find("::1::gognitti"),camera=director_find("::1::camera3");
    if(vinnie>=director.count || camera>=director.count || !prog.scripted_wakeup || !prog.scripted_wakeup[vinnie])return false;
    director_activate_character(vinnie);
    if(director.state[vinnie].activated)return false;
    // A legacy checkpoint can already have consumed OnActivate before the
    // preceding movie arms the actual window encounter.
    director.state[vinnie].activated=true;
    director_event(camera,EV_ARRIVE,"2");
    if(director.state[vinnie].activated)return false;
    director_activate_character(vinnie);
    return director.state[vinnie].activated && !director.controls &&
        director.camera==director_find("::blood02::camera1");
}

static unsigned reach(unsigned id,float back,float turn){
    Point at=director.state[id].position;
    Player p={.position={at.x,at.y-.9f,at.z-back},.yaw=turn};
    director_player(&p,director.state[id].room,false);
    return director.use_target;
}
// The button belongs to what Max faces, and a note comes before the drawers
// and the unarmed switches around it.
static bool verify_use_target(const char *stage){
    if(!strcmp(stage,"part0_level1")){
        // Beside a drawer, but the ringing telephone has a page to tell.
        director_start();director.controls=true;
        unsigned phone=director_find("::entrance03::note_01_trigger"),drawer=director_find("::entrance03::new mesh 62::action button trigger 00");
        if(phone>=director.count || drawer>=director.count)return false;
        director.state[drawer].position=director.state[phone].position;director.state[drawer].position.z-=.3f;
        if(reach(phone,.9f,0)!=phone)return false;
        Player p={.position=director.state[phone].position};p.position.y-=.9f;p.position.z-=.9f;
        return director_player(&p,director.state[phone].room,true) && director.novel && reach(phone,.9f,0)==drawer;
    }
    bool crate=!strcmp(stage,"p2_l2a-3") || !strcmp(stage,"part2_level2"),darts=!strcmp(stage,"p1_l2-1") || !strcmp(stage,"part1_level2");
    if(!crate && !darts)return true;
    director_start();director.controls=true;
    if(darts){
        unsigned radio=director_find("::kitchen::t_radio"),drawer=director_find("::kitchen::t_drawer01");
        if(radio>=director.count || drawer>=director.count || director.state[drawer].enabled)return false;
        if(reach(radio,1,0)!=radio || !director.can_use || !director.story_use || reach(radio,1,3.14159f)!=DIRECTOR_NONE || director.can_use)return false;
        Player p={.position=director.state[radio].position};p.position.y-=.9f;p.position.z-=1;
        if(!director_player(&p,director.state[radio].room,true) || !director.novel || director.note_count!=1)return false;
        return director.state[drawer].enabled && reach(radio,1,0)==drawer && director.can_use && !director.story_use; // Only now the drawer rattles.
    }
    unsigned note=director_find("::containers01::trigger01"),lid=director_find("::containers01::trigger04"),top=director_find("::containers01::top");
    if(note>=director.count || lid>=director.count || top>=director.count || reach(lid,.6f,0)!=note)return false;
    Player p={.position=director.state[lid].position};p.position.y-=.9f;p.position.z-=.6f;
    unsigned at=director.state[lid].room;
    if(!director_player(&p,at,true) || !director.novel || !director.state[lid].enabled || director.use_target!=note)return false;
    return director_player(&p,at,true) && director.use_target==lid && director.state[top].clip!=DIRECTOR_NONE;
}
static bool verify_bridge_water_triggers(const char *stage){
    if(strcmp(stage,"p2_l2a-3"))return true;
    director_start();director.controls=true;
    // The fence lock switches the sensor to its sole (already current)
    // state. Removing the padlock without moving the gate traps the loot.
    unsigned lock=director_find("::5::lock"),gate=director_find("::5::door"),sensor=director_find("::5::trigger");
    if(lock>=director.count || gate>=director.count || sensor>=director.count ||
       director.def[lock].prop>=CAMPAIGN_PROPS || !director.state[sensor].enabled ||
       director.state[gate].clip!=DIRECTOR_NONE)return false;
    director_pierce_prop(director.def[lock].prop,0,5);
    if(!campaign_props[director.def[lock].prop].hidden || director.state[sensor].enabled ||
       director.state[gate].clip==DIRECTOR_NONE){
        fprintf(stderr,"Broken fence padlock did not release its gate\n");return false;
    }
    unsigned water=director_find("::16_bridge::player collide trigger 02"),wait=director_find("::16_bridge::wait");
    if(water>=director.count || wait>=director.count){fprintf(stderr,"Bridge missing %u %u of %u\n",water,wait,director.count);return false;}
    for(unsigned i=1;i<director.count;i++)director.state[i].enabled=i==water;
    room=director.state[water].room;
    Point trigger=director.state[water].position;
    Player player={.position={trigger.x,-3,trigger.z}};
    director_player(&player,room,false);
    // The old cylindrical test reaches above the sphere onto the bridge deck.
    if(director.state[water].inside || director.state[wait].clip!=DIRECTOR_NONE || director.reload){fprintf(stderr,"Bridge deck inside=%u wait=%u reload=%u\n",director.state[water].inside,director.state[wait].clip,director.reload);return false;}
    unsigned below=director_find("::16_bridge::player collide trigger 01");
    if(below>=director.count)return false;
    director.state[water].enabled=false;director.state[below].enabled=true;
    player.position=(Point){2.4375f,-3.5f,2.5f};
    director_player(&player,room,false);
    if(director.state[below].inside || director.state[wait].clip!=DIRECTOR_NONE || director.reload)return false;
    director.state[below].enabled=false;director.state[water].enabled=true;
    // The original fall/reset event must still work below the bridge.
    player.position=trigger;
    director_player(&player,room,false);
    if(!director.state[water].inside || director.state[wait].clip==DIRECTOR_NONE){fprintf(stderr,"Bridge fall inside=%u wait=%u\n",director.state[water].inside,director.state[wait].clip);return false;}
    for(unsigned i=0;i<60 && !director.reload;i++)director_tick(1.f/30);
    if(!director.reload){fprintf(stderr,"Bridge timer did not reload\n");return false;}
    fprintf(stderr,"Bridge deck avoids water reset; falling still loads the last save.\n");
    return true;
}

static bool playing(unsigned id,const char *name){
    uint16_t clip=director.state[id].clip;
    return clip!=DIRECTOR_NONE && !strcmp(director_text(prog.clips[clip].name),name);
}
static bool verify_prop_hits(const char *stage){
    director_start();
    if(!strcmp(stage,"p3_l3-3")){
        unsigned mine=director_find("::airlock2::d_mine05"),door=director_find("::airlock2::door1");
        if(mine>=director.count || door>=director.count)return false;
        director_pierce_prop(director.def[mine].prop,0,5);
        return director.state[mine].dead && campaign_props[director.def[mine].prop].hidden && playing(door,"break");
    }
    if(!strcmp(stage,"p3_l5b-1")){
        unsigned mine=director_find("::startroom::d_mine01"),guard=director_find("::startroom::e01");
        if(mine>=director.count || guard>=director.count || director.state[guard].target==0)return false;
        director_pierce_prop(director.def[mine].prop,0,5);
        return director.state[mine].dead && director.state[guard].target==0;
    }
    if(!strcmp(stage,"p3_l2b-3")){
        unsigned a=director_find("::startroom::d_mine10"),b=director_find("::startroom::d_mine11");
        if(a>=director.count || b>=director.count)return false;
        director_pierce_prop(director.def[a].prop,0,5);
        return campaign_props[director.def[a].prop].hidden && campaign_props[director.def[b].prop].hidden;
    }
    unsigned art=director_find("::workroom::painting_parent07::painting_rotate_parent::painting");
    if(art>=director.count)return false;
    director_pierce_prop(director.def[art].prop,0,5);
    if(director.state[art].dead || !playing(art,"swing"))return false;
    director_pierce_prop(director.def[art].prop,0,10);
    return director.state[art].dead && playing(art,"swing_drop");
}

int main(int argc,char **argv){
    bool alternate=argc==3 && !strcmp(argv[2],"--npc");
    if((argc!=2 && !alternate) || !director_open(argv[1],NULL,stderr) || !campaign_bounds_open(argv[1]))return 1;
    visited=calloc(prog.h.messages+1,1);
    if(!visited)return 2;
    if(!verify_saved_objectives(argv[1])){
        fprintf(stderr,"Incorrect legacy objective recovery in %s\n",argv[1]);
        return 6;
    }
    if(!verify_particle_bindings())return 7;
    if(!verify_window_activation(argv[1]))return 8;
    if(!verify_bridge_water_triggers(argv[1]))return 9;
    if(!verify_use_target(argv[1])){fprintf(stderr,"Wrong use target in %s\n",argv[1]);return 11;}
    bool hit_test=!strcmp(argv[1],"p3_l3-3") || !strcmp(argv[1],"p3_l5b-1") ||
                  !strcmp(argv[1],"p3_l2b-3") || !strcmp(argv[1],"part0_level1");
    if(hit_test && !verify_prop_hits(argv[1])){
        fprintf(stderr,"Broken bullet or destruction event in %s\n",argv[1]);return 10;
    }
    // The scene probes intentionally dispatch authored events.
    // Reset the director before the independent event-table traversal.
    if(hit_test || !strcmp(argv[1],"p1_l3b-4") || !strcmp(argv[1],"p2_l2a-3") || !strcmp(argv[1],"part2_level2") ||
       !strcmp(argv[1],"p1_l2-1") || !strcmp(argv[1],"part1_level2")){
        director_close();if(!director_open(argv[1],NULL,stderr))return 1;
    }
    EntityState *initial=malloc(director.count*sizeof *initial);
    if(!visited || !initial)return 2;
    if(!strcmp(argv[1],"tutorial") && !verify_script_clock())return 5;
    memset(visited,0,prog.h.messages+1);
    static CampaignProp base_props[CAMPAIGN_PROPS];
    static PropMotion base_motion[CAMPAIGN_PROPS];
    director_start();director_tick(0);
    Director initial_director=director;
    memcpy(initial,director.state,director.count*sizeof *initial);
    memcpy(base_props,campaign_props,sizeof base_props);memcpy(base_motion,motion,sizeof base_motion);
    unsigned events=0,absent=0;
    for(unsigned actor_index=0;actor_index<director.count;actor_index++){
        unsigned id=alternate?director.count-actor_index-1:actor_index;
        const EntityDef *d=director.def+id;
        for(unsigned row=0;row<d->events;row++){
            unsigned j=d->first_event+(alternate?d->events-1-row:row);
            Event e=prog.events[j];if(!e.count)continue;
            director=initial_director;memcpy(director.state,initial,director.count*sizeof *initial);
            memcpy(campaign_props,base_props,sizeof base_props);memcpy(motion,base_motion,sizeof base_motion);
            if(prog.contacts)memset(prog.contacts,0,(prog.trigger_count*prog.character_count+7)/8+1);
            prog.depth=prog.delivered=0;
            prog.activator=alternate && prog.character_count?prog.characters[row%prog.character_count]:0;
            room=d->room==DIRECTOR_NONE?0:d->room;
            if(e.type==EV_CAMERA){
                camera_events(e.key,(float)e.condition-1,e.condition,e.condition==DIRECTOR_NONE);
            }else if(e.type==EV_POSE){
                unsigned variant=0;while(variant<16 && prog.pose_key[variant]!=e.key)variant++;
                unsigned clip=variant<16?pose_bank_find(director_text(d->model),variant):0;
                if(!clip){absent++;fprintf(stderr,"NOPOSE %s %s %s %s frame %u\n",director_text(d->name),director_text(d->model),director_text(e.key),e.count?director_text(prog.messages[e.first].op):"",e.condition);continue;}
                EntityState *actor=director.state+id;actor->dead=false;actor->custom_pose=clip;actor->pose_variant=variant;
                float rate=pose_bank_rate(clip);
                actor->pose_seconds=fmaxf(0,(e.condition-.25f)/rate);
                pose_tick(id,.5f/rate);
            }else if(e.type==EV_SWITCH){
                // Select the authored source state, then run the real opcode
                // when one exists. A direct event call alone masks lost switches.
                director.state[id].state=e.condition==DIRECTOR_NONE?e.key:e.condition;
                const Message *request=NULL;
                for(unsigned n=0;n<prog.h.messages;n++){
                    const Message *m=prog.messages+n;
                    if(m->target==d->name && m->count && m->args[0]==e.key &&
                       !strcmp(director_text(m->op),"fsm_switch")){request=m;break;}
                }
                visited[e.first]=0;
                if(request)execute(request,id);
                else director_event(id,EV_SWITCH,director_text(e.key));
                if(!visited[e.first]){
                    fprintf(stderr,"Missing state action in %s %s -> %s\n",argv[1],director_text(d->name),director_text(e.key));
                    return 10;
                }
            }else{
                if(e.condition!=DIRECTOR_NONE)director.state[id].state=e.condition;
                director_event(id,e.type,director_text(e.key));
            }
            float dt=alternate?1.f/60:1.f/30;
            director_camera_tick(dt);director_tick(dt);
            if(director.failed || !director_valid_state()){
                fprintf(stderr,"Invalid state in %s entity %s event %u key %s condition %u\n",argv[1],director_text(d->name),e.type,director_text(e.key),e.condition);
                return 3;
            }
            events++;
        }
    }
    unsigned observed=0;
    for(unsigned i=0;i<prog.h.messages;i++)observed+=visited[i]!=0;
    printf("%s\t%u\t%u\t%u\t%u\n",argv[1],events,observed,prog.h.messages,absent);
    bool complete=observed==prog.h.messages && !absent;
    free(initial);free(visited);campaign_bounds_close();director_close();
    return complete?0:4;
}
