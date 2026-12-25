#ifndef MP_CAMPAIGN_NAV_H
#define MP_CAMPAIGN_NAV_H
#include "room.h"
typedef struct {
    int next;float remaining,portal_travel;
    bool riding,carried,following,released,direct_leg;uint16_t goal_room;
    Point platform_velocity,clearance[2];uint8_t clearance_step;
} NavAgent;
bool campaign_nav_open(const char *stage);
void campaign_nav_close(void);
typedef bool (*NavPassage)(uint16_t *room,Point *from,unsigned destination,Point target,
                           bool crouched,float stride,float *yaw,float *travel);
void campaign_nav_guard(NavPassage guard);
void campaign_nav_reset(NavAgent *agent);
void campaign_nav_event(NavAgent *agent,const char *op);
bool campaign_nav_recover_below_room(Point *feet,unsigned room);
bool campaign_nav_short_leg(Point from,Point target,bool crouched);
bool campaign_nav_direct(NavAgent *agent,Player *body,Point target,float distance,float step,
                         float eye_height,bool ordered);
bool campaign_nav_drop_target(const NavAgent *agent,unsigned room,Point *target);
bool campaign_nav_step(NavAgent *agent,Point *from,uint16_t *room,Point target,unsigned target_room,
                       float dt,float stride,unsigned visible_room,float *yaw,bool crouched);
#endif
