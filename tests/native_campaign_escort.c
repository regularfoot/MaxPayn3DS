/* Physical escort regression with original MPC/NAV/EVT resources.
 * Uses production world collision, props, floor support and navigation.
 * Max is staged at the listed interactions; NPCs move themselves. Combat,
 * rendered poses and locomotion blend speeds still need native emulator tests.
 */
#include "director.h"
#include "pose_bank.h"
#include "campaign_world.h"
#include "campaign_nav.h"
#include "campaign_bounds.h"
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <stdio.h>
static unsigned target_focus=DIRECTOR_NONE,audit_clock;
static float fps=20;
static const char *root;
static NavAgent *agents;
static void record_tip(unsigned owner,const char *op,const char *const *args,unsigned count){
 if(agents && owner<director.count)campaign_nav_event(agents+owner,op);
 if(agents && target_focus<director.count && owner==target_focus && (!strcmp(op,"c_goto") || !strcmp(op,"c_gotoandshoot") || !strcmp(op,"c_gotoplayer") || !strcmp(op,"c_teleport")))fprintf(stderr,"ORDER\t%u\t%s\t%s\t%s\n",audit_clock,director_text(director.def[owner].name),op,count?args[0]:"");

}
static unsigned room,focus=DIRECTOR_NONE,clock_tick;
static unsigned previous_target[4096],idle_ticks[4096];
static Point last_position[4096];
static bool reported[4096];
static void audit_move(unsigned i,float dt){
 EntityState *e=director.state+i;
 if(!(director.def[i].flags&4) || !e->enabled || agents[i].carried || e->dead || e->target>=director.count)return;
 EntityState*t=director.state+e->target;Point target;director_pose(e->target,&target,NULL,NULL);
 float dx=target.x-e->position.x,dz=target.z-e->position.z,dy=target.y-e->position.y,dist=hypotf(dx,dz);
 if(t->room==e->room && dist<=(e->target?.20f:1.f) && fabsf(dy)<1.5f){if(e->target)e->target=DIRECTOR_NONE;return;}
 float stride=(e->target?3.75f:2.f)*e->pace*dt;
 Player p={.position=e->position,.yaw=e->yaw,.crouched=!strncmp(director_text(e->ai),"crouch",6)};
 bool moved=e->room==t->room && e->room==campaign_room_id() &&
     campaign_nav_direct(agents+i,&p,target,dist,fminf(stride,dist-.18f),1.3f,e->target!=0 || !director.controls);
 if(!moved)moved=campaign_nav_step(agents+i,&p.position,&e->room,target,t->room,dt,stride,campaign_room_id(),&p.yaw,p.crouched);
 e->position=p.position;e->yaw=p.yaw;
 if(i==focus && director.controls){
  float moved_distance=hypotf(p.position.x-last_position[i].x,p.position.z-last_position[i].z)+fabsf(p.position.y-last_position[i].y);
  if(previous_target[i]!=e->target || moved_distance>.001f){idle_ticks[i]=0;reported[i]=false;last_position[i]=p.position;}
  else idle_ticks[i]++;
  if(idle_ticks[i]>90 && !reported[i]){
   fprintf(stderr,"STALL\t%u\t%s\t%s\troom=%u pos=%.4f,%.4f,%.4f target=%s target_room=%u at=%.4f,%.4f,%.4f node=%d\n",clock_tick,director_text(director.def[i].name),director_text(director.def[i].model),e->room,p.position.x,p.position.y,p.position.z,director_text(director.def[e->target].name),t->room,target.x,target.y,target.z,agents[i].next);reported[i]=true;
  }
  previous_target[i]=e->target;
 }
}


FILE *campaign_file(const char *name){char path[512];snprintf(path,sizeof path,"%s/%s",root,name);return fopen(path,"rb");}
static PlatformContact *support;

