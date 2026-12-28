#ifndef DEATH_MOTION_H
#define DEATH_MOTION_H
#include "scene.h"
#include <math.h>
#include <string.h>
/* Where the original moves a body during its death clip: metres to the right
   and forwards after one third, two thirds and all of the clip. The skin's own
   distance sets the scale. */
typedef struct {const char *clip;float path[3][2];} DeathTravel;
static const DeathTravel death_travels[]={
    {"death_shotgun_a",{{0,-2.57104f},{0,-3.28023f},{0,-3.63855f}}},
    {"death_shotgun_b",{{0,-2.57104f},{0,-3.28023f},{0,-3.63855f}}},
    {"death_flybackward",{{0,-1.5f},{0,-1.75f},{0,-2}}},
    {"death_explosion_b",{{0,-1.15703f},{0,-2.05285f},{0,-2.48856f}}},
    {"death_staggerbackwards",{{.07f,-.59f},{.31f,-1.87f},{.38f,-2.26f}}},
    {"death_headshot",{{-.12f,0},{-1.21f,0},{-1.43f,0}}},
    {"death_woospin",{{.176f,.113f},{1.129f,.733f},{1.33f,.866f}}},
    {"death_backward",{{0,-.4f},{0,-.8f},{0,-1.2f}}},
    {"death_stomach",{{0,-.35f},{0,-.7f},{0,-1.05f}}},
    {"death_flip",{{-.13433f,-.09233f},{-.26867f,-.18467f},{-.403f,-.277f}}},
    {"death_fire",{{-.10f,.114f},{.4165f,.93415f},{-.05987f,1.199f}}},
    {"death_fire_b",{{0,.282f},{0,1.212f},{0,1.545f}}},
    {"death_falling",{{0,.3275f},{0,.655f},{0,.9825f}}},
};
static inline Point death_offset(const DeathTravel *t,float phase){
    float at=3*fminf(1,fmaxf(0,phase));
    unsigned part=at>=2?2:at>=1?1:0;
    const float origin[2]={0,0},*from=part?t->path[part-1]:origin,*to=t->path[part];
    at-=part;
    return (Point){from[0]+(to[0]-from[0])*at,0,from[1]+(to[1]-from[1])*at};
}
static inline Point death_travel(const char *name,float seconds,float distance,float yaw,float start,float end){
    if(!name || seconds<=0 || distance<=0 || start>=seconds || end<=start)return (Point){0};
    for(unsigned i=0;i<sizeof death_travels/sizeof *death_travels;i++){
        const DeathTravel *t=death_travels+i;
        if(strcmp(t->clip,name))continue;
        float scale=distance/hypotf(t->path[2][0],t->path[2][1]);
        Point a=death_offset(t,start/seconds),b=death_offset(t,end/seconds);
        float side=(b.x-a.x)*scale,front=(b.z-a.z)*scale,sn=sinf(yaw),cs=cosf(yaw);
        return (Point){side*cs+front*sn,0,front*cs-side*sn};
    }
    return (Point){0};
}
/* A body on stairs or a slope. The original turns the whole body until its
   length follows the floor below the neck and the lower legs. Two points miss
   the edges of the steps between them, so lay a plane through the floor below
   the whole body and raise it until it rests on the highest edge. All values
   are in the frame of the body, with the ground measured from its feet. */
enum { CORPSE_ALONG=6,CORPSE_ACROSS=3 };
typedef struct {bool on;float x,z,way_x,way_z,angle,lift;} CorpseTilt;
static inline CorpseTilt corpse_tilt(Point neck,const Point *ground,unsigned count){
    CorpseTilt t={0};
    // Upright until the upper body comes down.
    float lying=fminf(1,fmaxf(0,(1.1f-neck.y)/.8f));
    if(count<4 || lying<=0)return t;
    float x=0,y=0,z=0,n=1.f/count;
    for(unsigned i=0;i<count;i++){x+=ground[i].x*n;y+=ground[i].y*n;z+=ground[i].z*n;}
    float xx=0,xz=0,zz=0,xy=0,zy=0;
    for(unsigned i=0;i<count;i++){
        float a=ground[i].x-x,b=ground[i].z-z,h=ground[i].y-y;
        xx+=a*a;xz+=a*b;zz+=b*b;xy+=a*h;zy+=b*h;
    }
    // A few samples in a row say nothing about the slope across them.
    float soft=.01f*count;xx+=soft;zz+=soft;
    float det=xx*zz-xz*xz,sx=(xy*zz-zy*xz)/det,sz=(zy*xx-xy*xz)/det,slope=hypotf(sx,sz);
    if(slope>1.2f)return t; // No stairs are that steep.
    float edge=0;
    for(unsigned i=0;i<count;i++)edge=fmaxf(edge,ground[i].y-y-sx*(ground[i].x-x)-sz*(ground[i].z-z));
    t.x=x;t.z=z;t.lift=(y+fminf(edge,.4f))*lying;t.angle=atanf(slope)*lying;
    if(slope>0){t.way_x=sx/slope;t.way_z=sz/slope;}
    t.on=t.angle>.01f || fabsf(t.lift)>.01f;
    return t;
}
static inline void corpse_tilt_rows(const CorpseTilt *t,float m[3][4]){
    float c=cosf(t->angle),s=sinf(t->angle),x=t->way_x,z=t->way_z;
    const float r[3][3]={{c*x*x+z*z,-s*x,(c-1)*x*z},{s*x,c,s*z},{(c-1)*x*z,-s*z,c*z*z+x*x}};
    const float to[3]={t->x,t->lift,t->z};
    for(unsigned i=0;i<3;i++){
        for(unsigned k=0;k<3;k++)m[i][k]=r[i][k];
        m[i][3]=to[i]-r[i][0]*t->x-r[i][2]*t->z;
    }
}
#endif
