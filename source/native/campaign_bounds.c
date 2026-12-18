#include "campaign_bounds.h"
#include "campaign_file.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    uint16_t room,prop,first,count;
    Point lo,hi;
} Bounds;
typedef struct {Point a,b,c;} Face;
static Bounds *boxes;
static Face *faces;
static Bounds *by_prop[CAMPAIGN_PROPS];
enum { UNCHECKED, BOX_ONLY, FOOTPRINT, BEAM };
static uint8_t contact_shape[CAMPAIGN_PROPS];
static unsigned room_begin[129];

static float cross_xz(Point a,Point b,Point p){
    return (b.x-a.x)*(p.z-a.z)-(b.z-a.z)*(p.x-a.x);
}
static bool same_xz(Point a,Point b){
    return fabsf(a.x-b.x)<.001f && fabsf(a.z-b.z)<.001f;
}
static Point corner(Face f,unsigned i){return i==0?f.a:i==1?f.b:f.c;}

// A trip beam is a thin triangular prism. Its walkable faces describe both
// ends, but usually just one side, so it doesn't have two matching caps.
// Test the additional separating axis of its diagonal in the broad plane.
static float projection(Point p,Point origin,Point n){
    return (p.x-origin.x)*n.x+(p.y-origin.y)*n.y+(p.z-origin.z)*n.z;
}
static Point beam_normal(const Bounds *b){
    Point p=faces[b->first].a;
    float x=b->hi.x-b->lo.x,y=b->hi.y-b->lo.y,z=b->hi.z-b->lo.z;
    if(p.x-b->lo.x>x*.5f)x=-x;
    if(p.y-b->lo.y>y*.5f)y=-y;
    if(p.z-b->lo.z>z*.5f)z=-z;
    if(fabsf(y)<.03f && fabsf(x)>.1f && fabsf(z)>.1f)return (Point){-z,0,x};
    if(fabsf(z)<.03f && fabsf(x)>.1f && fabsf(y)>.1f)return (Point){-y,x,0};
    if(fabsf(x)<.03f && fabsf(y)>.1f && fabsf(z)>.1f)return (Point){0,-z,y};
    return (Point){0};
}
static bool has_beam(const Bounds *b){
    if(b->count<2 || b->count>6)return false;
    Point n=beam_normal(b);
    if(!n.x && !n.y && !n.z)return false;
    Point start=faces[b->first].a;
    Point end={b->lo.x+b->hi.x-start.x,b->lo.y+b->hi.y-start.y,b->lo.z+b->hi.z-start.z};
    bool spans=false;
    for(unsigned i=0;i<b->count;i++)for(unsigned j=0;j<3;j++){
        Point p=corner(faces[b->first+i],j);
        if(fabsf(p.x-start.x)<.03f && fabsf(p.y-start.y)<.03f && fabsf(p.z-start.z)<.03f)continue;
        if(fabsf(p.x-end.x)>.03f || fabsf(p.y-end.y)>.03f || fabsf(p.z-end.z)>.03f)return false;
        spans=true;
    }
    return spans;
}
static bool beam_contact(const Bounds *box,Point a,Point b,float radius){
    Point n=beam_normal(box);
    Point mid={(box->hi.x+box->lo.x)*.5f,(box->hi.y+box->lo.y)*.5f,(box->hi.z+box->lo.z)*.5f};
    float width=0;
    for(unsigned i=0;i<box->count;i++)for(unsigned j=0;j<3;j++){
        float distance=fabsf(projection(corner(faces[box->first+i],j),mid,n));
        if(distance>width)width=distance;
    }
    float reach=width+radius*sqrtf(n.x*n.x+n.y*n.y+n.z*n.z);
    float low=projection(a,mid,n),high=projection(b,mid,n);
    return (low<=reach || high<=reach) && (low>=-reach || high>=-reach);
}

