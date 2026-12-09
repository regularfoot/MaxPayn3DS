#ifndef MP_TRIGGER_CONTACT_H
#define MP_TRIGGER_CONTACT_H
#include "room.h"
#include <math.h>

// Distance from the trigger center to the vertical segment inside the capsule.
static inline bool trigger_capsule(Point center,float height,float body,Point trigger,float radius){
    float x=center.x-trigger.x,z=center.z-trigger.z,reach=radius+body;
    float y=fmaxf(0,fabsf(center.y-trigger.y)-fmaxf(0,height*.5f-body));
    return x*x+y*y+z*z<=reach*reach;
}

// Authored triggers are sphere objects. Keep the existing actor contact radius,
// but measure distance in all three axes rather than an enclosing cylinder.
static inline bool trigger_contact(Point actor, Point trigger, float radius) {
    const float body=.38f;
    float x=actor.x-trigger.x,z=actor.z-trigger.z;
    float y=actor.y-trigger.y;
    float reach=radius+body;
    return x*x+y*y+z*z<=reach*reach;
}
#endif
