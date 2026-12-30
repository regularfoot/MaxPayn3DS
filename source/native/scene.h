#ifndef MP_NATIVE_SCENE_H
#define MP_NATIVE_SCENE_H
#include "room.h"
typedef struct { Point point,normal; float distance;unsigned face; } Hit;
typedef struct {
    Point eye,forward,right,up;
    float follow_y,side,reach;
    float distance;
    bool following;
} Camera;
typedef struct { Point point,normal; float life; unsigned room,decal;uint16_t support;Point local,tangent,bitangent;char material[32]; } Impact;
enum { SURFACE_MARKS=12, FLOOR_BLOOD_MARKS=16, IMPACT_COUNT=SURFACE_MARKS+FLOOR_BLOOD_MARKS };
typedef struct { Impact marks[IMPACT_COUNT]; unsigned next,next_blood; Point muzzle; float flash; unsigned flash_room; const char *camera_cue; } Effects;

void scene_face_bounds(const Triangle *faces,unsigned count,Point *lo,Point *hi);
typedef struct {Point low,high;} SceneBounds;
void scene_bind(const Triangle *faces,unsigned count,const uint8_t *mask,SceneBounds *bounds);
typedef bool (*LandingWallTest)(const Player *body,Point target,bool airborne);
void scene_landing_walls(LandingWallTest test);
bool scene_reserve(unsigned faces);
bool scene_open_bounds(const Triangle *faces,unsigned count,const uint8_t *mask,const SceneBounds *baked);
bool scene_open(const Triangle *faces,unsigned count);
enum { SCENE_BODY=1,SCENE_SHOT=2,SCENE_BIG_SHOT=4,SCENE_PIERCE=8,SCENE_PLAYER_OVERLAP=16,
       SCENE_MOVED=32,SCENE_DEATH_VOLUME=64 };
bool scene_open_masks(const Triangle *faces,unsigned count,const uint8_t *mask);
float scene_panel_distance(const Triangle *face,const Player *body);
float scene_overhead_distance(const Triangle *face,const Player *body);
bool scene_panel_blocks(const Triangle *face,const Player *body,Point target,bool airborne);
bool scene_wall_overlap(unsigned first,unsigned count,const Player *body,bool airborne);
bool scene_body_touched(unsigned first,unsigned count);
// After moving faces and their blocks by hand.
void scene_moved(void);
void scene_refit(unsigned first_face,unsigned count);
bool scene_toggle_crouch(Player *p);
bool scene_ground(Point feet,Hit *hit);
bool scene_floor_trace(Point from,float length,Hit *hit);
bool scene_support_trace(Point from,float length,Hit *hit);
unsigned scene_floor_patch(const Hit *floor,float radius,Point *vertices,unsigned capacity);
// Floor and other traces and patches again, for the second core during rendering.
bool scene_shadow_trace(Point from,float length,Hit *hit);
unsigned scene_shadow_patch(const Hit *floor,float radius,Point *vertices,unsigned capacity);
bool scene_glow_trace(Point from,Point direction,float length,Hit *hit);
unsigned scene_glow_patch(const Hit *hit,float radius,Point *vertices,unsigned capacity,bool wall);
unsigned scene_wall_patch(const Hit *floor,float radius,Point *vertices,unsigned capacity);
bool scene_fell_outside(Point feet,Point last_ground);
typedef struct {float x,z;} HorizontalVelocity;
HorizontalVelocity scene_air_velocity(HorizontalVelocity takeoff,HorizontalVelocity input,float steering);
void scene_close(void);
// Pass NULL for an obstruction test that can stop at the first contact.
bool scene_trace_mask(Point start,Point direction,float length,unsigned mask,Hit *hit);
bool scene_trace_filtered(Point start,Point direction,float length,unsigned mask,Hit *hit,
                          bool (*accept)(unsigned face,void *context),void *context);
bool scene_trace(Point start,Point direction,float length,Hit *hit);
typedef bool (*CameraTrace)(Point,Point,float,Hit *);
// The arm is relative to the falling actor, including on moving platforms.
typedef struct {Point arm;} DeathCamera;
bool scene_death_camera(DeathCamera *orbit,Camera *camera,Point pivot,float dt,CameraTrace trace);
void scene_clip_camera(Camera *camera,Point pivot,CameraTrace trace);
float scene_aim_pitch(float pitch);
void scene_camera_sweep(Camera *c,const Player *p,float dt,CameraTrace trace);
void scene_camera_converge(Camera *camera,const Player *player,float distance,float weight);
void scene_camera(Camera *camera,const Player *p,float dt);
bool scene_camera_hides_player(const Camera *camera,const Player *player);
bool scene_move_npc_direct(Player *player,float dx,float dz);
// Presentation only: the subject and simulation remain frozen while this runs.
typedef struct {
    Camera view;
    Point pivot,entry_forward;
    float angle,direction,speed,radius,entry_pitch,elapsed,lookahead;
    bool orbiting;
} PauseCamera;
void scene_pause_begin(PauseCamera *orbit,const Camera *entry,const Player *player);
void scene_pause_step(PauseCamera *orbit,float dt,CameraTrace trace);
void scene_scope(Camera *camera,const Player *p);
void scene_script_camera(Camera *camera,Point eye,Point forward,Point up);
typedef struct { Point feet;bool active,crouched;float bottom,top,radius; } ShotTarget;
bool scene_triangle(const Triangle *face,Point start,Point direction,float *nearest,Point *normal);
bool scene_bodies(Point from,Point direction,float limit,const ShotTarget *targets,unsigned count,Hit *hit,int *actor);
bool scene_body_overlaps(const ShotTarget *target,Point point,float margin);
bool scene_cast(Point from,Point direction,float limit,const ShotTarget *targets,unsigned count,Hit *hit,int *actor);
bool scene_fire(Effects *fx,const Camera *c,Point shoulder,Point muzzle,Hit *hit,
                const ShotTarget *targets,unsigned count,int *actor);
bool scene_shot(Effects *effects,const Camera *camera,Point shoulder,Point muzzle,Hit *hit);
typedef struct { float velocity; bool airborne; } Jump;
#define SCENE_STEP_DOWN .60f
bool scene_settle_step(Player *player,Jump *jump);
typedef bool (*RoomBodyTrace)(unsigned room,Point start,Point direction,float length,Hit *hit);
bool scene_npc_drop(Point *feet,Point target,float stride,float gravity,HorizontalVelocity *velocity);
void scene_move_npc_grounded(Player *p,Jump *jump,float dx,float dz);
bool scene_move_npc_step(Player *p,float dx,float dz,float target_height);
void scene_move_npc_airborne(Player *p,Jump *jump,float dx,float dz,float dt,float gravity,
                             unsigned room,RoomBodyTrace remote_trace);
void scene_move_corpse(Player *p,Jump *jump,HorizontalVelocity *air,Point inherited,float dt,float gravity,
                       unsigned room,RoomBodyTrace remote_trace);
void scene_move_gravity(Player *p,Jump *j,float dx,float dz,float dt,bool takeoff,float gravity,float launch);
void scene_move_player(Player *player,Jump *jump,float dx,float dz,float dt,bool takeoff);
void scene_age(Effects *effects,float dt);
#endif