// The bounds file only keeps walkable faces. For a prism, the two horizontal
// caps describe its exact footprint. Internal diagonals can differ, but every
// projected edge must occur an even number of times across both caps.
static bool has_footprint(const Bounds *b){
    if(!b->count)return false;
    bool thin=b->hi.y-b->lo.y<.001f;
    float area[2]={0,0};
    unsigned edges[2]={0,0};
    const Face *cap=faces+b->first;
    for(unsigned i=0;i<b->count;i++){
        Face f=cap[i];
        unsigned top=!thin && fabsf(f.a.y-b->hi.y)<.001f;
        float y=top?b->hi.y:b->lo.y;
        if(fabsf(f.a.y-y)>.001f || fabsf(f.b.y-y)>.001f || fabsf(f.c.y-y)>.001f)return false;
        for(unsigned j=0;j<3;j++){
            Point p=corner(f,j);
            if(fabsf(p.x-b->lo.x)<.001f)edges[top]|=1;
            if(fabsf(p.x-b->hi.x)<.001f)edges[top]|=2;
            if(fabsf(p.z-b->lo.z)<.001f)edges[top]|=4;
            if(fabsf(p.z-b->hi.z)<.001f)edges[top]|=8;
        }
        area[top]+=.5f*fabsf(cross_xz(f.a,f.b,f.c));
    }
    float box=(b->hi.x-b->lo.x)*(b->hi.z-b->lo.z);
    if(edges[0]!=15 || area[0]<=0 || area[0]>=box*.9999f)return false;
    if(thin)return true;
    if(edges[1]!=15 || area[1]<=0 || fabsf(area[0]-area[1])>.001f*box)return false;
    for(unsigned i=0;i<b->count;i++)for(unsigned j=0;j<3;j++){
        Point a=corner(cap[i],j),c=corner(cap[i],(j+1)%3);
        unsigned matches=0;
        for(unsigned k=0;k<b->count;k++)for(unsigned l=0;l<3;l++){
            Point p=corner(cap[k],l),q=corner(cap[k],(l+1)%3);
            if((same_xz(a,p) && same_xz(c,q)) || (same_xz(a,q) && same_xz(c,p)))matches++;
        }
        if(matches&1)return false;
    }
    return true;
}