static void advance(unsigned ticks){
 for(unsigned k=0;k<ticks && !director.next_level && !director.finished && !director.failed;k++){
  clock_tick++;audit_clock=clock_tick;float dt=director.speed/fps;
  unsigned visible=focus<director.count?director.state[focus].room:director.state[0].room;
  if(visible!=campaign_room_id()){
    if(!campaign_enter(visible)){fprintf(stderr,"ENTER FAILED %u\n",visible);exit(41);}
  }
  if(director.collision_dirty){if(!campaign_collision())exit(42);director.collision_dirty=false;}
  campaign_update_moving_rooms();
  for(unsigned i=1;i<director.count;i++) if(director.def[i].flags&4) support[i]=campaign_actor_support(director.state[i].room,director.state[i].position);
  director_camera_tick(1.f/fps);director_tick(dt);
  for(unsigned i=1;i<director.count;i++) if(director.def[i].flags&4) {
    Point before=director.state[i].position;campaign_ride(support[i],&director.state[i].position);
    agents[i].riding=support[i].prop>=0;
    Point after=director.state[i].position;
    agents[i].carried=fabsf(after.x-before.x)+fabsf(after.y-before.y)+fabsf(after.z-before.z)>.0001f;
  }
  for(unsigned i=1;i<director.count;i++)audit_move(i,dt);
  {Player scripted={.position=director.state[0].position,.yaw=director.state[0].yaw};director_player(&scripted,director.state[0].room,false);}
  director_character_contacts();
  if(director.novel){director.note_count=0;director.novel=false;}
 }
}

