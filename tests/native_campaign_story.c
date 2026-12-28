/* Run authored event chains quickly against the same director as the 3DS build. */
#include "director.h"
#include "pose_bank.h"
#include "campaign_world.h"
#include "campaign_nav.h"
#include "campaign_bounds.h"
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <stdio.h>
CampaignProp campaign_props[CAMPAIGN_PROPS];
static const char *root;
static NavAgent *agents;
static unsigned training_tips;
static void record_tip(unsigned owner,const char *op,const char *const *args,unsigned count){
 if(agents && owner<director.count)campaign_nav_event(agents+owner,op);
 if(!count || strcmp(op,"mphm_printtipalways"))return;
 const char *const required[]={"tip_01","tip_06","tip_12","tip_37","tip_44","tip_49","tip_50","tip_54"};
 for(unsigned i=0;i<sizeof required/sizeof *required;i++)if(!strcmp(args[0],required[i]))training_tips|=1u<<i;
}
// Forcing a single camera event leaves out the moving train, door or mast.
// Check the positive attachments and returns of control on the complete route.
static const char *const train_shots[]={
 "::startroom::mover::camera1","::outdoor1::camera2","::1::camera3","control",
 "::blood02::camera1","::rooftoprails::camera2","::dirtyroom::camera3","::dirtyroom::camera4","control",
 "::rails::camera1","::rails::camera2","::rails::camera3","::rails::cam_rotator::camera4",
 "::rails::camera6","::rails::camera5","::rails::camera7","control",NULL
};
static const char *const manor_shots[]={
 "::office_entrance::camera1","::office::camera2","control","::u::camera1","control",NULL
};
static const char *const roof_shots[]={
 "::outside::cin1_cam1","::outside::cin1_cam2","::outside::cin1_cam3","::outside::cin1_cam4",
 "::outside::cin1_cam5","::outside::cin1_cam6","control","::outside::cin2_cam1","::outside::cin2_cam2","control",
 "::outside::cam_rotator::e_cam1","::outside::e_cam2","::outside::mast_falling::1::pivot_helper1::2::3::e_cam3",
 "::outside::e_cam4","::outside::e_cam4b","::outside::e_cam5_rotator::e_cam5","::outside::e_cam6",
 "::outside::e_cam7","::outside::e_cam8","::outside::e_cam9","::outside::e_cam10",
 "::outside::e_cam13_rotator::e_cam13","::outside::e_cam14","::outside::cam_dummy::e_cam15",
 "::startroom::end_credits::camera_01",NULL
};
static const char *const *expected_shots;
static unsigned shot_index;
static bool shot_mismatch;
static void record_route_camera(unsigned owner,const char *op,const char *const *args,unsigned count){
 record_tip(owner,op,args,count);
 if(!count || shot_mismatch)return;
 const char *name;
 if(!strcmp(op,"gm_setplayercontrols") && (!strcmp(args[0],"true") || !strcmp(args[0],"1")))name="control";
 else if(!strcmp(op,"cam_attachtodo") && strtof(args[0],NULL)>0 && owner<director.count)
  name=director_text(director.def[owner].name);
 else return;
 if(!expected_shots[shot_index] || strcmp(name,expected_shots[shot_index])){
  fprintf(stderr,"Unexpected camera event %s at step %u\n",name,shot_index+1);
  shot_mismatch=true;
 }else shot_index++;
}
static unsigned room;
unsigned campaign_room_id(void){return room;}

