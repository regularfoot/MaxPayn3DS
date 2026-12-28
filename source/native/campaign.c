#include "language.h"
#include "animation_state.h"
#include "dodge_animation.h"
#include "weapon_timing.h"
#include "npc_ai.h"
#include "campaign_file.h"
#include "campaign.h"
#include "game_rules.h"
#include "audio_bank.h"
#include "campaign_world.h"
#include "campaign_bounds.h"
#include "campaign_nav.h"
#include "campaign_combat.h"
#include "comic.h"
#include "director.h"
#include "death_motion.h"
#include "movie.h"
#include "presentation.h"
#include "particles.h"
#include "pose_bank.h"
#include "camera_path.h"
#include "item_mesh.h"
#include "phone.h"
#include "render.h"
#include "world_depth.h"
#include "save.h"
#include "async_save.h"
#include "async_log.h"
#include "localization.h"
#include "touch.h"
#include "gyro.h"
#include <3ds.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

typedef enum { PISTOL,DUAL_PISTOL,EAGLE,PUMP,SAWED,JACKHAMMER,INGRAM,DUAL_INGRAM,COMMANDO,
               SNIPER,BAT,PIPE,GRENADE,MOLOTOV,M79,GUNS } GunId;
typedef struct {const char *id,*title;unsigned capacity,pocket,damage,pellets;float delay;Weapon pose;bool automatic;} Gun;
static const Gun guns[]={
    {"beretta",MP_TEXT("Беретта","Beretta"),18,162,5,1,.25f,BERETTA,false},{"berettadual",MP_TEXT("Две Беретты","Dual Berettas"),36,162,5,2,.25f,BERETTA,false},
    {"deserteagle","Desert Eagle",12,48,10,1,1.f/3,BERETTA,false},{"pumpshotgun",MP_TEXT("Дробовик","Pump Shotgun"),7,80,5,5,1.f,SHOTGUN,false},
    {"sawedshotgun",MP_TEXT("Обрез","Sawed-Off"),2,80,5,5,.5f,SHOTGUN,false},{"jackhammer","Jackhammer",12,168,5,5,1.f/3,SHOTGUN,true},
    {"ingram","Ingram",50,300,5,1,.125f,BERETTA,true},{"ingramdual",MP_TEXT("Два Ingram","Dual Ingrams"),100,300,5,2,.125f,BERETTA,true},
    {"mp5","Colt Commando",30,150,10,1,1.f/6,RIFLE,true},{"sniper",MP_TEXT("Снайперская винтовка","Sniper Rifle"),5,20,70,1,1.f,RIFLE,false},
    {"baseballbat",MP_TEXT("Бита","Baseball Bat"),0,0,15,1,.52f,BERETTA,false},{"leadpipe",MP_TEXT("Труба","Lead Pipe"),0,0,10,1,.52f,BERETTA,false},
    {"grenade",MP_TEXT("Граната","Grenade"),1,10,50,1,1.f,BERETTA,false},{"molotov",MP_TEXT("Коктейль Молотова","Molotov Cocktail"),1,10,20,1,1.f,BERETTA,false},
    {"m79","M79",1,10,70,1,1.f,RIFLE,false}
};
typedef struct {bool owned;unsigned rounds,reserve;} Stock;
typedef struct {
    Stock stock[GUNS];int equipped;unsigned pills,zoom;
    float recovery,bullet_time,dodge_time,dodge_x,dodge_z;
    bool slow;Clip dodge;
    uint16_t infinite_ammo; // Occupies the two trailing padding bytes of v2-v8 ARM saves.
} Inventory;
_Static_assert(sizeof(Inventory)==216 && offsetof(Inventory,infinite_ammo)==214,"ARM inventory save layout");
static const char *const gun_round[GUNS]={"bullet_beretta","bullet_berettadual","bullet_deserteagle","bullet_pumpshotgun",
    "bullet_sawedshotgun","bullet_jackhammer","bullet_ingram","bullet_ingram","bullet_mp5","bullet_sniper",
    "bullet_baseballbat","bullet_leadpipe",NULL,NULL,"bullet_m79"};
static Inventory inventory;
static float health_fraction;
static bool player_crouched;
static unsigned retry_deaths;
static const char *const mode_ids[]={"normal","nightmare","hell","timedmode"};
static bool sound_ready,hud_dirty;
static FILE *log_file;
typedef struct {char items[3][96],caption[192];float seconds;bool always;} Journal;
static Journal journal_state;
static char current_objective[3][160];
static char chapter[64];
static Enemy *actors;
static const Animation *motion_player_animation;
static const Player *motion_player;
typedef struct {
    float seconds,delay,dodge_remaining;
    uint16_t patrol[6];
    uint8_t face,default_weapon,patrol_count,waypoint,dodge,shoot_dodge;
    uint16_t grin_ms; // Former checkpoint padding before Jump.
    Jump jump;
    HorizontalVelocity air_velocity;
} ActorExtra;
static ActorExtra *visuals;
// Short, room-local lights on the same game clock as the muzzle sprites.
enum { FLASHES=4 };
typedef struct {Point source;unsigned room;float time;Point aim;} ShotLight;
static ShotLight flashes[FLASHES];
static void tick_flashes(float dt){
    for(unsigned i=0;i<FLASHES;i++)if(flashes[i].time>0)flashes[i].time-=dt;
}
float campaign_flash_source(Point *src,Point *dir){
    float best=0;
    for(unsigned i=0;i<FLASHES;i++){
        ShotLight f=flashes[i];
        if(f.room!=campaign_room_id() || f.time<=best)continue;
        *src=f.source;*dir=f.aim;best=f.time;
    }
    return best/.09f;
}
static void light_shot(unsigned room,Point source,Point aim){
    unsigned oldest=0;
    for(unsigned i=1;i<FLASHES;i++)if(flashes[i].time<flashes[oldest].time)oldest=i;
    flashes[oldest]=(ShotLight){source,room,.09f,aim};
}
static float face_tick_fraction;
static void tick_face_expressions(float dt){
    float ticks=face_tick_fraction+dt*1000;
    unsigned whole=(unsigned)ticks;
    face_tick_fraction=ticks-whole;
    for(unsigned i=0;i<director.count;i++)if(visuals[i].grin_ms)
        visuals[i].grin_ms=whole<visuals[i].grin_ms?visuals[i].grin_ms-whole:0;
}
static void reset_teleport_motion(unsigned id);
static void start_npc_dodge(unsigned id,Clip direction,bool firing);
static void launch_npc_dodge(unsigned id);
static NavAgent *paths;
static PlatformContact *platforms;
static unsigned actor_ids[CAST_SLOTS];
static int find_gun(const char *name) {
    if(!strcmp(name,"coltcommando")) name="mp5";
    for(unsigned i=0;i<GUNS;i++) if(!strcmp(name,guns[i].id)) return i;
    return -1;
}
static int pool_id(int gun) {
    if(gun==DUAL_PISTOL) gun=PISTOL;
    if(gun==DUAL_INGRAM) gun=INGRAM;
    if(gun==SAWED) gun=PUMP;
    return gun;
}
static Stock *ammo_pool(int gun) {return inventory.stock+pool_id(gun);}

