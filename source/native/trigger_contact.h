#ifndef MP_TRIGGER_CONTACT_H
#define MP_TRIGGER_CONTACT_H
#include "room.h"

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