FILE *campaign_file(const char *name){char path[512];snprintf(path,sizeof path,"%s/%s",root,name);return fopen(path,"rb");}
typedef struct {unsigned id;char action[32];} Step;
static PlatformContact *support;
void room_move(Player *p,float dx,float dz){p->position.x+=dx;p->position.z+=dz;}
bool scene_trace(Point p,Point dir,float length,Hit *hit){(void)p;(void)dir;(void)length;(void)hit;return false;}
bool scene_move_npc_direct(Player *p,float dx,float dz){room_move(p,dx,dz);return hypotf(dx,dz)>.001f;}
bool scene_move_npc_step(Player *p,float x,float z,float height){(void)p;(void)x;(void)z;(void)height;return false;}
static void advance(unsigned ticks){
 for(unsigned k=0;k<ticks && !director.next_level && !director.finished && !director.failed;k++){
  float dt=director.speed/30.f;
  for(unsigned i=1;i<director.count;i++) if(director.def[i].flags&4) support[i]=campaign_remote_floor(director.state[i].room,director.state[i].position);
  director_camera_tick(1.f/30.f);director_tick(dt);
  for(unsigned i=1;i<director.count;i++) if(director.def[i].flags&4) {
    Point before=director.state[i].position;campaign_ride(support[i],&director.state[i].position);
    agents[i].riding=support[i].prop>=0;
    Point after=director.state[i].position;
    agents[i].carried=fabsf(after.x-before.x)+fabsf(after.y-before.y)+fabsf(after.z-before.z)>.0001f;
  }
  for(unsigned i=1;i<director.count;i++){
   EntityState *e=director.state+i;
   if(!(director.def[i].flags&4) || agents[i].carried || e->dead || e->target>=director.count)continue;
   EntityState *t=director.state+e->target;Point target;director_pose(e->target,&target,NULL,NULL);
   float dx=target.x-e->position.x,dz=target.z-e->position.z,dist=hypotf(dx,dz);
   if(t->room!=e->room || fabsf(e->position.y-target.y)>1.1f || (!director.controls && dist>2))campaign_nav_step(agents+i,&e->position,&e->room,target,t->room,dt,2.f*dt,room,&e->yaw,!strncmp(director_text(e->ai),"crouch",6));
   else if(dist>.2f){e->position.x+=dx*fminf(dt*2,dist)/dist;e->position.z+=dz*fminf(dt*2,dist)/dist;}
  }
  {Player scripted={.position=director.state[0].position,.yaw=director.state[0].yaw};director_player(&scripted,director.state[0].room,false);}
  director_character_contacts();
  if(director.novel){director.note_count=0;director.novel=false;}
 }
}
static void operate(Step *s){
 unsigned i=s->id;const EntityDef *d=director.def+i;EntityState *e=director.state+i;
 if(!e->enabled)return;
 if(!strcmp(s->action,"death") || !strcmp(s->action,"do_ondeath")){
   if(!director.controls || e->invulnerable || e->immortal || e->dead)return;
   director_hit(i,e->hp);
 }else if(!strcmp(s->action,"do_bulletcollides") || (!strcmp(s->action,"t_activate") && d->trigger==2)){
   Point end;director_pose(i,&end,NULL,NULL);Point start=end;start.z-=.3f;
   director_bullet(start,end,d->room,d->prop==DIRECTOR_NONE?-1:d->prop,10,0);
 }else {
   if(!director.controls)return;
   Player p={0};director_pose(i,&p.position,NULL,NULL);p.position.y-=.85f;p.position.z-=.05f;
   room=d->room;Player out=p;out.position.x+=20;director_player(&out,room,false);
   director_player(&p,room,true);
 }
}
static void visit(const char *name,const char *event,unsigned duration) {
 for(unsigned i=0;i<director.count;i++)if(!strcmp(director_text(director.def[i].name),name)){
    Step step={.id=i};strcpy(step.action,event);operate(&step);advance(duration);
    return;
 }
}
// A living actor in the off-map staging room is not part of a playable wave.
static bool training_wave(unsigned first,unsigned last){
 for(unsigned n=1;n<=6;n++){
  char name[48];snprintf(name,sizeof name,"::teleport::e%02u",n);
  unsigned id=director_find(name);if(id>=director.count)return false;
  const EntityState *e=director.state+id;
  bool active=e->enabled && !e->dead && e->hp>0 && e->room!=director.def[id].room;
  if(active!=(n>=first && n<=last))return false;
  if(active && strcmp(director_text(e->weapon),n==2?"pumpshotgun":"beretta"))return false;
 }
 return true;
}
static bool test_lockers(void){
 unsigned doors[4];
 for(unsigned i=0;i<4;i++){
  char name[64];snprintf(name,sizeof name,"::st01::locker01::t_locker_door%02u",i+1);
  doors[i]=director_find(name);
  if(doors[i]>=director.count || !director.state[doors[i]].enabled)return false;
 }
 room=director.state[doors[1]].room;
 Player p={0};director_pose(doors[1],&p.position,NULL,NULL);p.position.y-=.9f;p.position.z-=.18f;
 director.controls=true;
 if(director_player(&p,room,false) || !director.can_use || !director_player(&p,room,true))return false;
 for(unsigned i=0;i<4;i++)if(director.state[doors[i]].enabled!=(i!=1))return false;
 if(!director.can_use)return false; // Another locker remains within reach.
 p.position.x+=30;
 return !director_player(&p,room,true) && !director.can_use;
}
static bool test_wounds(void){
 unsigned id=director_find("::bridget01::e2");
 if(id>=director.count || strcmp(director_text(director.def[id].model),"c1_all_johnny"))return false;
 EntityState *e=director.state+id;
 float full=director.def[id].max_health;
 const SkinRules *rules=pose_skin_rules(pose_bank_skin("c1_all_johnny"));
 if(!rules || full<=0 || e->dead || e->invulnerable)return false;
 director_set_health(id,full);
 director_hit(id,full*(1-rules->wounded)+.01f);
 if(!e->wounded || e->dead)return false;
 director_hit(id,.01f);
 if(!e->wounded || e->dead)return false;
 director_set_health(id,full);
 return !e->wounded && !e->dead;
}