// A fresh NPC weapon has a loaded magazine. An explicit ammo grant replaces
// the default spare, including when the script grants ammunition before the gun.
typedef struct {
    uint16_t issued,infinite,supplied,reserve[GUNS];
    uint8_t rounds[GUNS],held;
} NpcAmmo;
static NpcAmmo **arsenals,*npc_stock;
static unsigned npc_count;
static bool open_arsenals(void){
    npc_count=0;
    for(unsigned i=1;i<director.count;i++)if(director.def[i].flags&4)npc_count++;
    arsenals=calloc(director.count,sizeof(*arsenals));
    npc_stock=calloc(npc_count?npc_count:1,sizeof(*npc_stock));
    if(!arsenals || !npc_stock)return false;
    unsigned next=0;
    for(unsigned i=1;i<director.count;i++)if(director.def[i].flags&4)arsenals[i]=npc_stock+next++;
    return true;
}
static void equip_npc(unsigned id,int gun){
    NpcAmmo *a=arsenals[id];
    if(a->held!=gun+1 && actors[id].animation.action==RELOAD)actor_action(&actors[id].animation,IDLE);
    a->held=gun+1;
    if(gun<0 || (a->issued&(1u<<gun)))return;
    a->issued|=1u<<gun;a->rounds[gun]=guns[gun].capacity;
    int pool=pool_id(gun);
    if(!(a->supplied&(1u<<pool)) && !a->reserve[pool])a->reserve[pool]=guns[gun].capacity;
}
static void npc_inventory(unsigned id,const char *op,const char *const *args,unsigned count){
    NpcAmmo *a=arsenals[id];
    if(!strcmp(op,"c_removeallweapons")){
        uint16_t infinite=a->infinite;
        *a=(NpcAmmo){.infinite=infinite};
        if(actors[id].animation.action==RELOAD)actor_action(&actors[id].animation,IDLE);
    }
    if(!strcmp(op,"c_pickupweapon") || !strcmp(op,"c_removeallweapons")){
        equip_npc(id,count?find_gun(args[0]):-1);return;
    }
    if(count<2)return;
    if(!strcmp(op,"c_pickupammo")){
        int gun=find_gun(args[0]);if(gun<0)return;
        int pool=pool_id(gun);long amount=strtol(args[1],NULL,10);
        if(!(a->supplied&(1u<<pool)))a->reserve[pool]=0;
        a->supplied|=1u<<pool;
        if(amount>0)a->reserve[pool]+=amount>UINT16_MAX-a->reserve[pool]?UINT16_MAX-a->reserve[pool]:amount;
    }else if(!strcmp(op,"c_setinfiniteammo")){
        int gun=find_gun(args[0]);if(gun<0)return;
        if(!strcmp(args[1],"true") || atoi(args[1])!=0)a->infinite|=1u<<gun;
        else a->infinite&=~(1u<<gun);
    }
}
static bool infinite_rounds(int gun){return (inventory.infinite_ammo&(1u<<gun))!=0;}
static bool spare_rounds(int gun){return ammo_pool(gun)->reserve || infinite_rounds(gun);}
static void grant_ammo(const char *name,unsigned amount){
    if(!strcmp(name,"painkiller"))inventory.pills+=amount>8-inventory.pills?8-inventory.pills:amount;
    else {
        int gun=find_gun(name);if(gun<0)return;
        Stock *pool=ammo_pool(gun);
        pool->reserve=fminf(guns[gun].pocket,pool->reserve+roundf(amount*game_tuning()->ammo));
    }
    hud_dirty=true;
}
static bool npc_has_spare(const NpcAmmo *a,int gun){
    return (a->infinite&(1u<<gun)) || a->reserve[pool_id(gun)];
}
static void refill_npc(NpcAmmo *a,int gun){
    unsigned fill=guns[gun].capacity-a->rounds[gun];
    if(gun==PUMP && fill>1)fill=1;
    if(!(a->infinite&(1u<<gun))){
        uint16_t *reserve=a->reserve+pool_id(gun);
        if(fill>*reserve)fill=*reserve;
        *reserve-=fill;
    }
    a->rounds[gun]+=fill;
}
static unsigned maximum_health(void) {
    return director.def[0].max_health?director.def[0].max_health:100;
}
static void pickup(const char *name) {
    if(!strcmp(name,"painkiller")) return;
    int gun=find_gun(name);if(gun<0) return;
    Stock *s=inventory.stock+gun;
    bool fresh=!s->owned;
    if(fresh){s->owned=true;s->rounds=guns[gun].capacity;}
    if(inventory.equipped<0 || (ui_settings.autoswitch && fresh)){inventory.equipped=gun;inventory.zoom=1;}
    hud_dirty=true;
}
static void copy_text_key(char *out,size_t capacity,const char *key) {
    snprintf(out,capacity,"%s",key?key:"");
}
static void objective(const char *key,unsigned line) {
    if(line<3){copy_text_key(current_objective[line],sizeof current_objective[line],key);hud_dirty=true;}
}
static void objective_text(char result[483]) {
    result[0]=0;
    for(unsigned i=0;i<3;i++){
        char line[sizeof current_objective[i]];
        localization_read(current_objective[i],line,sizeof line);
        if(!line[0])continue;
        if(result[0])strcat(result," ");
        strcat(result,line);
    }
}
static void set_caption(const char *key,float seconds,bool always) {
    copy_text_key(journal_state.caption,sizeof journal_state.caption,key);
    journal_state.seconds=seconds;journal_state.always=always;hud_dirty=true;
}
static bool death_camera(void);
bool campaign_bone_frame(unsigned owner,const char *bone,Point *position,Point *direction,Point *vertical){
    unsigned slot=0;
    if(owner){
        while(slot<CAST_SLOTS && actor_ids[slot]!=owner)slot++;
        if(slot==CAST_SLOTS)return false;
        slot++;
    }
    Point local,forward,up;
    if(!actor_emitter_frame(slot,owner,bone,&local,&forward,&up))return false;
    const EntityState *e=director.state+owner;
    float c=cosf(e->yaw),s=sinf(e->yaw);
    *position=(Point){e->position.x+c*local.x+s*local.z,e->position.y+local.y,e->position.z-s*local.x+c*local.z};
    if(direction)*direction=(Point){c*forward.x+s*forward.z,forward.y,-s*forward.x+c*forward.z};
    if(vertical)*vertical=(Point){c*up.x+s*up.z,up.y,-s*up.x+c*up.z};
    return true;
}
static void action(unsigned id,const char *op,const char *const *args,unsigned count) {
    presentation_event(op,args,count,death_camera());
    if(paths && id<director.count)campaign_nav_event(paths+id,op);
    if(visuals && id<director.count){
        ActorExtra *extra=visuals+id;
        if(!strcmp(op,"c_teleport")){
            reset_teleport_motion(id);
            extra->patrol_count=0;extra->waypoint=0;
        }
        if(!strcmp(op,"c_patrol") && count>1){
            extra->patrol_count=0;extra->waypoint=0;
            for(unsigned i=0;i+1<count && i<6;i++){
                unsigned waypoint=director_find(args[i]);
                if(waypoint<director.count)extra->patrol[extra->patrol_count++]=waypoint;
            }
        }
        if(!strcmp(op,"c_goto") || !strcmp(op,"c_gotoplayer") || !strcmp(op,"c_gotoandshoot"))extra->patrol_count=0;
        if(!strcmp(op,"c_setstatemachine")){
            const char *ai=args[0];
            extra->delay=0;extra->dodge_remaining=0;
            if(!strncmp(ai,"delay",5))extra->delay=strtof(ai+5,NULL)*(strstr(ai,"ms")?.001f:1);
            if(!strncmp(ai,"single",6)){
                Clip direction=strstr(ai,"left")?DODGE_LEFT:strstr(ai,"right")?DODGE_RIGHT:strstr(ai,"backward")?DODGE_BACKWARD:DODGE_FORWARD;
                if(id)start_npc_dodge(id,direction,strstr(ai,"shoot")!=NULL);
            }
        }
        if(!strcmp(op,"c_animatetexture") && count>=2 && !strcmp(args[0],"facetexture_id")){
            if(!strcmp(args[1],"facetexture_grin_id") && count>=3){
                // characters.h specifies 0.7 seconds for a shot, 2 seconds for a shoot-dodge.
                float seconds=!strcmp(args[2],"facetexture_shootgrintime")?.7f:
                              !strcmp(args[2],"facetexture_dodgeshootgrintime")?2.f:strtof(args[2],NULL);
                extra->grin_ms=(uint16_t)lroundf(1000*fminf(2,fmaxf(0,seconds)));
            }else{
                extra->grin_ms=0;
                extra->face=!strcmp(args[1],"facetexture_death_id")?1:!strcmp(args[1],"facetexture_wounded_id")?2:0;
            }
        }
        if(!strcmp(op,"ws_animate") && !strcmp(args[0],"weaponanim_default")){
            visuals[id].default_weapon=true;visuals[id].seconds=0;
        }
    }
    if(!strcmp(op,"gm_enablegamelevel") && count==2 && !strcmp(args[0],mode_ids[game_run.mode])){
        for(unsigned i=1;i<GAME_MODES;i++)if(!strcmp(args[1],mode_ids[i]) && !save_unlock_mode(i))
            ui_notice(MP_TEXT("Не удалось записать открытый режим","Could not save the unlocked mode"));
    }
    if(!strcmp(op,"ps_starteffect"))
        particles_event(id,op,count?args[0]:"",count>1?args[1]:"");
    else if(!strcmp(op,"ps_stopallemissions"))particles_event(id,op,"",count?args[0]:"");
    if(!strcmp(op,"mphm_changehudvisibility") || !strcmp(op,"mphm_enablehud"))hud_dirty=true;
    if(!strcmp(op,"gm_setplayercontrolledslowmotion")){if(!director.player_slow)inventory.slow=false;hud_dirty=true;}
    if(!strcmp(op,"gm_resetlevelitems")){memset(journal_state.items,0,sizeof journal_state.items);hud_dirty=true;}
    if(!strcmp(op,"mphm_printinventory") && count>=2) {
        unsigned line=atoi(args[1]);
        if(line<3)copy_text_key(journal_state.items[line],sizeof journal_state.items[line],args[0]);
        hud_dirty=true;
    }
    if(!strcmp(op,"mphm_print") || !strcmp(op,"mphm_printtip") || !strcmp(op,"mphm_printtipalways") || (!strcmp(op,"mphm_printtipnym") && game_run.mode==NEW_YORK_MINUTE)){
        set_caption(args[0],6,strcmp(op,"mphm_printtip")!=0);
    }
    if(!strcmp(op,"gm_transferplayerweaponto") && count)
        director_transfer_weapon(args[0],inventory.equipped>=0?guns[inventory.equipped].id:"");
    if(id<director.count && (!strcmp(op,"p_createprojectile") || !strcmp(op,"p_createprojectiletobone"))) {
        Point origin,forward,up;director_pose(id,&origin,&forward,&up);
        Point axes[3];bool attached=false;
        if(!strcmp(op,"p_createprojectiletobone") && count>2 && (id==0 || (director.def[id].flags&4))){
            const Player *p=id?(actors?&actors[id].body:NULL):motion_player;
            const Animation *a=id?(actors?&actors[id].animation:NULL):motion_player_animation;
            if(p && a){
                Player body=*p;body.position=director.state[id].position;body.yaw=director.state[id].yaw;
                attached=actor_projectile_frame(&body,a,args[2],&origin,axes);
            }
        }
        unsigned copies=count>1?atoi(args[1]):1;
        for(unsigned i=0;i<(copies?copies:1) && i<16;i++){
            if(attached)combat_launch_attached(args[0],id,director.state[id].room,origin,axes);
            else if(director.def[id].flags&4)combat_launch(args[0],id,director.state[id].room,origin,forward);
            else combat_launch_oriented(args[0],id,director.state[id].room,origin,forward,up);
        }
    }
    if(id && id<director.count && (director.def[id].flags&4) && arsenals && op[0]=='c')npc_inventory(id,op,args,count);
    if(!id) {
        if(!strcmp(op,"c_pickupweapon")) pickup(args[0]);
        else if(!strcmp(op,"c_removeallweapons")) {
            memset(inventory.stock,0,sizeof inventory.stock);inventory.equipped=-1;inventory.zoom=1;hud_dirty=true;
            pickup(args[0]);
        } else if(!strcmp(op,"c_pickupammo")) {
            grant_ammo(args[0],strtoul(args[1],NULL,10));
        } else if(!strcmp(op,"c_setinfiniteammo") && count>=2){
            int gun=find_gun(args[0]);
            if(gun>=0){
                if(!strcmp(args[1],"true") || atoi(args[1]))inventory.infinite_ammo|=1u<<gun;
                else inventory.infinite_ammo&=~(1u<<gun);
            }
        }
    }
    if(!strcmp(op,"mphm_printobjective")) objective(args[0],count>1?(unsigned)atoi(args[1]):0);
    if(!strcmp(op,"a_playmusic")) bank_music(args[0]);
    if(!strcmp(op,"a_stopall3dsounds")) bank_stop_spatial(id,count?args[0]:"");
    if(!strcmp(op,"a_play3dsound") || !strcmp(op,"a_playsound") || !strcmp(op,"a_playfloating3dsound")) {
        bool explicit_3d=strcmp(op,"a_playsound")!=0;
        if((id || explicit_3d) && id<director.count){
            bool floating=!strcmp(op,"a_playfloating3dsound");
            Point pos=director.state[id].position;
            if(floating && !(director.def[id].flags&4))director_pose(id,&pos,NULL,NULL);
            bank_attached_sound(id,args[0],args[1],pos,!floating,explicit_3d,count>2?args[2]:"");
        }else bank_sound(id,args[0],args[1]);
    }
    if(log_file && (!strcmp(op,"gm_init") || !strcmp(op,"mpgnm_pickupnote") || !strcmp(op,"gm_setplayercontrols") ||
        !strcmp(op,"c_teleport") || !strcmp(op,"mphm_printobjective"))) {
        fprintf(log_file,"CAMPAIGN event=%s entity=%u arg=%s\n",op,id,args[0]);fflush(log_file);
    }
}
static bool collect_drop(const Projectile *drop,const char *name){
    int gun=find_gun(name);bool pills=!strcmp(name,"medipack_small");
    if(gun<0 && !pills)return false;
    bool fresh=!pills && !inventory.stock[gun].owned;
    const DropGrant *g=combat_drop_grant(drop,fresh);
    if(pills && inventory.pills>=8)return false;
    if(!pills && !fresh && ammo_pool(gun)->reserve>=guns[gun].pocket){
        bool missing=false;
        if(g)for(unsigned i=0;i<2;i++){
            int companion=find_gun(g->weapons[i]);
            if(companion>=0 && !inventory.stock[companion].owned)missing=true;
        }
        if(!missing)return false;
    }
    if(g){
        for(unsigned i=0;i<2 && g->weapons[i][0];i++)pickup(g->weapons[i]);
        grant_ammo(g->ammo,g->amount);
        bank_sound(0,"level_items",g->sound);
        set_caption(g->caption,6,true);
    }else if(pills)grant_ammo("painkiller",1);
    else{
        pickup(name);
        if(!fresh)grant_ammo(name,guns[gun].capacity);
    }
    return true;
}
static bool read_notes(void) {
    const char *names[DIRECTOR_NOTES];
    for(unsigned i=0;i<director.note_count;i++) names[i]=director_text(director.notes[i]);
    if(C3D_FrameBegin(0)) C3D_FrameEnd(0);
    bool ok=comic_campaign(names,director.note_count,log_file);
    director.novel=false;director.note_count=0;hud_dirty=true;return ok;
}
static bool enter(unsigned id) {
    u64 start=svcGetSystemTick();
    if(!room_campaign_enter(id)) return false;
    for(unsigned k=0;k<CAST_SLOTS;k++) actor_ids[k]=DIRECTOR_NONE;
    if(log_file){
        fprintf(log_file,"CAMPAIGN room=%u %s\nPERF load_ms=%.1f linear_free=%lu\n",id,campaign_room_name(),
                (svcGetSystemTick()-start)*(1000./SYSCLOCK_ARM11),(unsigned long)linearSpaceFree());
    }
    return true;
}
typedef struct {Point feet;unsigned room;} GroundAnchor;
static void remember_ground(GroundAnchor *anchor,const Player *p){
    Hit floor;
    if(!scene_ground(p->position,&floor) || campaign_hit_prop(floor.face)>=0)return;
    *anchor=(GroundAnchor){floor.point,campaign_room_id()};
}
// Input, falling and moving platforms must transfer the same gameplay state.
static bool transfer_player(Player *p,Jump *jump,Camera *camera,Point *fall_reference,
                            unsigned *physics_room,unsigned slot,const Point *ground,u64 *previous){
    CampaignExit exit=*campaign_exit(slot);
    if(camera->following){
        Point anchor=p->position;anchor.y=camera->follow_y;
        camera->follow_y=campaign_transform(&exit,anchor,false).y;
    }
    campaign_cross(p,&exit,ground);
    HorizontalVelocity air=visuals[0].air_velocity;
    Point relative=campaign_transform(&exit,(Point){air.x,0,air.z},true);
    visuals[0].air_velocity=(HorizontalVelocity){relative.x,relative.z};
    if(inventory.dodge_time>0){
        Point direction=campaign_transform(&exit,(Point){inventory.dodge_x,0,inventory.dodge_z},true);
        inventory.dodge_x=direction.x;inventory.dodge_z=direction.z;
    }
    u64 load_start=svcGetSystemTick();
    if(!enter(exit.room))return false;
    *previous+=svcGetSystemTick()-load_start;*physics_room=exit.room;
    if(ground && !scene_settle_step(p,jump))jump->airborne=true;
    *fall_reference=jump->airborne?campaign_transform(&exit,*fall_reference,false):p->position;
    return true;
}
typedef struct {u64 audio,room,contact,save,gyro,input;} SetupTiming;
typedef struct {
    unsigned room,frames,over_budget,worst_from;
    u64 total,worst,setup,simulation,prepare,draw;
    SetupTiming parts;
    RoomDrawTiming render;
} RoomTiming;
static void log_room_timing(const char *stage,const RoomTiming *t) {
    if(!log_file || !t->frames)return;
    const double ms=1000./SYSCLOCK_ARM11;
    PoseCacheStats cache=pose_bank_cache_stats();
    fprintf(log_file,"PERF stage=%s room=%u frames=%u mean_ms=%.2f worst_ms=%.2f over_20ms=%u "
            "worst_from=%u setup_ms=%.2f sim_ms=%.2f prepare_ms=%.2f draw_ms=%.2f "
            "audio_ms=%.2f room_ms=%.2f contact_ms=%.2f save_ms=%.2f gyro_ms=%.2f input_ms=%.2f "
            "gpu_wait_ms=%.2f skin_ms=%.2f effects_ms=%.2f commands_ms=%.2f gpu_end_ms=%.2f "
            "pose_reads=%llu pose_read_bytes=%llu pose_cache_bytes=%lu pose_page_frames=%u\n",
            stage,t->room,t->frames,t->total*ms/t->frames,t->worst*ms,t->over_budget,
            t->worst_from,t->setup*ms,t->simulation*ms,t->prepare*ms,t->draw*ms,
            t->parts.audio*ms,t->parts.room*ms,t->parts.contact*ms,t->parts.save*ms,t->parts.gyro*ms,t->parts.input*ms,
            t->render.wait*ms,t->render.skin*ms,t->render.effects*ms,t->render.commands*ms,t->render.finish*ms,
            (unsigned long long)cache.reads,(unsigned long long)cache.read_bytes,(unsigned long)cache.cache_bytes,cache.frames);
}
static bool camera_obstacle(Point start,Point dir,float length,Hit *hit){
    const EntityState *player=director.state;
    const Point *feet=player->room==campaign_room_id()?&player->position:NULL;
    return campaign_camera_trace(feet,start,dir,length,director.exits,hit);
}
static bool cinematic_obstacle(Point start,Point dir,float length,Hit *hit){
    bool wall=campaign_camera_trace(NULL,start,dir,length,director.exits,hit);
    return combat_camera_blocked(start,dir,wall?hit->distance:length,hit) || wall;
}
static bool death_camera(void){
    return !director.state[0].dead && director.path.path!=DIRECTOR_NONE && director.path.parented &&
           director.path.owner>0 && director.path.owner<director.count &&
           director.state[director.path.owner].dead && (director.def[director.path.owner].flags&4);
}
static Point death_camera_pivot(Point feet,float elapsed,float duration){
    // Frame the standing torso first, then lower the sightline as the body
    // settles. Follow the pose clock even when the camera runs in real time.
    float fall=fminf(1,elapsed/fmaxf(.1f,.75f*duration));
    feet.y+=1.02f-.59f*fall*fall*(3-2*fall);
    return feet;
}
static bool local_cast(const Player *player,const Camera *camera,const Point *subject,Enemy render[],unsigned *count) {
    Point pivot=player->position;pivot.y+=player->crouched?.91f:1.42f;
    bool follow=(director.controls || director.state[0].dead || director.skip_death_view) && director.state[0].room==campaign_room_id();
    const Point *feet=follow && (!death_camera() || director.skip_death_view)?&player->position:NULL;
    if(subject){pivot=*subject;follow=true;}
    // A DO camera retains its authored room while its animation can fly through
    // a portal. Resolve the eye from that camera's anchor, not Max's remote room.
    if(!follow && !director.controls && director.camera<director.count){
        pivot=director.def[director.camera].position;follow=true;
    }
    campaign_camera_room(feet,pivot,camera,follow?director.exits:NULL);
    campaign_update_moving_rooms();
    float slope=cast_slope(director.state[0].dead?1.f:presentation_value(presentation.fov));
    int8_t views[CAMPAIGN_VIEWS]={0};
    float distance[CAST_SLOTS];const char *names[CAST_SLOTS];unsigned n=0;
    for(unsigned i=1;i<director.count;i++) {
        const EntityDef *def=director.def+i;const EntityState *e=director.state+i;
        if(!(def->flags&4) || !e->enabled)continue;
        const char *model=director_text(def->model);
        if(!strcmp(model,"rat") || !strcmp(model,"invisible"))continue;
        for(unsigned portal=campaign_first_view(e->room);portal!=255;portal=campaign_next_view(portal)){
            if(!campaign_view_enabled(portal,director.exits))continue;
            Player body=actors[i].body;
            // The prologue nursery places the baby 15.5 cm above the bedding.
            if(!strcmp(model,"dead_baby") && !strcmp(director_text(def->name),"::babys_room::character 00"))
                body.position.y-=.155f;
            if(!campaign_placement(e->room,portal,&body))continue;
            float dx=body.position.x-camera->eye.x,dy=body.position.y+.9f-camera->eye.y,dz=body.position.z-camera->eye.z;
            float depth=dx*camera->forward.x+dy*camera->forward.y+dz*camera->forward.z;
            float side=dx*camera->right.x+dy*camera->right.y+dz*camera->right.z;
            float height=dx*camera->up.x+dy*camera->up.y+dz*camera->up.z;
            if(!cast_in_view(depth,side,height,slope))continue;
            // A room may be reachable through several different openings.
            // Skin its cast only on paths that can actually get a stencil.
            // Bodies straddling a doorway use the parent's stencil instead.
            if(portal && director.controls && !director.state[0].dead){
                if(!views[portal])views[portal]=campaign_cast_view(portal,camera,slope)?1:-1;
                if(views[portal]<0 && campaign_body_view(portal,e->position,body.crouched)==portal)continue;
            }
            float d=dx*dx+dy*dy+dz*dz;unsigned k=0;while(k<n && distance[k]<=d)k++;
            if(k>=CAST_SLOTS)continue;
            if(n<CAST_SLOTS)n++;
            for(unsigned j=n-1;j>k;j--){actor_ids[j]=actor_ids[j-1];distance[j]=distance[j-1];names[j]=names[j-1];render[j]=render[j-1];}
            actor_ids[k]=i;names[k]=model;distance[k]=d;render[k]=actors[i];render[k].body=body;render[k].portal=portal;
        }
    }
    for(unsigned i=0;i<n;i++)render[i].animation.slot=i+1;
    *count=n;return actor_cast(n,names,actor_ids);
}
static const char *weapon_mesh(int gun) {
    if(gun==DUAL_PISTOL) gun=PISTOL;
    if(gun==DUAL_INGRAM) gun=INGRAM;
    return guns[gun].id;
}
static void player_listener(unsigned room,const Player *p){
    Point ear=p->position;ear.y+=p->crouched?.91f:1.42f;
    bank_listener(room,ear,p->yaw);
}
// WEAPONANIM_SHOOT and WEAPONANIM_RELOAD events from the disc's weapon definitions.
typedef struct {const char *mesh;float delay;bool reload;} CaseEvent;
static const CaseEvent case_events[GUNS]={
    [PISTOL]={"case_9mm",1.f/30,false},[DUAL_PISTOL]={"case_9mm",1.f/30,false},
    [EAGLE]={"case_50cal",1.f/30,false},[PUMP]={"case_12ga",16.f/30,false},
    [SAWED]={"case_12ga",0,true},[INGRAM]={"case_9mm",0,false},
    [DUAL_INGRAM]={"case_9mm",0,false},[COMMANDO]={"case_300cal",0,false},
    [SNIPER]={"case_300cal",18.f/10,false},[M79]={"case_40mm",0,true}
};
typedef struct {
    Projectile shell;float delay,life,spin;
    int gun,side;
} Casing;
static Casing casings[24];
static PlatformContact casing_support[24];
static unsigned next_case;
static void eject_cases(unsigned owner,int gun,bool reload,unsigned count,int side){
    if(gun<0 || !case_events[gun].mesh || case_events[gun].reload!=reload)return;
    if(campaign_first_view(director.state[owner].room)==255)return;
    for(unsigned i=0;i<count;i++){
        unsigned index=next_case++%(sizeof casings/sizeof *casings);
        casing_support[index].prop=-1;
        casings[index]=(Casing){.shell={.owner=owner},.gun=gun,.delay=case_events[gun].delay,.life=4,
            .side=side,.spin=(float)(index%5+8)};
    }
}
static void tick_casings(float dt){
    for(unsigned i=0;i<sizeof casings/sizeof *casings;i++){
        Casing *b=casings+i;if(b->life<=0)continue;
        Projectile *p=&b->shell;
        if(!p->active){
            if(director.state[0].dead){b->life=0;continue;}
            b->delay-=dt;if(b->delay>0)continue;
            EntityState *e=director.state+p->owner;
            if(!e->enabled || e->dead || campaign_first_view(e->room)==255){b->life=0;continue;}
            float sn=sinf(e->yaw),cs=cosf(e->yaw),hand=.18f*b->side;
            p->room=e->room;p->position=(Point){e->position.x+.28f*sn+hand*cs,
                e->position.y+(campaign_actor_crouched(p->owner)?.90f:1.35f),e->position.z+.28f*cs-hand*sn};
            const char *name=b->gun==SAWED?"case_12ga_sawed":case_events[b->gun].mesh;
            if(!combat_eject_case(p,name,b->side,e->yaw)){b->life=0;continue;}
        }
        b->life-=dt;
        if(!p->resting)combat_tick_case(p,dt,director.state[0].dead);
    }
}
static void capture_casing_supports(void){
    for(unsigned i=0;i<sizeof casings/sizeof *casings;i++){
        Projectile *p=&casings[i].shell;
        int previous=casing_support[i].prop;casing_support[i]=(PlatformContact){.prop=-1};
        if(casings[i].life<=0 || !p->resting)continue;
        casing_support[i]=campaign_actor_support(p->room,p->position);
        if(previous>=0 && casing_support[i].prop<0 && !combat_supported(p))p->resting=false;
    }
}
static void ride_casings(float dt){
    for(unsigned i=0;i<sizeof casings/sizeof *casings;i++){
        Projectile *p=&casings[i].shell;PlatformContact c=casing_support[i];
        if(casings[i].life<=0 || !p->resting || c.prop<0)continue;
        const CampaignProp *support=campaign_props+c.prop;
        if(support->hidden || !support->solid || (support->collision_mask && !(support->collision_mask&SCENE_BODY))){p->resting=false;continue;}
        Point before=p->position;campaign_ride(c,&p->position);CampaignExit exit;
        if(dt>0)p->velocity=(Point){(p->position.x-before.x)/dt,(p->position.y-before.y)/dt,(p->position.z-before.z)/dt};
        if(campaign_actor_exit(p->room,before,p->position,&exit)){
            p->position=campaign_transform(&exit,p->position,false);
            p->velocity=campaign_transform(&exit,p->velocity,true);p->room=exit.room;
        }
    }
}
static void gun_sound(int gun,bool reload,unsigned owner,Point where,unsigned clip) {
    const char *name=weapon_mesh(gun);
    if(!reload && (gun==GRENADE || gun==MOLOTOV)) name="throwable";
    if(!reload && gun==DUAL_INGRAM) name="ingramdual";
    if(reload && gun==MOLOTOV) name="grenade";
    char key[48];snprintf(key,sizeof key,"%s_%s",reload?"reload":"shoot",name);
    if(pose_message_matches(clip,"a_play3dsound","weapons",key))return;
    if(owner)bank_scene_sound(owner,"weapons",key,where,reload,true);
    else bank_sound(0,"weapons",key);
}
static int held_weapon(unsigned instance) {
    if(!instance) return inventory.equipped;
    unsigned id=actor_ids[instance-1];
    return id>=director.count || director.state[id].dead?-1:find_gun(director_text(director.state[id].weapon));
}
typedef struct {
    bool ready,wounded,holstering,drawing;int gun,old_gun;unsigned skin,last_gait,clock_clip;float hp,yaw,clock,manual_turn,forward_travel,side_travel;
    uint8_t dive_direction;unsigned dive_getup;
    uint16_t dive[8],shoot_dive[8],medicine,scope,holster,death_action[2];
    uint16_t gait[CLIP_COUNT],shots[3],reload,turn[2],diagonal[4],land,hit,crouch_hit,getup[4],draw,use,jump[3];
    unsigned transient;float age;bool recovery;
    struct {unsigned clip;float time;} cursor[2];
    unsigned render_gait,render_action,weapon_track[2];
    float render_time,render_overlay,weapon_time[2],exchange_weight;
    bool whole,hidden,weapon_cued[2],skip_past,attack_events,previous_fire_paid;
    float pickup_retry;
    bool close_combat,rat,rat_started;RatTrack rat_track;float rat_time;
    const SkinRules *rules;
    const FireRate *fire_rate;
    ActorTimeline timeline;
    const char *weapon_effect[2]; // Runtime only; beyond the compatible save prefix.
    bool dodge_queued,corpse_checked;
    uint8_t death; // The death that gait[FALL] was chosen for.
    CorpseTilt tilt;Player tilted;bool tilt_done;
    bool lies;Point lying[2]; // feet and neck of a dead or posed body, from its origin

} MotionStyle;
static MotionStyle *styles;
static Jump *motion_jump;
static Effects *motion_effects;
static const Camera *motion_camera;
static unsigned pending_jump;
static bool dodge_block,reticle_visible=true;
static float dodge_scale=1,dodge_target=1,dodge_fade;
static float controlled_scale,music_mix,heartbeat,camera_pose_offset;
static void refill_player(int gun){
    if(gun<0)return;
    Stock *stock=inventory.stock+gun,*pool=ammo_pool(gun);
    unsigned fill=guns[gun].capacity-stock->rounds;
    if(gun==PUMP && fill>1)fill=1;
    if(!infinite_rounds(gun)){if(fill>pool->reserve)fill=pool->reserve;pool->reserve-=fill;}
    stock->rounds+=fill;hud_dirty=true;
}
bool campaign_reticle_visible(void){return reticle_visible;}
static bool attacking(Clip action){
    return action==FIRE || action==THROW_ITEM || action==SWING;
}
static const char *const weapon_targets[]={"righthandweapon","lefthandweapon"};
static void release_round(unsigned id,int gun,int side,bool quiet){
    EntityState *e=director.state+id;
    if(!e->enabled || e->dead || !motion_effects || combat_waits_for_target(id))return;
    const Player *body=id?&actors[id].body:motion_player;
    Point eye=body->position;eye.y+=styles[id].rat?.13f:body->crouched?.91f:id?1.35f:1.42f;
    Camera aim;
    Point muzzle;
    if(id){
        float sn=sinf(body->yaw),cs=cosf(body->yaw),h=cosf(body->pitch),v=sinf(body->pitch);
        aim=(Camera){.eye=eye,.forward={sn*h,v,cs*h},.right={cs,0,-sn},.up={-sn*v,h,-cs*v}};
        muzzle=(Point){eye.x+.24f*aim.forward.x,eye.y+.24f*v,eye.z+.24f*aim.forward.z};
    }else{
        Point offset={0};if(gun>=0)item_weapon_effect(weapon_mesh(gun),&offset);
        aim=*motion_camera;muzzle=actor_hand_point(body,motion_player_animation,side<0,offset);
    }
    if(id && (gun==DUAL_PISTOL || gun==DUAL_INGRAM)){
        muzzle.x+=side*.18f*aim.right.x;muzzle.z+=side*.18f*aim.right.z;
    }
    bool melee=gun<0 || !guns[gun].capacity;
    if(!melee){
        if(id){if(!arsenals[id]->rounds[gun])return;arsenals[id]->rounds[gun]--;}
        else{if(!inventory.stock[gun].rounds)return;inventory.stock[gun].rounds--;hud_dirty=true;}
        eject_cases(id,gun,false,1,side);
        if(!quiet && gun!=GRENADE && gun!=MOLOTOV)light_shot(e->room,muzzle,aim.forward);
        unsigned hand=side<0;
        MotionStyle *style=styles+id;
        const char *effect=quiet?NULL:item_weapon_effect(weapon_mesh(gun),NULL);
        if(effect && effect[0] && !pose_has_target_event(style->shots[0],weapon_targets[hand],"ps_starteffect"))
            style->weapon_effect[hand]=effect;
    }
    if(gun==BAT || gun==PIPE){
        Point origin,axes[3];const Animation *a=id?&actors[id].animation:motion_player_animation;
        if(actor_projectile_frame(body,a,gun==PIPE?"neck":"head",&origin,axes))
            combat_launch_attached(gun_round[gun],id,e->room,origin,axes);
    }else if(gun==GRENADE || gun==MOLOTOV || gun==M79)
        combat_launch(gun==M79?"bullet_m79":guns[gun].id,id,e->room,muzzle,aim.forward);
    else if(gun==PUMP || gun==SAWED || gun==JACKHAMMER){
        const char *group=gun==PUMP?"bullet_pumpshotgun_group":gun==SAWED?"bullet_sawedshotgun_group":"bullet_jackhammer_group";
        combat_hitscan(id,e->room,&aim,eye,muzzle,2,guns[gun].damage,100,gun_round[gun],motion_effects);
        combat_hitscan(id,e->room,&aim,eye,muzzle,2,guns[gun].damage,100,group,motion_effects);
        combat_hitscan(id,e->room,&aim,eye,muzzle,1,guns[gun].damage,100,"bullet_shotgun_straight",motion_effects);
    }else{
        unsigned pellets=(gun<0 || gun==DUAL_PISTOL || gun==DUAL_INGRAM)?1:guns[gun].pellets;
        combat_hitscan(id,e->room,&aim,eye,muzzle,pellets,gun<0?5:guns[gun].damage,
                       melee?(id?1.7f:1.8f):100.f,gun<0?NULL:(quiet && (gun==INGRAM || gun==DUAL_INGRAM))?"bullet_ingram_noeffects":gun_round[gun],motion_effects);
    }
    if(gun>=0)gun_sound(gun,false,id,muzzle,styles[id].shots[0]);
}
static void frame_message(unsigned id,const char *target,const char *op,const char *const *args,unsigned n);
static float animation_logical_time(const AnimationTimeline *t);
static void begin_attack(unsigned id,Animation *animation,int gun,float late){
    MotionStyle *s=styles+id;
    bool melee=gun<0 || !guns[gun].capacity;
    visuals[id].default_weapon=false;
    if(attacking(animation->action) && s->cursor[1].clip==s->shots[0]){
        s->attack_events=true;
        // A repeat can fall between two rendered frames. Events after that
        // instant belong to the replacement attack, not the outgoing tail.
        float end=fmaxf(0,animation->action_time-late);
        if(s->timeline.active && s->timeline.source[0]==s->shots[0]){
            AnimationTimeline clock=s->timeline.layer[0];
            // Stop at the replacement's real source time, including entry delay
            // and mode-0 restart. Simulation age includes time spent blending in.
            animation_step(&clock,fmaxf(0,animation->action_time-s->timeline.input[0]-late));
            end=animation_logical_time(&clock);
        }
        pose_events(id,s->shots[0],s->cursor[1].time,end,frame_message);
        s->attack_events=false;
    }
    s->cursor[1].clip=0;s->previous_fire_paid=false;
    actor_action(animation,melee?SWING:(gun==GRENADE || gun==MOLOTOV)?THROW_ITEM:FIRE);
    // A few NPC skins and the resident fallback have no weapon-event channel.
    bool authored=melee?(gun>=0 && pose_message_matches(s->shots[0],"p_createprojectiletobone",gun_round[gun],NULL)):
        pose_has_event(s->shots[0],"ws_animateshooting");
    if(!authored)release_round(id,gun,1,false);
}
static void play_effect_camera(const char *name,bool parented){
    if(director.path.path!=DIRECTOR_NONE)return;
    int path=camera_path_id(name);
    if(path>=0)director.path=(CameraPath){.path=path,.key=DIRECTOR_NONE,.owner=0,.parented=parented};
}
static void frame_message(unsigned id,const char *target,const char *op,const char *const *args,unsigned n){
    MotionStyle *s=styles+id;EntityState *e=director.state+id;
    bool on=!strcmp(args[0],"true") || atoi(args[0])!=0;
    int gun=s->gun;
    if(!strcmp(op,"c_reload")){
        if(gun>=0){if(id)refill_npc(arsenals[id],gun);else refill_player(gun);}
    }else if(!strcmp(op,"c_setdodgeimmortal")){if(!id)director.dodge_immortal=on;}
    else if(!strcmp(op,"gm_enablebullettimeblock")){if(!id)dodge_block=on;}
    else if(!strcmp(op,"gm_enablebullettime")){if(!id && !on){inventory.slow=false;hud_dirty=true;}}
    else if(!strcmp(op,"gm_changegamespeed")){if(!id){dodge_target=strtof(args[0],NULL);dodge_fade=strtof(args[1],NULL);if(!dodge_fade)dodge_scale=dodge_target;}}
    else if(!strcmp(op,"c_enableprojectilecollisions")){if(id)e->pass_projectiles=!on;else director.dodge_pass_projectiles=!on;}
    else if(!strcmp(op,"c_displaycrosshair")){if(!id)reticle_visible=on;}
    else if(!strcmp(op,"c_addhealth")){
        if(!e->dead && (id || !s->medicine || s->transient!=s->medicine))
            director_set_health(id,fminf(id?director.def[id].max_health:maximum_health(),e->hp+strtof(args[0],NULL)));
    }else if(!strcmp(op,"c_jump")){
        Jump *jump=id?&visuals[id].jump:motion_jump;
        bool jumping=id?visuals[id].dodge_remaining>0:(pending_jump || inventory.dodge_time>0);
        float speed=strtof(args[0],NULL);
        if(jump && jumping && !jump->airborne && speed>0 && isfinite(speed)){
            *jump=(Jump){.velocity=speed,.airborne=true};
            if(id)launch_npc_dodge(id);else pending_jump=0;
        }
    }else if(!strcmp(op,"ws_hide"))s->hidden=on;
    else if(!strcmp(op,"ps_starteffect") && n && (!strcmp(target,weapon_targets[0]) || !strcmp(target,weapon_targets[1]))){
        // A cue addressed to a weapon uses its socket, and can fall on a
        // different frame from the ammunition and projectile event.
        s->weapon_effect[!strcmp(target,weapon_targets[1])]=args[0];
    }else if(!strcmp(op,"ws_animate") || !strcmp(op,"ws_animateshooting")){
        unsigned hand=!strcmp(target,weapon_targets[1]);
        s->weapon_track[hand]=strstr(args[0],"reload")?2:strstr(args[0],"shoot")?1:0;
        s->weapon_cued[hand]=true;s->weapon_time[hand]=0;
        if(s->attack_events && !s->previous_fire_paid && !strcmp(op,"ws_animateshooting"))
            release_round(id,gun,hand?-1:1,strstr(args[0],"_noeffects")!=NULL);
    }else if(!strcmp(op,"cam_animateinplace") || !strcmp(op,"cam_animateplayerparented")){
        if(!id)play_effect_camera(args[0],!strcmp(op,"cam_animateplayerparented"));
    }else if(!strcmp(op,"p_createprojectiletobone")){
        // Footstep projectiles select a sound from the surface under the foot.
        if(!strncmp(args[0],"dummy_footstep",14)){
            float offset=!strcmp(args[2],"foot-l")?-.13f:!strcmp(args[2],"foot-r")?.13f:0;
            Point feet=e->position;feet.x+=cosf(e->yaw)*offset;feet.z-=sinf(e->yaw)*offset;
            if(offset)campaign_bone_frame(id,args[2],&feet,NULL,NULL);
            combat_footstep(args[0],id,e->room,feet,motion_effects);return;
        }
        if(!strncmp(args[0],"bullet_",7)){
            if(s->attack_events && !s->previous_fire_paid && (gun==BAT || gun==PIPE) && !strcmp(gun_round[gun],args[0]))
                release_round(id,gun,1,false);
            return;
        }
        const Player *body=id?&actors[id].body:motion_player;const Animation *a=id?&actors[id].animation:motion_player_animation;
        Point pos,axes[3];
        if(body && a && actor_projectile_frame(body,a,args[2],&pos,axes))
            for(int i=0;i<atoi(args[1]);i++)combat_launch_attached(args[0],id,e->room,pos,axes);
    }else action(id,op,args,n);
}
static void advance_cues(MotionStyle *s,unsigned id,unsigned layer,unsigned clip,float time,bool looping){
    unsigned prev=s->cursor[layer].clip;float start=s->cursor[layer].time;
    if(s->skip_past && !(layer==1 && s->attack_events && prev==clip && clip)){s->cursor[layer].clip=clip;s->cursor[layer].time=time;return;}
    if(clip!=prev)start=-1;
    if(clip)pose_events_advance(id,clip,start,time,looping,frame_message);
    s->cursor[layer].clip=clip;s->cursor[layer].time=time;
}
static unsigned variant(unsigned skin,const char *action,bool heavy,bool wounded){
    char key[64];unsigned clip=0;
    if(wounded){
        snprintf(key,sizeof key,heavy?"w_2_%s":"w_%s",action);
        clip=pose_motion_action(skin,key);
    }
    if(!clip && heavy){snprintf(key,sizeof key,"2_%s",action);clip=pose_motion_action(skin,key);}
    return clip?clip:pose_motion_action(skin,action);
}
static unsigned equipment_clip(unsigned skin,const char *weapon,unsigned index){
    static const char *const action[]={"shoot","shootlow","shoothigh","reload"};
    char key[64];snprintf(key,sizeof key,"%s%s",action[index],weapon);
    return pose_motion_action(skin,key);
}
static void configure_death(MotionStyle *s,unsigned id,bool heavy){
    static const char *const action[DEATH_KINDS]={NULL,"randomdeath1","randomdeath2","randomdeath3","randomdeath4",
        "shotgundeath","shotgundeath2","burningdeath","burningdeath2","grenadedeath","fallingdeath"};
    unsigned kind=director_death(director.state+id),clip=0;
    if(kind)clip=variant(s->skin,action[kind],heavy,s->wounded);
    if(!clip){
        char death[24];snprintf(death,sizeof death,"randomdeath%u",1+id%4);
        clip=variant(s->skin,death,heavy,s->wounded);
    }
    s->gait[FALL]=clip;s->death=kind;
}
static void configure_motion(MotionStyle *s,unsigned id,int gun){
    const EntityState *e=director.state+id;
    bool wounded=e->wounded || e->force_wounded;
    if(s->drawing && gun!=s->gun && !e->dead)return; // Finish drawing before holstering the next selection.
    if(s->ready && s->gun==gun && s->wounded==wounded)return;
    bool switching=s->ready && gun!=s->gun;
    int outgoing=s->holstering?s->old_gun:s->gun;
    const char *model=director_text(director.def[id].model);
    s->rat=!strcmp(model,"rat");
    if(id && switching && attacking(actors[id].animation.action))actors[id].animation.action=IDLE;
    s->skin=pose_bank_skin(model);s->gun=gun;s->wounded=wounded;
    const char *weapon=gun>=0?guns[gun].id:"empty";
    s->rules=pose_skin_rules(s->skin);s->fire_rate=pose_fire_rate(weapon);
    bool heavy=pose_bank_two_handed(weapon);
    const char *const gait[]={"stand","walk","run","walkbackward","strafeleft","straferight"};
    for(unsigned i=0;i<sizeof gait/sizeof *gait;i++)s->gait[i]=variant(s->skin,gait[i],heavy,wounded);
    s->gait[CROUCH_IDLE]=variant(s->skin,"crouch",heavy,wounded);
    s->gait[JUMP]=variant(s->skin,"jump",heavy,wounded);
    configure_death(s,id,heavy);
    s->death_action[0]=pose_motion_action(s->skin,"customdeath1");
    s->death_action[1]=pose_motion_action(s->skin,"customdeath2");
    const char *const directions[]={"forward","backward","left","right","backwardleft","backwardright","forwardleft","forwardright"};
    for(unsigned i=0;i<8;i++){
        char key[48];snprintf(key,sizeof key,"dodge%s",directions[i]);s->dive[i]=variant(s->skin,key,heavy,wounded);
        snprintf(key,sizeof key,"shootdodge%s",directions[i]);s->shoot_dive[i]=variant(s->skin,key,heavy,wounded);
    }
    s->medicine=pose_motion_action(s->skin,"shootpainkiller");
    s->scope=pose_motion_action(s->skin,"modeswitchsniper");
    s->holster=variant(s->skin,"holsterweapon",outgoing>=0 && pose_bank_two_handed(guns[outgoing].id),wounded);
    for(unsigned i=0;i<3;i++)s->shots[i]=equipment_clip(s->skin,weapon,i);
    s->reload=equipment_clip(s->skin,weapon,3);
    s->land=variant(s->skin,"land",heavy,wounded);s->use=variant(s->skin,"use",heavy,wounded);
    s->hit=variant(s->skin,"getdamage",heavy,wounded);s->crouch_hit=variant(s->skin,"getdamagecrouched",heavy,wounded);
    s->draw=variant(s->skin,"getweapon",heavy,wounded);
    const char *diag[]={"backwardleft","backwardright","forwardleft","forwardright"};
    const char *up[]={"shootdodgeforward_getup","shootdodgebackward_getup","shootdodgeleft_getup","shootdodgeright_getup"};
    for(unsigned i=0;i<4;i++){s->diagonal[i]=variant(s->skin,diag[i],heavy,wounded);s->getup[i]=variant(s->skin,up[i],heavy,wounded);}
    s->turn[0]=variant(s->skin,"turnleft",heavy,wounded);s->turn[1]=variant(s->skin,"turnright",heavy,wounded);
    s->jump[0]=variant(s->skin,"jumpforwardleft",heavy,wounded);s->jump[1]=variant(s->skin,"jumpforward",heavy,wounded);
    s->jump[2]=variant(s->skin,"jumpforwardright",heavy,wounded);
    if(!s->ready){s->hp=e->hp;s->yaw=e->yaw;s->ready=true;}
    if(switching){
        if(s->holstering)return; // Retarget the draw without rewinding the outgoing hand.
        s->old_gun=outgoing;s->holstering=outgoing>=0 && s->holster;
        s->drawing=!s->holstering && gun>=0 && s->draw;
        s->age=0;s->recovery=false;s->transient=s->holstering?s->holster:s->drawing?s->draw:0;
        if(!id && s->holstering){inventory.slow=false;hud_dirty=true;}
    }
}
static unsigned npc_dodge_clip(const MotionStyle *s,Clip direction,bool firing){
    if(direction<DODGE_FORWARD || direction>DODGE_RIGHT)return 0;
    unsigned index=direction-DODGE_FORWARD;
    return firing?s->shoot_dive[index]:s->dive[index];
}
static void reset_teleport_motion(unsigned id){
    ActorExtra *extra=visuals+id;
    extra->jump=(Jump){0};extra->air_velocity=(HorizontalVelocity){0};
    // A script may place the double at its launch point after issuing
    // SingleDodge in the same event. A stunt already in motion ends here.
    if(!styles[id].dodge_queued)extra->dodge_remaining=0;
}
static Point dodge_step(Clip direction,float yaw,float distance){
    float side=direction==DODGE_LEFT?-1:direction==DODGE_RIGHT?1:0;
    float front=direction==DODGE_FORWARD?1:direction==DODGE_BACKWARD?-1:0;
    float sn=sinf(yaw),cs=cosf(yaw);
    return (Point){(side*cs+front*sn)*distance,0,(front*cs-side*sn)*distance};
}
static float npc_dodge_speed(unsigned id){
    const ActorExtra *extra=visuals+id;
    unsigned clip=npc_dodge_clip(styles+id,extra->dodge,extra->shoot_dodge);
    float seconds=pose_bank_duration(clip),travel=pose_stride(clip);
    return seconds>0 && travel>0?travel/seconds:3.4f;
}
static void launch_npc_dodge(unsigned id){
    ActorExtra *extra=visuals+id;
    const char *skin=director_text(director.def[id].model);
    // The Xbox humanoid NPC skins have AirborneSpeed 1.5. Scripted stand-ins
    // using Max's skins inherit his steering speed; the invisible skin has none.
    float steering=!strcmp(skin,"invisible")?0:!strcmp(skin,"young_max_payne")?3.f:!strcmp(skin,"max_payne")?2.5f:1.5f;
    Point velocity=dodge_step(extra->dodge,director.state[id].yaw,npc_dodge_speed(id)+steering);
    extra->air_velocity=(HorizontalVelocity){velocity.x,velocity.z};
}
static void start_npc_dodge(unsigned id,Clip direction,bool firing){
    ActorExtra *extra=visuals+id;
    MotionStyle *s=styles+id;
    configure_motion(s,id,find_gun(director_text(director.state[id].weapon)));
    unsigned clip=npc_dodge_clip(s,direction,firing);
    extra->dodge=direction;extra->shoot_dodge=firing;
    extra->dodge_remaining=clip?pose_bank_duration(clip):actor_duration(direction);
    s->dodge_queued=true;
    if(!firing && attacking(actors[id].animation.action)){
        actor_action(&actors[id].animation,IDLE);
        s->cursor[1].clip=0;
        s->weapon_cued[0]=s->weapon_cued[1]=false;
    }
}
static void aiming_motion(unsigned slot,unsigned id,const Player *body,const Camera *view){
    const MotionStyle *s=styles+id;
    float sn=sinf(body->yaw),cs=cosf(body->yaw),y=body->crouched?.91f:id?1.35f:1.42f;
    Point target={0,y+100*sinf(body->pitch),100*cosf(body->pitch)};
    if(view){
        float x=view->eye.x+100*view->forward.x-body->position.x;
        float z=view->eye.z+100*view->forward.z-body->position.z;
        target=(Point){x*cs-z*sn,view->eye.y+100*view->forward.y-body->position.y,x*sn+z*cs};
    }
    const unsigned actions[3]={s->shots[0],s->shots[1],s->shots[2]};
    actor_aim(slot,actions,target,s->gun>=0 && guns[s->gun].capacity && s->gun!=GRENADE && s->gun!=MOLOTOV);
}
static unsigned weapon_clip(const MotionStyle *s,Clip state,float pitch){
    if(state==RELOAD)return s->reload;
    if(!attacking(state))return 0;
    (void)pitch; // The actor blends neutral/low/high continuously; events retain this action.
    return s->shots[0];
}
// actor_step advances seconds even when the resident fallback has ended.
// Keep the authored action alive until its own clock reaches the last frame.
static void finish_weapon_step(unsigned id,Animation *a,Clip previous){
    MotionStyle *s=styles+id;unsigned clip=weapon_clip(s,previous,0);
    if(!clip)return;
    float seconds=pose_bank_duration(clip);
    const AnimationTimeline *clock=s->timeline.layer;
    bool scheduled=s->timeline.active && clock->clip==clip;
    if(previous==RELOAD && pose_bank_loops(clip)){
        int gun=s->gun;
        bool needs_rounds=gun>=0 && (id?arsenals[id]->rounds[gun]:inventory.stock[gun].rounds)<guns[gun].capacity &&
            (id?npc_has_spare(arsenals[id],gun):spare_rounds(gun));
        // Pump reload is one authored shell cycle. Repeat only while it can
        // transfer another shell, then finish the current cycle before leaving.
        float step=scheduled?fmaxf(0,a->action_time-s->timeline.input[0]):0;
        if(needs_rounds || (scheduled && (clock->stage==1 || clock->current.time+step<seconds))){
            a->action=previous;return;
        }
    }else
    if(scheduled?(clock->stage==1 || clock->current.time<seconds):a->action_time<seconds){a->action=previous;return;}
    if(s->cursor[1].clip==clip){
        s->attack_events=attacking(previous);
        pose_events(id,clip,s->cursor[1].time,seconds,frame_message);
        s->attack_events=false;
    }
    a->action=IDLE;
}
// The original event channel waits through mode-0 entry, then restarts at zero.
static float animation_logical_time(const AnimationTimeline *t){
    return t->stage==1?t->current.time-t->current.origin-t->seconds:t->current.time;
}
static void motion_timeline(MotionStyle *s,const Animation *a,unsigned gait,unsigned action,unsigned secondary,bool whole,float dt,float gait_dt,float *gait_time,float *action_time){
    ActorTimeline *t=&s->timeline;
    unsigned lower=a->scripted?a->scripted:secondary?s->shoot_dive[0]:gait;
    unsigned upper=a->scripted?a->scripted:whole || secondary || a->gait==JUMP || a->gait==FALL?lower:action?action:lower;
    unsigned requested[2]={upper,lower};float supplied[2]={*action_time,*gait_time};
    if(a->scripted)supplied[0]=supplied[1]=a->script_time;
    else if(upper==lower)supplied[0]=supplied[1];
    float delta[2]={gait_dt,gait_dt};
    if(action && upper==action && t->source[0]==upper && supplied[0]>=t->input[0])delta[0]=supplied[0]-t->input[0];
    bool initialized=t->active,separated=t->source[0]!=t->source[1];
    // Follow the requested lower clip before either layer takes this tick.
    // Copying its advanced time makes the torso lead by a frame after an action.
    AnimationTimeline lower_entry=t->layer[1];
    for(int layer=1;layer>=0;layer--){
        unsigned clip=requested[layer];if(!clip)continue;
        AnimationSource source={clip,pose_bank_duration(clip),pose_bank_loops(clip)?pose_bank_loop_start(clip):pose_bank_duration(clip)};
        if(!(source.end>0))continue;
        AnimationTimeline *clock=t->layer+layer;
        bool restart=initialized && clip==t->source[layer] && supplied[layer]+.00001f<t->input[layer] &&
            ((a->scripted && !pose_bank_loops(clip)) || (layer==0 && action==clip));
        if(!initialized || !clock->clip){
            clock->weight=1;animation_set(clock,source,fmaxf(0,supplied[layer]));clock->generation++;
            if(layer)lower_entry=*clock;
            t->sample[layer]=animation_evaluation(clock);
        }else{
            bool change=clock->clip!=clip || restart;
            if(change){
                unsigned mode=restart?4:pose_transition_mode(clock->clip,clip);
                if(a->gait==FALL)mode=4; // All original death entries have a zero transition time.
                if(!layer && upper==lower && separated && !whole && !secondary && !a->scripted)mode=5;
                // A scripted pose can return mid-clip after a walk. Its frame
                // messages have already advanced on the director's clock.
                float start=(a->scripted || restart)?fmaxf(0,supplied[layer]):0;
                animation_request(clock,source,mode,start,pose_transition_rule(clip)->seconds,&lower_entry);
                if(layer==1 && (mode==2 || mode==3)){
                    s->cursor[0].clip=secondary?s->shoot_dive[0]:gait;
                    s->cursor[0].time=clock->current.time;
                }
            }
            float step=change && (a->scripted || (!layer && action==upper))?0:delta[layer];
            if(layer)lower_entry=*clock;
            t->sample[layer]=a->scripted && !change?
                animation_script_step(clock,supplied[layer],dt):animation_step(clock,step);
        }
        t->source[layer]=clip;t->input[layer]=supplied[layer];
    }
    bool aiming=action && upper==action && action==s->shots[0] && !whole && !secondary && !a->scripted;
    if(!aiming)t->aim_age=0;
    t->aim_weight=aiming?fminf(1,t->aim_age/.08f):0;
    if(aiming)t->aim_age=fminf(.08f,t->aim_age+dt);
    t->aiming=aiming;t->active=true;
    *gait_time=t->sample[1].time;*action_time=t->sample[0].time;
}
static float player_run_speed(MotionStyle *s,float forward,float side,float dt){
    Clip state=retail_locomotion(forward,side,false,1,true);
    unsigned clip=s->gait[state];
    if(fabsf(side)>.22f*hypotf(forward,side) && fabsf(forward)>.22f*hypotf(forward,side)){
        unsigned diagonal=s->diagonal[(forward>0?2:0)+(side>0)];if(diagonal)clip=diagonal;
    }
    float distance=pose_stride(clip),duration=pose_bank_duration(clip);
    float speed=duration>0?distance/duration:0;
    if(!s->timeline.active || !s->timeline.layer[1].clip || duration<=0)return speed;
    // Xbox locomotion travel uses the live source weights: a captured pose has
    // no travel. In particular, Stand -> Run ramps over the authored 0.3 s.
    AnimationTimeline clock=s->timeline.layer[1];
    if(clock.clip!=clip){
        AnimationSource source={clip,duration,pose_bank_loops(clip)?pose_bank_loop_start(clip):duration};
        animation_request(&clock,source,pose_transition_mode(clock.clip,clip),0,pose_transition_rule(clip)->seconds,NULL);
    }
    AnimationEvaluation sample=animation_step(&clock,dt);
    float previous_duration=pose_bank_duration(sample.previous_clip);
    float previous_speed=previous_duration>0?pose_stride(sample.previous_clip)/previous_duration:0;
    return speed*sample.current+previous_speed*sample.previous;
}
typedef enum { MOTION_NONE, MOTION_USE, MOTION_MEDICINE, MOTION_SCOPE } MotionEvent;
static void rat_motion(MotionStyle *s,unsigned id,const Animation *a,const Player *p,float forward,float side,float dt){
    RatTrack track=RAT_STAND;
    float turn=remainderf(p->yaw-s->yaw,6.2831853f);s->yaw=p->yaw;
    if(director.state[id].dead)track=id%2?RAT_DEATH_A:RAT_DEATH_B;
    else if(attacking(a->action))track=p->pitch>.34f?RAT_SHOOT_UP:p->pitch<-.34f?RAT_SHOOT_DOWN:RAT_SHOOT;
    else if(fabsf(side)>.22f*hypotf(forward,side)){
        if(forward>fabsf(side)*.22f)track=side<0?RAT_FORWARD_LEFT:RAT_FORWARD_RIGHT;
        else track=side<0?RAT_LEFT:RAT_RIGHT;
    }else if(a->gait==RUN || a->gait==JUMP)track=RAT_RUN;
    else if(a->gait==WALK || a->gait==BACKPEDAL)track=RAT_WALK;
    else if(fabsf(turn)>.001f)track=turn>0?RAT_TURN_RIGHT:RAT_TURN_LEFT;
    float duration=item_rat_duration(track);
    if(duration<=0)return;
    bool entry=!s->rat_started || track!=s->rat_track;
    bool dead=track==RAT_DEATH_A || track==RAT_DEATH_B;
    float from=entry?-.001f:s->rat_time,to=(entry?0:s->rat_time)+dt;
    if(entry && dead){
        Point torso=p->position;torso.y+=.12f;
        combat_launch("blood_dummy",id,director.state[id].room,torso,(Point){0,-1,0});
    }
    float cue=dead?10.f/30:track==RAT_STAND?40.f/30:0;
    const char *sound=dead?"rat_death":track==RAT_STAND?"rat_idle":track==RAT_RUN?"rat_run":track==RAT_WALK?"rat_walk":NULL;
    if(!dead && to>=duration){
        if(sound && from<cue && cue<duration && cue>fmodf(to,duration))
            bank_scene_sound(id,"characters",sound,p->position,true,true);
        from=-.001f;to=fmodf(to,duration);
    }
    if(sound && from<cue && to>=cue)bank_scene_sound(id,"characters",sound,p->position,true,true);
    s->rat_started=true;s->rat_track=track;s->rat_time=fminf(to,duration);
}
static void retail_motion(unsigned slot,unsigned id,const Animation *a,const Player *p,int gun,float dt,float forward,float side,MotionEvent interaction){
    MotionStyle *s=styles+id;configure_motion(s,id,gun);
    if(s->rat){rat_motion(s,id,a,p,forward,side,dt);return;}
    unsigned gait=s->gait[a->gait],action=0,event=0,secondary=0;float direction_weight=0,gait_dt=dt;
    float duration=actor_duration(a->gait),phase=duration>0?a->gait_time/duration:0;
    float turn=id?remainderf(p->yaw-s->yaw,6.2831853f):s->manual_turn;s->yaw=p->yaw;
    if(id && a->gait==IDLE && fabsf(turn)>.001f && s->turn[turn>0]){
        gait=s->turn[turn>0];
    }else if(a->gait>=WALK && a->gait<=STRAFE_RIGHT && fabsf(side)>.22f*hypotf(forward,side) && fabsf(forward)>.22f*hypotf(forward,side)){
        unsigned diagonal=s->diagonal[(forward>0?2:0)+(side>0)];if(diagonal)gait=diagonal;
    }else if(a->gait==JUMP && forward>.0001f){
        unsigned jumping=s->jump[side<-.3f*forward?0:side>.3f*forward?2:1];if(jumping)gait=jumping;
    }
    if(!id && a->gait==JUMP){
        if(pending_jump)gait=pending_jump;
        else if(s->last_gait==JUMP && s->clock_clip)gait=s->clock_clip;
    }
    bool diving=a->gait>=DODGE_FORWARD && a->gait<=DODGE_RIGHT;
    if(diving){
        if(id && (unsigned)a->gait!=s->last_gait){
            s->dive_direction=a->gait-DODGE_FORWARD;

        }
        gait=(id==0 || visuals[id].shoot_dodge)?s->shoot_dive[s->dive_direction]:s->dive[s->dive_direction];
        if(!id){
            float travel_yaw=atan2f(inventory.dodge_x,inventory.dodge_z);
            DodgeBlend blend=dodge_animation_blend(travel_yaw,p->yaw);
            unsigned first=s->shoot_dive[blend.first],second=s->shoot_dive[blend.second];
            if(first && second){gait=first;secondary=second;direction_weight=blend.weight;}
            s->dive_getup=dodge_animation_getup(blend.angle);
        }
    }
    if(s->last_gait==JUMP && a->gait!=JUMP)event=s->land;
    if(s->last_gait>=DODGE_FORWARD && s->last_gait<=DODGE_RIGHT && a->gait!=s->last_gait){
        if(!id)s->dive_getup=dodge_animation_getup(dodge_animation_blend(atan2f(inventory.dodge_x,inventory.dodge_z),p->yaw).angle);
        // Ordinary NPC rolls already contain their recovery frames.
        if(!id || visuals[id].shoot_dodge)event=s->getup[id?s->last_gait-DODGE_FORWARD:s->dive_getup];
    }
    if(interaction==MOTION_USE)event=s->use;
    if(interaction==MOTION_MEDICINE)event=s->medicine;
    if(interaction==MOTION_SCOPE)event=s->scope;
    bool playing_hit=s->transient && (s->transient==s->hit || s->transient==s->crouch_hit);
    if(!playing_hit && !director.state[id].dead && director.state[id].hp<s->hp)event=p->crouched?s->crouch_hit:s->hit;
    s->hp=director.state[id].hp;s->last_gait=a->gait;
    if(event){
        s->holstering=s->drawing=false;s->transient=event;s->age=0;
        s->recovery=event==s->land || event==s->getup[0] || event==s->getup[1] ||
                    event==s->getup[2] || event==s->getup[3];
    }
    if(diving || a->gait==JUMP){s->transient=0;s->holstering=s->drawing=false;}
    bool whole_body=false;
    float overlay_time=0;
    s->exchange_weight=-1;
    float time=phase*pose_bank_duration(gait);
    if(s->clock_clip!=gait){s->clock_clip=gait;s->clock=0;}
    if(diving && gait)time=fminf(a->gait_time,pose_bank_duration(gait));
    if(gait && (a->gait==IDLE || a->gait==CROUCH_IDLE)){
        s->clock=pose_bank_wrap_time(gait,s->clock+dt);time=s->clock;
    }else if(gait && a->gait>=WALK && a->gait<=STRAFE_RIGHT){
        float travel=pose_stride(gait),duration=pose_bank_duration(gait);
        float step=travel>0?hypotf(forward,side)*duration/travel:dt;
        s->clock=pose_bank_wrap_time(gait,s->clock+step);time=s->clock;gait_dt=id?step:dt;
    }else if(a->gait==FALL){
        time=fminf(a->gait_time,pose_bank_duration(gait));
    }
    if(s->transient && !director.state[id].dead){
        s->age+=dt;
        if(s->age>=pose_bank_duration(s->transient)){
            // The last source-frame message can fall between two renders.
            // Drain whichever layer owned this transient before discarding it.
            for(unsigned layer=0;layer<2;layer++)if(s->cursor[layer].clip==s->transient){
                float end=pose_bank_duration(s->transient);
                pose_events(id,s->transient,s->cursor[layer].time,end,frame_message);
                s->cursor[layer].time=end;
            }
            s->age-=pose_bank_duration(s->transient);
            s->drawing=s->holstering && s->gun>=0 && s->draw;
            s->holstering=false;s->transient=s->drawing?s->draw:0;
        }
        if(s->transient && (s->holstering || s->drawing) && a->action==IDLE){
            action=s->transient;overlay_time=s->age;
            s->exchange_weight=1;
        }else if(s->transient && (a->gait==IDLE || s->recovery)){
            gait=s->transient;time=s->age;
            bool hit=s->transient==s->hit || s->transient==s->crouch_hit;
            // Damage may animate the lower channel, while the live weapon
            // channel retains its pose, clock and frame events.
            whole_body=!(hit && (attacking(a->action) || a->action==RELOAD));
        }
        else if(s->transient && a->action==IDLE){action=s->transient;overlay_time=s->age;}
    }
    if(a->action==RELOAD)action=s->reload;
    if(attacking(a->action))action=weapon_clip(s,a->action,p->pitch);
    if(a->action!=IDLE && action)overlay_time=a->action_time;
    unsigned cue_action=attacking(a->action)?s->shots[0]:action;
    if(!id && cue_action!=s->cursor[1].clip && pose_has_event(s->cursor[1].clip,"c_displaycrosshair"))reticle_visible=true;
    bool getting_up=s->recovery && s->transient && s->transient!=s->land;
    if(!id && inventory.dodge_time<=0 && !getting_up && (dodge_block || dodge_target!=1)){
        dodge_block=false;dodge_target=1;dodge_fade=.5f;
    }
    for(unsigned hand=0;hand<2;hand++){
        if(cue_action!=s->cursor[1].clip)s->weapon_cued[hand]=false;
        s->weapon_time[hand]+=dt;
    }
    // The director already advances scripted idles with their own frame channel.
    unsigned gait_cues=a->scripted?0:gait;
    // The directional shoot-dodge poses share the forward track's timed controls.
    if(!id && diving && gait_cues)gait_cues=s->shoot_dive[0];
    if(a->scripted && director.state[id].dead){
        for(unsigned k=0;k<2;k++)if(s->death_action[k] && pose_clip_id(s->death_action[k])==a->scripted){
            gait_cues=s->death_action[k];break;
        }
    }
    if(!id && s->cursor[0].clip!=gait_cues){
        director.dodge_immortal=false;director.dodge_pass_projectiles=false;
    }
    float weapon_cue_time=overlay_time;
    motion_timeline(s,a,gait,action,secondary,whole_body,dt,gait_dt,&time,&overlay_time);
    float gait_cue_time=a->scripted?a->script_time:animation_logical_time(s->timeline.layer+1);
    // Shoot-dodge owns both pose channels, while weapon messages still follow
    // their independent attack. Its source age must never become dodge age.
    float action_cue_time=s->timeline.source[0]==cue_action?animation_logical_time(s->timeline.layer):weapon_cue_time;
    advance_cues(s,id,0,gait_cues,gait_cue_time,!a->scripted && !whole_body && (a->gait<FIRE || a->gait==CROUCH_IDLE));
    s->attack_events=attacking(a->action) && !director.state[id].dead;
    // Aim blending changes only the pose. The neutral action owns chronological weapon events.
    advance_cues(s,id,1,a->scripted?0:cue_action,action_cue_time,a->action==RELOAD && pose_bank_loops(cue_action));
    s->attack_events=false;
    if(action && cue_action && action!=cue_action)
        overlay_time*=pose_bank_duration(action)/fmaxf(.001f,pose_bank_duration(cue_action));
    s->skip_past=false;
    s->render_gait=gait;s->render_action=action;s->render_time=time;s->render_overlay=overlay_time;s->whole=whole_body;
    if(!id)actor_exchange_from(s->drawing && s->old_gun>=0?s->holster:0);
    actor_motion(slot,gait,time,action,overlay_time,whole_body,s->gun<0,pose_bank_two_handed_bones(gun<0?"empty":guns[gun].id),s->exchange_weight,dt);
    actor_set_timeline(slot,&s->timeline);
    aiming_motion(slot,id,p,id?NULL:motion_camera);
    if(secondary)actor_blend_gait(slot,secondary,direction_weight,s->shoot_dive[0]);
}
static const char *world_item(unsigned id,const char **category) {
    const EntityDef *def=director.def+id;const EntityState *actor=director.state+id;
    if((!actor->enabled && !director_item_preview(id)) || campaign_first_view(actor->room)==255) return NULL;
    const char *name=director_text(def->model);
    if(def->flags&2) {*category="items";return name;}
    if((def->flags&4) && !strcmp(name,"rat")) {*category="cast";return name;}
    if((def->flags&4) && actor->dead && !actor->loot_collected && !combat_has_weapon_drops()) {
        int gun=find_gun(director_text(actor->weapon));
        if(gun>=0) {*category="weapons";return weapon_mesh(gun);}
    }
    return NULL;
}
static void footstep_name(char name[64],bool right,const char *material){
    const char *suffix=strcmp(material,"default")?material:"";
    snprintf(name,64,"run_%sfoot%s%s",right?"right":"left",*suffix?"/":"",suffix);
}
static void preload_footsteps(const char *material){
    for(unsigned foot=0;foot<2;foot++){
        char name[64];footstep_name(name,foot!=0,material);bank_preload("characters",name);
    }
}
static void preload_pose_sound(unsigned actor,const char *target,const char *op,const char *const *args,unsigned count){
    (void)actor;(void)target;
    if(count>=2 && (!strcmp(op,"a_play3dsound") || !strcmp(op,"a_playsound")))bank_preload(args[0],args[1]);
}
static void preload_weapon_sounds(bool equipped_only){
    unsigned skin=pose_bank_skin(director_text(director.def[0].model));
    for(unsigned j=0;j<GUNS;j++){
        if(((int)j==inventory.equipped)!=equipped_only)continue;
        if(!inventory.stock[j].owned && !director_has_text(guns[j].id) && !(j==COMMANDO && director_has_text("coltcommando")))continue;
        if(j==PUMP || j==SAWED){
            bank_preload("projectiles","case_12ga_ricochet");
            bank_preload("projectiles","case_12ga_freeze");
        }else if(j==M79){
            bank_preload("projectiles","case_40mm_ricochet");
            bank_preload("projectiles","case_40mm_freeze");
        }
        for(unsigned reload=0;reload<2;reload++){
            const char *name=weapon_mesh(j);
            if(!reload && (j==GRENADE || j==MOLOTOV))name="throwable";
            if(!reload && j==DUAL_INGRAM)name="ingramdual";
            if(reload && j==MOLOTOV)name="grenade";
            char key[64];snprintf(key,sizeof key,"%s_%s",reload?"reload":"shoot",name);bank_preload("weapons",key);
            snprintf(key,sizeof key,"%s%s",reload?"reload":"shoot",guns[j].id);
            unsigned clip=pose_motion_action(skin,key);
            pose_events(0,clip,-1,pose_bank_duration(clip),preload_pose_sound);
        }
    }
}
static bool preload_stage_models(void){
    const char *const debris[]={"wood_crate","debris_wood_crate","debris_blue_sign"};
    for(unsigned i=0;i<3;i++)if(!item_mesh_load("debris",debris[i]))return false;
    memset(casings,0,sizeof casings);next_case=0;
    for(unsigned j=0;j<GUNS;j++){
        bool relevant=inventory.stock[j].owned || director_has_text(guns[j].id) ||
                      (j==COMMANDO && director_has_text("coltcommando"));
        if(relevant && (!item_mesh_load("weapons",weapon_mesh(j)) ||
           (case_events[j].mesh && !item_mesh_load("cases",case_events[j].mesh))))return false;
    }
    unsigned player_skin=pose_bank_skin(director_text(director.def[0].model));
    // Load every movement direction before optional attacks and NPC idles.
    if(!pose_bank_preload_player(player_skin))return false;
    pose_bank_preload(director.state[0].custom_pose);
    if(inventory.equipped>=0){
        for(unsigned i=0;i<4;i++)pose_bank_preload(equipment_clip(player_skin,guns[inventory.equipped].id,i));
    }
    for(unsigned i=0;i<director.count;i++){
        const EntityDef *d=director.def+i;const char *name=director_text(d->model);
        if(d->flags&2){if(!item_mesh_load("items",name))return false;}
        else if((d->flags&4) && !strcmp(name,"rat")){if(!item_mesh_load("cast",name))return false;}
        else if(!i || (d->flags&4)){
            if(i && strcmp(name,"invisible"))actor_preload(name);
            unsigned skin=pose_bank_skin(name);
            const char *const common[]={"use","2_use","stand","2_stand"};
            for(unsigned k=0;k<sizeof common/sizeof *common;k++)pose_bank_preload(pose_bank_action(skin,common[k]));
        }
        ui_loading_progress(91+7*i/director.count);
    }
    return true;
}
static const char *projectile_folder(const char *name,bool pickup){
    if(pickup || !strcmp(name,"medipack_small"))return "items";
    if(!strncmp(name,"case_",5))return "cases";
    if(!strncmp(name,"debris_",7) || !strcmp(name,"wood_crate"))return "debris";
    return "weapons";
}
static int visible_weapon(unsigned instance){
    unsigned id=instance?actor_ids[instance-1]:0;
    if(!director.state[id].dead && (styles[id].holstering || styles[id].drawing))
        return styles[id].holstering?styles[id].old_gun:styles[id].gun;
    return held_weapon(instance);
}
static bool prepare_visible_drops(void){
    for(unsigned i=0;i<PROJECTILE_LIMIT;i++) {
        if(!campaign_projectiles[i].active || campaign_first_view(campaign_projectiles[i].room)==255)continue;
        bool pickup=false;const char *name=combat_mesh(campaign_projectiles+i,&pickup);
        if(name && !item_mesh_load(projectile_folder(name,pickup),name)) return false;
    }
    return true;
}
// On large stages the general preload can run out of optional space before
// the first visible actor. Warm Max's room before optional detail textures
// and the pose cache. Saves may also resume in the middle of a door opening.
static bool warm_entry_models(void){
    if(!prepare_visible_drops())return false;
    unsigned budget=3;
    for(unsigned pass=0;pass<2;pass++)for(unsigned i=1;i<director.count;i++){
        const EntityState *e=director.state+i;
        bool neighbour=e->room!=campaign_room_id();
        if(neighbour!=(pass==1) || !(director.def[i].flags&4) || !e->enabled || campaign_first_view(e->room)==255)continue;
        const char *skin=director_text(director.def[i].model);
        if(!strcmp(skin,"rat") || !strcmp(skin,"invisible"))continue;
        if(!actor_warm_nearby(skin,e->dead || visuals[i].face,&budget))return false;
    }
    return true;
}
// Cover the first interpolation and simultaneous aim layers before returning
// control. Bound extra reads on crowded maps, prioritizing current poses.
static void warm_nearby_poses(void){
    unsigned budget=24;
    for(unsigned pass=0;pass<2 && budget;pass++)for(unsigned i=0;i<director.count && budget;i++){
        const EntityState *e=director.state+i;
        if(i && (!(director.def[i].flags&4) || !e->enabled || campaign_first_view(e->room)==255))continue;
        const MotionStyle *s=styles+i;
        if(!pass){
            pose_bank_warm(e->custom_pose,e->pose_seconds,2,&budget);
            if(s->timeline.active)for(unsigned j=0;j<2;j++){
                const AnimationEvaluation *sample=s->timeline.sample+j;
                pose_bank_warm(sample->clip,sample->time,2,&budget);
            }
        }else if(i && !e->dead){
            int gun=find_gun(director_text(e->weapon));
            if(gun<0)continue;
            unsigned skin=pose_bank_skin(director_text(director.def[i].model));
            for(unsigned j=0;j<4;j++)pose_bank_warm(equipment_clip(skin,guns[gun].id,j),0,12,&budget);
        }
    }
}
static bool prepare_models(unsigned count) {
    for(unsigned i=0;i<=count;i++) {
        unsigned id=i?actor_ids[i-1]:0;
        unsigned face=director.state[id].dead?1:visuals[id].grin_ms?3:visuals[id].face;
        if(!actor_face(i,director_text(director.def[id].model),face))return false;
        int gun=visible_weapon(i),next=held_weapon(i);
        if(gun>=0 && !item_mesh_load("weapons",weapon_mesh(gun))) return false;
        if(next!=gun && next>=0 && !item_mesh_load("weapons",weapon_mesh(next))) return false;
    }
    return prepare_visible_drops();
}
typedef struct {
    const Player *player;
    const Animation *animation;
    const Effects *effects;
    Camera entry;
    PauseCamera orbit;
    unsigned zoom;
} CampaignPause;
static void pause_frame(float dt,void *context){
    CampaignPause *pause=context;
    if(dt>=0)scene_pause_step(&pause->orbit,dt,camera_obstacle);
    const Camera *view=dt<0?&pause->entry:&pause->orbit.view;
    // Resolve the camera's room along the same boom the orbit swept through
    // doorways. The gameplay camera's higher pivot can take a different path.
    const Point *pivot=dt>=0 && pause->orbit.orbiting?&pause->orbit.pivot:NULL;
    Enemy cast[CAST_SLOTS]={0};unsigned count=0;
    if(!local_cast(pause->player,view,pivot,cast,&count) || !prepare_models(count))return;
    for(unsigned k=0;k<count;k++){
        MotionStyle *s=styles+actor_ids[k];
        actor_motion(k+1,s->render_gait,s->render_time,s->render_action,s->render_overlay,s->whole,s->gun<0,
                     pose_bank_two_handed_bones(s->gun<0?"empty":guns[s->gun].id),s->exchange_weight,0);
        actor_set_timeline(k+1,&s->timeline);
        aiming_motion(k+1,actor_ids[k],&actors[actor_ids[k]].body,NULL);
    }
    room_render_campaign(pause->player,pause->animation,view,pause->effects,cast,count,inventory.equipped<0,dt<0?pause->zoom:1);
}
// Follows the floor from the feet of the body to a point below it. Going there
// step by step finds steps above the feet without looking through a ceiling,
// and stops at a drop or at furniture that no stair is as high as.
static bool lying_ground(unsigned room,const Player *body,Point at,float *height){
    float c=cosf(body->yaw),s=sinf(body->yaw),length=hypotf(at.x,at.z);
    unsigned steps=1+(unsigned)(length/.28f);
    float ground=body->position.y;
    for(unsigned i=1;i<=steps;i++){
        float x=at.x*i/steps,z=at.z*i/steps;Hit hit;int prop;
        Point from={body->position.x+c*x+s*z,ground+.34f,body->position.z-s*x+c*z};
        if(!campaign_support_trace(room,from,.8f,&hit,&prop))return false;
        ground=hit.point.y;
    }
    *height=ground-body->position.y;return true;
}
static void find_lying(unsigned id,const Animation *a){
    const EntityState *e=director.state+id;MotionStyle *s=styles+id;
    const Player origin={0};Point other,axes[3];
    s->lies=(e->dead || e->custom_pose) && actor_projectile_frame(&origin,a,"foot-l",s->lying,axes) &&
        actor_projectile_frame(&origin,a,"foot-r",&other,axes) && actor_projectile_frame(&origin,a,"neck",s->lying+1,axes);
    if(s->lies)s->lying[0]=(Point){(s->lying[0].x+other.x)*.5f,(s->lying[0].y+other.y)*.5f,(s->lying[0].z+other.z)*.5f};
}
static void tilt_corpse(unsigned id,const Player *body,const Animation *a){
    const EntityState *e=director.state+id;MotionStyle *s=styles+id;
    find_lying(id,a);
    if(!e->dead || e->custom_pose || !s->ready || a->gait!=FALL || visuals[id].jump.airborne){s->tilt=(CorpseTilt){0};s->tilt_done=false;return;}
    if(s->tilt_done && !memcmp(&s->tilted.position,&body->position,sizeof(Point)) && s->tilted.yaw==body->yaw)return;
    const Player origin={0};Point neck,left,right,axes[3];
    CorpseTilt t={0};
    if(actor_projectile_frame(&origin,a,"neck",&neck,axes) && actor_projectile_frame(&origin,a,"foot-l",&left,axes) &&
       actor_projectile_frame(&origin,a,"foot-r",&right,axes)){
        Point feet={(left.x+right.x)*.5f,0,(left.z+right.z)*.5f},ground[CORPSE_ALONG*CORPSE_ACROSS];
        float x=neck.x-feet.x,z=neck.z-feet.z,length=hypotf(x,z);unsigned count=0;
        // From the toes to the top of the head, as wide as the shoulders.
        if(length>.3f && neck.y<1.1f)for(unsigned i=0;i<CORPSE_ALONG;i++)for(unsigned k=0;k<CORPSE_ACROSS;k++){
            float along=-.08f+(length+.3f)/length*i/(CORPSE_ALONG-1),side=(k-1.f)*.22f/length;
            Point at={feet.x+x*along+z*side,0,feet.z+z*along-x*side};
            if(lying_ground(e->room,body,at,&at.y))ground[count++]=at;
        }
        t=corpse_tilt(neck,ground,count);
    }
    s->tilt=t;s->tilted=*body;
    s->tilt_done=a->gait_time>pose_bank_duration(s->gait[FALL])+.1f;
}
void campaign_lay_down(unsigned slot,C3D_Mtx *model){
    const CorpseTilt *t=&styles[slot?actor_ids[slot-1]:0].tilt;
    if(!t->on)return;
    float m[3][4];corpse_tilt_rows(t,m);
    C3D_Mtx turn;Mtx_Identity(&turn);
    for(unsigned i=0;i<3;i++)turn.r[i]=FVec4_New(m[i][0],m[i][1],m[i][2],m[i][3]);
    Mtx_Multiply(model,model,&turn);
}
// The opening whose outline limits a character.
unsigned campaign_actor_view(unsigned slot,unsigned view,bool crouched){
    unsigned id=slot?actor_ids[slot-1]:0;
    const MotionStyle *s=styles+id;const Player *body=&actors[id].body;
    unsigned found=campaign_body_view(view,campaign_actor_feet(slot),crouched);
    if(found!=view || !view || !slot || !s->lies)return found;
    float c=cosf(body->yaw),n=sinf(body->yaw),m[3][4]={{1},{0,1},{0,0,1}};Point at[2];
    if(s->tilt.on)corpse_tilt_rows(&s->tilt,m);
    for(unsigned i=0;i<2;i++){
        Point p=s->lying[i],q={m[0][0]*p.x+m[0][1]*p.y+m[0][2]*p.z+m[0][3],m[1][0]*p.x+m[1][1]*p.y+m[1][2]*p.z+m[1][3],
                              m[2][0]*p.x+m[2][1]*p.y+m[2][2]*p.z+m[2][3]};
        at[i]=(Point){body->position.x+c*q.x+n*q.z,body->position.y+q.y,body->position.z-n*q.x+c*q.z};
    }
    return campaign_lying_view(view,at[0],at[1]);
}
Point campaign_actor_feet(unsigned slot){return director.state[slot?actor_ids[slot-1]:0].position;}
bool campaign_actor_grounded_room(unsigned slot){
    const EntityState *e=director.state+(slot?actor_ids[slot-1]:0);
    return !e->dead && e->room==campaign_room_id();
}
uint32_t campaign_actor_light(unsigned slot) {
    const EntityState *e=director.state+(slot?actor_ids[slot-1]:0);
    uint32_t light=campaign_light(e->room,e->position);
    if(!director.controls){
        // A soft fill keeps faces readable in the low-key rooftop and house close-ups.
        uint32_t lit=0xff000000;
        for(unsigned i=0;i<3;i++){
            unsigned channel=(light>>(8*i))&255;
            lit|=(channel+(255-channel)*3/5)<<(8*i);
        }
        light=lit;
    }
    return light;
}
ActorLight room_model_light(unsigned room,const Player *body,bool campaign,bool cinematic){
    Point chest=body->position;chest.y+=body->crouched?.76f:1.15f;
    IncidentLight incident=campaign_incident(room,chest);
    if(campaign)particles_light(room,chest,&incident);
    uint32_t probe=campaign_light(room,chest);
    float fill=cinematic?34.f:18.f;
    Point base={fill+(probe&255)*.68f,fill+((probe>>8)&255)*.68f,fill+((probe>>16)&255)*.68f};
    if(campaign){
        float before=incident.amount.x;
        for(unsigned i=0;i<FLASHES;i++){
            ShotLight f=flashes[i];
            if(f.room!=room || f.time<=0)continue;
            float gain=f.time/.09f;
            campaign_add_light(&incident,chest,f.source,3.8f,(Point){gain,.52f*gain,.19f*gain});
        }
        float bounce=fminf(1,incident.amount.x-before);
        base.x+=40*bounce;base.y+=20*bounce;base.z+=7*bounce;
    }
    Point direction=incident.vector;
    direction.y+=.12f;direction.z+=.07f;
    float inv=1.f/fmaxf(.0001f,sqrtf(direction.x*direction.x+direction.y*direction.y+direction.z*direction.z));
    float c=cosf(body->yaw),s=sinf(body->yaw);
    Point key={(direction.x*c-direction.z*s)*inv,direction.y*inv,(direction.x*s+direction.z*c)*inv};
    Point rgb=incident.amount;
    Point diffuse={base.x*.65f+300*rgb.x/(.5f+rgb.x),base.y*.65f+300*rgb.y/(.5f+rgb.y),base.z*.65f+300*rgb.z/(.5f+rgb.z)};
    return (ActorLight){base,diffuse,key};
}
bool campaign_actor_crouched(unsigned id){return id?actors[id].body.crouched:player_crouched;}
ActorLight campaign_model_light(unsigned slot){
    unsigned id=slot?actor_ids[slot-1]:0;
    const EntityState *e=director.state+id;
    Player body={.position=e->position,.yaw=e->yaw,.crouched=campaign_actor_crouched(id)};
    return room_model_light(e->room,&body,true,!director.controls);
}
static void draw_item(unsigned room,Point pos,float yaw,float roll,float spin,const char *category,const char *name,
                      int uniform,const C3D_Mtx *combined,const MotionStyle *animal,const C3D_Mtx *orientation) {
    for(unsigned portal=campaign_first_view(room);portal!=255;portal=campaign_next_view(portal)){
        if(!campaign_view_enabled(portal,director.exits) || !campaign_visible_transform(portal))continue;
        Player body={.position=pos,.yaw=yaw};
        if(!campaign_placement(room,portal,&body))continue;
        C3D_Mtx model=*combined;
        Mtx_Translate(&model,body.position.x,body.position.y,body.position.z,true);
        Mtx_RotateY(&model,orientation?body.yaw-yaw:body.yaw,true);
        if(orientation){C3D_Mtx placed;Mtx_Multiply(&placed,&model,orientation);model=placed;}
        if(roll)Mtx_RotateZ(&model,roll,true);
        if(spin)Mtx_RotateX(&model,spin,true);
        campaign_stencil(portal);
        C3D_TexEnvColor(C3D_GetTexEnv(0),campaign_light(room,pos));
        if(animal)item_rat_draw(animal->rat_track,animal->rat_time,uniform,&model);
        else item_mesh_draw(category,name,uniform,&model);
    }
}
void campaign_draw_items(int uniform,const C3D_Mtx *combined) {
    for(unsigned i=0;i<sizeof casings/sizeof *casings;i++){
        const Casing *b=casings+i;
        const Projectile *p=&b->shell;
        if(b->life>0 && p->active)draw_item(p->room,p->position,0,p->resting?1.57f:b->life*b->spin,
            p->resting?0:b->life*6,"cases",case_events[b->gun].mesh,uniform,combined,NULL,NULL);
    }
    for(unsigned i=1;i<director.count;i++) {
        const char *category=NULL,*name=world_item(i,&category);
        if(!name)continue;
        const EntityState *e=director.state+i;
        Point pos,forward,up;director_pose(i,&pos,&forward,&up);
        C3D_Mtx orientation;const C3D_Mtx *authored=NULL;
        if(director.def[i].flags&2){
            // Placed pickups retain authored pitch/roll and moving-parent motion.
            // The portal yaw is applied separately by draw_item.
            Point right={up.y*forward.z-up.z*forward.y,up.z*forward.x-up.x*forward.z,up.x*forward.y-up.y*forward.x};
            float length=sqrtf(right.x*right.x+right.y*right.y+right.z*right.z);
            if(length>.0001f){
                right.x/=length;right.y/=length;right.z/=length;
                Mtx_Identity(&orientation);
                orientation.r[0]=FVec4_New(right.x,up.x,forward.x,0);
                orientation.r[1]=FVec4_New(right.y,up.y,forward.y,0);
                orientation.r[2]=FVec4_New(right.z,up.z,forward.z,0);authored=&orientation;
            }
        }
        draw_item(e->room,pos,e->yaw,e->dead && strcmp(category,"cast")?1.5707963f:0,0,category,name,uniform,combined,
            !strcmp(category,"cast")?styles+i:NULL,authored);
    }
    for(unsigned i=0;i<PROJECTILE_LIMIT;i++) {
        const Projectile *p=campaign_projectiles+i;bool pickup=false;const char *name=combat_mesh(p,&pickup);
        if(name)draw_item(p->room,p->position,0,0,p->age*4,projectile_folder(name,pickup),name,uniform,combined,NULL,NULL);
    }
}
void campaign_draw_weapon(unsigned instance,const Animation *animation,int uniform,const C3D_Mtx *body) {
    unsigned id=instance?actor_ids[instance-1]:0;
    int gun=visible_weapon(instance);
    if(gun<0 || styles[id].hidden) return;
    const ActorExtra *v=visuals+id;
    unsigned hands=(gun==DUAL_PISTOL || gun==DUAL_INGRAM)?2:1;
    for(unsigned index=0;index<hands;index++){
        float rows[3][4];actor_draw_hand(instance,index!=0,rows);
        C3D_Mtx hand,combined;Mtx_Identity(&hand);
        for(unsigned i=0;i<3;i++)hand.r[i]=FVec4_New(rows[i][0],rows[i][1],rows[i][2],rows[i][3]);
        Mtx_Multiply(&combined,body,&hand);
        unsigned track=0;float time=v->default_weapon?v->seconds:animation->action_time;
        if(!v->default_weapon && hands==1)track=animation->action==RELOAD?2:attacking(animation->action)?1:0;
        if(styles[id].weapon_cued[index]){track=styles[id].weapon_track[index];time=styles[id].weapon_time[index];}
        item_weapon_draw(weapon_mesh(gun),uniform,&combined,track,time);
    }
}
void campaign_prepare_weapon_effects(unsigned visible,unsigned count){
    // Actor palettes have now been prepared for this frame. Both eyes share
    // one emission at the very same socket used to draw each weapon.
    for(unsigned instance=0;instance<=count;instance++){
        unsigned id=instance?actor_ids[instance-1]:0;
        MotionStyle *s=styles+id;
        if(visible&(1u<<instance))particles_attach_actor(id,instance);
        if(!(visible&(1u<<instance)) || (!s->weapon_effect[0] && !s->weapon_effect[1]) || s->gun<0 || s->hidden)continue;
        const Player *body=instance?&actors[id].body:motion_player;
        float cs=cosf(body->yaw),sn=sinf(body->yaw);
        for(unsigned hand=0;hand<2;hand++)if(s->weapon_effect[hand]){
            float m[3][4];actor_draw_hand(instance,hand!=0,m);
            Point origin={body->position.x+cs*m[0][3]+sn*m[2][3],body->position.y+m[1][3],body->position.z-sn*m[0][3]+cs*m[2][3]};
            Point forward={cs*m[0][2]+sn*m[2][2],m[1][2],-sn*m[0][2]+cs*m[2][2]};
            Point up={cs*m[0][1]+sn*m[2][1],m[1][1],-sn*m[0][1]+cs*m[2][1]};
            particles_weapon_burst(id,director.state[id].room,origin,forward,up,s->weapon_effect[hand]);
        }
    }
    for(unsigned id=0;id<director.count;id++)styles[id].weapon_effect[0]=styles[id].weapon_effect[1]=NULL;
}
static bool remote_body_trace(unsigned room,Point from,Point direction,float length,Hit *hit){
    int prop;
    if(direction.y<0)return campaign_floor_trace(room,from,length,hit,&prop);
    return campaign_ray_wall(room,from,direction,length,hit,&prop);
}
// Navigation handles its own room changes. A physical roll, jump or moving
// platform can also carry an actor through an opening between two waypoints.
static bool cross_actor(unsigned id,Point from,Point *feet){
    EntityState *actor=director.state+id;
    if(from.x==feet->x && from.y==feet->y && from.z==feet->z)return false;
    CampaignExit exit;
    if(!campaign_actor_exit(actor->room,from,*feet,&exit))return false;
    *feet=campaign_transform(&exit,*feet,false);
    actor->room=exit.room;actor->yaw+=atan2f(exit.transform[6],exit.transform[8]);
    paths[id].following=false;paths[id].next=-1;paths[id].remaining=0;
    paths[id].platform_velocity=campaign_transform(&exit,paths[id].platform_velocity,true);
    HorizontalVelocity v=visuals[id].air_velocity;
    Point next=campaign_transform(&exit,(Point){v.x,0,v.z},true);
    visuals[id].air_velocity=(HorizontalVelocity){next.x,next.z};
    return true;
}
// During gameplay Max uses the interactive room crossing path. During the
// death camera he travels like the rest of the cast, without firing triggers.
static void capture_supports(unsigned first){
    for(unsigned i=first;i<director.count;i++) {
        EntityState *e=director.state+i;platforms[i].prop=-1;
        if((!i || ((director.def[i].flags&4) && e->enabled)) && !visuals[i].jump.airborne)
            platforms[i]=campaign_actor_support(e->room,e->position);
    }
    combat_capture_supports();capture_casing_supports();
}
static void ride_supports(unsigned first,float dt){
    for(unsigned i=first;i<director.count;i++) {
        EntityState *e=director.state+i;
        Point before_ride=e->position;
        int prop=platforms[i].prop;
        if(prop>=0){
            const CampaignProp *support=campaign_props+prop;
            if(support->hidden || !support->solid || (support->collision_mask && !(support->collision_mask&SCENE_BODY)))
                platforms[i].prop=-1;
        }
        campaign_ride(platforms[i],&e->position);
        Point ride={e->position.x-before_ride.x,e->position.y-before_ride.y,e->position.z-before_ride.z};
        NavAgent *path=paths+i;
        bool moved=fabsf(ride.x)+fabsf(ride.y)+fabsf(ride.z)>.0001f;
        path->released=(path->riding || prop>=0) && platforms[i].prop<0 && !visuals[i].jump.airborne;
        // Remember a stationary support too, so removal after a stop still
        // releases living actors and corpses into the ordinary fall path.
        path->riding=platforms[i].prop>=0;
        // Contact alone must not stop walking onto a lift, reaching its
        // button trigger or leaving it once it has stopped.
        path->carried=moved;
        if(moved && dt>0){
            path->platform_velocity=(Point){ride.x/dt,ride.y/dt,ride.z/dt};
            cross_actor(i,before_ride,&e->position);
        }else if(!path->released)path->platform_velocity=(Point){0};
    }
    combat_ride_supports(dt);ride_casings(dt);
}
static bool remote_corpse_trace(unsigned room,Point from,Point direction,float length,Hit *hit){
    int prop;
    if(direction.y<0)return campaign_support_trace(room,from,length,hit,&prop);
    return remote_body_trace(room,from,direction,length,hit);
}
// World-space step of the body between two moments of its death clip.
static Point death_step(unsigned clip,float yaw,float start,float end){
    return clip?death_travel(pose_bank_name(clip),pose_bank_duration(clip),pose_stride(clip),yaw,start,end):(Point){0};
}
static void slide_corpse(unsigned id,Player *body,Point step,float dt){
    EntityState *e=director.state+id;ActorExtra *extra=visuals+id;
    if(dt<=0)return;
    float distance=campaign_slide_body(e->room,body,&extra->jump,&step);
    if(distance<=0)return;
    if(extra->jump.airborne)extra->air_velocity=(HorizontalVelocity){step.x/dt,step.z/dt};
    if(cross_actor(id,e->position,&body->position))body->yaw=e->yaw;
    e->position=body->position;
}
// The clip advances from start by advance seconds during this step.
static void move_corpse(unsigned id,Player *body,float dt,float start,float advance){
    EntityState *e=director.state+id;ActorExtra *extra=visuals+id;
    NavAgent *path=paths+id;
    body->position=e->position;body->yaw=e->yaw;
    // A kill or a load can take place after a deck has already moved away.
    // In that case there is no previous contact to signal a release. Check
    // ordinary bodies once, leaving authored poses and valid supports alone.
    bool first=!styles[id].corpse_checked;
    styles[id].corpse_checked=true;
    MotionStyle *style=styles+id;
    if(style->ready && style->death!=director_death(e))
        configure_death(style,id,style->gun>=0 && pose_bank_two_handed(guns[style->gun].id));
    if(!extra->jump.airborne && !e->custom_pose && style->ready)
        slide_corpse(id,body,death_step(style->gait[FALL],e->yaw,start,start+advance),dt);
    if(!extra->jump.airborne){
        if(path->riding)return;
        if(id && !path->released && (!first || e->custom_pose || campaign_has_ground(e->room,e->position)))return;
    }
    scene_move_corpse(body,&extra->jump,&extra->air_velocity,path->released?path->platform_velocity:(Point){0},
                      dt,game_gravity(),e->room,e->room==campaign_room_id()?NULL:remote_corpse_trace);
    if(cross_actor(id,e->position,&body->position))body->yaw=e->yaw;
    e->position=body->position;
}
static void simulate_actors(Player *p,float dt) {
    for(unsigned i=1;i<director.count;i++) {
        const EntityDef *d=director.def+i;EntityState *st=director.state+i;
        if(!(d->flags&4) || !st->enabled) continue;
        Point previous=st->position;unsigned previous_room=st->room;float previous_yaw=st->yaw;
        styles[i].forward_travel=styles[i].side_travel=0;
        Enemy *actor=actors+i;actor->body.position=st->position;actor->body.yaw=st->yaw;
        const char *name=director_text(st->weapon),*ai=director_text(st->ai);
        int gun=find_gun(name);
        equip_npc(i,gun);NpcAmmo *ammo=arsenals[i];
        actor->unarmed=gun<0;actor->animation.weapon=gun<0?BERETTA:guns[gun].pose;
        actor->animation.scripted=0;
        ActorExtra *extra=visuals+i;
        if(st->dead){
            move_corpse(i,&actor->body,dt,actor->animation.gait==FALL?actor->animation.gait_time:0,dt);
            if(!st->loot_collected && combat_has_weapon_drops()){
                Point hand=gun>=0?actor_attachment(&actor->body,&actor->animation,true):st->position;
                Point facing={sinf(st->yaw),0,cosf(st->yaw)};
                combat_drop_on_death(i,gun>=0?guns[gun].id:"",hand,facing);
            }
            actor->animation.action=IDLE;actor_step(&actor->animation,FALL,1,dt);
            actor->animation.scripted=st->custom_pose;actor->animation.script_time=st->pose_seconds;continue;
        }
        styles[i].corpse_checked=false;
        bool dodging=extra->dodge_remaining>0;
        styles[i].dodge_queued=false;
        bool local=st->room==campaign_room_id();
        // A scripted route can leave a lift along an authored navigation edge
        // that spans a gap. Its height comes from the same edge as its X/Z.
        bool on_cutscene_edge=!director.controls && paths[i].following && st->target<director.count && !st->hostile;
        if(!dodging && !on_cutscene_edge && paths[i].released && !extra->jump.airborne){
            Point above=st->position;above.y+=.321f;Hit floor;
            if(!remote_body_trace(st->room,above,(Point){0,-1,0},.921f,&floor) || floor.normal.y<=.62f){
                Point v=paths[i].platform_velocity;
                extra->jump=(Jump){.velocity=v.y,.airborne=true};
                extra->air_velocity=(HorizontalVelocity){v.x,v.z};
            }
        }
        bool flying=extra->jump.airborne;
        if(flying){
            scene_move_npc_airborne(&actor->body,&extra->jump,extra->air_velocity.x*dt,extra->air_velocity.z*dt,dt,game_gravity(),st->room,local?NULL:remote_body_trace);
            if(cross_actor(i,st->position,&actor->body.position)){
                actor->body.yaw=st->yaw;local=st->room==campaign_room_id();
            }
            st->position=actor->body.position;
        }
        configure_motion(styles+i,i,gun);
        const SkinRules *rules=styles[i].rules;
        if(extra->delay>0){
            extra->delay=fmaxf(0,extra->delay-dt);
            Clip previous_action=actor->animation.action;bool loading=previous_action==RELOAD;
            actor_step(&actor->animation,IDLE,1,dt);
            finish_weapon_step(i,&actor->animation,previous_action);
            if(!loading && actor->animation.action==IDLE){
                actor->animation.scripted=st->custom_pose;
                actor->animation.script_time=st->pose_seconds;
            }
            if(loading && actor->animation.action!=RELOAD && gun>=0 && !pose_has_event(styles[i].reload,"c_reload"))refill_npc(ammo,gun);
            continue;
        }
        actor->body.crouched=!dodging && !strncmp(ai,"crouch",6);
        if(dodging){
            float t=fminf(dt,extra->dodge_remaining);
            if(!flying){
                Point shift=dodge_step(extra->dodge,st->yaw,npc_dodge_speed(i)*t);
                if(local)scene_move_npc_grounded(&actor->body,&extra->jump,shift.x,shift.z);
                else{
                    actor->body.position.x+=shift.x;actor->body.position.z+=shift.z;
                    Point above=actor->body.position;above.y+=.321f;Hit floor;
                    if(remote_body_trace(st->room,above,(Point){0,-1,0},.921f,&floor) && floor.normal.y>.62f)
                        actor->body.position.y=floor.point.y;
                    else extra->jump.airborne=true;
                }
                if(extra->jump.airborne && t>0){
                    // Cinematic dodges supply their own trajectory. Adding the
                    // support's speed sends stunt doubles past the landing.
                    Point carry={0};
                    if(director.controls)carry=paths[i].platform_velocity;
                    extra->air_velocity=(HorizontalVelocity){carry.x+shift.x/t,carry.z+shift.z/t};
                    extra->jump.velocity=carry.y;
                }
                if(cross_actor(i,st->position,&actor->body.position))actor->body.yaw=st->yaw;
            }
            st->position=actor->body.position;extra->dodge_remaining-=t;
        }
        if(extra->patrol_count && !st->hostile){
            unsigned waypoint=extra->patrol[extra->waypoint];Point at;director_pose(waypoint,&at,NULL,NULL);
            if(st->room==director.state[waypoint].room && hypotf(st->position.x-at.x,st->position.z-at.z)<.45f &&
               fabsf(st->position.y-at.y)<1.5f)extra->waypoint=(extra->waypoint+1)%extra->patrol_count;
            st->target=extra->patrol[extra->waypoint];
        }
        bool remote=st->room!=director.state[0].room;
        // Older saves can contain the hostility acquired before this check.
        bool awaiting_target=combat_waits_for_target(i);
        if(awaiting_target)st->hostile=false;
        bool watching=!awaiting_target && npc_waits_for_sight(ai,director_text(d->model),gun>=0);
        if(!st->hostile && director.controls && (watching || remote)){
            bool noticed=false;
            if(!remote || campaign_first_view(st->room)!=255){
                Point eye=st->position;eye.y+=styles[i].rat?.13f:actor->body.crouched?.91f:1.35f;
                Point target=p->position,dir;target.y+=p->crouched?.91f:1.35f;
                if(combat_sight(st->room,eye,director.state[0].room,target,rules?rules->visual_radius:16,true,&dir)){
                    float facing=sinf(st->yaw)*dir.x+cosf(st->yaw)*dir.z;
                    noticed=facing>=0 || (!remote && rules && hypotf(target.x-eye.x,target.z-eye.z)<=rules->general_radius);
                }
            }
            if(noticed){
                // A scripted escort can see Max through a doorway while
                // OnActivate is gated. Its existing GoTo must still advance.
                if(!st->activated){
                    if(director_activate_character(i))continue;
                }else if(watching && npc_can_acquire_enemy(ai,director_text(d->model),gun>=0))st->hostile=true;
            }else if(remote && st->active_seconds<=0)st->activated=false;
        }
        // An explicit scripted target stays explicit after death. BB must not
        // silently retarget Max when Alex dies; a script can select a new target.
        if(st->aim==i)st->aim=DIRECTOR_NONE;
        unsigned victim=st->aim<director.count?st->aim:0;
        if(st->aim<director.count && (!director.state[st->aim].enabled || director.state[st->aim].dead) && attacking(actor->animation.action)){
            actor_action(&actor->animation,IDLE);styles[i].cursor[1].clip=0;
        }
        unsigned destination=st->target<director.count && !(extra->patrol_count && st->hostile)?st->target:st->hostile?victim:DIRECTOR_NONE;
        bool moving=false,melee=gun<0 || gun==BAT || gun==PIPE;
        bool scripted_stride=st->target>0 && st->target<director.count && (!director.controls || st->pace>=1) &&
                          !st->hostile && !extra->patrol_count && !styles[i].rat;
        if(destination<director.count) {
            EntityState *to=director.state+destination;
            Point target;director_pose(destination,&target,NULL,NULL);
            float dx=target.x-st->position.x,dz=target.z-st->position.z,dy=target.y-st->position.y;
            float distance=hypotf(dx,dz),pace=dt*st->pace;
            if(destination && !extra->patrol_count && to->room==st->room && distance<=.20f && fabsf(dy)<1.5f)
                st->target=DIRECTOR_NONE;
            bool mob=!strcmp(ai,"mobstercombat"),merc=!strcmp(ai,"merccombat"),merc_def=!strcmp(ai,"merccombatdefensive");
            float close_range=mob?4.f:merc?6.4f:merc_def?8.f:!strcmp(ai,"mobstercombatdefensive")?7.2f:6.f;
            float stop=destination==victim && st->hostile?(melee?1.1f:close_range):.18f;
            // MobsterCombat_BackAway and MercCombat_CloseCombat_CrouchAndDodge
            // are separate Xbox substates. Leave authored movement orders in control.
            bool close=destination==victim && st->hostile && st->target==DIRECTOR_NONE && !melee &&
                       st->room==campaign_room_id() && st->room==to->room && distance<stop;
            if(close && !paths[i].carried && !dodging){
                if(mob && distance<1.f && distance>.01f){
                    float retreat=fminf(2*pace,1.f-distance)/distance;
                    room_move(&actor->body,-dx*retreat,-dz*retreat);
                    st->position=actor->body.position;moving=true;
                }else if(merc || merc_def){
                    actor->body.crouched=true;
                    if(!styles[i].close_combat && actor->animation.action!=RELOAD){
                        start_npc_dodge(i,i%2?DODGE_LEFT:DODGE_RIGHT,false);
                    }
                }
            }
            styles[i].close_combat=close || (styles[i].close_combat && !melee && distance<stop+1 && st->hostile);
            if(!dodging && !extra->jump.airborne && !paths[i].carried && (st->target<director.count || !strstr(ai,"static")) && (to->room!=st->room || distance>stop)) {
                actor->body.crouched=false;
                float stride=2.f*pace;
                if(scripted_stride){
                    unsigned run=styles[i].gait[RUN];
                    float duration=pose_bank_duration(run),travel=pose_stride(run);
                    if(duration>0 && travel>0)stride=pace*travel/duration;
                }
                if(st->room==to->room && st->room==campaign_room_id()) {
                    bool ordered=st->target==destination && (destination!=0 || !director.controls);
                    moving=campaign_nav_direct(paths+i,&actor->body,target,distance,
                        fminf(stride,distance-stop),styles[i].rat?.13f:1.3f,ordered);
                    if(moving){st->position=actor->body.position;st->yaw=actor->body.yaw;}
                }
                if(!moving) moving=campaign_nav_step(paths+i,&st->position,&st->room,target,to->room,dt,stride,campaign_room_id(),&st->yaw,actor->body.crouched);
                Point landing;
                if(!moving && local && !destination && st->hostile && !strstr(ai,"static") &&
                   to->room==st->room && campaign_nav_drop_target(paths+i,st->room,&landing) &&
                   scene_npc_drop(&st->position,landing,stride,game_gravity(),&extra->air_velocity)){
                    extra->jump=(Jump){.airborne=true};extra->dodge=JUMP;
                    extra->shoot_dodge=false;moving=flying=true;
                    campaign_nav_reset(paths+i);
                }
            }
        }
        if(moving)actor->body.crouched=false;
        actor->body.position=st->position;actor->body.yaw=st->yaw;
        EntityState *target=director.state+victim;
        // A script can stage an encounter entirely behind a closed door.
        // Its explicit target survives ForceUpdate expiry and checkpoint loads.
        bool scripted_pair=victim && st->aim==victim;
        bool engaging=!awaiting_target && st->enabled && (dodging?extra->shoot_dodge:st->hostile) && target->enabled && !target->dead &&
            (scripted_pair || st->room==campaign_room_id() || target->room==campaign_room_id()) &&
            (director.controls || st->aim<director.count || st->target<director.count);
        bool throwable=gun==GRENADE || gun==MOLOTOV;
        MotionStyle *style=styles+i;
        unsigned hit_clip=actor->body.crouched?style->crouch_hit:style->hit;
        bool flinching=(hit_clip && st->hp<style->hp) || (style->transient &&
            (style->transient==style->hit || style->transient==style->crouch_hit));
        if(flinching && actor->animation.action!=RELOAD)actor->animation.action=IDLE;
        if(!flinching && !melee && !ammo->rounds[gun] && actor->animation.action==IDLE && npc_has_spare(ammo,gun)){
            if(throwable)refill_npc(ammo,gun);
            else{
                extra->default_weapon=false;
                eject_cases(i,gun,true,gun==SAWED?guns[gun].capacity-ammo->rounds[gun]:1,1);
                actor_action(&actor->animation,RELOAD);gun_sound(gun,true,i,st->position,styles[i].reload);
            }
        }
        if(!engaging)actor->sees=false;
        if(engaging) {
            Point eye=st->position;eye.y+=styles[i].rat?.13f:actor->body.crouched?.91f:1.35f;
            Point aim_at=target->position,forward;
            // Invisible scene markers are much shorter than standing actors.
            const Combatant *marker=scripted_pair && director.by_actor &&
                !strcmp(director_text(director.def[victim].model),"invisible")?director.by_actor[victim]:NULL;
            aim_at.y+=marker?(marker->bottom+marker->top)*.5f:
                styles[victim].rat?.13f:(victim?actors[victim].body.crouched:p->crouched)?.91f:1.35f;
            bool visible=combat_sight(st->room,eye,target->room,aim_at,melee?1.65f:(rules?rules->visual_radius:20.f),false,&forward);
            // Only directed scenes may keep facing an obscured actor. Normal
            // combat must not follow Max's exact position behind a wall.
            bool directed=st->room==target->room && (!director.controls || (victim && st->aim==victim));
            if(!visible && directed){
                float dx=aim_at.x-eye.x,dz=aim_at.z-eye.z;
                forward=(Point){dx,aim_at.y-eye.y,dz};
            }
            bool aligned=false;
            if(visible || directed){
                const float radians=.01745329252f;
                float delta=remainderf(atan2f(forward.x,forward.z)-previous_yaw,6.2831853f);
                float step=rules?npc_yaw_step(delta,rules->aim_cone*radians,rules->turn_speed*radians,rules->aim_speed*radians,dt)
                                :fmaxf(-6.f*dt,fminf(6.f*dt,delta));
                actor->body.yaw=st->yaw=previous_yaw+step;
                float pitch=atan2f(forward.y,hypotf(forward.x,forward.z));
                actor->body.pitch=npc_aim_pitch(actor->body.pitch,pitch,rules?rules->pitch_speed:30.f,dt);
                float cone=rules?rules->shooting_cone*radians:1.f;
                aligned=fabsf(delta-step)<=cone && fabsf(pitch-actor->body.pitch)<=cone;
            }
            if(visible && !actor->sees)actor->attack=fmaxf(actor->attack,rules?rules->reaction_time:0.f);
            actor->sees=visible;
            float attack_late=weapon_cooldown_step(&actor->attack,dt);
            if(visible && aligned && !flinching && actor->attack<=0 && (actor->animation.action==IDLE || actor->animation.action==FIRE) &&
               !style->holstering && !style->drawing && (melee || ammo->rounds[gun])) {
                bool repeating=actor->animation.action==FIRE;
                begin_attack(i,&actor->animation,gun,repeating?attack_late:0);
                const FireRate *rate=styles[i].fire_rate;
                float interval=rate && rules?pose_fire_interval(rate,rules,rand()/(float)RAND_MAX):gun>=0?guns[gun].delay:1.2f;
                actor->animation.action_time=weapon_cooldown_start(&actor->attack,interval,repeating?attack_late:0);
                hud_dirty=true;
            }
        }
        actor->animation.scripted=(moving || engaging || dodging || actor->animation.action==RELOAD)?0:st->custom_pose;
        actor->animation.script_time=st->pose_seconds;
        float dx=st->position.x-previous.x,dz=st->position.z-previous.z;
        if(previous_room==st->room){
            float sn=sinf(st->yaw),cs=cosf(st->yaw);
            styles[i].forward_travel=dx*sn+dz*cs;
            styles[i].side_travel=dx*cs-dz*sn;
        }else if(moving)styles[i].forward_travel=paths[i].portal_travel;
        Clip previous_action=actor->animation.action;bool loading=previous_action==RELOAD;
        actor_locomotion_style(&actor->animation,styles[i].forward_travel,styles[i].side_travel,
                               actor->body.crouched,(dodging || flying)?(Clip)extra->dodge:IDLE,dt,scripted_stride && st->pace>=1 && moving);
        finish_weapon_step(i,&actor->animation,previous_action);
        if(loading && actor->animation.action!=RELOAD && gun>=0 && !pose_has_event(styles[i].reload,"c_reload"))refill_npc(ammo,gun);
    }
    (void)p;
}
static bool hud_loading;
static void hud(bool reloading) {
    hud_loading=reloading;
    char message[sizeof journal_state.caption]="";
    if(journal_state.seconds>0 && (journal_state.always || ui_settings.tips))
        localization_read(journal_state.caption,message,sizeof message);
    bool caption=message[0]!=0;
    if(presentation_value(presentation.visibility)<.5f && !director.state[0].dead) {
        ui_caption(chapter,message);hud_dirty=false;return;
    }
    int gun=inventory.equipped;
    Stock s=gun<0?(Stock){0}:inventory.stock[gun];
    char task[483];objective_text(task);
    ui_begin_update();
    ui_hud(chapter,director.state[0].dead?MP_TEXT("A   Продолжить","A   Continue"):caption?message:task,gun>=0?guns[gun].title:NULL,
           (unsigned)fmaxf(0,ceilf(director.state[0].hp*100/maximum_health())),inventory.pills,gun<0?-1:(int)guns[gun].pose,
           s.rounds,gun<0?0:ammo_pool(gun)->reserve,reloading,gun==SNIPER?inventory.zoom:0,gun>=0,0,0,caption && journal_state.always);
    ui_combat_hud(inventory.bullet_time,inventory.slow,player_crouched,director.player_slow);
    int saves=game_save_limit()?(int)game_save_limit()-(int)game_run.saves:-1;
    ui_run_status(game_run.mode==NEW_YORK_MINUTE?(int)ceilf(game_run.remaining):-1,saves);
    uint32_t owned=0,loaded=0;
    for(unsigned i=0;i<GUNS;i++)if(inventory.stock[i].owned){
        owned|=1u<<i;if(inventory.stock[i].rounds || !guns[i].capacity || spare_rounds(i))loaded|=1u<<i;
    }
    ui_weapon_palette(owned,loaded,inventory.equipped);
    ui_end_update();
    hud_dirty=false;
}
enum { SAVE_TEXT_KEYS=13, SAVE_AIR_MOTION=14 };
_Static_assert(offsetof(ActorExtra,jump)==32,"version 7 NPC state layout");
typedef struct {
    uint32_t version,count;
    Player player;Jump jump;Animation animation;Inventory inventory;
    float cooldown,speed;bool controls,widescreen;
    uint16_t camera,objective;
    Presentation presentation;CameraPath path;
    char prompt[3][160];
    bool exits[DIRECTOR_EXITS];
    CampaignProp props[CAMPAIGN_PROPS];
    Projectile projectiles[PROJECTILE_LIMIT];
} Checkpoint;
typedef struct {Journal journal;bool ai_exits[DIRECTOR_EXITS];float speed_target,speed_remaining;} SaveJournal;
static size_t checkpoint_size(void) {return sizeof(Checkpoint)+director.count*(sizeof(EntityState)+sizeof(Enemy));}
static size_t arsenal_size(void){return npc_count*sizeof(*npc_stock);}
// Version 11 introduced the compatible playback prefix. Version 12 adds both
// source clocks and active local snapshots; no runtime pointers are saved.
enum { MOTION_SAVE_BYTES=offsetof(MotionStyle,rules) };
typedef struct {
    char tag[4];uint32_t bytes,actors;
    float controlled,music,heartbeat,camera_height,scale,target,fade;
    uint16_t pending;uint8_t flags,reserved;
} SavedPlayback;
_Static_assert(MOTION_SAVE_BYTES==296 && sizeof(SavedPlayback)==44,"version 11 playback save layout");
_Static_assert(sizeof(ActorTimeline)==220,"version 12 channel clock save layout");
static size_t playback_size_for(unsigned version,unsigned snapshots){
    return sizeof(SavedPlayback)+(npc_count+1)*(4+MOTION_SAVE_BYTES+(version>=12?sizeof(ActorTimeline):0))+
        (version>=12?snapshots*ACTOR_TRANSITION_SNAPSHOT_BYTES:0);
}
static size_t playback_size(void){return playback_size_for(12,actor_save_transitions(NULL));}
static bool motion_entity(unsigned id){return !id || (director.def[id].flags&4);}
static void store_playback(void *data){
    SavedPlayback h={.tag={'A','M','C','2'},.bytes=MOTION_SAVE_BYTES+sizeof(ActorTimeline),.actors=npc_count+1,.reserved=actor_save_transitions(NULL),
        .controlled=controlled_scale,.music=music_mix,.heartbeat=heartbeat,.camera_height=camera_pose_offset,
        .scale=dodge_scale,.target=dodge_target,.fade=dodge_fade,.pending=pending_jump,
        .flags=dodge_block | (reticle_visible<<1) | (director.dodge_immortal<<2) | (director.dodge_pass_projectiles<<3)};
    uint8_t *out=data;memcpy(out,&h,sizeof h);out+=sizeof h;
    for(unsigned id=0;id<director.count;id++)if(motion_entity(id)){
        uint16_t prefix[2]={id,director_pose_started(id)};
        memcpy(out,prefix,sizeof prefix);out+=sizeof prefix;
        memcpy(out,styles+id,MOTION_SAVE_BYTES);out+=MOTION_SAVE_BYTES;
        memcpy(out,&styles[id].timeline,sizeof(ActorTimeline));out+=sizeof(ActorTimeline);
    }
    actor_save_transitions(out);
}
static bool valid_motion_clip(unsigned clip){return !clip || pose_bank_duration(clip)>0;}
static bool valid_timeline(const ActorTimeline *t){
    if(!t->active)return true;
    if(!isfinite(t->aim_age) || !isfinite(t->aim_weight) || t->aim_age<0 || t->aim_age>.081f || t->aim_weight<0 || t->aim_weight>1)return false;
    for(unsigned i=0;i<2;i++){
        const AnimationTimeline *c=t->layer+i;const AnimationEvaluation *e=t->sample+i;
        if(c->stage>4 || !valid_motion_clip(c->clip) || !valid_motion_clip(c->previous_clip) ||
           !valid_motion_clip(t->source[i]) || !valid_motion_clip(e->clip) || !valid_motion_clip(e->previous_clip) ||
           !isfinite(c->seconds) || !isfinite(c->weight) || !isfinite(t->input[i]) || c->seconds<0 || c->seconds>1 ||
           c->weight<0 || c->weight>1 || e->stage>4)return false;
        const AnimationClock *clocks[]={&c->current,&c->previous};
        for(unsigned j=0;j<2;j++){
            const AnimationClock *k=clocks[j];
            if(!isfinite(k->time) || !isfinite(k->origin) || !isfinite(k->end) || !isfinite(k->loop_start) ||
               k->end<0 || k->loop_start<0 || k->loop_start>k->end || k->loop>1)return false;
        }
        if(!isfinite(e->time) || !isfinite(e->previous_time) || !isfinite(e->current) || !isfinite(e->previous) || !isfinite(e->snapshot) ||
           e->current<-.0001f || e->previous<-.0001f || e->snapshot<-.0001f || fabsf(e->current+e->previous+e->snapshot-1)>.0001f)return false;
    }
    return true;
}
static bool restore_playback(const void *data,unsigned version){
    const uint8_t *in=data;SavedPlayback h;memcpy(&h,in,sizeof h);in+=sizeof h;
    if(memcmp(h.tag,version>=12?"AMC2":"AMC1",4) || h.bytes!=MOTION_SAVE_BYTES+(version>=12?sizeof(ActorTimeline):0) || h.actors!=npc_count+1 ||
       (version>=12?h.reserved>CAST_SLOTS+1:h.reserved!=0) || h.flags>15 ||
       !isfinite(h.controlled) || !isfinite(h.music) || !isfinite(h.heartbeat) || !isfinite(h.camera_height) ||
       !isfinite(h.scale) || !isfinite(h.target) || !isfinite(h.fade) || h.controlled<0 || h.controlled>4 ||
       h.music<0 || h.music>1 || h.heartbeat<0 || h.scale<=0 || h.target<=0 || h.fade<0 || !valid_motion_clip(h.pending))return false;
    for(unsigned id=0;id<director.count;id++)if(motion_entity(id)){
        uint16_t prefix[2];MotionStyle m={0};
        memcpy(prefix,in,sizeof prefix);in+=sizeof prefix;memcpy(&m,in,MOTION_SAVE_BYTES);in+=MOTION_SAVE_BYTES;
        if(version>=12){memcpy(&m.timeline,in,sizeof m.timeline);in+=sizeof m.timeline;if(!valid_timeline(&m.timeline))return false;}
        if(prefix[0]!=id || prefix[1]>1 || m.gun< -1 || m.gun>=GUNS || m.old_gun< -1 || m.old_gun>=GUNS ||
           m.last_gait>=CLIP_COUNT || m.dive_direction>=8 || m.dive_getup>=4 || m.rat_track>=RAT_TRACKS ||
           !isfinite(m.clock) || !isfinite(m.age) || !isfinite(m.hp) || !isfinite(m.yaw) || !isfinite(m.rat_time) ||
           !isfinite(m.pickup_retry) || !isfinite(m.render_time) || !isfinite(m.render_overlay) || !isfinite(m.exchange_weight) ||
           !isfinite(m.manual_turn) || !isfinite(m.forward_travel) || !isfinite(m.side_travel) ||
           m.clock<0 || m.age<0 || m.rat_time<0 ||
           !valid_motion_clip(m.clock_clip) || !valid_motion_clip(m.transient))return false;
        for(unsigned layer=0;layer<2;layer++)
            if(!valid_motion_clip(m.cursor[layer].clip) || !isfinite(m.cursor[layer].time) ||
               !isfinite(m.weapon_time[layer]))return false;
        if(m.ready){
            if(m.skin!=pose_bank_skin(director_text(director.def[id].model)))return false;
            m.rules=pose_skin_rules(m.skin);m.fire_rate=pose_fire_rate(m.gun<0?"empty":guns[m.gun].id);
        }
        styles[id]=m;director_resume_pose(id,prefix[1]!=0);
    }
    if(!actor_load_transitions(in,version>=12?h.reserved:0))return false;
    controlled_scale=h.controlled;music_mix=h.music;heartbeat=h.heartbeat;camera_pose_offset=h.camera_height;
    dodge_scale=h.scale;dodge_target=h.target;dodge_fade=h.fade;pending_jump=h.pending;
    dodge_block=h.flags&1;reticle_visible=(h.flags&2)!=0;
    director.dodge_immortal=(h.flags&4)!=0;director.dodge_pass_projectiles=(h.flags&8)!=0;
    MotionStyle *p=styles;
    if(p->ready)actor_motion(0,p->render_gait,p->render_time,p->render_action,p->render_overlay,p->whole,p->gun<0,pose_bank_two_handed_bones(p->gun<0?"empty":guns[p->gun].id),p->exchange_weight,0);
    if(p->ready)actor_set_timeline(0,&p->timeline);
    if(p->ready)aiming_motion(0,0,motion_player,NULL);
    return true;
}
static u64 autosave_retry_at;
static void report_autosave(void){
    SaveJob result;
    if(!async_save_result(&result))return;
    if(log_file)fprintf(log_file,"SAVE slot=%u stage=%s ok=%u\n",result.slot,result.stage,result.ok);
    if(!result.ok){
        director.autosave=true;
        autosave_retry_at=svcGetSystemTick()+5ULL*SYSCLOCK_ARM11;
    }
}
static void finish_autosave(void){
    async_save_finish();report_autosave();
}
static bool snapshot(bool background,unsigned slot,const char *stage,const Player *p,const Jump *jump,const Animation *a,float cooldown) {
    // Grounded snapshots retain the existing on-disk layout.
    unsigned version=(jump->airborne || pending_jump)?SAVE_AIR_MOTION:SAVE_TEXT_KEYS;
    for(unsigned i=1;i<director.count;i++)if(visuals[i].jump.airborne){version=SAVE_AIR_MOTION;break;}
    size_t actor_bytes=version==SAVE_AIR_MOTION?sizeof(ActorExtra):offsetof(ActorExtra,jump);
    size_t size=checkpoint_size()+sizeof(SaveJournal)+sizeof particle_sources+1+sizeof director.pause_remaining+sizeof(GameRun)+director.count*actor_bytes+arsenal_size()+playback_size()+bank_ambient_size();Checkpoint *c=calloc(1,size);if(!c) return false;
    c->version=version;c->count=director.count;c->player=*p;c->jump=*jump;c->animation=*a;c->inventory=inventory;
    c->cooldown=cooldown;c->speed=director.speed;c->controls=director.controls;c->widescreen=director.widescreen;
    c->presentation=presentation_snapshot();c->path=director.path;
    c->camera=director.camera;c->objective=director.objective;
    memcpy(c->prompt,current_objective,sizeof c->prompt);memcpy(c->exits,director.exits,sizeof c->exits);
    memcpy(c->props,campaign_props,sizeof c->props);
    memcpy(c->projectiles,campaign_projectiles,sizeof c->projectiles);
    EntityState *state=(EntityState*)(c+1);memcpy(state,director.state,director.count*sizeof(*state));
    memcpy(state+director.count,actors,director.count*sizeof(*actors));
    SaveJournal *extra=(SaveJournal*)((char*)c+checkpoint_size());extra->journal=journal_state;
    memcpy(extra->ai_exits,director.ai_exits,sizeof extra->ai_exits);
    extra->speed_target=director.speed_target;extra->speed_remaining=director.speed_remaining;
    memcpy(extra+1,particle_sources,sizeof particle_sources);uint8_t *tail=(uint8_t*)(extra+1)+sizeof particle_sources;
    *tail=director.player_slow;memcpy(tail+1,director.pause_remaining,sizeof director.pause_remaining);
    memcpy(tail+1+sizeof director.pause_remaining,&game_run,sizeof game_run);
    uint8_t *saved_actors=tail+1+sizeof director.pause_remaining+sizeof game_run;
    for(unsigned i=0;i<director.count;i++)memcpy(saved_actors+i*actor_bytes,visuals+i,actor_bytes);
    uint8_t *ammo=saved_actors+director.count*actor_bytes;
    memcpy(ammo,npc_stock,arsenal_size());
    store_playback(ammo+arsenal_size());
    bank_store_ambient(ammo+arsenal_size()+playback_size());
    SaveJob job={.slot=slot,.signature=director_signature(),.data=c,.size=size};
    snprintf(job.stage,sizeof job.stage,"%s",stage);
    snprintf(job.room,sizeof job.room,"%s",campaign_room_name());
    if(log_file)fprintf(log_file,"CHECKPOINT slot=%u stage=%s room=%s position=%.6f,%.6f,%.6f bytes=%lu background=%u\n",
                        slot,stage,job.room,p->position.x,p->position.y,p->position.z,(unsigned long)size,background);
    if(background){
        if(async_save_submit(&job))return true;
        free(c);return false;
    }
    finish_autosave();
    job.ok=save_write(job.slot,job.stage,job.room,job.signature,job.data,job.size);free(c);
    if(log_file)fprintf(log_file,"SAVE slot=%u stage=%s ok=%u\n",slot,stage,job.ok);
    return job.ok;
}
static bool store_state(unsigned slot,const char *stage,const Player *p,const Jump *jump,const Animation *a,float cooldown){
    return snapshot(false,slot,stage,p,jump,a,cooldown);
}
static bool valid_animation(const Animation *a){
    return (unsigned)a->gait<CLIP_COUNT && (unsigned)a->previous_gait<CLIP_COUNT && (unsigned)a->action<CLIP_COUNT &&
           (unsigned)a->weapon<WEAPON_COUNT && isfinite(a->gait_time) && isfinite(a->previous_time) && isfinite(a->action_time) &&
           isfinite(a->transition) && isfinite(a->script_time);
}
static void restore_objectives(const Checkpoint *c) {
    if(c->version>=SAVE_TEXT_KEYS){
        memcpy(current_objective,c->prompt,sizeof current_objective);
        return;
    }
    const char *keys[3]={0};unsigned visible=0;
    for(unsigned i=0;i<3;i++)if(c->prompt[i][0]){
        visible|=1u<<i;
        keys[i]=localization_key_for_saved_text(c->prompt[i],sizeof c->prompt[i]);
    }
    director_recover_objectives(c->objective,visible,keys);
    for(unsigned i=0;i<3;i++)
        copy_text_key(current_objective[i],sizeof current_objective[i],keys[i]);
}
static void restore_journal(const Journal *saved,unsigned version) {
    journal_state=*saved;
    if(version>=SAVE_TEXT_KEYS)return;
    for(unsigned i=0;i<3;i++){
        size_t size=sizeof saved->items[i];
        copy_text_key(journal_state.items[i],size,localization_key_for_saved_text(saved->items[i],size));
    }
    size_t size=sizeof saved->caption;
    copy_text_key(journal_state.caption,size,localization_key_for_saved_text(saved->caption,size));
}
static bool restore_state(const SaveHeader *h,const Checkpoint *c,Player *p,Jump *j,Animation *a,float *cooldown) {
    size_t actor_bytes=c->version>=SAVE_AIR_MOTION?sizeof(ActorExtra):offsetof(ActorExtra,jump);
    size_t fixed=checkpoint_size()+(c->version>=3?sizeof(SaveJournal):0)+(c->version>=4?sizeof particle_sources:0)+
        (c->version>=5)+(c->version>=6?sizeof director.pause_remaining:0)+(c->version>=7?sizeof(GameRun)+director.count*actor_bytes:0)+
        (c->version>=8?arsenal_size():0);
    size_t playback=0;
    if(c->version>=11){
        if(h->bytes<fixed+sizeof(SavedPlayback))return false;
        SavedPlayback saved;memcpy(&saved,(const uint8_t*)c+fixed,sizeof saved);
        if(saved.reserved>CAST_SLOTS+1)return false;
        playback=playback_size_for(c->version,saved.reserved);fixed+=playback;
    }
    if(!director_signature_matches(h->signature) || c->version<2 || c->version>SAVE_AIR_MOTION || c->count!=director.count ||
       (c->version>=8?h->bytes<fixed:h->bytes!=fixed) ||
       (c->version>=9 && (c->inventory.infinite_ammo>>GUNS)) || c->inventory.pills>8 || c->inventory.equipped< -1 || c->inventory.equipped>=GUNS || (!memchr(c->prompt[0],0,160) || !memchr(c->prompt[1],0,160) || !memchr(c->prompt[2],0,160)) ||
       (c->camera!=DIRECTOR_NONE && c->camera>=director.count) || !valid_animation(&c->animation) || !isfinite(c->speed) || !isfinite(c->cooldown) ||
       (c->inventory.zoom!=1 && c->inventory.zoom!=2 && c->inventory.zoom!=4)) return false;
    const EntityState *st=(const EntityState*)(c+1);
    memcpy(director.state,st,c->count*sizeof(*st));
    memcpy(campaign_projectiles,c->projectiles,sizeof c->projectiles);
    if(!director_valid_state() || !combat_valid()) return false;
    // A save made after premature activation must still get its real
    // activation event when the script assigns the opponent.
    for(unsigned id=1;id<director.count;id++)
        if(director_needs_target(id))director.state[id].activated=false;
    memcpy(actors,st+c->count,c->count*sizeof(*actors));
    for(unsigned i=0;i<c->count;i++){
        if(!valid_animation(&actors[i].animation))return false;
        retail_restore_animation(&actors[i].animation,actors[i].body.crouched);
    }
    if(c->version>=8){
        const uint8_t *data=(const uint8_t*)c+fixed-arsenal_size()-playback;
        memcpy(npc_stock,data,arsenal_size());
        for(unsigned i=0;i<npc_count;i++){
            const NpcAmmo *ammo=npc_stock+i;
            if(ammo->held>GUNS || ((ammo->issued|ammo->infinite|ammo->supplied)>>GUNS))return false;
            for(int g=0;g<GUNS;g++)if(ammo->rounds[g]>guns[g].capacity)return false;
        }
        if(playback && !restore_playback(data+arsenal_size(),c->version))return false;
        if(!bank_restore_ambient(data+arsenal_size()+playback,h->bytes-fixed))return false;
    }else{
        for(unsigned i=1;i<director.count;i++)if(director.def[i].flags&4){
            int gun=find_gun(director_text(st[i].weapon));equip_npc(i,gun);
            if(st[i].infinite_ammo && gun>=0)arsenals[i]->infinite|=1u<<gun;
        }
    }
    if(c->version>=3){
        const SaveJournal *extra=(const SaveJournal*)((const char*)c+checkpoint_size());
        for(unsigned i=0;i<3;i++)if(!memchr(extra->journal.items[i],0,sizeof extra->journal.items[i]))return false;
        if(!memchr(extra->journal.caption,0,sizeof extra->journal.caption) || !isfinite(extra->journal.seconds) ||
           !isfinite(extra->speed_remaining) || !isfinite(extra->speed_target))return false;
        if(c->version>=4){
            memcpy(particle_sources,extra+1,sizeof particle_sources);if(!particles_valid())return false;
            particles_restore_bindings();
        }
        if(c->version>=5){
            const uint8_t *tail=(const uint8_t*)(extra+1)+sizeof particle_sources;director.player_slow=*tail!=0;
            if(c->version>=6){
                memcpy(director.pause_remaining,tail+1,sizeof director.pause_remaining);
                if(c->version>=7){
                    GameRun restored;memcpy(&restored,tail+1+sizeof director.pause_remaining,sizeof restored);
                    if(!game_run_valid(&restored))return false;
                    game_run=restored;
                    const uint8_t *saved=tail+1+sizeof director.pause_remaining+sizeof game_run;
                    for(unsigned i=0;i<director.count;i++){
                        ActorExtra *v=visuals+i;*v=(ActorExtra){0};
                        memcpy(v,saved+i*actor_bytes,actor_bytes);
                        if(!isfinite(v->jump.velocity) || !isfinite(v->air_velocity.x) || !isfinite(v->air_velocity.z) ||
                           ((v->dodge_remaining>0 || (v->jump.airborne && !(i && v->dodge==JUMP))) &&
                           (v->dodge<DODGE_FORWARD || v->dodge>DODGE_RIGHT)))return false;
                        if(v->grin_ms>2000)v->grin_ms=0;
                        if(!isfinite(v->seconds) || !isfinite(v->delay) || !isfinite(v->dodge_remaining) ||
                           v->seconds<0 || v->face>2 || v->default_weapon>1 || v->dodge>=CLIP_COUNT ||
                           v->patrol_count>6 || (v->patrol_count && v->waypoint>=v->patrol_count))return false;
                        for(unsigned k=0;k<v->patrol_count;k++)if(v->patrol[k]>=director.count)return false;
                    }
                }
                for(unsigned i=0;i<CAMPAIGN_PROPS;i++)if(!isfinite(director.pause_remaining[i]) || director.pause_remaining[i]<0)return false;
            }
        }
        restore_journal(&extra->journal,c->version);memcpy(director.ai_exits,extra->ai_exits,sizeof director.ai_exits);
        director.speed_target=extra->speed_target;director.speed_remaining=extra->speed_remaining;
    }
    memcpy(director.exits,c->exits,sizeof c->exits);memcpy(campaign_props,c->props,sizeof c->props);
    director.speed=c->speed;director.controls=c->controls;director.camera=c->camera;director.widescreen=c->widescreen;
    if(c->path.path!=DIRECTOR_NONE && (camera_path_duration(c->path.path)<=0 || c->path.owner>=director.count))return false;
    presentation_restore(c->presentation,c->widescreen);director.path=c->path;
    // Older checkpoints may have been written while the kill camera hid the HUD.
    if(death_camera())presentation.visibility=(Tween){.first=1,.last=1};
    director.objective=c->objective;restore_objectives(c);
    *p=c->player;*j=c->jump;*a=c->animation;inventory=c->inventory;*cooldown=c->cooldown;
    retail_restore_animation(a,p->crouched);
    if(inventory.equipped!=SNIPER)inventory.zoom=1;
    // Retail scripts only grant the player infinite ammo for the bat and pipe.
    // Older saves recorded a single flag even when a different weapon was drawn.
    if(c->version<9)inventory.infinite_ammo=0;
    director_repair_fire_checkpoint();
    director_restore_poses();
    // Repair an already saved failed stunt only when its protected story actor
    // is below every floor in its room. Do not snap live cinematic jumps or
    // ordinary enemies back onto navigation while the game is running.
    if(director.controls)for(unsigned id=1;id<director.count;id++){
        EntityState *e=director.state+id;ActorExtra *v=visuals+id;
        if(!(director.def[id].flags&4) || !e->enabled || e->dead || e->hostile || !e->invulnerable ||
           e->target>=director.count || !v->jump.airborne || v->dodge_remaining>0)continue;
        Point before=e->position;
        if(!campaign_nav_recover_below_room(&e->position,e->room))continue;
        v->jump=(Jump){0};v->air_velocity=(HorizontalVelocity){0};
        actors[id].body.position=e->position;campaign_nav_reset(paths+id);
        if(log_file)fprintf(log_file,"RECOVERY scripted_actor=%s room=%u from=%.3f,%.3f,%.3f to=%.3f,%.3f,%.3f\n",
            director_text(director.def[id].name),e->room,before.x,before.y,before.z,e->position.x,e->position.y,e->position.z);
    }
    if(!enter(director.state[0].room))return false;
    combat_restore_supports();
    return true;
}
static void restart_frame_clock(APT_HookType event,void *context){
    if(event==APTHOOK_ONRESTORE || event==APTHOOK_ONWAKEUP)*(bool*)context=true;
}
static bool run_map(const char *stage,UiChoice *next,char following[64],const SaveHeader *header,const Checkpoint *saved) {
    memset(flashes,0,sizeof flashes);
    u64 load_begin=svcGetSystemTick();
    unsigned automatic_slot=save_autosave_slot(stage);
    autosave_retry_at=0;
    RoomTiming timing={0};
    Player p;
    ui_level_loading(stage);
    if(!room_campaign(stage,&p,!strcmp(stage,"part0_level1"))) return false;
    GroundAnchor ground_anchor={p.position,campaign_room_id()};
    ui_loading_progress(75);
    bool ok=false;
    director_motion_guard(campaign_panel_blocked);
    if(!localization_open() || !game_rules_enter(stage) || !presentation_open(stage,chapter) || !director_open(stage,action,log_file) || !campaign_collision()) goto done;
    campaign_bind_items();
    director_contact_frame(campaign_contact_frame);
    director_mesh_contact(campaign_body_contact);
    director_collision_relevance(campaign_collision_relevant);
    room_motion_range(director_prop_travel());
    styles=calloc(director.count,sizeof(*styles));
    visuals=calloc(director.count,sizeof(*visuals));actors=calloc(director.count,sizeof(*actors));paths=calloc(director.count,sizeof(*paths));
    platforms=calloc(director.count,sizeof(*platforms));
    if(!styles || !visuals || !actors || !paths || !platforms || !open_arsenals() || !campaign_nav_open(stage) || !combat_open() || !particles_open() || !actor_campaign_moves() || !actor_rifle()) goto done;
    campaign_nav_guard(campaign_npc_passage);
    ui_loading_progress(85);
    sound_ready=phone_open(false);
    if(sound_ready) phone_finish_calls();
    for(unsigned i=0;i<CAST_SLOTS;i++) actor_ids[i]=DIRECTOR_NONE;
    EntityState *player=director.state;
    player->position=p.position;player->room=campaign_room_id();player->yaw=p.yaw;
    player_listener(player->room,&p);
    if(!saved) {director_set_health(0,health_fraction*maximum_health());director_start();}
    if(log_file) {fprintf(log_file,"CAMPAIGN start=%s room=%u entities=%u\n",stage,campaign_room_id(),director.count);fflush(log_file);}
    Camera camera={0};Effects fx={0};Animation anim={0};Jump jump={0};TouchInput touch={0};
    motion_effects=&fx;motion_player=&p;motion_camera=&camera;motion_player_animation=&anim;motion_jump=&jump;pending_jump=0;dodge_scale=dodge_target=1;dodge_fade=0;dodge_block=false;reticle_visible=true;
    controlled_scale=1;music_mix=1;heartbeat=0;camera_pose_offset=0;
    float cooldown=0,death_time=0;
    DeathCamera death_orbit={0};
    unsigned death_owner=DIRECTOR_NONE;
    unsigned count=0,frames=0,rendered_zoom=1;
    if(saved && !restore_state(header,saved,&p,&jump,&anim,&cooldown)) goto done;
    // The opening timer runs after the comic, while Max and the waiting cast
    // still share a staging room. Older autosaves can resume inside this gap.
    if(presentation.fade_from==0x000000ff && presentation.fade_to==0x000000ff)
        director_hold_opening_controls();
    if(saved && saved->version<11)for(unsigned i=0;i<director.count;i++){
        styles[i].skip_past=true;
        const Animation *restored=i?&actors[i].animation:&anim;
        if(attacking(restored->action)){
            int gun=i?find_gun(director_text(director.state[i].weapon)):inventory.equipped;
            configure_motion(styles+i,i,gun);
            styles[i].previous_fire_paid=saved->version<10;
            styles[i].cursor[1].clip=styles[i].shots[0];
            styles[i].cursor[1].time=restored->action_time;
        }
    }
    player_listener(player->room,&p);
    const GameTuning *tuning=game_tuning();
    combat_set_health_scales(tuning->player_health,tuning->enemy_health);
    if(retry_deaths>game_run.deaths)game_run.deaths=retry_deaths;
    retry_deaths=0;unsigned locked=DIRECTOR_NONE;float look_idle=0,since_hit=0;
    float focus_distance=0,focus_weight=0;
    player_crouched=p.crouched;
    if(saved && log_file){fprintf(log_file,"LOAD stage=%s room=%u\n",stage,player->room);fflush(log_file);}
    if(!saved) director.autosave=true;
    float air_steering=!strcmp(director_text(director.def[0].model),"young_max_payne")?3.f:2.5f;
    Point fall_reference=p.position;
    unsigned physics_room=player->room;
    if(!jump.airborne && physics_room==campaign_room_id())remember_ground(&ground_anchor,&p);
    // These recur for every bullet/casing. Reserve their complete variants
    // before optional weapon tails can consume the bounded stage cache.
    bank_preload("projectiles","bullethit_generic");
    bank_preload("projectiles","casehit_generic");
    preload_weapon_sounds(true);
    ui_loading_progress(87);
    campaign_visit_surfaces(preload_footsteps);
    ui_loading_progress(88);
    director_preload_sounds(bank_preload);
    ui_loading_progress(89);
    // Optional weapon tails must not evict the budget for steps or opening props.
    preload_weapon_sounds(false);
    ui_loading_progress(90);
    if(!preload_stage_models() || !warm_entry_models())goto done;
    unsigned promoted=campaign_upgrade_graphics();
    if(log_file)fprintf(log_file,"LOAD graphics auto extra_textures=%u linear_free=%lu vram_free=%lu\n",
        promoted,(unsigned long)linearSpaceFree(),(unsigned long)vramSpaceFree());
    // A worker needs its own stack. If the system cannot provide it, use
    // the verified manual write path for this map instead of aborting load.
    bool background_saves=async_save_open();
    if(!background_saves && log_file)fputs("SAVE worker unavailable, using synchronous checkpoints\n",log_file);
    pose_bank_prepare_cache();
    warm_nearby_poses();
    if(log_file){
        PoseCacheStats cache=pose_bank_cache_stats();
        fprintf(log_file,"LOAD pose_cache pages=%u frames=%u bytes=%lu linear_free=%lu\n",
                cache.pages,cache.frames,(unsigned long)cache.cache_bytes,(unsigned long)linearSpaceFree());
    }
    u64 gyro_begin=svcGetSystemTick();gyro_prepare(ui_settings.gyro);
    if(log_file)fprintf(log_file,"LOAD gyro stage=%s enabled=%u elapsed_ms=%.2f\n",stage,ui_settings.gyro,(svcGetSystemTick()-gyro_begin)*(1000./SYSCLOCK_ARM11));
    campaign_update_moving_rooms();
    // Select the opening camera's room while the loading screen is still up.
    if(director_view_room()!=campaign_room_id() && !enter(director_view_room()))goto done;
    ui_loading_progress(100);
    if(log_file){fprintf(log_file,"LOAD ready stage=%s elapsed_ms=%.1f\n",stage,(svcGetSystemTick()-load_begin)*(1000./SYSCLOCK_ARM11));fflush(log_file);}
    hud_dirty=true;ok=true;
    u64 previous=svcGetSystemTick(),ready_tick=previous;bool control_logged=false,control_draw_logged=false;
    int pending_reload=-1;
    bool woke=false;
    aptHookCookie clock_hook;
    aptHook(&clock_hook,restart_frame_clock,&woke);
    while(aptMainLoop()) {
        u64 frame_start=svcGetSystemTick();
        if(woke){
            pending_reload=-1;
            // HOME and sleep are outside active play, including in New York Minute.
            previous=frame_start;touch=(TouchInput){0};woke=false;
        }
        SetupTiming setup={0};u64 section=frame_start;
        unsigned frame_room=campaign_room_id();
        async_log_watch("audio");
        bank_tick();
        async_log_watch("setup");
        setup.audio=svcGetSystemTick()-section;section=svcGetSystemTick();
        report_autosave();
        if(director.failed){ok=false;break;}
        if(director.reload) {
            async_log_watch(NULL);
            finish_autosave();
            int retry_slot=save_latest(automatic_slot);
            if(log_file)fprintf(log_file,"RETRY stage=%s slot=%d\n",stage,retry_slot);
            if(retry_slot>=0){ui_save_slot=(unsigned)retry_slot;*next=UI_LOAD;}
            else snprintf(following,64,"%s",stage);
            break;
        }
        if(director.novel) {
            async_log_watch(NULL);
            gyro_set_active(false);
            if(!(ok=read_notes())) break;
            previous=svcGetSystemTick();continue;
        }
        if(director.next_level || director.finished) {
            async_log_watch(NULL);
            gyro_set_active(false);
            if(director.next_level)game_rules_finish(director_text(director.next_level),player->hp/maximum_health()+inventory.pills*game_pill_fraction());
            if(director.next_level) snprintf(following,64,"%s",director_text(director.next_level));
            if(director.finished) {
                following[0]=0;
                if(!strcmp(stage,"p3_l7-3") && game_run.mode==DEAD_ON_ARRIVAL && !save_completion())ui_notice(MP_TEXT("Не удалось записать прохождение на SD","Could not save progress to SD"));
                if(C3D_FrameBegin(0)) C3D_FrameEnd(0);
                bank_clear();movie_play("credits.mpv");
                if(!strcmp(stage,"p3_l7-3") && game_run.mode==NEW_YORK_MINUTE){
                    unsigned best,seconds=(unsigned)ceilf(game_run.elapsed);
                    if(!save_race_time(seconds,&best))ui_notice(MP_TEXT("Не удалось записать рекорд","Could not save the record"));
                    ui_race_finish(seconds,best);
                }
                if(!strcmp(stage,"p3_l7-3") && game_run.mode==DEAD_ON_ARRIVAL)snprintf(following,64,"end_combat");
            }
            break;
        }
        int previous_gun=inventory.equipped;
        unsigned view_room=director_view_room();
        if(view_room!=campaign_room_id()) {
            u64 load_start=svcGetSystemTick();
            if(!(ok=enter(view_room))) break;
            previous+=svcGetSystemTick()-load_start;
            camera=(Camera){0};
            death_orbit=(DeathCamera){0};
        }
        if(physics_room!=player->room){
            physics_room=player->room;jump=(Jump){0};fall_reference=player->position;
            visuals[0].air_velocity=(HorizontalVelocity){0};
        }
        p.position=player->position;p.yaw=player->yaw;
        bool player_input=!player->dead && director.controls && player->room==view_room && !death_camera();
        if(!player_input)pending_reload=-1;
        if(player_input && !control_logged){
            control_logged=true;
            if(log_file)fprintf(log_file,"LOAD controls stage=%s after_ready_ms=%.1f\n",stage,(svcGetSystemTick()-ready_tick)*(1000./SYSCLOCK_ARM11));
        }
        setup.room=svcGetSystemTick()-section;section=svcGetSystemTick();
        if(player_input)campaign_panel_contact(&p,jump.airborne);
        setup.contact=svcGetSystemTick()-section;section=svcGetSystemTick();
        if(director.autosave && player_input && !player->dead && svcGetSystemTick()>=autosave_retry_at) {
            u64 save_start=svcGetSystemTick();
            if(snapshot(background_saves,automatic_slot,stage,&p,&jump,&anim,cooldown))director.autosave=false;
            else autosave_retry_at=svcGetSystemTick()+5ULL*SYSCLOCK_ARM11;
            previous+=svcGetSystemTick()-save_start;
        }
        setup.save=svcGetSystemTick()-section;section=svcGetSystemTick();
        gyro_set_active(ui_settings.gyro && player_input && !player->dead);
        setup.gyro=svcGetSystemTick()-section;section=svcGetSystemTick();
        hidScanInput();u32 down=hidKeysDown(),held=hidKeysHeld();
        setup.input=svcGetSystemTick()-section;
        if(down&KEY_START) {
            pending_reload=-1;
            async_log_watch(NULL);
            ui_weapon_close();gyro_set_active(false);
            finish_autosave();bank_pause(true);
            bool can_save=!player->dead && (!game_save_limit() || game_run.saves<game_save_limit());
            CampaignPause pause={.player=&p,.animation=&anim,.effects=&fx,.entry=camera,.zoom=rendered_zoom};
            // Keep a frozen dive in frame when the torso is below standing height.
            Player subject=p;
            subject.position.y+=fmaxf(-.5f,camera_pose_offset);
            scene_pause_begin(&pause.orbit,&camera,&subject);
            UiChoice choice=player_input?ui_pause_menu(can_save,pause_frame,&pause):ui_menu(true,can_save);
            if(choice==UI_ANIMATIONS){room_animation_gallery();choice=UI_RESUME;}
            if(choice==UI_JOURNAL){
                char task[483],items[3][96],message[sizeof journal_state.caption];objective_text(task);
                for(unsigned i=0;i<3;i++)localization_read(journal_state.items[i],items[i],sizeof items[i]);
                localization_read(journal_state.caption,message,sizeof message);ui_journal(task,items,message);choice=UI_RESUME;
            }
            bank_pause(false);
            if(choice==UI_SAVE) {
                if(game_save_limit())game_run.saves++;
                if(!store_state(ui_save_slot,stage,&p,&jump,&anim,cooldown)){
                    if(game_save_limit())game_run.saves--;
                    ui_notice(MP_TEXT("Ошибка сохранения","Save failed"));
                }
                choice=UI_RESUME;
            }
            if(choice!=UI_RESUME){*next=choice;break;}
            if(sound_ready) phone_volume();
            gyro_prepare(ui_settings.gyro);
            previous=svcGetSystemTick();touch=(TouchInput){0};hud_dirty=true;continue;
        }
        if(player->dead){
            if(!death_time){
                death_orbit=(DeathCamera){0};
                death_owner=0;
                hud_dirty=true;camera=(Camera){0};inventory.slow=false;bank_time_scale(1);
                pending_jump=0;director.can_use=false;visuals[0].jump=jump;
            }
            if(hud_dirty || hud_loading!=(anim.action==RELOAD)) hud(anim.action==RELOAD);
            if(down&KEY_A){retry_deaths=game_run.deaths+1;director.reload=true;continue;}
            if(!death_time && styles[0].ready)
                configure_death(styles,0,styles[0].gun>=0 && pose_bank_two_handed(guns[styles[0].gun].id));
            float death_length=styles[0].ready && styles[0].gait[FALL]?pose_bank_duration(styles[0].gait[FALL]):actor_duration(FALL);

            u64 tick=svcGetSystemTick();
            float step=fminf(.05f,(float)(tick-previous)/SYSCLOCK_ARM11);
            previous=tick;
            capture_supports(0);
            presentation_tick(step);director_camera_tick(step);
            float dt=step*director.speed;
            tick_flashes(dt);
            tick_face_expressions(dt);
            director_tick(dt);
            if(director.reload || !player->dead || player->room!=view_room)continue;
            ride_supports(0,dt);
            if(director.collision_dirty){if(!(ok=campaign_collision()))break;director.collision_dirty=false;}
            // The camera can remain up long after the final animation frame.
            // Advance physical supports on world time even when the pose stops.
            for(unsigned i=1;i<director.count;i++){
                EntityState *e=director.state+i;
                if(!(director.def[i].flags&4) || !e->enabled)continue;
                if(e->dead)move_corpse(i,&actors[i].body,dt,0,0);
                else {actors[i].body.position=e->position;actors[i].body.yaw=e->yaw;}
            }
            combat_settle_drops(dt);tick_casings(dt);
            move_corpse(0,&p,dt,death_time,fminf(step,fmaxf(0,death_length-death_time)));
            jump=visuals[0].jump;physics_room=player->room;
            if(player->room!=view_room)continue;
            p.pitch=-.18f;
            float advance=fminf(step,fmaxf(0,death_length-death_time));
            death_time+=step;anim.scripted=0;anim.action=IDLE;
            actor_step(&anim,FALL,1,advance);
            Point pivot=death_camera_pivot(p.position,death_time,death_length);
            Camera framed={0};
            if(director.path.path!=DIRECTOR_NONE && director.path.parented && !director.path.owner){
                camera_path_view(&framed,director.path.path,director.path.time,&p);
            }else{
                // Stay on the last side when a track finishes while waiting
                // for a retry. Only trace the shoulder as a last resort.
                Point back=death_orbit.arm;
                if(!back.x && !back.z)back=(Point){-2*sinf(p.yaw),.85f,-2*cosf(p.yaw)};
                framed.eye=(Point){pivot.x+back.x,pivot.y+back.y,pivot.z+back.z};
            }
            combat_camera_bodies(0,player->room);
            bool framed_body=scene_death_camera(&death_orbit,&framed,pivot,step,cinematic_obstacle);
            if(framed_body)camera=framed;
            else scene_camera_sweep(&camera,&p,0,camera_obstacle);
            player_listener(player->room,&p);
            Enemy cast[CAST_SLOTS]={0};
            if(!(ok=local_cast(&p,&camera,framed_body?&pivot:NULL,cast,&count) && prepare_models(count)))break;
            retail_motion(0,0,&anim,&p,inventory.equipped,advance,0,0,MOTION_NONE);
            rendered_zoom=1;
            room_render_campaign(&p,&anim,&camera,&fx,cast,count,inventory.equipped<0,rendered_zoom);
            continue;
        }
        death_time=0;
        async_log_watch("player");
        u64 now=svcGetSystemTick();
        float wall_time=(float)(now-previous)/SYSCLOCK_ARM11;
        float real=fminf(.05f,wall_time);previous=now;
        if(player_input && !player->dead){
            game_run.elapsed+=wall_time;game_run.chapter_time+=wall_time;
            game_rules_watch(player->hp/maximum_health()+inventory.pills*game_pill_fraction(),wall_time);
            if(game_run.mode==NEW_YORK_MINUTE){
                int before=(int)ceilf(game_run.remaining);
                game_run.remaining=fmaxf(0,game_run.remaining-wall_time);
                int seconds=(int)ceilf(game_run.remaining);
                if(before!=seconds){hud_dirty=true;if(seconds<=10)bank_sound(0,"menu","timeout");}
                if(!seconds){player->dead=true;player->hp=0;hud_dirty=true;continue;}
            }
        }
        u32 physical_buttons=held;
        down=ui_game_keys(down);held=ui_game_keys(held);
        if(journal_state.seconds>0){
            journal_state.seconds=fmaxf(0,journal_state.seconds-real);
            if(!journal_state.seconds)hud_dirty=true;
        }
        touchPosition pen={0};if(held&KEY_TOUCH)hidTouchRead(&pen);
        unsigned buttons=TOUCH_BIT(TOUCH_CROUCH)|TOUCH_BIT(TOUCH_WEAPON);
        if(director.player_slow && ui_touch_slow())buttons|=TOUCH_BIT(TOUCH_SLOW);
        if(ui_touch_shortcuts())buttons|=TOUCH_SHORTCUTS;
        TouchAction gesture=touch_update(&touch,held&KEY_TOUCH,pen.px,pen.py,buttons);
        uint32_t owned_weapons=0;
        for(unsigned i=0;i<GUNS;i++)if(inventory.stock[i].owned)owned_weapons|=1u<<i;
        WeaponChoice choice=ui_weapon_input(down&KEY_TOUCH,pen.px,pen.py,
            player_input && presentation_value(presentation.visibility)>=.5f,owned_weapons,inventory.equipped);
        if(choice.consumed){touch.origin=TOUCH_WEAPON;gesture=(TouchAction){0};}
        if(choice.changed)hud_dirty=true;
        if(choice.selected!=inventory.equipped){
            inventory.equipped=choice.selected;inventory.zoom=1;actor_action(&anim,IDLE);
            bank_sound(0,"hud","weaponselectionconfirmed");
        }else if(choice.changed)bank_sound(0,"hud","weaponselectionchanges");
        if(player_input && (down&KEY_TOUCH)) {
            if(gesture.pressed==TOUCH_JOURNAL){
                char task[483],items[3][96],message[sizeof journal_state.caption];
                objective_text(task);
                for(unsigned i=0;i<3;i++)localization_read(journal_state.items[i],items[i],sizeof items[i]);
                localization_read(journal_state.caption,message,sizeof message);
                bank_pause(true);
                gyro_set_active(false);
                ui_journal(task,items,message);bank_pause(false);
                previous=svcGetSystemTick();touch=(TouchInput){0};hud_dirty=true;continue;
            }
            if(gesture.pressed==TOUCH_HEAL) down|=KEY_SELECT;
            if(gesture.pressed==TOUCH_CROUCH && inventory.dodge_time<=0 && !jump.airborne && !pending_jump &&
               !(styles[0].recovery && styles[0].transient && styles[0].transient!=styles[0].land)) {
                scene_toggle_crouch(&p);
                player_crouched=p.crouched;hud_dirty=true;
            }
        }
        bool toggle_slow=(down&KEY_ZL) || ((down&KEY_TOUCH) && gesture.pressed==TOUCH_SLOW);
        if(player_input && toggle_slow && director.player_slow && !dodge_block && (inventory.slow || inventory.bullet_time>.001f)){
            inventory.slow=!inventory.slow;hud_dirty=true;
        }
        if(ui_touch_shortcuts() && gesture.pressed==TOUCH_FIRE)down|=KEY_R;
        if(ui_touch_shortcuts() && gesture.held==TOUCH_FIRE)held|=KEY_R;

        MotionEvent interaction=MOTION_NONE;
        bool used_object=false;
        if(player_input && (down&KEY_SELECT) && inventory.pills && player->hp<maximum_health() && inventory.recovery<=0) {
            float immediate=fminf(tuning->immediate,game_pill_fraction());
            director_set_health(0,fminf(maximum_health(),player->hp+maximum_health()*immediate));
            // The retail ShootPainkiller frame channel owns its sound.
            interaction=MOTION_MEDICINE;inventory.pills--;inventory.recovery=2;hud_dirty=true;
        }
        if(inventory.recovery>0){float step=fminf(real,inventory.recovery);director_set_health(0,fminf(maximum_health(),player->hp+(game_pill_fraction()-fminf(tuning->immediate,game_pill_fraction()))*.5f*maximum_health()*step));
            inventory.recovery-=step;hud_dirty=true;}
        if(player_input && inventory.slow && !dodge_block) {
            int before=(int)(inventory.bullet_time*86);
            // Charge only the unscaled time actually advanced by gameplay.
            inventory.bullet_time=fmaxf(0,inventory.bullet_time-real/15.f);
            if(inventory.bullet_time==0) inventory.slow=false;
            if(before!=(int)(inventory.bullet_time*86)) hud_dirty=true;
        }
        bool slowed=player_input && inventory.slow && !dodge_block;
        float target=slowed?.2f:1.f;
        controlled_scale+=fminf(fabsf(target-controlled_scale),real*.8f/(slowed?.3f:.5f))*((target>controlled_scale)-(target<controlled_scale));
        if(dodge_fade>0){float step=fminf(real,dodge_fade);dodge_scale+=(dodge_target-dodge_scale)*(step/dodge_fade);dodge_fade-=step;}
        float time_scale=player_input?fminf(controlled_scale,dodge_scale):1;
        bool quiet=slowed || (player_input && dodge_scale<.99f);
        music_mix=quiet?fmaxf(0,music_mix-real*2):fminf(1,music_mix+real*2);
        bank_music_level(music_mix);
        if(quiet){heartbeat+=real;if(heartbeat>=1.25f){bank_sound(0,"menu","slomo_heartbeat");heartbeat=fmodf(heartbeat,1.25f);}}
        else heartbeat=0;
        float dt=real*director.speed*time_scale;
        tick_flashes(dt);
        tick_face_expressions(dt);
        combat_slow_rounds(director.speed*time_scale<.99f);
        bank_time_scale(player_input && (inventory.slow || inventory.dodge_time>0)?.72f:1.f);
        if(!player_input) down=held=0;
        if((down&KEY_Y) && inventory.equipped>=0) {
            const unsigned order[]={BAT,PIPE,EAGLE,DUAL_PISTOL,PISTOL,JACKHAMMER,PUMP,SAWED,COMMANDO,DUAL_INGRAM,INGRAM,M79,GRENADE,MOLOTOV,SNIPER};
            unsigned start=0;while(start<GUNS && order[start]!=(unsigned)inventory.equipped)start++;
            for(int delta=1;delta<=GUNS;delta++){int k=order[(start+delta)%GUNS];if(inventory.stock[k].owned){inventory.equipped=k;break;}}
            hud_dirty=true;inventory.zoom=1;actor_action(&anim,IDLE);
        }
        if(player_input && (down&KEY_X) && inventory.equipped>=0 &&
           guns[inventory.equipped].capacity && spare_rounds(inventory.equipped))
            pending_reload=inventory.equipped;
        circlePosition move={0},look={0};hidCircleRead(&move);hidCstickRead(&look);
        GameSticks sticks=ui_game_sticks(physical_buttons,move.dx,move.dy,look.dx,look.dy);
        styles[0].manual_turn=0;
        float x=player_input?sticks.x:0,z=player_input?sticks.z:0;
        bool focused=false;
        if(player_input) {
            GyroLook motion=gyro_read(real,ui_settings.gyro_horizontal,ui_settings.gyro_vertical,ui_settings.gyro_deadzone);
            float turn=sticks.turn,pitch=sticks.pitch;
            float manual_yaw=touch_look_angle(turn+!!(held&KEY_DRIGHT)-!!(held&KEY_DLEFT),gesture.dx,real,ui_settings.stick_horizontal,ui_settings.touch_horizontal,false);
            float manual_pitch=touch_look_angle(pitch+!!(held&KEY_DUP)-!!(held&KEY_DDOWN),gesture.dy,real,ui_settings.stick_vertical,ui_settings.touch_vertical,true);
            styles[0].manual_turn=manual_yaw/inventory.zoom;
            p.yaw+=styles[0].manual_turn+motion.yaw/inventory.zoom;
            float angle=(manual_pitch+motion.pitch)/inventory.zoom;
            p.pitch=scene_aim_pitch(p.pitch+(ui_settings.inverted?-angle:angle));
            bool looking=motion.yaw || motion.pitch || turn || pitch || gesture.dx || gesture.dy || (held&(KEY_DUP|KEY_DDOWN|KEY_DLEFT|KEY_DRIGHT));
            look_idle=looking?0:look_idle+real;
            if(ui_settings.recenter && look_idle>.65f && fabsf(x)+fabsf(z)>.1f && inventory.zoom==1)
                p.pitch*=fmaxf(0,1-4*real);
            bool tap_aim=gesture.pressed==TOUCH_AIM;
            bool snap=ui_settings.quickaim && ((down&KEY_R) || tap_aim);
            bool tracking=ui_settings.lock && (locked!=DIRECTOR_NONE || (held&KEY_R) || gesture.held==TOUCH_AIM);
            if(inventory.equipped>=0 && inventory.equipped!=BAT && inventory.equipped!=PIPE && inventory.equipped!=M79 && inventory.equipped!=GRENADE && inventory.equipped!=MOLOTOV && inventory.equipped!=SNIPER && (snap || tracking || (ui_settings.autoaim && (held&KEY_R)))){
                Point ray;locked=combat_aim_target(&p,ui_settings.lock?locked:DIRECTOR_NONE,
                    snap?.52f:tracking?.40f:.035f*tuning->aim_radius,&ray,&focus_distance);
                if(locked!=DIRECTOR_NONE){
                    float mix=snap?1:fminf(1,real*(tracking?12:18));
                    focused=true;focus_weight+=mix*(1-focus_weight);
                    float delta=atan2f(ray.x,ray.z)-p.yaw;
                    p.yaw+=atan2f(sinf(delta),cosf(delta))*mix;
                    p.pitch+=(atan2f(ray.y,hypotf(ray.x,ray.z))-p.pitch)*mix;
                }
            }else locked=DIRECTOR_NONE;
        }
        if(!player_input)focus_weight=0;
        else if(!focused && anim.action!=FIRE)focus_weight=fmaxf(0,focus_weight-8*real);
        float forward_travel=0,side_travel=0;
        if(player_input) {
            // Retail Max binds Walk to Run: stick travel selects direction,
            // while the authored animation controls speed, even at half tilt.
            float length=fmaxf(.0001f,hypotf(x,z)),si=sinf(p.yaw),co=cosf(p.yaw);
            float vx=(co*x+si*z)/length,vz=(co*z-si*x)/length;
            bool touch_jump=gesture.pressed==TOUCH_JUMP;
            bool rising=styles[0].recovery && styles[0].transient && styles[0].transient!=styles[0].land;
            bool jump_pressed=!rising && ((down&KEY_B) || touch_jump);
            if(!rising && !pending_jump && (down&KEY_L) && director.player_slow && !jump.airborne && !p.crouched && fabsf(x)+fabsf(z)>.35f && inventory.dodge_time<=0 &&
               inventory.bullet_time>=.01f && inventory.equipped>=0 && inventory.equipped!=SNIPER && inventory.equipped!=GRENADE && inventory.equipped!=MOLOTOV && inventory.equipped!=BAT && inventory.equipped!=PIPE) {
                inventory.bullet_time=fmaxf(0,inventory.bullet_time-.10f);hud_dirty=true;
                inventory.dodge=fabsf(x)>fabsf(z)?(x<0?DODGE_LEFT:DODGE_RIGHT):(z<0?DODGE_BACKWARD:DODGE_FORWARD);
                configure_motion(styles,0,inventory.equipped);
                unsigned dir=inventory.dodge-DODGE_FORWARD;
                if(fabsf(x)>.4142f*fabsf(z) && fabsf(z)>.4142f*fabsf(x))dir=4+(z>0?2:0)+(x>0);
                styles[0].dive_direction=dir;
                float duration=pose_bank_duration(styles[0].shoot_dive[dir]);
                inventory.dodge_time=duration>0?duration:actor_duration(inventory.dodge);
                float magnitude=fmaxf(.001f,hypotf(vx,vz));
                inventory.dodge_x=vx/magnitude;inventory.dodge_z=vz/magnitude;
                hud_dirty=true;
            }
            // Retail has a stationary kneel, not crouch locomotion. Stand before
            // moving; if there is no headroom, stay put instead of crawling.
            if(p.crouched && hypotf(x,z)>.04f)scene_toggle_crouch(&p);
            if(player_crouched!=p.crouched){player_crouched=p.crouched;hud_dirty=true;}
            configure_motion(styles,0,inventory.equipped);
            bool diving=inventory.dodge_time>0;
            bool record_takeoff=(!jump.airborne && !pending_jump) || diving;
            HorizontalVelocity velocity;
            if(diving) {
                jump_pressed=false;
                vx=inventory.dodge_x;vz=inventory.dodge_z;
                unsigned clip=styles[0].shoot_dive[styles[0].dive_direction];
                float duration=pose_bank_duration(clip),distance=pose_stride(clip);
                float speed=(duration>0 && distance>0)?distance/duration:4.5f;
                velocity=(HorizontalVelocity){vx*speed,vz*speed};
                inventory.dodge_time=fmaxf(0,inventory.dodge_time-dt);
            }else if(jump.airborne){
                velocity=scene_air_velocity(visuals[0].air_velocity,(HorizontalVelocity){vx,vz},air_steering);
            }else{
                float speed=p.crouched?0:player_run_speed(styles,z,x,dt);
                velocity=(HorizontalVelocity){vx*speed,vz*speed};
            }
            Point feet=p.position;bool airborne=jump.airborne;float impact_speed=-jump.velocity+game_gravity()*dt;
            bool takeoff=jump_pressed && !p.crouched && !airborne && !pending_jump;
            if(takeoff){
                configure_motion(styles,0,inventory.equipped);
                unsigned clip=styles[0].gait[JUMP];
                unsigned forward_jump=styles[0].jump[x<-.3f*z?0:x>.3f*z?2:1];
                if(z>.01f && forward_jump)clip=forward_jump;
                if(pose_has_event(clip,"c_jump")){pending_jump=clip;takeoff=false;}
            }
            Jump before_step=jump;
            scene_move_gravity(&p,&jump,velocity.x*dt,velocity.z*dt,dt,takeoff,game_gravity(),7.5f);
            CampaignContact touch;
            int crossing=campaign_crossing(&p,feet,(Point){velocity.x*dt,0,velocity.z*dt},director.exits,&touch);
            if(crossing==-1 && !airborne && !jump_pressed && jump.airborne)
                crossing=campaign_step_down(&p,feet,director.exits);
            if(crossing==CAMPAIGN_CROSS_BLOCKED){
                // Re-evaluate the vertical step over the source floor. The rejected
                // destination can lie outside this room's BSP floor triangles.
                p.position=feet;jump=before_step;
                Point slide=touch.slide;
                scene_move_gravity(&p,&jump,slide.x,slide.z,dt,takeoff,game_gravity(),7.5f);
                if((slide.x || slide.z) && campaign_crossing(&p,feet,slide,director.exits,NULL)!=-1){
                    // A slide can't silently cross another opening at a corner.
                    p.position=feet;jump=before_step;
                    scene_move_gravity(&p,&jump,0,0,dt,takeoff,game_gravity(),7.5f);
                }
            }
            bool landed=airborne && !jump.airborne;
            int landing_prop=-1;
            if(landed){
                Hit floor;
                if(scene_ground(p.position,&floor))landing_prop=campaign_hit_prop(floor.face);
            }
            float dx=p.position.x-feet.x,dz=p.position.z-feet.z;
            if(record_takeoff && dt>0)visuals[0].air_velocity=(HorizontalVelocity){dx/dt,dz/dt};
            forward_travel=dx*si+dz*co;side_travel=dx*co-dz*si;
            if(crossing>=0 && !(ok=transfer_player(&p,&jump,&camera,&fall_reference,&physics_room,
                                                   crossing,!airborne && !jump_pressed?&feet:NULL,&previous)))break;
            if(!airborne && jump.airborne)bank_sound(0,"characters","jump_medium");
            if(jump.airborne && scene_fell_outside(p.position,fall_reference)){
                u64 start=svcGetSystemTick();
                if(campaign_room_id()!=ground_anchor.room && !(ok=enter(ground_anchor.room)))break;
                previous+=svcGetSystemTick()-start;physics_room=ground_anchor.room;
                if(log_file)fprintf(log_file,"RECOVERY fall room=%u\n",physics_room);
                p.position=fall_reference=ground_anchor.feet;jump=(Jump){0};camera=(Camera){0};
                pending_jump=0;inventory.dodge_time=0;forward_travel=side_travel=0;
                visuals[0].air_velocity=(HorizontalVelocity){0};
            }
            player_listener(campaign_room_id(),&p);
            used_object=director_player_move(&p,campaign_room_id(),down&KEY_A,touch.panel);
            if(landed && player->room==campaign_room_id() && player->position.x==p.position.x &&
               player->position.y==p.position.y && player->position.z==p.position.z){
                // A scripted contact volume can remove its own collision as Max
                // enters it. Continue the descent until he hits a lasting surface.
                if(landing_prop>=0 && (campaign_props[landing_prop].hidden || !campaign_props[landing_prop].solid)){
                    jump=(Jump){.velocity=-impact_speed,.airborne=true};
                }else{
                    bank_sound(0,"characters","land_lowheight");
                    if(impact_speed>15){
                        director_hit(0,.01f*maximum_health()*powf(impact_speed-10,2.1f));
                        director_set_death(player,DEATH_FALLING);
                    }
                }
            }
            if(!jump.airborne){
                fall_reference=p.position;remember_ground(&ground_anchor,&p);
            }
            if(used_object && interaction==MOTION_NONE)interaction=MOTION_USE;
            for(unsigned i=1;i<director.count;i++) {
                const EntityDef *d=director.def+i;EntityState *e=director.state+i;
                if((d->flags&4) && e->room==campaign_room_id() && e->dead && e->enabled && !e->loot_collected && !combat_has_weapon_drops() &&
                   room_near(&p,e->position,1.f)) {
                    int weapon=find_gun(director_text(e->weapon));
                    if(weapon>=0) {
                        bool owned=inventory.stock[weapon].owned;
                        pickup(guns[weapon].id);
                        if(owned) {Stock *pool=ammo_pool(weapon);pool->reserve=fminf(guns[weapon].pocket,pool->reserve+guns[weapon].capacity);}
                    }
                    e->loot_collected=true;
                }
                styles[i].pickup_retry=fmaxf(0,styles[i].pickup_retry-dt);
                if((d->flags&2) && e->room==campaign_room_id() && director_item_near(i,p.position)) {
                    const char *model=director_text(d->model);int item=find_gun(model);
                    bool pills=!strcmp(model,"medipack_small");
                    const char *key=!strncmp(model,"ammo_",5)?model+5:model;
                    int type=find_gun(!strcmp(key,"shotgun")?"pumpshotgun":key);
                    bool full=type>=0 && (item<0 || inventory.stock[item].owned) && ammo_pool(type)->reserve>=guns[type].pocket;
                    if((pills && inventory.pills>=8) || full){
                        if(styles[i].pickup_retry<=0){
                            const char *caption=type<0?"":guns[pool_id(type)].id;
                            if(type==PUMP || type==SAWED)caption="shotgun";
                            if(type==COMMANDO)caption="coltcommando";
                            char label[80];
                            if(pills)snprintf(label,sizeof label,"hudprint_pickup_painkillers_full");
                            else snprintf(label,sizeof label,"hudprint_pickup_%s_ammo_full",caption);
                            set_caption(label,5,true);
                            bank_sound(0,"level_items","pickup_ammo_full");styles[i].pickup_retry=5;
                        }
                        continue;
                    }
                    director_event(i,item>=0 && !inventory.stock[item].owned?EV_FIRST_PICKUP:EV_PICKUP,"");e->enabled=false;
                }
            }
        }
        if(!player_input) {
            pending_jump=0;
            Player scripted={.position=player->position,.yaw=player->yaw};
            director_player(&scripted,player->room,false);
        }
        PlatformContact support={.prop=-1};
        unsigned previous_room=player->room;
        if(!jump.airborne)
            support=player->room==campaign_room_id()?campaign_standing_on(player->position):campaign_remote_floor(player->room,player->position);
        Point before=player->position;
        capture_supports(1);
        bool hud_before=presentation_value(presentation.visibility)>=.5f;
        presentation_tick(real);director_camera_tick(real);
        if(hud_before!=(presentation_value(presentation.visibility)>=.5f))hud_dirty=true;
        async_log_watch("scripts");director_tick(dt);
        if(previous_room==player->room && before.x==player->position.x && before.y==player->position.y && before.z==player->position.z){
            campaign_ride(support,&player->position);
            if(player_input && player->room==campaign_room_id() &&
               (before.x!=player->position.x || before.y!=player->position.y || before.z!=player->position.z)){
                Player carried=p;carried.position=player->position;carried.yaw=player->yaw;
                Point travel={carried.position.x-before.x,carried.position.y-before.y,carried.position.z-before.z};
                int crossing=campaign_crossing(&carried,before,travel,director.exits,NULL);
                if(crossing==CAMPAIGN_CROSS_BLOCKED)player->position=before;
                else if(crossing>=0){
                    if(!(ok=transfer_player(&carried,&jump,&camera,&fall_reference,&physics_room,crossing,jump.airborne?NULL:&before,&previous)))break;
                    director_player(&carried,campaign_room_id(),false);
                }
            }
        }
        ride_supports(1,dt);
        if(director.collision_dirty){if(!(ok=campaign_collision())) break;director.collision_dirty=false;}
        if(player->dead || director_view_room()!=campaign_room_id()) continue;
        p.position=player->position;p.yaw=player->yaw;
        float before_combat=player->hp;
        async_log_watch("combat");simulate_actors(&p,dt);
        for(unsigned i=1;i<director.count;i++){
            if(!(director.def[i].flags&4) || !director.state[i].enabled)continue;
            retail_motion(CAST_SLOTS+1,i,&actors[i].animation,&actors[i].body,find_gun(director_text(director.state[i].weapon)),dt,styles[i].forward_travel,styles[i].side_travel,MOTION_NONE);
        }
        director_character_contacts();
        for(unsigned i=0;i<director.count;i++)if(visuals[i].default_weapon)visuals[i].seconds+=dt;
        particles_tick(dt);combat_tick(dt,&fx);tick_casings(dt);
        if(player->dead)continue;
        if(fx.camera_cue && director.controls)play_effect_camera(fx.camera_cue,false);
        if(player->hp<before_combat){
            since_hit=0;hud_dirty=true;
            if(ui_settings.slow_assist && director.controls && director.player_slow && player->hp>0 &&
               player->hp<maximum_health()*.25f && inventory.bullet_time>.15f)inventory.slow=true;
        } else if(director.controls && !player->dead){
            since_hit+=real;
            float floor=maximum_health()*tuning->regenerate;
            if(since_hit>3 && player->hp<floor){director_set_health(0,fminf(floor,player->hp+real));hud_dirty=true;}
        }
        KillRewards rewards=combat_take_rewards();
        if(rewards.timed && game_run.mode==NEW_YORK_MINUTE)game_run.remaining+=game_kill_bonus()*rewards.timed;
        if(rewards.health>0)director_set_health(0,fminf(maximum_health(),player->hp+rewards.health));
        if(rewards.slow>0){inventory.bullet_time=fminf(1,inventory.bullet_time+rewards.slow*tuning->bullet_gain);hud_dirty=true;}
        for(unsigned i=0;i<PROJECTILE_LIMIT;i++) {
            Projectile *drop=campaign_projectiles+i;bool collect=false;const char *name=combat_mesh(drop,&collect);
            if(collect && name && drop->room==player->room && director.controls && room_near(&p,drop->position,.9f)) {
                if(collect_drop(drop,name))drop->active=false;
            }
        }
        if(previous_gun!=inventory.equipped)actor_action(&anim,IDLE);
        Clip previous_action=anim.action;bool was_loading=previous_action==RELOAD;
        int gun=inventory.equipped;
        if(was_loading && gun==PUMP && inventory.stock[gun].rounds && player_input && (down&KEY_R)){
            anim.action=previous_action=IDLE;
        }
        if(gun>=0) {
            anim.weapon=guns[gun].pose;
            if(anim.weapon==RIFLE && !actor_rifle()){ok=false;break;}
        }
        u64 prepare_start=svcGetSystemTick();
        async_log_watch("prepare-models");
        Clip override=inventory.dodge_time>0?inventory.dodge:(jump.airborne || pending_jump)?JUMP:IDLE;
        anim.scripted=player->custom_pose;anim.script_time=player->pose_seconds;
        configure_motion(styles,0,inventory.equipped);
        if(player_input && (styles[0].drawing || styles[0].holstering))anim.scripted=0;
        int contact=actor_locomotion_style(&anim,forward_travel,side_travel,p.crouched,override,dt,
            styles[0].gait[WALK] && pose_clip_id(styles[0].gait[WALK])==pose_clip_id(styles[0].gait[RUN]));
        const FireRate *fire_rate=styles[0].fire_rate;
        float fire_dt=weapon_time_step(dt,real*director.speed,fire_rate?fire_rate->slow_multiplier:0);
        if(attacking(previous_action))anim.action_time+=fire_dt-dt;
        finish_weapon_step(0,&anim,previous_action);
        scene_age(&fx,dt);
        float fire_late=weapon_cooldown_step(&cooldown,fire_dt);
        bool death_view=death_camera();
        unsigned subject_id=death_view && !director.skip_death_view?director.path.owner:DIRECTOR_NONE;
        if(subject_id!=death_owner){
            // A cinematic arm is relative to the victim. Never feed it into
            // the shoulder filter on return, even in the same room.
            if(subject_id==DIRECTOR_NONE)camera=(Camera){0};
            death_owner=subject_id;
            death_orbit=(DeathCamera){0};
        }
        bool relative_effect=director.path.key==DIRECTOR_NONE && !director.path.parented;
        bool gameplay_camera=director.controls && (director.path.path==DIRECTOR_NONE || relative_effect) && !player->dead;
        if(gameplay_camera && gun==SNIPER && gun==previous_gun && (down&KEY_A) && !used_object){
            interaction=MOTION_SCOPE;inventory.zoom=inventory.zoom==4?1:inventory.zoom*2;hud_dirty=true;
        }
        unsigned view_zoom=gameplay_camera && gun==SNIPER?inventory.zoom:1;
        if(death_view && director.skip_death_view){
            scene_camera_sweep(&camera,&p,0,camera_obstacle);
        }else if(death_view){
            camera=(Camera){0};
        }else if(!director.controls && director.camera<director.count) {
            Point origin,forward,up;director_pose(director.camera,&origin,&forward,&up);
            scene_script_camera(&camera,origin,forward,up);
        } else if(view_zoom>1) scene_scope(&camera,&p);
        else {
            bool dodge_pose=(anim.gait>=DODGE_FORWARD && anim.gait<=DODGE_RIGHT) ||
                (styles[0].last_gait>=DODGE_FORWARD && styles[0].last_gait<=DODGE_RIGHT);
            bool getup_pose=styles[0].recovery && styles[0].transient && styles[0].transient!=styles[0].land;
            float target=gameplay_camera && (dodge_pose || getup_pose)?actor_camera_offset(&anim):0;
            camera_pose_offset+=(target-camera_pose_offset)*fminf(1,real*12);
            Player follow=p;follow.position.y+=camera_pose_offset;
            scene_camera_sweep(&camera,&follow,real,camera_obstacle);
            if(gameplay_camera && focus_weight>0)
                scene_camera_converge(&camera,&p,focus_distance,focus_weight);
        }
        if(director.path.path!=DIRECTOR_NONE && !(death_view && director.skip_death_view)) {
            EntityState *owner=director.state+director.path.owner;
            Player anchor={.position=owner->position,.yaw=owner->yaw};
            camera_path_view(&camera,director.path.path,director.path.time,director.path.parented?&anchor:NULL);
        }
        Point subject={0};
        if(subject_id!=DIRECTOR_NONE){
            const Animation *fall=&actors[subject_id].animation;
            unsigned clip=styles[subject_id].gait[FALL];
            subject=death_camera_pivot(director.state[subject_id].position,fall->gait==FALL?fall->gait_time:0,
                                       clip?pose_bank_duration(clip):actor_duration(FALL));
            combat_camera_bodies(subject_id,campaign_room_id());
            if(!scene_death_camera(&death_orbit,&camera,subject,real,cinematic_obstacle)){
                director.skip_death_view=true;
                if(campaign_room_id()!=player->room)continue;
                scene_camera_sweep(&camera,&p,0,camera_obstacle);
            }
        }
        if(!director.controls || death_view)bank_listener(director_view_room(),camera.eye,atan2f(camera.forward.x,camera.forward.z));
        Enemy render[CAST_SLOTS]={0};
        if(!(ok=local_cast(&p,&camera,death_view && !director.skip_death_view?&subject:NULL,render,&count) && prepare_models(count))) break;
        for(unsigned k=0;k<count;k++){
            MotionStyle *s=styles+actor_ids[k];
            actor_motion(k+1,s->render_gait,s->render_time,s->render_action,s->render_overlay,s->whole,s->gun<0,pose_bank_two_handed_bones(s->gun<0?"empty":guns[s->gun].id),s->exchange_weight,dt);
            actor_set_timeline(k+1,&s->timeline);
        aiming_motion(k+1,actor_ids[k],&actors[actor_ids[k]].body,NULL);
            tilt_corpse(actor_ids[k],&actors[actor_ids[k]].body,&render[k].animation);
        }
        tilt_corpse(0,&p,&anim);
        bool ready=gun>=0 && gun==styles[0].gun && !styles[0].holstering && !styles[0].drawing;
        bool can_act=player_input && director.controls && !death_view && !player->dead;
        bool trigger=ready && can_act && (anim.action==IDLE || anim.action==FIRE) &&
                     ((down&KEY_R) || (guns[gun].automatic && (held&KEY_R)));
        bool empty_trigger=trigger && guns[gun].capacity && !inventory.stock[gun].rounds && spare_rounds(gun);
        // A shot can have a long return-to-idle tail. Yield it at the next
        // legal repeat point, after both hands have sent all their events.
        bool tail=(pending_reload>=0 || empty_trigger) && anim.action==FIRE && !cooldown &&
                  styles[0].cursor[1].clip==styles[0].shots[0] &&
                  pose_cues_finished(styles[0].shots[0],styles[0].cursor[1].time);
        bool reload=reload_requested(&pending_reload,gun,empty_trigger,
                                     can_act,!ready || (anim.action!=IDLE && !tail),was_loading || anim.action==RELOAD);
        if(ready) {
            Stock *stock=inventory.stock+gun;const Gun *g=guns+gun;
            if(was_loading && anim.action!=RELOAD && !pose_has_event(styles[0].reload,"c_reload"))refill_player(gun);
            bool fire=trigger && pending_reload<0;
            if(fire && ui_settings.autoswitch && g->capacity && !stock->rounds && !spare_rounds(gun)){
                const int best[]={JACKHAMMER,COMMANDO,DUAL_INGRAM,INGRAM,PUMP,SAWED,EAGLE,DUAL_PISTOL,PISTOL,BAT,PIPE};
                for(unsigned i=0;i<sizeof best/sizeof *best;i++){
                    int k=best[i];
                    if(inventory.stock[k].owned && (inventory.stock[k].rounds || spare_rounds(k) || !guns[k].capacity)){
                        inventory.equipped=k;inventory.zoom=1;hud_dirty=true;break;
                    }
                }
            }
            if(reload && spare_rounds(gun) && stock->rounds<g->capacity) {
                eject_cases(0,gun,true,gun==SAWED?g->capacity-stock->rounds:1,1);
                visuals[0].default_weapon=false;actor_action(&anim,RELOAD);gun_sound(gun,true,0,p.position,styles[0].reload);hud_dirty=true;
            } else if(fire && (stock->rounds || !g->capacity) && !cooldown && anim.action!=RELOAD) {
                bool repeating=anim.action==FIRE;
                begin_attack(0,&anim,gun,repeating?fire_late:0);
                float interval=fire_rate?1.f/fire_rate->maximum:g->delay;
                anim.action_time=weapon_cooldown_start(&cooldown,interval,repeating?fire_late:0);
                hud_dirty=true;
            }
        }
        retail_motion(0,0,&anim,&p,gun,dt,forward_travel,side_travel,interaction);
        if(contact>=0 && director.controls && !pose_message_matches(styles[0].render_gait,"p_createprojectiletobone","dummy_footstep",NULL) &&
           !combat_footstep(contact?"dummy_footstep_right":"dummy_footstep_left",0,player->room,p.position,&fx)){
            Hit floor;const char *material=scene_ground(p.position,&floor)?campaign_surface(floor.face):"default";
            char name[64];footstep_name(name,contact!=0,material);
            bank_sound(0,"characters",name);
        }
        if(hud_dirty || hud_loading!=(anim.action==RELOAD)) hud(anim.action==RELOAD);
        u64 draw_start=svcGetSystemTick();
        rendered_zoom=view_zoom;
        room_render_campaign(&p,&anim,&camera,&fx,render,count,gun<0,rendered_zoom);
        if(log_file && director.controls && !player->dead){
            u64 end=svcGetSystemTick(),ticks=end-frame_start;
            unsigned room=campaign_room_id();
            if(!control_draw_logged || ticks>SYSCLOCK_ARM11/2){
                if(!control_draw_logged)fprintf(log_file,"LOAD first_control_frame stage=%s\n",stage);
                RoomTiming frame={.room=room,.frames=1,.worst_from=frame_room,.total=ticks,.worst=ticks,
                    .setup=now-frame_start,.simulation=prepare_start-now,.prepare=draw_start-prepare_start,
                    .draw=end-draw_start,.parts=setup,.render=room_draw_timing(),.over_budget=ticks>SYSCLOCK_ARM11/50};
                log_room_timing(stage,&frame);control_draw_logged=true;
            }
            if(timing.room!=room || timing.frames==300){
                log_room_timing(stage,&timing);
                timing=(RoomTiming){.room=room};
                previous+=svcGetSystemTick()-end;
            }
            timing.frames++;timing.total+=ticks;
            if(ticks>SYSCLOCK_ARM11/50)timing.over_budget++;
            if(ticks>timing.worst){
                timing.worst=ticks;timing.worst_from=frame_room;
                timing.setup=now-frame_start;timing.simulation=prepare_start-now;
                timing.prepare=draw_start-prepare_start;timing.draw=end-draw_start;
                timing.parts=setup;
                timing.render=room_draw_timing();
            }
        }
        if(!frames++ && log_file){fprintf(log_file,"CAMPAIGN draw %s actors=%u hp=%.1f\n",campaign_room_name(),count,player->hp);fflush(log_file);}
    }
    aptUnhook(&clock_hook);
done:
    async_log_watch(NULL);
    gyro_prepare(false);
    finish_autosave();async_save_close();log_room_timing(stage,&timing);
    if(ok && director.count) health_fraction=fmaxf(0,director.state[0].hp)/maximum_health();
    if(!ok && log_file){fprintf(log_file,"CAMPAIGN load failed %s room=%u\n",stage,campaign_room_id());fflush(log_file);}
    motion_effects=NULL;motion_player=NULL;motion_camera=NULL;motion_player_animation=NULL;motion_jump=NULL;bank_clear();bank_time_scale(1);bank_music_level(1);
    if(sound_ready) phone_close();
    sound_ready=false;free(npc_stock);npc_stock=NULL;free(arsenals);arsenals=NULL;free(styles);styles=NULL;free(visuals);visuals=NULL;free(actors);actors=NULL;free(paths);paths=NULL;free(platforms);platforms=NULL;
    combat_close();campaign_nav_close();director_close();room_close();localization_close();return ok;
}
bool campaign_play(const char *stage,int load_slot,UiChoice *next,FILE *journal) {
    game_run=(GameRun){.mode=load_slot<0 && strcmp(stage,"tutorial") && strcmp(stage,"end_combat")?selected_mode:FUGITIVE};
    save_begin_run();
    if(load_slot<0)retry_deaths=0;
    log_file=journal;journal_state=(Journal){0};inventory=(Inventory){.equipped=-1,.zoom=1,.bullet_time=1};health_fraction=1;
    char current[64],following[64];
    SaveHeader header={0};Checkpoint *saved=NULL;
    if(load_slot>=0) {
        saved=save_read(load_slot,&header);
        if(log_file){
            fprintf(log_file,"LOAD slot=%d valid=%u stage=%.31s room=%.47s generation=%lu bytes=%lu crc=%08lx\n",
                    load_slot,saved!=NULL,header.stage,header.room,(unsigned long)header.generation,
                    (unsigned long)header.bytes,(unsigned long)header.crc);
            fflush(log_file);
        }
        if(!saved || header.bytes<sizeof(Checkpoint)){free(saved);return false;}
        stage=header.stage;
    }
    snprintf(current,sizeof current,"%s",stage);
    while(current[0] && aptMainLoop()) {
        journal_state.caption[0]=0;journal_state.seconds=0;
        following[0]=0;memset(current_objective,0,sizeof current_objective);
        Inventory initial=inventory;float initial_health=health_fraction;
        bool ok=run_map(current,next,following,&header,saved);free(saved);saved=NULL;
        if(!ok) return false;
        if(!strcmp(following,current)) {inventory=initial;health_fraction=initial_health;}
        snprintf(current,sizeof current,"%s",following);
    }
    free(saved);return true;
}