void campaign_bounds_close(void) {
    free(boxes);free(faces);boxes=NULL;faces=NULL;
    memset(contact_shape,UNCHECKED,sizeof contact_shape);
    memset(by_prop,0,sizeof by_prop);memset(room_begin,0,sizeof room_begin);
}
bool campaign_bounds_open(const char *stage) {
    campaign_bounds_close();
    char name[64];snprintf(name,sizeof name,"%s.bounds",stage);
    FILE *f=campaign_file(name);if(!f)return false;
    struct {char tag[4];uint32_t boxes,faces;} h;
    bool ok=fread(&h,sizeof h,1,f)==1 && !memcmp(h.tag,"MPB1",4) && h.boxes<=CAMPAIGN_PROPS && h.faces<=65535;
    if(ok) {
        boxes=calloc(h.boxes+1,sizeof(*boxes));faces=calloc(h.faces+1,sizeof(*faces));
        ok=boxes && faces && fread(boxes,sizeof(*boxes),h.boxes,f)==h.boxes && fread(faces,sizeof(*faces),h.faces,f)==h.faces && fgetc(f)==EOF;
    }
    for(unsigned i=0;ok && i<h.boxes;i++) {
        Bounds *b=boxes+i;
        ok=b->room<128 && (!i || boxes[i-1].room<=b->room) && b->prop<CAMPAIGN_PROPS && !by_prop[b->prop] && b->first+b->count<=h.faces;
        if(ok) {by_prop[b->prop]=b;room_begin[b->room+1]++;}
    }
    fclose(f);
    if(!ok){campaign_bounds_close();return false;}
    for(unsigned r=1;r<=128;r++)room_begin[r]+=room_begin[r-1];
    return true;
}
static float triple(Point a,Point b,Point c) {
    return a.x*(b.y*c.z-b.z*c.y)+a.y*(b.z*c.x-b.x*c.z)+a.z*(b.x*c.y-b.y*c.x);
}
static bool inverse_point(const float *m,Point feet,Point *out) {
    Point x={m[0],m[1],m[2]},y={m[3],m[4],m[5]},z={m[6],m[7],m[8]};
    Point delta={feet.x-m[9],feet.y-m[10],feet.z-m[11]};
    float det=triple(x,y,z);if(fabsf(det)<.00001f)return false;
    *out=(Point){triple(delta,y,z)/det,triple(x,delta,z)/det,triple(x,y,delta)/det};
    return true;
}
static bool local_point(unsigned prop,Point feet,Point *out) {
    const CampaignProp *p=campaign_props+prop;
    if(!p->moved){*out=feet;return true;}
    return inverse_point(p->matrix,feet,out);
}
static bool contains(const Bounds *b,Point p,float r) {
    return p.x>=b->lo.x-r && p.x<=b->hi.x+r && p.y>=b->lo.y-r && p.y<=b->hi.y+r && p.z>=b->lo.z-r && p.z<=b->hi.z+r;
}
bool campaign_bounds_overlap(unsigned prop,Point p,float radius) {
    return prop<CAMPAIGN_PROPS && by_prop[prop] && !campaign_props[prop].hidden && campaign_props[prop].solid &&
        local_point(prop,p,&p) && contains(by_prop[prop],p,radius);
}
static bool upright_rigid(const float *m){
    return fabsf(m[1])+fabsf(m[3])+fabsf(m[5])+fabsf(m[7])<.001f &&
        fabsf(fabsf(m[4])-1)<.001f && fabsf(m[0]*m[0]+m[2]*m[2]-1)<.001f &&
        fabsf(m[6]*m[6]+m[8]*m[8]-1)<.001f && fabsf(m[0]*m[6]+m[2]*m[8])<.001f;
}
static bool footprint_contact(const Bounds *box,Point p,Point q,float radius){
    float dy=fmaxf(0,fmaxf(box->lo.y-fmaxf(p.y,q.y),fminf(p.y,q.y)-box->hi.y));
    float reach2=radius*radius-dy*dy;
    if(reach2<0)return false;
    for(unsigned i=box->first;i<box->first+box->count;i++){
        Face f=faces[i];
        float area=cross_xz(f.a,f.b,f.c);
        if(fabsf(area)<.000001f)continue;
        bool inside=true;
        for(unsigned j=0;j<3;j++){
            Point a=corner(f,j),b=corner(f,(j+1)%3);
            if(cross_xz(a,b,p)*area<0)inside=false;
            float x=p.x-a.x,z=p.z-a.z,dx=b.x-a.x,dz=b.z-a.z;
            float t=fminf(1,fmaxf(0,(x*dx+z*dz)/(dx*dx+dz*dz)));
            x-=t*dx;z-=t*dz;
            if(x*x+z*z<=reach2)return true;
        }
        if(inside)return true;
    }
    return false;
}
bool campaign_bounds_character(unsigned prop,Point center,float height){
    center.y-=.9f;
    return campaign_bounds_capsule(prop,center,height,.22f);
}
bool campaign_bounds_capsule(unsigned prop,Point feet,float height,float radius){
    if(prop>=CAMPAIGN_PROPS || !by_prop[prop] || campaign_props[prop].hidden || !campaign_props[prop].solid)return false;
    Point a=feet,b=feet;
    a.y+=fminf(radius,height*.5f);b.y+=fmaxf(height-radius,height*.5f);
    if(!local_point(prop,a,&a) || !local_point(prop,b,&b))return false;
    const Bounds *box=by_prop[prop];float near=0,far=1;
    float start[]={a.x,a.y,a.z},delta[]={b.x-a.x,b.y-a.y,b.z-a.z};
    // Exact landings can put the reconstructed capsule endpoint a few ulps
    // outside a zero-thickness detector. Include contact, so its script can
    // disable the panel instead of leaving an invisible floor under Max.
    const float contact=radius+.001f;
    float lo[]={box->lo.x-contact,box->lo.y-contact,box->lo.z-contact};
    float hi[]={box->hi.x+contact,box->hi.y+contact,box->hi.z+contact};
    for(unsigned i=0;i<3;i++){
        if(fabsf(delta[i])<.000001f){if(start[i]<lo[i] || start[i]>hi[i])return false;continue;}
        float first=(lo[i]-start[i])/delta[i],last=(hi[i]-start[i])/delta[i];
        if(first>last){float t=first;first=last;last=t;}
        near=fmaxf(near,first);far=fminf(far,last);if(near>far)return false;
    }
    // Classify only touched sensors, once per level. A tilted or scaled object
    // no longer has a vertical capsule of the same radius in its local frame.
    if(contact_shape[prop]==UNCHECKED)
        contact_shape[prop]=has_footprint(box)?FOOTPRINT:has_beam(box)?BEAM:BOX_ONLY;
    if(contact_shape[prop]!=BOX_ONLY && (!campaign_props[prop].moved || upright_rigid(campaign_props[prop].matrix))){
        if(contact_shape[prop]==BEAM)return beam_contact(box,a,b,contact);
        return footprint_contact(box,a,b,contact);
    }
    return true;
}
PlatformContact campaign_platform_contact(int prop,Point feet) {
    PlatformContact c={.prop=prop,.previous=feet};
    if(prop>=0 && !local_point(prop,feet,&c.local))c.prop=-1;
    return c;
}
PlatformContact campaign_platform_placed(int prop,Point feet,const float *placement){
    Point home;
    if(!inverse_point(placement,feet,&home))return (PlatformContact){.prop=-1};
    PlatformContact c=campaign_platform_contact(prop,home);c.previous=feet;c.placed=true;
    memcpy(c.placement,placement,sizeof c.placement);return c;
}
PlatformContact campaign_remote_floor(unsigned room,Point feet) {
    PlatformContact contact={.prop=-1};
    if(room>=128)return contact;
    float best=.15f;
    for(unsigned i=room_begin[room];i<room_begin[room+1];i++) {
        const Bounds *b=boxes+i;
        if(campaign_props[b->prop].hidden || !campaign_props[b->prop].solid || (campaign_props[b->prop].collision_mask && !(campaign_props[b->prop].collision_mask&SCENE_BODY)))continue;
        Point local;
        if(!local_point(b->prop,feet,&local) || !contains(b,local,.15f))continue;
        for(unsigned j=b->first;j<b->first+b->count;j++) {
            const Face *f=faces+j;
            float x=f->b.x-f->a.x,z=f->b.z-f->a.z,xx=f->c.x-f->a.x,zz=f->c.z-f->a.z;
            float det=x*zz-z*xx;if(fabsf(det)<.000001f)continue;
            float dx=local.x-f->a.x,dz=local.z-f->a.z;
            float u=(dx*zz-dz*xx)/det,v=(x*dz-z*dx)/det;
            if(u<-.001f || v<-.001f || u+v>1.001f)continue;
            float delta=fabsf(f->a.y+u*(f->b.y-f->a.y)+v*(f->c.y-f->a.y)-local.y);
            if(delta<best){
                contact=(PlatformContact){.prop=b->prop,.previous=feet,.local=local};
                best=delta;
            }
        }
    }
    return contact;
}
void campaign_ride(PlatformContact c,Point *feet) {
    if(c.prop<0 || campaign_props[c.prop].hidden || !campaign_props[c.prop].solid || feet->x!=c.previous.x ||
       feet->y!=c.previous.y || feet->z!=c.previous.z)return;
    const CampaignProp *p=campaign_props+c.prop;
    Point a=c.local;
    if(p->moved){
        const float *m=p->matrix;
        a=(Point){m[9]+a.x*m[0]+a.y*m[3]+a.z*m[6],m[10]+a.x*m[1]+a.y*m[4]+a.z*m[7],
                  m[11]+a.x*m[2]+a.y*m[5]+a.z*m[8]};
    }
    if(c.placed){
        const float *m=c.placement;
        a=(Point){m[9]+a.x*m[0]+a.y*m[3]+a.z*m[6],m[10]+a.x*m[1]+a.y*m[4]+a.z*m[7],
                  m[11]+a.x*m[2]+a.y*m[5]+a.z*m[8]};
    }
    *feet=a;
}