static bool test_rats(void){
 unsigned rats[2][3];
 for(unsigned team=0;team<2;team++)for(unsigned member=0;member<3;member++){
  char name[64];
  snprintf(name,sizeof name,"::rat_room2::rat_controller%u::r%u",team+1,member+1);
  rats[team][member]=director_find(name);
  if(rats[team][member]>=director.count)return false;
 }
 EntityState *first=director.state+rats[0][0];
 Player p={.position=first->position};
 director_player(&p,first->room,false);
 for(unsigned team=0;team<2;team++)for(unsigned member=0;member<3;member++){
  const EntityState *rat=director.state+rats[team][member];
  if(rat->activated || rat->hostile || strcmp(director_text(rat->weapon),"empty"))return false;
 }
 unsigned trigger=director_find("::startroom::rat_trigger"),lamp=director_find("::rat_room2::lamp");
 if(trigger>=director.count || lamp>=director.count)return false;
 Step lamp_shot={lamp,"do_bulletcollides"},trigger_shot={trigger,"do_bulletcollides"};
 operate(&lamp_shot);
 if(director.state[lamp].clip!=DIRECTOR_NONE || strcmp(director_text(director.state[lamp].state),"disabled"))return false;
 operate(&trigger_shot);
 if(first->aim!=DIRECTOR_NONE || director.state[trigger].dead)return false;
 operate(&trigger_shot);
 if(!director.state[trigger].dead || strcmp(director_text(director.state[lamp].state),"enabled"))return false;
 for(unsigned team=0;team<2;team++)for(unsigned member=0;member<3;member++)
  if(director.state[rats[team][member]].aim!=0)return false;
 operate(&lamp_shot);
 if(director.state[lamp].clip==DIRECTOR_NONE || first->aim!=0)return false;
 for(unsigned tick=0;tick<60;tick++)director_tick(1.f/30.f);
 director_player(&p,first->room,false);
 for(unsigned team=0;team<2;team++)for(unsigned member=0;member<3;member++){
  const EntityState *rat=director.state+rats[team][member];
  if(rat->aim!=rats[1-team][member] || !rat->activated || !rat->hostile ||
     !strcmp(director_text(rat->weapon),"empty"))return false;
 }
 return true;
}

static bool test_passive_rats(void){
 unsigned count=0;
 for(unsigned id=1;id<director.count;id++){
  if(strcmp(director_text(director.def[id].model),"rat"))continue;
  count++;
  director_activate_character(id);
  const EntityState *rat=director.state+id;
  const char *weapon=director_text(rat->weapon);
  if(rat->hostile || (*weapon && strcmp(weapon,"empty")))return false;
 }
 return count>0;
}

static bool test_scripted_combat(void){
 unsigned id=director_find("::wc::junkie"),opponent=director_find("::wc::e01");
 if(id>=director.count || opponent>=director.count)return false;
 const EntityState *junkie=director.state+id;
 director_activate_character(id);
 if(junkie->activated || junkie->hostile || strcmp(director_text(junkie->weapon),"empty"))return false;
 visit("::wc::t_wc","t_activate",1);
 director_activate_character(opponent);
 if(junkie->aim!=opponent)return false;
 director_activate_character(id);
 if(!junkie->activated || !junkie->hostile || strcmp(director_text(junkie->weapon),"beretta"))return false;
 director_hit(opponent,director.state[opponent].hp);
 return junkie->aim==0;
}

