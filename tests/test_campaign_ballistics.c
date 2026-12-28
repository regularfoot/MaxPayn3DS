/* Two rooms joined by a quarter-turn. A wall and an actor can each stop a
   shot on the far side. Exercise the combat path used by the ARM game loop. */
#include "../source/native/campaign_combat.h"
#include "../source/native/campaign_world.h"
#include "../source/native/director.h"
#include "../source/native/death_motion.h"
#include "../source/native/particle_layer.h"
#include "../source/native/depth_bias.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

Director director;
CampaignProp campaign_props[CAMPAIGN_PROPS];
static bool supported;
static Point platform_shift;
PlatformContact campaign_actor_support(unsigned room,Point feet){
    (void)room;
    return (PlatformContact){.prop=supported?7:-1,.previous=feet,
        .local={feet.x-platform_shift.x,feet.y-platform_shift.y,feet.z-platform_shift.z}};
}
void campaign_ride(PlatformContact c,Point *feet){
    assert(c.prop==7);
    *feet=(Point){c.local.x+platform_shift.x,c.local.y+platform_shift.y,c.local.z+platform_shift.z};
}
bool campaign_actor_exit(unsigned room,Point from,Point to,CampaignExit *out){
    (void)room;(void)from;(void)to;(void)out;return false;
}
static EntityDef defs[3];
static EntityState states[3];
static bool crouched[3];
bool campaign_actor_crouched(unsigned id){assert(id<director.count);return crouched[id];}
static const CampaignExit door={.id=0,.room=1,.normal={0,0,-1}};
static float wall_x;
static int wall_prop=17;
static bool ground;
static unsigned clip_bounces,clip_stops;
static unsigned shell_bounces,shell_stops;
static Point surface_at,surface_normal;
static unsigned bullet_room,blood_hits,explosions,impact_audio,impact_sparks;
static const char *retail_bank;
static float level_gravity=20;
float game_gravity(void){return level_gravity;}
void particles_burst(unsigned owner,unsigned room,Point at,const char *name){(void)owner;(void)room;(void)at;if(!strcmp(name,"explosion_grenade"))explosions++;
    if(room==1 && !strcmp(name,"bullethit_generic"))impact_sparks++;}