#include <assert.h>
static void player_at(unsigned where,Point feet){room=where;Player p={.position=feet};director_player(&p,where,false);}
static bool interaction(const char*name){
 unsigned id=director_find(name);assert(id<director.count);Point at;director_pose(id,&at,NULL,NULL);
 bool enabled=director.state[id].enabled,inside=director.state[id].inside;
 at.y-=.85f;player_at(director.state[id].room,at);
 if(!enabled){fprintf(stderr,"INPUT_DISABLED %s\n",name);return false;}
 // Automatic contact can already run and disable the original entry.
 if(director.state[id].enabled && !((director.def[id].trigger==1 || director.def[id].trigger==3) && !inside && director.state[id].inside))director_event(id,EV_ENTITY,"t_activate");
 fprintf(stderr,"INPUT %s\n",name);return true;
}
int main(int argc,char**argv){
 assert(argc==5);root=argv[1];fps=strtof(argv[4],NULL);assert(fps>=10 && fps<=120);const char*stage=argv[2],*name=argv[3];
 assert(campaign_open(stage,false) && director_open(stage,record_tip,stderr));focus=director_find(name);target_focus=focus;assert(focus<director.count);
 agents=calloc(director.count,sizeof*agents);support=calloc(director.count,sizeof*support);assert(agents&&support&&campaign_nav_open(stage));
 campaign_nav_guard(campaign_npc_passage);director_contact_frame(campaign_contact_frame);director_mesh_contact(campaign_body_contact);director_motion_guard(campaign_panel_blocked);director_collision_relevance(campaign_collision_relevant);
 Player initial;room=campaign_start(&initial);assert(campaign_enter(room));
 // Match campaign_play. Proximity before EV_START wakes ambushers before
 // the startup script can put them in idleuntilenemyseen.
 director.state[0].position=initial.position;director.state[0].room=room;director.state[0].yaw=initial.yaw;
 director_start();advance((unsigned)(20*fps));
 unsigned phase=0,after=0;bool finished=false;
 if(!strcmp(stage,"p3_l3-2")){
   // Follow the living escort through the cell, lift, ambush and airlock.
   // Only Max's actions are staged. Each escort contact must happen
   // on its own, in particular st1 beyond the cell wall.
   assert(interaction("::b::door_dummy10::trigger"));
 }
 else if(!strcmp(stage,"p3_l3-3"))assert(interaction("::startroom::trigger_mercs"));
 else if(!strcmp(stage,"p1_l3b-1")){
 assert(interaction("::startroom::t1"));advance((unsigned)(5*fps));
 unsigned trigger=director_find("::stairs2::trigger");Point p=director.state[trigger].position;p.y-=.001f;player_at(16,p);advance(1);fprintf(stderr,"PRECONDITION stairs2 collision=%u\n",campaign_props[director.def[trigger].prop].solid);
 assert(interaction("::stair_room::door_dummy1::door::t2"));
 }
 else {
 assert(interaction("::p2::t1"));advance((unsigned)(5*fps));
 director_hit(director_find("::p2::e1"),10000);director_hit(director_find("::r01::e1"),10000);advance((unsigned)(10*fps));
 assert(interaction("::r01::pt1"));
 }
 for(unsigned tick=0;tick<(unsigned)(300*fps) && !director.next_level && !director.failed;tick++){
  if(phase && !strcmp(stage,"p1_l3b-1")){
 EntityState*e=director.state+focus;Player p={.position=e->position,.yaw=e->yaw};room=e->room;director_player(&p,room,true);
 }
 advance(1);EntityState*s=director.state+focus;
  if(tick%100==0)fprintf(stderr,"STRICT %u phase=%u controls=%u npc_room=%u at=%.3f,%.3f,%.3f goal=%u ai=%s weapon=%s dead=%u\n",tick,phase,director.controls,s->room,s->position.x,s->position.y,s->position.z,s->target,director_text(s->ai),director_text(s->weapon),s->dead);
  if(!strcmp(stage,"p3_l3-2")){
   // The corridor trigger schedules c_kill after the scientist leaves
   // Max in the airlock. Until then he must survive and reach the controls.
   if(s->dead && phase<5)break;
   if(!phase && s->room==3 && director.controls && s->target==DIRECTOR_NONE){
     assert(!director.state[director_find("::b::st1")].enabled);
     assert(interaction("::shaft2::elevator::detect_player_trigger"));phase++;
   }else if(phase==1 && s->room==6 && director.state[director_find("::a::block_a_pt1")].enabled){
     assert(interaction("::a::block_a_pt1"));phase++;
   }else if(phase==2 && s->room==9 && !director.state[director_find("::startroom::scientist_trigger")].enabled &&
            !strcmp(director_text(s->ai),"crouch")){
     director_hit(director_find("::startroom::teleport::mercenary1"),10000);
     director_hit(director_find("::startroom::teleport::mercenary2"),10000);phase++;
   }else if(phase==3 && s->room==5){
     assert(interaction("::airlock::player_entered"));phase++;
   }else if(phase==4 && director.state[director_find("::airlock::detect_player2")].enabled){
     assert(interaction("::airlock::detect_player2"));phase++;
   }
   if(phase==5 && director.next_level){
     assert(s->room==director.state[director_find("::airlock_corridor::w1")].room);
     finished=!strcmp(director_text(director.next_level),"p3_l3-3");
   }
  }else if(!strcmp(stage,"p3_l3-3")){
   if(s->dead){finished=true;break;}
  }else if(!strcmp(stage,"p1_l3b-1")){
   if(!phase && director.controls && director.state[director_find("::door_room::max_in_place_trigger")].enabled){phase=1;assert(interaction("::door_room::max_in_place_trigger"));}
   if(phase==1 && !strcmp(director_text(s->weapon),"beretta") && strstr(director_text(s->ai),"shoot")){finished=true;break;}
  }else{
   if(!phase && director.controls && s->target==0){phase=1;after=tick;/* Max proceeds towards the maintenance door. */}
   else if(phase==1 && tick>after+(unsigned)(5*fps) && director.state[director_find("::startroom::helper_to_open_door_trigger")].enabled){phase=2;interaction("::startroom::helper_to_open_door_trigger");}
   if(phase==2 && s->dead){finished=true;break;}
  }
 }
 printf("CASE %s focus=%s finished=%u phase=%u next=%s\n",stage,name,finished,phase,director.next_level?director_text(director.next_level):"");
 campaign_nav_close();campaign_close();director_close();free(agents);free(support);return finished?0:9;
}