static bool test_cinematic_weapon(void){
 const char *name="::teleport::max";
 unsigned actor=director_find(name),camera=director_find("::helper::camera2");
 if(actor>=director.count || camera>=director.count)return false;
 director_event(camera,EV_ARRIVE,"1");
 EntityState *s=director.state+actor;
 if(s->idle!=2 || s->wounded || s->dead)return false;
 director_transfer_weapon(name,"beretta");
 unsigned light=s->custom_pose;
 if(strcmp(pose_bank_name(light),"idle_aim_beretta"))return false;
 director_transfer_weapon(name,"pumpshotgun");
 unsigned heavy=s->custom_pose;
 if(strcmp(pose_bank_name(heavy),"idle_aim_pumpshotgun") || s->pose_variant!=9)return false;
 director_tick(.1f);
 float time=s->pose_seconds;
 director_transfer_weapon(name,"pumpshotgun");
 if(time<=0 || s->pose_seconds!=time)return false;
 // A checkpoint from before the transfer fix could pair this gun with the old grip.
 s->custom_pose=light;s->pose_variant=1;
 director_restore_poses();
 return s->custom_pose==heavy && s->pose_variant==9 && s->pose_seconds==0 && !director_pose_started(actor);
}
static bool test_startroom_ambush(void){
 unsigned first=director_find("::startroom::j1_dummy::junkie");
 unsigned second=director_find("::startroom::j1_dummy2::junkie");
 unsigned trigger=director_find("::startroom::j1_dummy::alert_trigger_j5");
 if(first>=director.count || second>=director.count || trigger>=director.count)return false;
 // A denied wakeup must not consume this NPC's simulation step.
 if(director_activate_character(first) || director_activate_character(second))return false;
 if(director.state[first].activated || director.state[second].activated)return false;
 Point hit;director_pose(trigger,&hit,NULL,NULL);
 director_bullet(hit,hit,director.state[trigger].room,-1,10,0);
 director_activate_character(first);director_activate_character(second);
 return director.state[first].hostile && director.state[second].hostile;
}
// The host story harness does not link the renderer's portal traversal.
// T2's exit at z=-7.96875 maps to T1 at z=3.53125 in p2_l3-1.mpc.
static bool restaurant_door_frame(unsigned from,unsigned to,Point p,Point *mapped){
 const unsigned t1=director.state[director_find("::t1::t1")].room,t2=director.state[director_find("::t2::t3")].room;
 if(from==t1 && to==t2 && fabsf(p.z-3.53125f)<=.5f && p.x>=0 && p.x<=3){
  *mapped=(Point){p.x-7.5f,p.y,p.z-11.5f};
  return true;
 }
 if(from!=t2 || to!=t1 || fabsf(p.z+7.96875f)>.5f || p.x<-7.5f || p.x>-4.5f)return false;
 *mapped=(Point){p.x+7.5f,p.y,p.z+11.5f};
 return true;
}
static bool test_restaurant(void){
 unsigned kill=director_find("::t1::kill_trigger"),stop=director_find("::t2::stop_previous_lights_trigger");
 unsigned k2=director_find("::k2::fire_dummy1"),next=director_find("::t2::fire_dummy");
 unsigned rat=director_find("::t2::rat_controller1::r2");
 unsigned left=director_find("::t1::t1"),right=director_find("::t1::t2");
 if(kill>=director.count || stop>=director.count || k2>=director.count || next>=director.count ||
    rat>=director.count || left>=director.count || right>=director.count)return false;
 EntityState *s=director.state;
 // The stationary rat in the next room used to close T1 at level start.
 if(!s[rat].enabled || s[kill].enabled || !s[stop].enabled)return false;
 // Recreate the old checkpoint by running the actual premature event.
 director_event(stop,EV_ENTITY,"t_activate");
 if(!s[kill].enabled || s[stop].enabled || strcmp(director_text(s[k2].state),"secondary"))return false;
 director_repair_fire_checkpoint();
 if(s[kill].enabled || !s[stop].enabled || strcmp(director_text(s[k2].state),"initial"))return false;
 Player p={.position={1.28f,-2,.073f}};
 director_player(&p,s[kill].room,false);
 if(s[0].dead || s[0].hp<=0)return false;
 // Approach slightly off the seam. Both leaves must yield to the player.
 p.position=(Point){1.31f,-2,3.29f};
 room=s[kill].room;
 director_player(&p,room,false);
 if(s[left].enabled || s[right].enabled || s[0].dead)return false;

 // Wait at the open doors. Completion starts T2 and sends the rats running
 // even though Max is still in T1. Force a real crossing as well so the
 // check does not depend on which movement command the randomizer chooses.
 advance(30);
 if(strcmp(director_text(s[next].state),"started"))return false;
 s[rat].position=(Point){-6.67f,-2,4.23f};
 director_character_contacts();
 if(s[kill].enabled || !s[stop].enabled || s[0].dead)return false;
 advance(270);
 if(s[kill].enabled || !s[stop].enabled || s[0].dead || s[0].room!=room)return false;

 // Reproduce a checkpoint between the erroneous closure and the next
 // player contact. Repair the passage without rewinding T2's active fire.
 director_event(stop,EV_ENTITY,"t_activate");
 if(!s[kill].enabled || s[stop].enabled)return false;
 unsigned clip=s[next].clip;
 float time=s[next].time;
 director_repair_fire_checkpoint();
 if(s[kill].enabled || !s[stop].enabled || strcmp(director_text(s[next].state),"started") ||
    s[next].clip!=clip || s[next].time!=time)return false;

 // A save just over the seam already belongs to T2, but is still inside
 // the same T1 hazard. Repair before evaluating the first player contact.
 director_contact_frame(restaurant_door_frame);
 Point lip={-6,-2,-7.9f};
 s[0].room=s[stop].room;s[0].position=lip;
 director_event(stop,EV_ENTITY,"t_activate");
 if(!s[kill].enabled || s[stop].enabled)return false;
 director_repair_fire_checkpoint();
 if(s[kill].enabled || !s[stop].enabled)return false;
 p.position=lip;
 director_player(&p,s[stop].room,false);
 if(s[0].dead || s[0].hp<=0)return false;

 // Max crossing the sensor must still close the passage. Loading on the
 // far side must preserve that closure, including the original return hazard.
 p.position=s[stop].position;
 director_player(&p,s[stop].room,false);
 if(!s[kill].enabled || s[stop].enabled)return false;
 director_repair_fire_checkpoint();
 if(!s[kill].enabled || s[stop].enabled || s[0].dead)return false;
 p.position=lip;
 director_player(&p,s[stop].room,false);
 director_contact_frame(NULL);
 return s[0].hp<=0 || s[0].dead;
}
static bool contact_armed(unsigned id){
 unsigned prop=director.def[id].prop;
 return director.state[id].enabled && (prop>=CAMPAIGN_PROPS || campaign_props[prop].solid);
}
static unsigned touched_leaf=DIRECTOR_NONE;
static bool door_contact(unsigned prop){return prop==touched_leaf;}
static bool test_restaurant_doors(bool back_handle){
 unsigned left=director_find("::t2::door1"),right=director_find("::t2::door2");
 unsigned t1=director_find("::t1::t1"),t2=director_find("::t1::t2");
 unsigned t3=director_find("::t2::t3"),t4=director_find("::t2::t4");
 if(left>=director.count || right>=director.count || t1>=director.count || t2>=director.count ||
    t3>=director.count || t4>=director.count)return false;
 unsigned a=director.def[left].prop,b=director.def[right].prop;
 if(a>=CAMPAIGN_PROPS || b>=CAMPAIGN_PROPS)return false;
 EntityState *s=director.state;
 director_contact_frame(restaurant_door_frame);
 // Approach the left hinge outside the hand sensor. The recorded blocked
 // step must reach the actual leaf through the portal without a touch hint.
 Player p={.position={.512f,-2,3.05f}};
 director_player(&p,s[t1].room,false);
 if(!s[t1].enabled || !s[t2].enabled || !s[t3].enabled || !s[t4].enabled)return false;
 p.position.z=3.277f;
 director_player(&p,s[t1].room,false);
 director_tick(.1f);
 if(s[t1].enabled || s[t4].enabled || !s[t2].enabled || !s[t3].enabled ||
    campaign_props[a].matrix[2]<=0 || campaign_props[b].moved)return false;
 // Push the other leaf from T2. Test both a rejected long step near
 // its hinge and a handle position within reach of the opposite sensor.
 p.yaw=3.14159265f;
 if(back_handle)p.position=(Point){-5.6875f,-2,-7.69f};
 else{
  p.position=(Point){-5.012f,-2,-7.56f};
  director_mesh_contact(door_contact);
  touched_leaf=b;
 }
 director_player(&p,s[t3].room,false);
 director_tick(.1f);
 touched_leaf=DIRECTOR_NONE;
 director_mesh_contact(NULL);
 director_contact_frame(NULL);
 return !s[t2].enabled && !s[t3].enabled && campaign_props[b].matrix[2]>0;
}
static bool test_same_room_doors(float side){
 // The two mirrored doors in p1_l5-1 each have both sensors in one room.
 // Approach one at the handle (both sensors in reach), the other at its
 // hinge (only the physical leaf in reach). Each must swing away from Max.
 const char *names[]={"::startroom::door_dummy2::door","::startroom::door_dummy3::door"};
 const float x[]={8.8125f,-9.4f};
 for(unsigned i=0;i<2;i++){
  unsigned door=director_find(names[i]);
  if(door>=director.count || director.def[door].prop>=CAMPAIGN_PROPS)return false;
  CampaignProp *leaf=campaign_props+director.def[door].prop;
  Player p={.position={x[i],-3,1.5f+side*.28f},.yaw=side>0?3.14159265f:0};
  director_player(&p,director.state[door].room,false);
  director_tick(.1f);
  // The free end points along -X for the first door and +X for the second.
  if(!leaf->moved || leaf->matrix[2]*side*(i?-1:1)<=0)return false;
 }
 return true;
}
static bool test_fire_gate(const char *gate_name,const char *hazard_name,unsigned npc,Point feet){
 unsigned gate=director_find(gate_name),hazard=director_find(hazard_name);
 if(gate>=director.count || hazard>=director.count || npc>=director.count)return false;
 EntityState *s=director.state;
 if(!contact_armed(gate) || contact_armed(hazard) || !s[npc].enabled || s[npc].dead)return false;
 // The same physical crossing by an NPC must leave the path open for Max.
 s[npc].room=s[gate].room;s[npc].position=feet;
 director_character_contacts();
 if(!contact_armed(gate) || contact_armed(hazard))return false;
 Player p={.position=feet};
 director_player(&p,s[gate].room,false);
 return !contact_armed(gate) && contact_armed(hazard) && !s[0].dead;
}
static bool test_fire_meshes(const char *stage){
 if(!strcmp(stage,"p2_l3-2"))
  return test_fire_gate("::a1::kill_flames_trigger","::r1::kill_trigger",
                        director_find("::a1::e1"),(Point){-5,-2,.5f});
 unsigned rat=director_find("::t2::rat_controller1::r2");
 if(!test_fire_gate("::2::trigger_stairflames","::2::kill_trigger",rat,(Point){-5,-3.5f,2.5f}) ||
    !test_fire_gate("::2::room_end_trigger","::2::room_kill_trigger",rat,(Point){-4,-3.5f,8}))return false;
 // The actual hazard is still a normal contact and affects its activator.
 director.state[rat].position=(Point){-4,-3.5f,3};
 director_character_contacts();
 return director.state[rat].dead && !director.state[0].dead;
}
// The room in front of the manor door is called foyer in the Windows release.
static unsigned manor_find(const char *name){
 char full[64];snprintf(full,sizeof full,"::startroom::%s",name);
 unsigned id=director_find(full);
 if(id<director.count)return id;
 snprintf(full,sizeof full,"::foyer::%s",name);return director_find(full);
}
static bool test_manor_door(void){
 unsigned joe=manor_find("joe"),runner=director_find("::bedroom1::e1");
 unsigned guard=director_find("::bedroom2::e3"),mark=director_find("::teleport::invisible");
 unsigned approach=manor_find("door04::change_state_trigger");
 unsigned handle=manor_find("door04::t4"),door=manor_find("door04::door");
 unsigned sensor=director_find("::bedroom2::detect_m79"),detector=director_find("::bedroom1::explosion_detector");
 unsigned entry=manor_find("toggle3"),exit=director_find("::bedroom1::toggle3");
 if(joe>=director.count || runner>=director.count || guard>=director.count || mark>=director.count ||
    approach>=director.count || handle>=director.count || door>=director.count || sensor>=director.count ||
    detector>=director.count || entry>=director.count || exit>=director.count)return false;
 unsigned panel=director.def[door].prop,prop=director.def[detector].prop;
 unsigned a=director.def[entry].exit,b=director.def[exit].exit;
 if(panel>=CAMPAIGN_PROPS || prop>=CAMPAIGN_PROPS || a>=DIRECTOR_EXITS || b>=DIRECTOR_EXITS)return false;
 EntityState *s=director.state;
 unsigned offstage=s[mark].room;
 if(!s[joe].invulnerable || !s[runner].invulnerable || s[approach].enabled ||
    !campaign_props[prop].hidden || director.exits[a] || director.exits[b])return false;
 // Resolve the two encounters through their authored death events.
 visit("::gunroom::disable_invulnerability","t_activate",0);
 director_hit(joe,s[joe].hp);
 if(!s[joe].dead || s[runner].invulnerable || strcmp(director_text(s[handle].state),"open"))return false;
 advance(30);
 if(s[runner].room!=s[door].room || !director.exits[a] || !director.exits[b])return false;
 advance(90);
 if(director.exits[a] || director.exits[b])return false;
 director_hit(runner,s[runner].hp);
 advance(6);
 if(!s[runner].dead || !s[approach].enabled || s[mark].room!=s[detector].room)return false;
 room=s[handle].room;
 Player p={.position={-8.8f,1.125f,.875f}};
 director_player(&p,room,false);
 if(strcmp(director_text(s[handle].state),"gonna_blow") || !s[sensor].enabled)return false;
 p.position.x=-9.72f;
 director_player(&p,room,false);
 if(strcmp(director_text(s[handle].state),"locked"))return false;
 advance(180);
 if(!s[guard].hostile || s[guard].aim!=mark || s[guard].active_seconds<=0 ||
    s[guard].room==room || s[mark].room==room || s[guard].room==s[mark].room)return false;
 // Reproduce the state of an old save left waiting past ForceUpdate.
 // The order and its target must still be usable without replaying dialogue.
 advance(630);
 director_restore_poses();
 if(s[guard].active_seconds>0 || !s[guard].hostile || s[guard].aim!=mark ||
    !s[sensor].enabled || !campaign_props[prop].hidden || director.exits[a] || director.exits[b])return false;
 // This director harness has no combat simulation. Supply its two contacts
 // in room-local coordinates and let the original scripts perform the breach.
 Point from={-2,-1.4f,5},to={-1.6f,-1.4f,5};
 // A continuing segment already inside the sensor must not fire it again.
 // A new projectile born there must fire it, even before any impact.
 director_trajectory(from,to,s[guard].room,guard,true);
 if(!s[sensor].enabled || !campaign_props[prop].hidden)return false;
 director_trajectory(from,to,s[guard].room,guard,false);
 if(s[sensor].enabled || campaign_props[prop].hidden || s[detector].dead ||
    director.exits[a] || director.exits[b])return false;
 Point hit=s[detector].position,start=hit;start.x-=.4f;
 director_bullet(start,hit,s[detector].room,prop,10,guard);
 return s[detector].dead && campaign_props[prop].hidden && campaign_props[panel].hidden &&
        director.exits[a] && director.exits[b] && s[guard].aim==0 && s[mark].room==offstage;
}
static bool test_service_shaft(void){
 unsigned sensor=director_find("::shaft::grenade_detect1"),detector=director_find("::shaft::grenade_detect2");
 unsigned door=director_find("::storage::service_shaft_door"),broken=director_find("::storage::service_shaft_door2");
 if(sensor>=director.count || detector>=director.count || door>=director.count || broken>=director.count)return false;
 unsigned prop=director.def[detector].prop,a=director.def[door].prop,b=director.def[broken].prop;
 if(prop>=CAMPAIGN_PROPS || a>=CAMPAIGN_PROPS || b>=CAMPAIGN_PROPS)return false;
 if(!campaign_props[prop].hidden || campaign_props[a].hidden || !campaign_props[b].hidden)return false;
 // This time the projectile starts outside. Crossing the volume in flight
 // reveals the detector. Only its subsequent destruction swaps the door.
 Point end=director.state[sensor].position,start=end;start.y+=2;
 director_trajectory(start,end,director.state[sensor].room,0,true);
 if(campaign_props[prop].hidden || campaign_props[a].hidden || !campaign_props[b].hidden)return false;
 director_hit(detector,director.state[detector].hp);
 return campaign_props[a].hidden && !campaign_props[b].hidden;
}
static bool test_crane_awareness(void){
 unsigned snipers[4];
 for(unsigned i=0;i<4;i++){
  char name[32];snprintf(name,sizeof name,"::cr::sniper%02u",i+1);
  snipers[i]=director_find(name);
  if(snipers[i]>=director.count || director.state[snipers[i]].activated ||
     strcmp(director_text(director.state[snipers[i]].ai),"idle"))return false;
 }
 room=director.state[snipers[0]].room;
 Player p={.position={29,.5f,-40}};
 director_player(&p,room,false);
 for(unsigned i=0;i<4;i++)if(director.state[snipers[i]].activated)return false;
 // The perception path can still dispatch the real OnActivate messages.
 director_activate_character(snipers[1]);
 const EntityState *s=director.state+snipers[1];
 return s->activated && s->hostile && s->target==director_find("::cr::snipe02") &&
     !strcmp(director_text(s->ai),"standandshootstatic");
}