const char *campaign_room_surface(unsigned room,unsigned face){(void)face;return room==1?"metal":"default";}
void bank_impact_sound(unsigned owner,unsigned room,Point point,const char *key,const char *material){
    (void)owner;(void)point;
    if(room==1 && !strcmp(key,"projectiles/bullethit_generic") && !strcmp(material,"metal"))impact_audio++;
    if(!strcmp(key,"projectiles/clip_ricochet"))clip_bounces++;
    if(!strcmp(key,"projectiles/clip_freeze"))clip_stops++;
    if(!strcmp(key,"projectiles/case_12ga_ricochet"))shell_bounces++;
    if(!strcmp(key,"projectiles/case_12ga_freeze"))shell_stops++;
}
const char *director_text(unsigned key){
    static const char *const skins[]={"","rat","scientist","young_max_payne","empty","nonreactive","idle","beretta","merccombat","crouch"};
    return key<sizeof skins/sizeof *skins?skins[key]:"";
}
void bank_scene_sound(unsigned owner,const char *group,const char *name,Point at,bool follow,bool spatial){
    (void)owner;(void)group;(void)name;(void)at;(void)follow;(void)spatial;
}
bool campaign_anchor_mark(Impact *mark,unsigned face){(void)mark;return face!=UINT32_MAX;}
void particles_surface_burst(unsigned owner,unsigned room,Point at,Point normal,const char *name){
    assert(fabsf(normal.x)+fabsf(normal.y)+fabsf(normal.z)>.9f);
    if(!strcmp(name,"bullethit_generic")){surface_at=at;surface_normal=normal;}
    particles_burst(owner,room,at,name);
}
void particles_blood(unsigned actor,unsigned room,Point impact,Point direction){
    assert(actor && actor<director.count && room==states[actor].room && isfinite(impact.x) && isfinite(direction.z));
    blood_hits++;
}
static int bullet_prop;
static bool drop_table,burst_only;
static unsigned camera_room;
unsigned campaign_room_id(void){return camera_room;}
unsigned campaign_exit_count(void){return 1;}
const CampaignExit *campaign_exit(unsigned id){return id?NULL:&door;}
Point campaign_transform(const CampaignExit *e,Point p,bool dir){
    (void)e;return (Point){p.z-(dir?0:1),p.y,-p.x};
}
Point campaign_from_neighbour(unsigned slot,Point p){
    assert(slot==0);return (Point){-p.z,p.y,p.x+1};
}
const CampaignExit *campaign_room_exit(unsigned room,unsigned slot){
    return room==0?campaign_exit(slot):NULL;
}
Point campaign_from_room_neighbour(unsigned room,unsigned slot,Point p){
    assert(room==0);
    return campaign_from_neighbour(slot,p);
}
bool campaign_sound_path(unsigned room,Point listener,unsigned source,Point at,const bool *enabled,Point *apparent,float *distance){
    if(room!=source){
        if(!enabled[door.id])return false;
        at=room==0?campaign_from_neighbour(0,at):campaign_transform(&door,at,false);
    }
    *apparent=at;
    *distance=hypotf(at.y-listener.y,hypotf(at.x-listener.x,at.z-listener.z));
    return true;
}
bool campaign_ray_exit(unsigned room,Point from,Point direction,float *limit,const bool *enabled,CampaignExit *out){
    if(room || (enabled && !enabled[0]) || direction.z<=0)return false;
    float distance=(1-from.z)/direction.z;
    if(distance<0 || distance>=*limit || fabsf(from.x+direction.x*distance)>1)return false;
    *limit=distance;*out=door;return true;
}
bool campaign_ray_wall(unsigned room,Point from,Point direction,float limit,Hit *hit,int *prop){
    *prop=-1;
    bool floor=false;
    if(ground && direction.y<0){
        float d=-from.y/direction.y;
        if(d>=0 && d<=limit){
            *hit=(Hit){{from.x+direction.x*d,0,from.z+direction.z*d},{0,1,0},d,0};
            limit=d;floor=true;
        }
    }
    if(room!=1 || !wall_x || direction.x<=0)return floor;
    float d=(wall_x-from.x)/direction.x;
    if(d<0 || d>limit)return floor;
    *hit=(Hit){{wall_x,from.y+d*direction.y,from.z+d*direction.z},{-1,0,0},d,0};
    *prop=wall_prop;return true;
}
static bool projectile_shelf;
bool campaign_support_trace(unsigned room,Point from,float length,Hit *hit,int *prop){
    return !projectile_shelf && campaign_ray_wall(room,from,(Point){0,-1,0},length,hit,prop);
}
FILE *campaign_file(const char *name){
    if(!strcmp(name,"combatants.bin")){
        if(!retail_bank)return NULL;
        char path[1024];const char *last=strrchr(retail_bank,'/');
        if(!last)return fopen(name,"rb");
        if(snprintf(path,sizeof path,"%.*s/%s",(int)(last-retail_bank),retail_bank,name)>=(int)sizeof path)return NULL;
        return fopen(path,"rb");
    }
    assert(!strcmp(name,"projectiles.bin"));
    if(retail_bank)return fopen(retail_bank,"rb");
    FILE *f=tmpfile();assert(f);
    uint32_t header[2]={1,burst_only};fwrite("MPB1",4,1,f);fwrite(header,sizeof header,1,f);
    char id[48]="test",drop[32]={0};float values[]={15,0,0,20};uint16_t flags[4]={0};
    if(drop_table){strcpy(drop,"ingram");values[1]=1;values[3]=0;}
    if(burst_only){values[3]=0;flags[1]=flags[2]=1;}
    fwrite(id,sizeof id,1,f);fwrite(drop,sizeof drop,1,f);fwrite(values,sizeof values,1,f);fwrite(flags,sizeof flags,1,f);
    if(burst_only){float burst[]={0,.05f,.1f,5,0};fwrite(burst,sizeof burst,1,f);}
    if(drop_table){
        uint32_t count=1,type=0;
        DropGrant grants[2]={{.weapons={"ingram"},.ammo="ingram",.amount=10},
                             {.weapons={"ingramdual"},.ammo="ingram",.amount=20}};
        fwrite("DRO1",4,1,f);fwrite(&count,sizeof count,1,f);fwrite(&type,sizeof type,1,f);
        fwrite(grants,sizeof grants,1,f);
    }
    rewind(f);return f;
}
void director_pose(unsigned id,Point *p,Point *forward,Point *up){
    (void)forward;(void)up;*p=states[id].position;
}
void director_hit(unsigned id,float damage){states[id].hp-=damage;states[id].dead=states[id].hp<=0;}
void director_log_player_death(unsigned owner,const char *cause){(void)owner;(void)cause;}
static bool glass_wall;
static unsigned glass_hits;
bool campaign_ray_projectile(unsigned room,Point start,Point dir,float limit,bool large,Hit *hit,int *prop){
    if(room==1 && glass_wall && !large){*prop=-1;return false;}
    return campaign_ray_wall(room,start,dir,limit,hit,prop);
}
bool campaign_sight_blocked(unsigned room,Point start,Point dir,float limit){
    Hit hit;int prop;
    return campaign_ray_projectile(room,start,dir,limit,false,&hit,&prop);
}
static bool blast_passable;
bool campaign_ray_blast(unsigned room,Point start,Point dir,float limit,Hit *hit,int *prop){
    return !blast_passable && campaign_ray_projectile(room,start,dir,limit,false,hit,prop);
}
bool campaign_ray_emitted(unsigned emitter,unsigned room,Point start,Point dir,float limit,bool large,Hit *hit,int *prop){
    assert(emitter && emitter<director.count && !(defs[emitter].flags&4));
    return campaign_ray_projectile(room,start,dir,limit,large,hit,prop);
}
void campaign_pierced_props(unsigned room,Point start,Point dir,float limit,uint32_t *seen,unsigned owner,float damage){
    (void)owner;(void)damage;
    if(room==1 && glass_wall && dir.x>0 && wall_x>=start.x && wall_x<=start.x+limit*dir.x && !(seen[0]&1)){
        seen[0]|=1;glass_hits++;
    }
}
void director_bullet(Point start,Point end,unsigned room,int prop,float damage,unsigned owner){
    (void)start;(void)end;(void)damage;(void)owner;bullet_room=room;bullet_prop=prop;
}
static unsigned segments,last_owner,last_room;
static Point segment_start,segment_end;
static bool continued;
void director_trajectory(Point start,Point end,unsigned room,unsigned owner,bool continuing){
    segments++;last_owner=owner;last_room=room;
    segment_start=start;segment_end=end;continued=continuing;
}
void director_pierce_prop(unsigned prop,unsigned owner,float damage){
    (void)owner;(void)damage;bullet_prop=(int)prop;
}
// This isolated harness replaces the director and changes actor models between runs.
#include "../source/native/combatants.h"
static bool open_fixture(void){
    free_combatants();
    return read_combatants() && combat_open();
}
static void retail_casings(void){
    const struct {const char *name;float speed,scatter,gravity;} cases[]={
        {"case_9mm",1.5f,.08f,.8f},{"case_50cal",2,.2f,1},{"case_300cal",3,.1f,1},
        {"case_12ga",2.1f,.30f,1},{"case_12ga_sawed",6,.01f,1},{"case_40mm",2,0,1}
    };
    unsigned before=segments;
    bool was_open=director.exits[0],was_ground=ground;
    float was_wall=wall_x;
    ground=true;wall_x=0;director.exits[0]=false;
    for(unsigned i=0;i<sizeof cases/sizeof *cases;i++){
        for(unsigned j=0;j<3;j++)for(int side=-1;side<=1;side+=2){
            float dt=1.f/(float[]){20,30,60}[j];
            level_gravity=side>0?20:10;
            Projectile p={.position={0,1.35f,0}};
            assert(combat_eject_case(&p,cases[i].name,side,0));
            Point v=p.velocity;
            float speed=hypotf(v.x,hypotf(v.y,v.z));
            assert(fabsf(speed/cases[i].speed-1)<=cases[i].scatter+.0001f);
            if(i<4)assert(v.x*side>0 && v.y>0);
            else assert(v.z<0);
            combat_tick_case(&p,dt,true);
            assert(fabsf(p.velocity.y-(v.y-level_gravity*cases[i].gravity*dt))<.0001f);
            for(unsigned k=1;k*dt<3.99f && !p.resting;k++)combat_tick_case(&p,dt,true);
            assert(p.resting && p.active && p.position.y>0 && p.position.y<.03f);
        }
    }
    // A shell crossing a rotated exit should bounce off the far wall, even
    // if it is too slow for another bounce by the time it reaches the floor.
    director.exits[0]=true;wall_x=.13f;level_gravity=20;
    assert(!shell_bounces && !shell_stops);
    Projectile p={.position={0,1.35f,.95f}};
    assert(!combat_eject_case(&p,"grenade",1,0));
    assert(combat_eject_case(&p,"case_12ga",1,0));
    p.velocity=(Point){0,0,8};
    combat_tick_case(&p,.05f,false);
    assert(p.room==1 && !p.resting && p.position.x>.10f && p.position.x<wall_x);
    assert(fabsf(p.velocity.x+3.6f)<.001f && shell_bounces==1 && !shell_stops);
    for(unsigned i=0;i<90 && !p.resting;i++)combat_tick_case(&p,1.f/30,false);
    assert(p.resting && p.position.y<.03f && shell_stops==1);
    assert(segments==before);
    for(unsigned i=0;i<PROJECTILE_LIMIT;i++)assert(!campaign_projectiles[i].active);
    director.exits[0]=was_open;ground=was_ground;wall_x=was_wall;
}
static void retail_pickup(const char *type,const char *air_mesh,const char *item,Effects *fx){
    assert(open_fixture());ground=true;wall_x=.65f;director.exits[0]=true;
    states[1]=(EntityState){.enabled=true,.room=1,.hp=100,.position={.40f,0,0}};
    combat_launch(type,0,0,(Point){0,1.3f,.98f},(Point){0,0,1});
    Projectile *p=campaign_projectiles;bool pickup=false;
    assert(p->active && !strcmp(combat_mesh(p,&pickup),air_mesh) && !pickup && p->velocity.y>0);
    // Give every item the same path through an occupied doorway into a wall.
    p->velocity=(Point){0,0,5};
    for(unsigned i=0;i<15 && p->velocity.x>=0;i++){
        combat_tick(1.f/60,fx);
        if(p->room==1 && p->position.x>.60f && p->velocity.x<=0)break;
    }
    assert(p->room==1 && p->position.x>.60f && p->position.y>1 && p->velocity.x<=0 && !p->dropped);
    for(unsigned i=0;i<180 && !p->dropped;i++)combat_tick(1.f/60,fx);
    assert(p->active && p->dropped && p->resting && p->position.y<.04f && states[1].hp==100);
    assert(!strcmp(combat_mesh(p,&pickup),item) && pickup && combat_drop_grant(p,true));
    wall_x=0;ground=false;
}
static Point laid(const CorpseTilt *t,Point p){
    float m[3][4];corpse_tilt_rows(t,m);
    return (Point){m[0][0]*p.x+m[0][1]*p.y+m[0][2]*p.z+m[0][3],m[1][0]*p.x+m[1][1]*p.y+m[1][2]*p.z+m[1][3],
                   m[2][0]*p.x+m[2][1]*p.y+m[2][2]*p.z+m[2][3]};
}
static void bodies_on_stairs(void){
    for(unsigned turn=0;turn<16;turn++)for(unsigned way=0;way<4;way++){
        // A body in any direction on real steps: 20 cm high, 30 cm deep.
        float x=sinf(turn*.392699f),z=cosf(turn*.392699f),sx=way*.4f;
        Point ground[18],flat[18];unsigned n=0;
        for(unsigned i=0;i<6;i++)for(unsigned k=0;k<3;k++){
            float along=-.4f+i*.32f,side=(k-1.f)*.22f;
            Point p={x*along+z*side,0,z*along-x*side};flat[n]=p;
            p.y=.2f*floorf((p.x+sx)/.3f);ground[n++]=p;
        }
        Point neck={x*.9f,.12f,z*.9f};
        CorpseTilt t=corpse_tilt(neck,ground,n);assert(t.on);
        float deepest=0,gap=1;
        for(unsigned i=0;i<n;i++){
            float across=(ground[i].x-t.x)*t.way_x+(ground[i].z-t.z)*t.way_z,floor=t.lift+across*tanf(t.angle);
            deepest=fmaxf(deepest,ground[i].y-floor);gap=fminf(gap,floor-ground[i].y);
        }
        assert(deepest<.01f && gap<.01f && t.angle>.3f && t.angle<.75f); // rests on an edge, follows the 34 degrees
        Point a=laid(&t,flat[0]),b=laid(&t,flat[17]);
        assert(fabsf(hypotf(hypotf(a.x-b.x,a.z-b.z),a.y-b.y)-hypotf(flat[0].x-flat[17].x,flat[0].z-flat[17].z))<.001f); // turned, not stretched
        assert(!corpse_tilt(neck,flat,n).on && !corpse_tilt((Point){0,1.45f,.05f},ground,n).on && !corpse_tilt(neck,ground,3).on);
    }
}
static void death_curves(void){
    // Any frame rate adds up to the same distance, away from the way the body faces.
    for(unsigned hz=20;hz<=60;hz+=20){
        Point at={0};float thrown=0;
        for(unsigned i=0;i<hz*3;i++){
            Point s=death_travel("death_shotgun_a",2.54f,3.64f,1.5707963f,(float)i/hz,(float)(i+1)/hz);
            at.x+=s.x;at.z+=s.z;
            if(i<hz)thrown=at.x;
        }
        assert(fabsf(at.x+3.64f)<.001f && fabsf(at.z)<.001f && thrown<-2.5f);
    }
    // A sideways fall goes to the body's own left; a quarter turn makes that forwards.
    Point left=death_travel("death_headshot",2,1.43f,0,0,2);
    assert(fabsf(left.x+1.43f)<.001f && fabsf(left.z)<.001f);
    left=death_travel("death_headshot",2,1.43f,1.5707963f,0,2);
    assert(fabsf(left.x)<.001f && fabsf(left.z-1.43f)<.001f);
    Point still=death_travel("death_minimum",2,0,0,0,1);
    assert(!still.x && !still.z);
    still=death_travel("death_shotgun_a",2.54f,3.64f,0,2.54f,3);
    assert(!still.x && !still.z);
}
// Needs the projectile names of the game itself.
static void death_causes(void){
    const struct {const char *round;unsigned first,count;bool turns;} shot[]={
        {"bullet_beretta",DEATH_RANDOM,4,false},{"bullet_pumpshotgun",DEATH_SHOTGUN,2,true},
        {"bullet_deserteagle",DEATH_SHOTGUN,2,true},{"bullet_mp5",DEATH_RANDOM,4,false}};
    Camera camera={.eye={0,1.3f,0},.forward={0,0,1},.right={1,0,0},.up={0,1,0}};
    Point muzzle={0,1.3f,.3f};Effects fx={0};
    wall_x=0;director.exits[0]=director.ai_exits[0]=true;
    for(unsigned i=0;i<sizeof shot/sizeof *shot;i++)for(unsigned n=0;n<8;n++){
        states[1]=(EntityState){.enabled=true,.room=1,.hp=1,.position={3,0,0},.yaw=9};
        // Weapons spread, so single rounds may miss.
        for(unsigned tries=0;tries<200 && !states[1].dead;tries++)
            combat_hitscan(0,0,&camera,camera.eye,muzzle,1,50,100,shot[i].round,&fx);
        unsigned kind=director_death(states+1);
        assert(states[1].dead && kind>=shot[i].first && kind<shot[i].first+shot[i].count);
        // The shot enters the turned room along +x, so the body faces -x.
        assert(shot[i].turns?fabsf(sinf(states[1].yaw)+1)<.01f:states[1].yaw==9);
    }
    // A grenade on the right-hand side: the body turns to it before flying off.
    states[1]=(EntityState){.enabled=true,.hp=1,.position={0,0,3},.yaw=9};
    assert(open_fixture());ground=blast_passable=true;
    assert(combat_launch("grenade",0,0,(Point){1.5f,1,3},(Point){0,0,1}));
    campaign_projectiles[0].velocity=(Point){0};
    for(unsigned i=0;i<300 && !states[1].dead;i++)combat_tick(1.f/60,&fx);
    assert(director_death(states+1)==DEATH_EXPLOSION && sinf(states[1].yaw)>.5f);
    ground=blast_passable=false;
}
int main(int argc,char **argv){
    death_curves();bodies_on_stairs();
    // Retail heavy impact fragments use gravity 2 and an initial upward drift
    // of 3.5. They must turn downward within their visible lifetime; smoke's
    // negative gravity remains buoyant. Previously gravity was 9.81x too weak.
    float fragment=3.5f;
    for(unsigned i=0;i<20;i++)fragment=particle_vertical_step(fragment,2,1.f/60);
    assert(fragment<0 && particle_vertical_step(1,-.04f,.1f)>1);
    for(unsigned model=0;model<3;model++){
        ParticleDrag resistance={50,1,model,0};float speed=7;
        for(unsigned i=0;i<40;i++)speed=particle_drag_speed(speed,.4f,&resistance,.005f);
        float once=particle_drag_speed(7,.4f,&resistance,.2f);
        assert(speed>0 && speed<7 && fabsf(speed-once)<.0001f);
    }
    assert(particle_drag_speed(7,.4f,&(ParticleDrag){50,1,2,0},.4f)<.01f);
    for(unsigned i=0;i<3;i++){
        float depth=(float[]){.001f,.05f,.5f}[i],bias=depth_surface_bias(-depth,1);
        int exp;frexpf(depth,&exp);float ulp=ldexpf(1,exp-17);
        assert(bias>=ulp && bias<.0001f);
    }
    director=(Director){.count=2,.def=defs,.state=states};defs[1].flags=4;
    states[0]=(EntityState){.enabled=true,.hp=100};
    states[1]=(EntityState){.enabled=true,.room=1,.hp=100,.position={3,0,0}};
    Camera camera={.eye={0,1.3f,0},.forward={0,0,1},.right={1,0,0},.up={0,1,0}};
    Effects fx={0};Point muzzle={0,1.3f,.3f};director.exits[0]=director.ai_exits[0]=true;
    assert(open_fixture());
    combat_hitscan(0,0,&camera,camera.eye,muzzle,1,10,100,0,&fx);
    assert(blood_hits==1 && states[1].hp==90 && bullet_room==1 && bullet_prop==-1);
    assert(!fx.next && fx.flash_room==0);
    wall_x=1;
    combat_hitscan(0,0,&camera,camera.eye,muzzle,1,10,100,0,&fx);
    assert(blood_hits==1 && states[1].hp==90 && bullet_room==1 && bullet_prop==17);
    assert(fx.next==1 && fx.marks[0].room==1 && fabsf(fx.marks[0].point.x-1.f)<.0001f);
    states[1].position.x=1.1f; // The capsule sticks through, its axis is behind cover.
    Effects covered={0};
    combat_hitscan(0,0,&camera,camera.eye,muzzle,1,10,100,0,&covered);
    assert(blood_hits==1 && states[1].hp==90 && bullet_prop==17 && covered.next==1);
    states[1].position.x=3;
    glass_wall=true;
    combat_hitscan(0,0,&camera,camera.eye,muzzle,1,10,100,0,&fx);
    assert(glass_hits==1 && blood_hits==2 && states[1].hp==80 && bullet_prop==-1);
    glass_wall=false;states[1].hp=90;
    wall_x=0;director.exits[0]=false;
    combat_hitscan(0,0,&camera,camera.eye,muzzle,1,10,100,0,&fx);
    assert(states[1].hp==90 && bullet_room==0);
    assert(fx.next==1);
    assert(combat_launch("test",0,0,muzzle,camera.forward));
    segments=0;
    combat_tick(.10f,&fx);
    assert(segments==1 && last_room==0 && !continued && fabsf(segment_end.z-1)<.0001f);
    assert(!campaign_projectiles[0].active && campaign_projectiles[0].room==0);
    assert(campaign_projectiles[0].position.z<1.f);
    director.exits[0]=true;Point remote_eye={3,1.3f,0},forward;
    assert(combat_sight(1,remote_eye,0,camera.eye,10,true,&forward) && forward.x<-.99f);
    director.ai_exits[0]=false;assert(!combat_sight(1,remote_eye,0,camera.eye,10,true,&forward));
    assert(combat_sight(1,remote_eye,0,camera.eye,10,false,&forward));
    wall_x=1;assert(!combat_sight(1,remote_eye,0,camera.eye,10,false,&forward));wall_x=0;
    // The camera is in a third room during the manor door scene.
    camera_room=2;
    assert(combat_sight(0,camera.eye,1,remote_eye,10,false,&forward) && forward.z>.99f);
    assert(!combat_sight(0,camera.eye,1,remote_eye,10,true,&forward));
    assert(combat_sight(1,(Point){.5f,1.3f,0},1,remote_eye,10,false,&forward));
    wall_x=1;
    assert(!combat_sight(0,camera.eye,1,remote_eye,10,false,&forward));
    assert(!combat_sight(1,(Point){.5f,1.3f,0},1,remote_eye,10,false,&forward));
    wall_x=0;director.exits[0]=false;
    assert(!combat_sight(0,camera.eye,1,remote_eye,10,false,&forward));
    director.exits[0]=true;camera_room=0;
    Player player={0};states[1].hostile=true;
    float focus=0;
    assert(combat_aim_target(&player,DIRECTOR_NONE,.3f,&forward,&focus)==1 && forward.z>.99f);
    // A close target reached through a doorway must also sit on the actual
    // camera ray, even after a wall has pushed the over-shoulder lens inward.
    Camera assisted={.eye={.1587f,1.57f,-1.09f},.forward={.04f,0,1}};
    player.pitch=atan2f(forward.y,hypotf(forward.x,forward.z));
    player.yaw=atan2f(forward.x,forward.z);
    scene_camera_converge(&assisted,&player,focus,1);
    Point chest={forward.x*focus,1.42f+forward.y*focus,forward.z*focus};
    float travel=(chest.z-assisted.eye.z)/assisted.forward.z;
    assert(travel>0 && fabsf(assisted.eye.x+travel*assisted.forward.x-chest.x)<1e-4f);
    assert(fabsf(assisted.eye.y+travel*assisted.forward.y-chest.y)<1e-4f);
    // The shooter should block a kill-camera orbit even during dodge immunity.
    director.dodge_pass_projectiles=true;
    combat_camera_bodies(1,0);
    Hit obstruction;
    assert(combat_camera_blocked((Point){0,1,1.4f},(Point){0,0,-1},2,&obstruction));
    assert(obstruction.distance>0 && obstruction.distance<1.4f);
    assert(!combat_camera_blocked((Point){0,1,1.4f},(Point){1,0,0},2,&obstruction));
    director.dodge_pass_projectiles=false;
    player.pitch=0;player.yaw=0;
    wall_x=1;assert(combat_aim_target(&player,1,.3f,&forward,&focus)==DIRECTOR_NONE);
    wall_x=0;director.exits[0]=false;assert(combat_aim_target(&player,1,.3f,&forward,&focus)==DIRECTOR_NONE);
    director.exits[0]=true;player.yaw=1.2f;
    assert(combat_aim_target(&player,1,.3f,&forward,&focus)==DIRECTOR_NONE);
    player.yaw=0;crouched[1]=true;
    assert(combat_aim_target(&player,1,.3f,&forward,&focus)==1 && forward.y<-.14f);
    Camera high=camera;high.eye.y=1.55f;
    Point barrel=high.eye;barrel.z+=.3f;
    combat_hitscan(0,0,&high,high.eye,barrel,1,1,100,0,&fx);
    assert(states[1].hp==90);
    high.eye.y=barrel.y=1.0f;
    combat_hitscan(0,0,&high,high.eye,barrel,1,1,100,0,&fx);
    assert(states[1].hp==85);
    crouched[1]=false;states[1].hp=90;
    combat_launch("test",0,0,muzzle,camera.forward);
    combat_settle_drops(.2f);
    assert(campaign_projectiles[0].age==0 && campaign_projectiles[0].room==0 && states[1].hp==90);
    segments=0;
    combat_tick(.1f,&fx);
    assert(campaign_projectiles[0].active && campaign_projectiles[0].room==1 && campaign_projectiles[0].velocity.x>14);
    assert(segments==2 && last_room==1 && !continued && fabsf(segment_end.x-.8f)<.001f);
    combat_tick(.2f,&fx);assert(!campaign_projectiles[0].active && states[1].hp==70);
    assert(segments==3 && continued && segment_end.x<states[1].position.x);
    // A moving burst can activate a volume without any direct impact damage.
    // The rotated doorway starts a new segment. The solid clips the last one.
    burst_only=true;assert(open_fixture());wall_x=.65f;segments=0;bullet_prop=-1;
    assert(combat_launch("test",1,0,muzzle,camera.forward));
    combat_tick(.02f,&fx);
    assert(segments==1 && last_owner==1 && last_room==0 && !continued && fabsf(segment_end.z-.6f)<.001f);
    combat_tick(.04f,&fx);
    assert(segments==3 && last_room==1 && !continued && segment_start.x<.01f && fabsf(segment_end.x-.2f)<.001f);
    combat_tick(.10f,&fx);
    assert(segments==4 && continued && last_room==1 && segment_end.x==wall_x && bullet_prop==-1);
    burst_only=false;wall_x=0;
    drop_table=true;assert(open_fixture());
    segments=0;assert(combat_launch("test",0,0,muzzle,camera.forward));
    combat_tick(.1f,&fx);assert(!segments);
    Projectile drop={.active=true,.dropped=true,.room=1};
    bool pickup=false;
    const char *mesh=combat_mesh(&drop,&pickup);
    assert(mesh && !strcmp(mesh,"ingram") && pickup);
    const DropGrant *first=combat_drop_grant(&drop,true),*repeat=combat_drop_grant(&drop,false);
    assert(first && !strcmp(first->weapons[0],"ingram") && first->amount==10);
    // Settling must not detach a pickup from a moving floor, including after
    // a stop. Removing that floor resumes flight rather than freezing it.
    campaign_projectiles[0]=(Projectile){.active=true,.resting=true,.dropped=true,.age=100,.position={0,.03f,0}};
    campaign_props[7]=(CampaignProp){.solid=true};supported=true;
    combat_capture_supports();platform_shift=(Point){3,1,-2};combat_ride_supports(.5f);
    assert(campaign_projectiles[0].position.x==3 && campaign_projectiles[0].position.y==1.03f && campaign_projectiles[0].position.z==-2);
    assert(campaign_projectiles[0].active && campaign_projectiles[0].dropped);
    combat_capture_supports();combat_ride_supports(.5f);
    combat_capture_supports();campaign_props[7].hidden=true;combat_ride_supports(.5f);
    assert(campaign_projectiles[0].active && !campaign_projectiles[0].resting && !campaign_projectiles[0].dropped && campaign_projectiles[0].age==0);
    assert(campaign_projectiles[0].velocity.x==0 && campaign_projectiles[0].velocity.y==0);
    supported=false;platform_shift=(Point){0};
    // During the death camera an item released by a vanished platform keeps
    // falling and settles on the real lower surface while combat stays paused.
    ground=true;
    for(unsigned i=0;i<180;i++)combat_settle_drops(1.f/60);
    assert(campaign_projectiles[0].active && campaign_projectiles[0].resting && campaign_projectiles[0].dropped);
    assert(fabsf(campaign_projectiles[0].position.y-.03f)<.0001f);
    // Saving preserves resting flags but not the last platform contacts.
    // One gun was left at the old deck height and one is on solid ground.
    campaign_projectiles[1]=campaign_projectiles[0];
    campaign_projectiles[1].position.y+=4.125f;
    campaign_projectiles[1].age=100;
    // The prop at the lower position can support guns but not characters.
    // A restore must not reset the pickup's lifetime or bounce it again.
    projectile_shelf=true;
    campaign_projectiles[0].age=12;
    combat_restore_supports();
    projectile_shelf=false;
    assert(campaign_projectiles[0].resting && campaign_projectiles[0].dropped && campaign_projectiles[0].age==12);
    assert(!campaign_projectiles[1].resting && !campaign_projectiles[1].dropped && !campaign_projectiles[1].age);
    for(unsigned i=0;i<180;i++)combat_settle_drops(1.f/60);
    assert(campaign_projectiles[1].dropped && fabsf(campaign_projectiles[1].position.y-.03f)<.0001f);
    ground=false;
    assert(repeat && !strcmp(repeat->weapons[0],"ingramdual") && repeat->amount==20);
    drop_table=false;assert(open_fixture() && !combat_drop_grant(&drop,true));
    // A five-second jet must keep emitting well after the RPS 0.1-second
    // system step. Integration stays identical on Old/New frame rates.
    {
        ParticleLayer jet={0};
        for(unsigned k=0;k<8;k++)jet.keys[k].emitted=6.f*k/7; // 60 particles/s packed at 0.1 s.
        for(unsigned rate=20;rate<=120;rate+=10){
            unsigned total=0,late=0;
            for(unsigned frame=0;frame<6*rate;frame++){
                int count=particle_emission_count(&jet,(float)frame/rate,(float)(frame+1)/rate,5,.1f,.5f,1);
                assert(count>=0);total+=count;
                if(frame>=rate && frame<4*rate)late+=count;
                if(frame>=5*rate)assert(!count);
            }
            assert(total==300 && late==180);
        }
    }
    if(argc==2){
        ParticleLayer layer={0};
        for(unsigned k=0;k<8;k++)layer.keys[k].emitted=500.f*k/7;
        for(unsigned rate=20;rate<=120;rate+=10){
            unsigned emitted=0;
            for(unsigned i=0;i<5*rate;i++){
                int delta=particle_emission_count(&layer,(float)i/rate,(float)(i+1)/rate,.1f,5,.5f,1);
                if((float)i/rate>=.1f)assert(!delta);
                emitted+=delta;
            }
            assert(emitted==10);
        }
        retail_bank=argv[1];assert(open_fixture());
        retail_casings();
        unsigned decals=0;
        for(unsigned i=0;i<PROJECTILE_LIMIT;i++){
            const char *type=i&1?"decal_random_bullet":"debris_wood_crate";
            decals+=combat_launch(type,0,0,muzzle,camera.forward);
        }
        assert(decals>0 && decals<PROJECTILE_LIMIT);
        assert(combat_launch("damage_mine",0,0,muzzle,camera.forward));
        assert(combat_launch("grenade",0,0,muzzle,camera.forward));
        assert(combat_launch("enemy_berettadual",0,0,muzzle,camera.forward));
        assert(combat_valid() && open_fixture());
        states[1]=(EntityState){.enabled=true,.room=1,.hp=100,.position={1,0,0}};
        wall_x=2;ground=true;fx=(Effects){0};unsigned before=blood_hits;
        combat_hitscan(0,0,&camera,camera.eye,muzzle,1,5,100,"bullet_beretta",&fx);
        assert(blood_hits==before+1 && campaign_projectiles[0].active && campaign_projectiles[0].owner==1);
        assert(fx.next_blood==1 && fx.marks[SURFACE_MARKS].room==1 && fx.marks[SURFACE_MARKS].normal.y>.99f);
        for(unsigned i=0;i<60 && campaign_projectiles[0].active;i++)combat_tick(1.f/60,&fx);
        assert(fx.next && fx.marks[0].decal && fx.marks[0].room==1);
        states[1].enabled=false;wall_x=1;
        combat_hitscan(0,0,&camera,camera.eye,muzzle,1,5,100,"bullet_beretta",&fx);
        assert(impact_audio==1 && impact_sparks==1);
        Impact *wall_mark=&fx.marks[(fx.next-1)%SURFACE_MARKS];
        assert(fabsf(surface_at.x-wall_x)<.0001f && surface_normal.x<-.99f);
        assert(wall_mark->point.x==surface_at.x && wall_mark->point.y==surface_at.y && wall_mark->point.z==surface_at.z);
        for(unsigned i=0;i<SURFACE_MARKS+2;i++)
            combat_hitscan(0,0,&camera,camera.eye,muzzle,1,5,100,"bullet_beretta",&fx);
        scene_age(&fx,30);
        assert(fx.marks[SURFACE_MARKS].life>0 && fx.marks[SURFACE_MARKS].decal && fx.marks[0].life==0);
        // A Beretta strays up to 4 cm per metre, but most rounds stay near the middle.
        ground=false;assert(open_fixture());wall_x=10;
        unsigned close=0,rounds=4000;
        for(unsigned i=0;i<rounds;i++){
            combat_hitscan(0,0,&camera,camera.eye,muzzle,1,5,100,"bullet_beretta",&fx);
            float stray=hypotf(surface_at.y-camera.eye.y,surface_at.z-camera.eye.z)/(wall_x-camera.eye.x);
            assert(stray<=.044f);close+=stray<.02f;
        }
        assert(close>rounds*.58f && close<rounds*.70f);
        assert(open_fixture());wall_x=0;
        combat_launch("grenade",0,0,muzzle,camera.forward);
        assert(!explosions);
        for(unsigned i=0;i<150 && !explosions;i++)combat_tick(1.f/60,&fx);
        assert(explosions==1);
        assert(fx.camera_cue && !strcmp(fx.camera_cue,"explosion"));
        combat_tick(1.f/60,&fx);assert(!fx.camera_cue);
        assert(fx.flash==0); // Authored particles own explosion and muzzle art.
        for(unsigned melee=0;melee<2;melee++){
            assert(open_fixture());
            // Retail neck/head frame: local -Y points ahead, rather than down
            // the world's Y axis. A miss must not project a puff onto the floor.
            const Point axes[]={{1,0,0},{0,0,-1},{0,1,0}};
            states[1].enabled=false;ground=true;unsigned marks=fx.next;
            assert(combat_launch_attached(melee?"bullet_leadpipe":"bullet_baseballbat",0,0,muzzle,axes));
            assert(campaign_projectiles[0].velocity.z>0 && fabsf(campaign_projectiles[0].velocity.y)<5);
            for(unsigned i=0;i<30;i++)combat_tick(1.f/60,&fx);
            assert(fx.flash==0); // A melee damage volume must never draw fire.
            assert(fx.next==marks);ground=false;states[1].enabled=true;
        }
        // Authored extinguisher nozzles are rolled and pitched. Local X
        // must follow their actual right axis, not a world-up reconstruction
        // that sprays backwards into the mounting wall and leaves foam there.
        assert(open_fixture());
        const Point fronts[]={{-1,0,0},{0,0,1}};
        const Point ups[]={{0,-.9396926f,-.3420201f},{-.3420201f,-.9396926f,0}};
        const Point rights[]={{0,.3420201f,-.9396926f},{-.9396926f,.3420201f,0}};
        for(unsigned pose=0;pose<2;pose++)for(unsigned sample=0;sample<64;sample++){
            assert(combat_launch_oriented("debris_foam",0,0,muzzle,fronts[pose],ups[pose]));
            Projectile *foam=campaign_projectiles;
            Point v=foam->velocity;float speed=sqrtf(v.x*v.x+v.y*v.y+v.z*v.z);
            float dot=(v.x*rights[pose].x+v.y*rights[pose].y+v.z*rights[pose].z)/speed;
            assert(speed>3.9f && speed<4.1f && dot>.92f);
            if(!pose)assert(v.z<0);else assert(v.x<0);
            foam->active=false;
        }
        // The retail projectile manager receives the level gravity. A fixed
        // 9.81 makes foam and glass land too far from the broken source.
        for(unsigned scale=0;scale<2;scale++){
            level_gravity=scale?10:20;
            assert(open_fixture());ground=false;wall_x=0;
            assert(combat_launch_oriented("debris_foam",0,0,(Point){0,5,-10},fronts[0],ups[0]));
            Projectile *foam=campaign_projectiles;
            foam->velocity=(Point){0,0,-4};
            for(unsigned frame=0;frame<30;frame++)combat_tick(1.f/60,&fx);
            assert(foam->active && fabsf(foam->velocity.y+level_gravity*.5f)<.0001f);
            assert(fabsf(foam->position.y-(5-level_gravity*31.f/240))<.0001f);
        }
        level_gravity=20;
        // One grenade on the near side, with an NPC one metre past the rotated door.
        // A closed door stops noise and damage. A solid wall beyond an open door
        // still protects against the blast while the noise reaches the next room.
        for(unsigned scenario=0;scenario<4;scenario++){
            assert(open_fixture());director.exits[0]=scenario!=0;
            wall_x=scenario>=2?.55f:0;
            blast_passable=scenario==3;
            states[1]=(EntityState){.enabled=true,.room=1,.position={1,0,0},.hp=1000,.weapon=2};
            assert(combat_launch("grenade",0,0,(Point){0,.9f,.7f},camera.forward));
            campaign_projectiles[0].resting=true;
            for(unsigned f=0;f<300 && campaign_projectiles[0].active;f++)combat_tick(1.f/60,&fx);
            assert(states[1].hostile==(scenario!=0));
            assert((states[1].hp<1000)==(scenario==1 || scenario==3));
        }
        blast_passable=false;
        // The same audible grenade must not turn an unarmed scientist or a
        // script-staged guard into an enemy. Armed idle/combat guards react.
        const unsigned hear_cases[][4]={{5,4,2,0},{6,4,2,0},{9,4,2,0},{5,7,0,0},{6,7,0,1},{8,7,0,1}};
        for(unsigned sample=0;sample<sizeof hear_cases/sizeof *hear_cases;sample++){
            defs[1].model=hear_cases[sample][2];
            assert(open_fixture());director.exits[0]=true;wall_x=.55f;
            states[1]=(EntityState){.enabled=true,.room=1,.position={1,0,0},.hp=1000,
                .ai=hear_cases[sample][0],.weapon=hear_cases[sample][1]};
            assert(combat_launch("grenade",0,0,(Point){0,.9f,.7f},camera.forward));
            campaign_projectiles[0].resting=true;
            for(unsigned f=0;f<300 && campaign_projectiles[0].active;f++)combat_tick(1.f/60,&fx);
            assert(states[1].hostile==(hear_cases[sample][3]!=0) && states[1].hp==1000);
        }
        defs[1].model=0;
        for(unsigned scenario=0;scenario<3;scenario++){
            defs[1].flags=scenario==2?16:4;defs[1].prop=scenario==2?17:DIRECTOR_NONE;
            assert(open_fixture());wall_x=scenario?.55f:0;
            states[1]=(EntityState){.enabled=true,.room=1,.position={1,0,0},.hp=1000};
            assert(combat_launch("grenade",0,1,(Point){.1f,.9f,0},(Point){1,0,0}));
            campaign_projectiles[0].resting=true;
            for(unsigned f=0;f<300 && campaign_projectiles[0].active;f++)combat_tick(1.f/60,&fx);
            assert((states[1].hp<1000)==(scenario!=1));
        }
        // In the second airlock, a chain blast reaches a mine whose pivot
        // lies on the mounting wall. A separate panel or earlier wall still
        // shields it. A character gets no endpoint exception.
        const struct {int wall;float x;bool actor,damaged;} mounts[]={
            {-1,1.f,false,true}, {-1,.9999f,false,true},
            {-1,.99f,false,false}, {17,1.f,false,false}, {-1,1.f,true,false}
        };
        for(unsigned i=0;i<sizeof mounts/sizeof *mounts;i++){
            defs[1].flags=mounts[i].actor?4:16;
            defs[1].prop=mounts[i].actor?DIRECTOR_NONE:18;
            assert(open_fixture());wall_x=mounts[i].x;wall_prop=mounts[i].wall;
            states[1]=(EntityState){.enabled=true,.room=1,.position={1,mounts[i].actor?0:.9f,0},.hp=1000};
            assert(combat_launch("damage_mine",0,1,(Point){.1f,.9f,0},(Point){1,0,0}));
            for(unsigned f=0;f<10 && campaign_projectiles[0].active;f++)combat_tick(1.f/60,&fx);
            assert((states[1].hp<1000)==mounts[i].damaged);
        }
        wall_prop=17;
        defs[1].flags=4;defs[1].prop=DIRECTOR_NONE;
        wall_x=0;director.exits[0]=true;states[1].enabled=false;
        puts("Grenade noise and damage cross an open doorway. Cover blocks damage and a closed doorway blocks both.");

        // Real item physics must continue while the death camera leaves
        // gameplay events and timed hazards paused.
        assert(open_fixture());ground=true;wall_x=0;
        assert(combat_launch("enemy_painkiller",0,0,(Point){0,1,-2},(Point){0,0,-1}));
        assert(combat_launch("grenade",0,0,(Point){0,1,-2},(Point){0,0,-1}));
        unsigned blasts_before=explosions;
        for(unsigned i=0;i<300;i++)combat_settle_drops(1.f/60);
        assert(campaign_projectiles[0].active && campaign_projectiles[0].dropped);
        assert(campaign_projectiles[1].active && campaign_projectiles[1].age==0 && explosions==blasts_before);
        retail_pickup("enemy_berettadual","beretta","berettadual",&fx);
        retail_pickup("enemy_molotov","molotov","molotov",&fx);
        retail_pickup("enemy_painkiller","medipack_small","medipack_small",&fx);
        assert(open_fixture() && combat_has_weapon_drops());
        states[1].room=0;states[1].dead=true;states[1].loot_collected=false;
        // A full pool during a death frame must allow the event to retry.
        for(unsigned i=0;i<PROJECTILE_LIMIT;i++)campaign_projectiles[i].active=true;
        assert(!combat_drop_on_death(1,"berettadual",muzzle,camera.forward) && !states[1].loot_collected);
        campaign_projectiles[0].active=false;
        assert(combat_drop_on_death(1,"berettadual",muzzle,camera.forward) && states[1].loot_collected);
        assert(campaign_projectiles[0].owner==1 && !strcmp(combat_mesh(campaign_projectiles,&pickup),"beretta") && !pickup);
        assert(!combat_drop_on_death(1,"berettadual",muzzle,camera.forward));
        assert(open_fixture());states[1].loot_collected=false;
        assert(combat_drop_on_death(1,"baseballbat",muzzle,camera.forward) && !campaign_projectiles[0].active);
        assert(open_fixture());ground=true;
        combat_launch("clip_beretta",0,0,(Point){0,1.3f,0},(Point){0,0,1});
        for(unsigned i=0;i<120;i++)combat_tick(1.f/60,&fx);
        assert(clip_bounces && clip_stops==1 && campaign_projectiles[0].resting);
        puts("Retail drops cross an occupied doorway, bounce off the wall and become pickups on the floor. Reload debris plays its landing cue once.");
        defs[1].model=1;assert(open_fixture());combat_slow_rounds(false);wall_x=0;
        states[1]=(EntityState){.enabled=true,.hostile=true,.room=1,.hp=3,.position={1,0,0}};
        assert(combat_aim_target(&player,DIRECTOR_NONE,.8f,&forward,&focus)==DIRECTOR_NONE);
        combat_hitscan(0,0,&camera,camera.eye,muzzle,1,8,100,"bullet_beretta",&fx);
        assert(states[1].hp==3);
        Camera low=camera;low.eye.y=.1f;Point low_muzzle=low.eye;low_muzzle.z+=.25f;
        combat_hitscan(0,0,&low,low.eye,low_muzzle,1,8,100,"bullet_beretta",&fx);
        assert(states[1].dead);
        KillRewards rat=combat_take_rewards();assert(!rat.timed && !rat.health && !rat.slow);
        defs[1].model=3;assert(open_fixture());
        states[1]=(EntityState){.enabled=true,.hostile=true,.room=1,.hp=1,.position={1,0,0}};
        combat_slow_rounds(true);
        combat_hitscan(0,0,&camera,camera.eye,muzzle,1,5,100,"bullet_beretta",&fx);
        assert(campaign_projectiles[0].active && states[1].hp==1);
        for(unsigned i=0;i<90 && !states[1].dead;i++)combat_tick(.001f,&fx);
        assert(states[1].dead);
        KillRewards human=combat_take_rewards();assert(human.timed==1 && fabsf(human.slow-.12f)<.0001f);
        assert(!combat_take_rewards().timed);combat_slow_rounds(false);
        director.count=3;defs[1].flags=16;defs[2]=(EntityDef){.flags=4,.model=3};
        states[2]=(EntityState){.enabled=true,.room=1,.hp=20,.position={1,0,0}};
        assert(open_fixture());
        combat_hitscan(0,0,&camera,camera.eye,muzzle,1,5,100,"bullet_beretta",&fx);
        assert(states[2].hp==15 && states[1].dead);
        puts("Skin capsule, auto-aim exclusion, one-time rewards and travelling shot through a rotated door verified.");
        puts("Retail bullet hits, blood decals and grenade effects verified.");

        // A full adult health bar is 60 internal points. At 48 m the
        // incoming round needs several ticks and must sample the moving target.
        director.controls=true;director.count=2;defs[1].flags=4;
        states[1]=(EntityState){.enabled=true,.room=0,.aim=DIRECTOR_NONE};
        Camera incoming={.eye={0,1.3f,-48},.forward={0,0,1},.right={1,0,0},.up={0,1,0}};
        for(unsigned escape=0;escape<2;escape++){
            assert(open_fixture());combat_set_health_scales(1.2f,1);
            states[0]=(EntityState){.enabled=true,.hp=60};
            combat_hitscan(1,0,&incoming,incoming.eye,(Point){0,1.3f,-47.76f},1,70,100,"bullet_sniper",&fx);
            combat_tick(.05f,&fx);
            assert(states[0].hp==60 && campaign_projectiles[0].active && campaign_projectiles[0].age==0);
            combat_tick(.05f,&fx);combat_tick(.05f,&fx);
            assert(states[0].hp==60);
            if(escape)states[0].position.x=2;
            combat_tick(.05f,&fx);
            assert(fabsf(states[0].hp-(escape?60:60-70/1.2f))<.001f);
        }
        puts("Incoming shots take flight time, allow movement and retain the original health scale.");
        // A slow grenade can hit the moving player at chest height (backstage
        // and the Aesir stairwell). A capsule isn't a ledge. Even a contact
        // starting inside it may only deal impact damage once before falling.
        for(unsigned rate=0;rate<3;rate++)for(unsigned where=0;where<4;where++){
            float dt=1.f/(float[]){20,30,60}[rate];
            assert(open_fixture());combat_set_health_scales(1,1);
            ground=true;wall_x=.65f;
            states[0]=(EntityState){.enabled=true,.hp=60,.room=1,.position={1,0,0}};
            if(where==3)states[0].enabled=false;
            Point from=(Point){.64f,1.21f,0};
            if(where==1)from.x=.92f;
            if(where==2)from=(Point){1,2.1f,0};
            assert(combat_launch("grenade",1,1,from,(Point){1,0,0}));
            if(where!=3)wall_x=0;
            Projectile *grenade=campaign_projectiles;
            grenade->velocity=where==2?(Point){0,-1,0}:(Point){1,0,0};
            for(unsigned frame=0;frame*dt<1.6f;frame++){
                combat_tick(dt,&fx);
                assert(!grenade->resting || grenade->position.y<.04f);
            }
            assert(grenade->active && grenade->resting && !grenade->exploding);
            assert(states[0].hp==(where==3?60:59));
            for(unsigned frame=0;frame*dt<.65f;frame++)combat_tick(dt,&fx);
            assert(!grenade->active);
        }
        assert(open_fixture());ground=false;combat_set_health_scales(1,1);
        death_causes();
    }
    combat_close();free_combatants();puts("Rotated doorway, obstruction, enemy sight and projectile checks passed.");
}