int main(int argc,char **argv){
 if(argc!=4 && !(argc==5 && (!strcmp(argv[4],"--lose-escort") || !strcmp(argv[4],"--lockers") ||
                             !strcmp(argv[4],"--wounds") || !strcmp(argv[4],"--rats") ||
                             !strcmp(argv[4],"--passive-rats") || !strcmp(argv[4],"--scripted-combat") ||
                             !strcmp(argv[4],"--cinematic-weapon") || !strcmp(argv[4],"--ambush") ||
                             !strcmp(argv[4],"--restaurant") || !strcmp(argv[4],"--fire-meshes") ||
                             !strcmp(argv[4],"--door-edges") || !strcmp(argv[4],"--door-front") ||
                             !strcmp(argv[4],"--door-back") || !strcmp(argv[4],"--manor-door") ||
                             !strcmp(argv[4],"--service-shaft") ||
                             !strcmp(argv[4],"--crane-awareness"))))return 2;
 root=argv[1];FILE *input=fopen(argv[3],"r");if(!input)return 3;
 if(argc==4){
  if(!strcmp(argv[2],"p1_l3b-4"))expected_shots=train_shots;
  if(!strcmp(argv[2],"p2_l4-3"))expected_shots=manor_shots;
  if(!strcmp(argv[2],"p3_l7-3"))expected_shots=roof_shots;
 }
 if(!director_open(argv[2],expected_shots?record_route_camera:record_tip,stderr))return 4;
 // Sorting old saves by version relies on this without opening the stage.
 if(!director_stage_matches(argv[2],director_signature()) || director_stage_matches(argv[2],director_signature()+1))return 5;
 if(argc==5 && !strcmp(argv[4],"--wounds")){
  bool ok=test_wounds();fclose(input);director_close();return ok?0:9;
 }
 char map[96];snprintf(map,sizeof map,"%s.mpc",argv[2]);FILE *f=campaign_file(map);
 if(!f || fseek(f,12,SEEK_SET) || fread(&room,4,1,f)!=1)return 5;
 fseek(f,4,SEEK_CUR);fread(&director.state[0].position,sizeof(Point),1,f);fclose(f);director.state[0].room=room;
 Step steps[512];unsigned count=0;char name[512],action[32];
 while(fscanf(input,"%511s %31s",name,action)==2){
  for(char *p=name;*p;p++)if(*p=='|')*p=' ';
  unsigned i=0;while(i<director.count && strcmp(name,director_text(director.def[i].name)))i++;
  if(i==director.count || count==512)return 6;
  steps[count]=(Step){.id=i};strcpy(steps[count++].action,action);
 }
 fclose(input);support=calloc(director.count,sizeof(*support));if(!campaign_bounds_open(argv[2]))return 8;agents=calloc(director.count,sizeof(*agents));if(!campaign_nav_open(argv[2]))return 7;director_start();advance(600);
 if(!strcmp(argv[2],"part0_level1")){
  unsigned id=director_find("::teleport::michelle");
  if(id>=director.count || !director.state[id].dead)return 10;
  EntityState *s=director.state+id;
  if(strcmp(pose_bank_name(s->custom_pose),"michelle_dead") || s->pose_seconds!=pose_bank_duration(s->custom_pose))return 11;
  s->custom_pose=0;director_restore_poses();
  if(strcmp(pose_bank_name(s->custom_pose),"michelle_dead") || s->pose_seconds!=pose_bank_duration(s->custom_pose))return 12;
 }
 if(argc==5){
  bool passed;
  if(!strcmp(argv[4],"--lockers"))passed=test_lockers();
  else if(!strcmp(argv[4],"--rats"))passed=test_rats();
  else if(!strcmp(argv[4],"--passive-rats"))passed=test_passive_rats();
  else if(!strcmp(argv[4],"--scripted-combat"))passed=test_scripted_combat();
  else if(!strcmp(argv[4],"--cinematic-weapon"))passed=test_cinematic_weapon();
  else if(!strcmp(argv[4],"--ambush"))passed=test_startroom_ambush();
  else if(!strcmp(argv[4],"--restaurant"))passed=test_restaurant();
  else if(!strcmp(argv[4],"--fire-meshes"))passed=test_fire_meshes(argv[2]);
  else if(!strcmp(argv[4],"--door-edges"))passed=test_restaurant_doors(false);
  else if(!strcmp(argv[4],"--door-front"))passed=test_same_room_doors(1);
  else if(!strcmp(argv[4],"--door-back"))passed=!strcmp(argv[2],"p2_l3-1") || !strcmp(argv[2],"part2_level3")?
      test_restaurant_doors(true):test_same_room_doors(-1);
  else if(!strcmp(argv[4],"--manor-door"))passed=test_manor_door();
  else if(!strcmp(argv[4],"--service-shaft"))passed=test_service_shaft();
  else if(!strcmp(argv[4],"--crane-awareness"))passed=test_crane_awareness();
  else {
   // The Windows map opens with the scene of the previous Xbox map.
   for(unsigned i=0;i<60 && !director.controls;i++)advance(60);
   visit("::b::helper","death",1800);passed=director.reload;
  }
  campaign_nav_close();campaign_bounds_close();free(agents);free(support);director_close();
  return passed?0:9;
 }
 if(!strcmp(argv[2],"tutorial")){
  visit("::startroom::use_01","t_activate",300);
  visit("::startroom::t_van","t_activate",600);
  visit("::alley2::use_03","t_activate",300);
  visit("::alley2::use_04","t_activate",300);
  visit("::street::use_04","t_activate",450);
  visit("::street::t_dispenser","t_activate",180);
  bool waves=training_wave(1,3);
  for(unsigned i=1;i<=3;i++){
   char name[48];snprintf(name,sizeof name,"::teleport::e%02u",i);visit(name,"death",200);
  }
  visit("::subway::t_medikit","t_activate",260);
  visit("::subway::t_health","t_activate",480);
  visit("::street::t_01","t_activate",480);
  waves=waves && training_wave(4,6);
  for(unsigned i=4;i<=6;i++){
   char name[48];snprintf(name,sizeof name,"::teleport::e%02u",i);visit(name,"death",200);
  }
  advance(900);visit("::secret::player collide trigger 00","t_activate",90);
  visit("::street::t_dispenser","t_activate",150);
  unsigned button=director_find("::street::t_dispenser");
  for(unsigned round=0;round<2;round++){
   waves=waves && training_wave(1,6) && button<director.count && !director.state[button].enabled;
   for(unsigned i=1;i<=6;i++){
    char name[48];snprintf(name,sizeof name,"::teleport::e%02u",i);visit(name,"death",60);
    waves=waves && button<director.count && director.state[button].enabled==(i==6);
   }
   if(!round)visit("::street::t_dispenser","t_activate",150);
  }
  bool passed=training_tips==255 && waves;
  printf("tutorial\t%s\n",passed?"TRAINING COMPLETE":"PENDING");
  if(!passed)fprintf(stderr,"Tutorial tips %x, encounter sequence %d\n",training_tips,waves);
  campaign_nav_close();campaign_bounds_close();free(agents);free(support);director_close();return passed?0:9;
 }
 if(!strcmp(argv[2],"p1_l3b-4")){
  visit("::startroom::door_trigger","t_activate",2000);
  visit("::blood02::pt1","t_activate",2400);
  visit("::debrisroom::door_dummy1::door::t2","t_activate",1800);
  visit("::dirtyroom::gognitti_t1","t_activate",1900);
  visit("::hallway::door_dummy1::door::t2","t_activate",2100);
 }
 if(!strcmp(argv[2],"part1_level4"))visit("::basketballcourt03::gognitti_activate_trigger","t_activate",4800);
 if(!strcmp(argv[2],"p1_l4-3"))visit("::startroom::gognitti_activate_trigger","t_activate",4800);
 if(!strcmp(argv[2],"p3_l3-2")){
  visit("::b::door_dummy10::trigger","t_activate",2100);
  visit("::b::trigger_scientist_to_move","t_activate",1800);
  visit("::shaft2::elevator::detect_player_trigger","t_activate",1800);
  visit("::upper::pt1","t_activate",1500);
  visit("::a::block_a_pt1","t_activate",1400);
  visit("::startroom::teleport::mercenary1","death",200);
  visit("::startroom::teleport::mercenary2","death",2100);
  visit("::airlock::player_entered","t_activate",900);
  visit("::airlock::code_trigger","t_activate",900);
  visit("::airlock::detect_player2","t_activate",900);
 }
 if(!strcmp(argv[2],"p3_l7-3") || !strcmp(argv[2],"part3_level7")){
  // The room behind the first door is called ramp in the Windows release.
  const bool windows=argv[2][1]=='a';
  const char *entrance[]={windows?"::ramp::close_door_trigger":"::startroom::close_door_trigger",windows?"::ramp::ct1":"::startroom::ct1",
   windows?"::ramp::horne_shooting_trigger":"::startroom::horne_shooting_trigger","::outside::kattosys::open_door_trigger"};
  for(unsigned j=0;j<4;j++)for(unsigned i=0;i<director.count;i++)if(!strcmp(director_text(director.def[i].name),entrance[j])){
   Step entry={.id=i};strcpy(entry.action,"t_activate");operate(&entry);advance(j==3?3600:120);
  }
 }
 for(unsigned pass=0;pass<32 && !director.next_level && !director.finished && !director.failed;pass++){
  for(unsigned j=0;j<count && !director.next_level && !director.finished;j++){
   operate(steps+j);advance(5);
  }
  if(pass>=4 && director.controls && !director.next_level && !director.finished) {
   for(unsigned i=1;i<director.count && director.controls && !director.next_level && !director.finished;i++) {
    const EntityDef *d=director.def+i;
    if(d->trigger==DIRECTOR_NONE || !director.state[i].enabled)continue;
    Step visit={.id=i};strcpy(visit.action,"t_activate");operate(&visit);advance(12);
   }
  }
  advance(pass%4==3?900:10);
 }
 printf("%s\t%s\n",argv[2],director.finished?"CREDITS":director.next_level?director_text(director.next_level):director.failed?"SCRIPT ERROR":"PENDING");
 campaign_nav_close();campaign_bounds_close();free(agents);free(support);
 director_close();
 if(expected_shots && (shot_mismatch || expected_shots[shot_index])){
  fprintf(stderr,"%s stopped matching after %u camera events\n",argv[2],shot_index);
  return 9;
 }
 return 0;
}
