#include "scene.h"
#include <math.h>
#include <float.h>
#include <stdlib.h>
#include <string.h>

enum { BLOCK_SIZE=16 };
typedef SceneBounds Bounds;
static Bounds *blocks,*owned_blocks;
static const Triangle *triangles;
static const uint8_t *masks;
static unsigned triangle_count,block_count,block_capacity;
// The five near-plane rays, movement and ground probes often cover the same
// few metres. Keep conservative lists of intersecting blocks in face order.
// Overflow and long rays use the full scan, so this is optional acceleration.
enum { LOCAL_SETS=4, LOCAL_BLOCKS=128 };
typedef struct {
    Bounds box;
    unsigned count;
    uint16_t ids[LOCAL_BLOCKS],faces[LOCAL_BLOCKS];
    uint32_t known[(LOCAL_BLOCKS+31)/32];
} LocalSet;
_Static_assert(BLOCK_SIZE==16, "one face candidate mask per collision block");
static LocalSet local_sets[LOCAL_SETS];
static unsigned local_used,local_next;
static bool intersects(Point lo,Point hi,const Bounds *b){
    return !(hi.x<b->low.x || lo.x>b->high.x || hi.z<b->low.z || lo.z>b->high.z || hi.y<b->low.y || lo.y>b->high.y);
}
static LocalSet *local_blocks(Point lo,Point hi){
    if(block_count<20 || block_count>UINT16_MAX || hi.x-lo.x>5 || hi.y-lo.y>5 || hi.z-lo.z>5)return NULL;
    for(unsigned i=0;i<local_used;i++){
        LocalSet *s=local_sets+i;const Bounds *b=&s->box;
        if(lo.x>=b->low.x && hi.x<=b->high.x && lo.z>=b->low.z && hi.z<=b->high.z && lo.y>=b->low.y && hi.y<=b->high.y)
            return s->count<=LOCAL_BLOCKS?s:NULL;
    }
    LocalSet *s=local_sets+local_next;local_next=(local_next+1)%LOCAL_SETS;
    if(local_used<LOCAL_SETS)local_used++;
    s->box=(Bounds){{lo.x-1.5f,lo.y-.8f,lo.z-1.5f},{hi.x+1.5f,hi.y+.8f,hi.z+1.5f}};
    s->count=0;memset(s->known,0,sizeof s->known);
    for(unsigned i=0;i<block_count;i++)if(intersects(s->box.low,s->box.high,blocks+i)){
        if(s->count==LOCAL_BLOCKS){s->count++;return NULL;}
        s->ids[s->count++]=i;
    }
    return s;
}
// A query only needs detailed masks for the blocks it actually visits.
static unsigned local_face_mask(LocalSet *s,unsigned index,unsigned group){
    if(!s)return UINT16_MAX;
    uint32_t bit=1u<<(index%32);
    if(!(s->known[index/32]&bit)){
        unsigned bits=0;unsigned first=group*BLOCK_SIZE,limit=first+BLOCK_SIZE;
        if(limit>triangle_count)limit=triangle_count;
        Point lo=s->box.low,hi=s->box.high;
        // Pad the footprint for intersection roundoff near shared edges.
        lo.x-=.004f;lo.z-=.004f;hi.x+=.004f;hi.z+=.004f;
        for(unsigned j=first;j<limit;j++){
            const Triangle *t=triangles+j;
            const Point a=t->a,b=t->b,c=t->c;
            if((lo.x>a.x && lo.x>b.x && lo.x>c.x) || (hi.x<a.x && hi.x<b.x && hi.x<c.x) ||
               (lo.z>a.z && lo.z>b.z && lo.z>c.z) || (hi.z<a.z && hi.z<b.z && hi.z<c.z))continue;
            bits|=1u<<(j-first);
        }
        s->known[index/32]|=bit;s->faces[index]=bits;
    }
    return s->faces[index];
}

static unsigned body_contacts[32],body_contact_count;
bool scene_body_touched(unsigned first,unsigned count){
    for(unsigned i=0;i<body_contact_count;i++)if(body_contacts[i]>=first && body_contacts[i]-first<count)return true;
    return false;
}

static Point add(Point a, Point b,float scale) { return (Point){a.x+b.x*scale,a.y+b.y*scale,a.z+b.z*scale}; }
static Point cross(Point a,Point b) { return (Point){a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x}; }
static float dot(Point a,Point b) { return a.x*b.x+a.y*b.y+a.z*b.z; }
static Point unit(Point v) { float d=sqrtf(dot(v,v)); return d>1e-6f?(Point){v.x/d,v.y/d,v.z/d}:(Point){0}; }
static Point low(Point a,Point b) { return (Point){fminf(a.x,b.x),fminf(a.y,b.y),fminf(a.z,b.z)}; }
static Point high(Point a,Point b) { return (Point){fmaxf(a.x,b.x),fmaxf(a.y,b.y),fmaxf(a.z,b.z)}; }

void scene_face_bounds(const Triangle *faces,unsigned count,Point *lo,Point *hi) {
    *lo=*hi=faces[0].a;
    for(unsigned i=0;i<count;i++){
        *lo=low(*lo,low(faces[i].a,low(faces[i].b,faces[i].c)));
        *hi=high(*hi,high(faces[i].a,high(faces[i].b,faces[i].c)));
    }
}

bool scene_open(const Triangle *faces,unsigned count) {
    return scene_open_masks(faces,count,NULL);
}
bool scene_open_masks(const Triangle *faces,unsigned count,const uint8_t *mask) {
    return scene_open_bounds(faces,count,mask,NULL);
}
bool scene_reserve(unsigned faces){
    unsigned needed=(faces+BLOCK_SIZE-1)/BLOCK_SIZE;
    if(needed<=block_capacity)return true;
    Bounds *space=realloc(owned_blocks,needed*sizeof(*blocks));
    if(!space)return false;
    owned_blocks=space;block_capacity=needed;return true;
}
void scene_bind(const Triangle *faces,unsigned count,const uint8_t *mask,SceneBounds *bounds){
    local_used=local_next=0;
    body_contact_count=0;
    masks=mask;triangle_count=count;triangles=faces;block_count=(count+BLOCK_SIZE-1)/BLOCK_SIZE;blocks=bounds;
}
bool scene_open_bounds(const Triangle *faces,unsigned count,const uint8_t *mask,const SceneBounds *baked) {
    if(!scene_reserve(count))return false;
    scene_bind(faces,count,mask,owned_blocks);
    if(!block_count)return true;
    if(baked)memcpy(blocks,baked,block_count*sizeof(*blocks));
    else scene_refit(0,count);
    return true;
}
void scene_refit(unsigned first_face,unsigned count) {
    if(!count || first_face>=triangle_count || count>triangle_count-first_face)return;
    // A refit can bring a moving surface into a formerly empty cached region.
    local_used=local_next=0;
    unsigned last=(first_face+count-1)/BLOCK_SIZE;
    for (unsigned i=first_face/BLOCK_SIZE;i<=last;i++) {
        unsigned first=i*BLOCK_SIZE,n=triangle_count-first;
        if(n>BLOCK_SIZE)n=BLOCK_SIZE;
        scene_face_bounds(triangles+first,n,&blocks[i].low,&blocks[i].high);
    }
}
void scene_close(void) { free(owned_blocks);owned_blocks=NULL;blocks=NULL;triangles=NULL;masks=NULL;triangle_count=block_count=block_capacity=local_used=local_next=0; }

static bool ray_triangle_edge(const Triangle *triangle,Point start,Point dir,float *distance){
    const float origin[]={start.x,start.y,start.z},ray[]={dir.x,dir.y,dir.z};
    unsigned axis=fabsf(dir.x)>fabsf(dir.y)?0:1;
    if(fabsf(dir.z)>fabsf(ray[axis]))axis=2;
    unsigned x=(axis+1)%3,y=(axis+2)%3;
    const Point vertices[]={triangle->a,triangle->b,triangle->c};
    double px[3],py[3],depth[3];
    double sx=(double)ray[x]/ray[axis],sy=(double)ray[y]/ray[axis];
    for(unsigned i=0;i<3;i++){
        const float v[]={vertices[i].x,vertices[i].y,vertices[i].z};
        depth[i]=(double)v[axis]-origin[axis];
        px[i]=(double)v[x]-origin[x]-sx*depth[i];
        py[i]=(double)v[y]-origin[y]-sy*depth[i];
    }
    // Project along the ray. A shared edge uses the same endpoints in both
    // triangles, so its edge tests agree even when the fast path rounded out.
    double a=px[1]*py[2]-py[1]*px[2],b=px[2]*py[0]-py[2]*px[0],c=px[0]*py[1]-py[0]*px[1];
    if((a<0 || b<0 || c<0) && (a>0 || b>0 || c>0))return false;
    double area=a+b+c;
    if(!area)return false;
    *distance=(a*depth[0]+b*depth[1]+c*depth[2])/(area*ray[axis]);
    return true;
}
bool scene_triangle(const Triangle *t,Point start,Point dir,float *nearest,Point *normal) {
    Point ab=add(t->b,t->a,-1),ac=add(t->c,t->a,-1),h=cross(dir,ac);
    float det=dot(ab,h);
    if (fabsf(det)<.000001f) return false;
    Point delta=add(start,t->a,-1);
    float u=dot(delta,h)/det;
    const float edge_margin=.0001f;
    if (u<-edge_margin || u>1+edge_margin) return false;
    Point q=cross(delta,ab);
    float v=dot(dir,q)/det;
    if (v<-edge_margin || u+v>1+edge_margin) return false;
    float distance=dot(ac,q)/det;
    if((u<0 || v<0 || u+v>1) && !ray_triangle_edge(t,start,dir,&distance))return false;
    if (distance<.001f || distance>*nearest) return false;
    *nearest=distance;*normal=cross(ab,ac);return true;
}
static bool walkable_face(unsigned face,void *context);
bool scene_trace_filtered(Point start,Point dir,float length,unsigned mask,Hit *hit,
                          bool (*accept)(unsigned face,void *context),void *context) {
    Point end=add(start,dir,length),lo=low(start,end),hi=high(start,end),normal={0};
    float nearest=length;
    bool found=false;unsigned face=0;
    // A user filter can issue another trace while this one is in progress.
    LocalSet *near=!accept || accept==walkable_face?local_blocks(lo,hi):NULL;
    for (unsigned k=0,end=near?near->count:block_count;k<end;k++) {
        unsigned i=near?near->ids[k]:k;
        const Bounds b=blocks[i];
        if (hi.x<b.low.x || lo.x>b.high.x || hi.y<b.low.y || lo.y>b.high.y || hi.z<b.low.z || lo.z>b.high.z) continue;
        unsigned limit=(i+1)*BLOCK_SIZE;
        if (limit>triangle_count) limit=triangle_count;
        unsigned bits=local_face_mask(near,k,i);
        for (unsigned j=i*BLOCK_SIZE;bits && j<limit;j++,bits>>=1) {
            if(!(bits&1))continue;
            if(masks && !(masks[j]&mask))continue;
            const Triangle *t=triangles+j;
            float distance=nearest;Point candidate;
            if(scene_triangle(t,start,dir,&distance,&candidate) && (!accept || accept(j,context))){
                nearest=distance;normal=candidate;found=true;face=j;
            }
        }
    }
    if (found) {
        normal=unit(normal);
        if (dot(normal,dir)>0) normal=add((Point){0},normal,-1);
        *hit=(Hit){add(start,dir,nearest),normal,nearest,face};
    }
    return found;
}
bool scene_trace_mask(Point start,Point dir,float length,unsigned mask,Hit *hit) {
    return scene_trace_filtered(start,dir,length,mask,hit,NULL,NULL);
}
bool scene_trace(Point start,Point dir,float length,Hit *hit) {return scene_trace_mask(start,dir,length,SCENE_BODY,hit);}
static bool walkable_face(unsigned face,void *context){
    (void)context;
    return triangles[face].normal_y>.62f;
}
bool scene_fell_outside(Point feet,Point last_ground){
    if(feet.y>=last_ground.y-12.f)return false;
    // A deep drop within the level still belongs to its landing and damage logic.
    feet.y+=.06f;
    Hit floor;
    return !scene_trace_filtered(feet,(Point){0,-1,0},FLT_MAX,SCENE_BODY,&floor,walkable_face,NULL);
}
HorizontalVelocity scene_air_velocity(HorizontalVelocity takeoff,HorizontalVelocity input,float steering){
    HorizontalVelocity velocity={takeoff.x+input.x*steering,takeoff.z+input.z*steering};
    float limit=fmaxf(hypotf(takeoff.x,takeoff.z),steering),speed=hypotf(velocity.x,velocity.z);
    if(speed>limit){velocity.x*=limit/speed;velocity.z*=limit/speed;}
    return velocity;
}
bool scene_toggle_crouch(Player *p){
    Hit ceiling;Point head=p->position;head.y+=1.06f;
    if(p->crouched && scene_trace(head,(Point){0,1,0},.65f,&ceiling))return false;
    p->crouched=!p->crouched;return true;
}
bool scene_floor_trace(Point from,float length,Hit *hit){
    return scene_trace_filtered(from,(Point){0,-1,0},length,SCENE_BODY,hit,walkable_face,NULL);
}
bool scene_ground(Point feet,Hit *hit) {
    feet.y+=.12f;return scene_floor_trace(feet,.24f,hit);
}

/* Sweep the center and corners of the near plane along the camera arm. */
static Point sweep(Point pivot,Point boom,Point right,Point up,CameraTrace camera_trace) {
    float length=sqrtf(dot(boom,boom));
    if (length<.001f) return (Point){0};
    Point dir=unit(boom);
    const float corners[][2]={{0,0},{-.12f,-.08f},{.12f,-.08f},{-.12f,.08f},{.12f,.08f}};
    for (unsigned i=0;i<sizeof corners/sizeof corners[0];i++) {
        Point start=add(add(pivot,right,corners[i][0]),up,corners[i][1]);
        Hit hit;
        if (camera_trace(start,dir,length,&hit)) length=fmaxf(0,hit.distance-.10f);
    }
    return add((Point){0},dir,length);
}
void scene_clip_camera(Camera *camera,Point pivot,CameraTrace trace){
    Point arm=add(camera->eye,pivot,-1);
    Point clear=sweep(pivot,arm,camera->right,camera->up,trace);
    camera->eye=add(pivot,clear,1);
    camera->distance=sqrtf(dot(clear,clear));
}
static const float body_clearance=1.85f;
static bool frame_body(Camera *c,Point pivot,Point arm,CameraTrace trace){
    Point forward=unit(add((Point){0},arm,-1));
    Point right=unit(cross((Point){0,1,0},forward)),up=cross(forward,right);
    Point clear=sweep(pivot,arm,right,up,trace);
    if(dot(clear,clear)<body_clearance*body_clearance || clear.y<-.30f)return false;
    c->eye=add(pivot,clear,1);c->distance=sqrtf(dot(clear,clear));
    c->forward=forward;c->right=right;c->up=up;return true;
}
bool scene_death_camera(DeathCamera *orbit,Camera *c,Point pivot,float dt,CameraTrace trace){
    // Several tracks orbit within a metre of the feet, even below the floor.
    // Keep their azimuth, push-in and downward tilt, with space for the body.
    Point track=add(c->eye,pivot,-1),old=orbit->arm;
    float radius=hypotf(track.x,track.z),previous=hypotf(old.x,old.z);
    float angle=radius>.05f?atan2f(track.x,track.z):previous>.05f?atan2f(old.x,old.z):0;
    float range=2.1f+.3f*fminf(2,fmaxf(0,radius-.75f));
    float height=fmaxf(track.y,.38f+1.65f*fmaxf(0,-c->forward.y));
    if(previous>.05f){
        // Filter on the circle. A straight blend between opposite sides can
        // pass through the actor. Retract instantly, ease back out of cover.
        float before=atan2f(old.x,old.z),turn=angle-before;
        if(turn>3.14159265f)turn-=6.28318531f;
        if(turn< -3.14159265f)turn+=6.28318531f;
        dt=fminf(.05f,fmaxf(0,dt));
        float blend=1-expf(-14*dt),limit=3.6f*dt;
        angle=before+fminf(limit,fmaxf(-limit,turn*blend));
        range=previous+(range-previous)*blend;
        height=old.y+(height-old.y)*blend;
    }
    Point arm={range*sinf(angle),height,range*cosf(angle)};
    bool clear=frame_body(c,pivot,arm,trace);
    // At a shallow wall angle a tiny rotation can cost half a metre of
    // framing. Prefer the previous side when it still has more clearance.
    bool shortened=clear && c->distance*c->distance+.001f<dot(arm,arm);
    if(previous>.05f && (!clear || (shortened && c->distance+2*dt<sqrtf(dot(old,old))))){
        Camera held=*c;
        if(frame_body(&held,pivot,old,trace) && (!clear || held.distance>c->distance)){
            *c=held;clear=true;
        }
    }
    if(!clear){
        // Only cut if the last angle is obstructed too. Try both nearby
        // diagonals before the opposite wall, then look over low furniture.
        static const int sides[]={1,-1,2,-2,3,-3,4,0};
        unsigned i=0;
        for(;i<sizeof sides/sizeof sides[0];i++){
            float side=angle+sides[i]*.78539816f;
            float reach=sides[i]?2.3f:1.35f;
            Point alternate={reach*sinf(side),sides[i]?.85f:1.8f,reach*cosf(side)};
            if(frame_body(c,pivot,alternate,trace))break;
        }
        if(i==sizeof sides/sizeof sides[0]){orbit->arm=(Point){0};return false;}
    }
    orbit->arm=add(c->eye,pivot,-1);
    return true;
}
void scene_pause_begin(PauseCamera *o,const Camera *entry,const Player *p){
    Point pivot=p->position;pivot.y+=p->crouched?.69f:.95f;
    Point arm=add(entry->eye,pivot,-1);
    float horizontal=hypotf(arm.x,arm.z);
    // A scoped view starts inside Max. Pull out behind his facing direction
    // instead of orbiting from an arbitrary world axis through his head.
    bool close=horizontal<.35f;
    *o=(PauseCamera){.view=*entry,.pivot=pivot,.entry_forward=entry->forward,
        .angle=close?p->yaw+3.14159265f:atan2f(arm.x,arm.z),.direction=1,
        .radius=p->crouched?2.05f:2.4f,.entry_pitch=close?.22f:atan2f(arm.y,horizontal)};
}
static Camera pause_view(const PauseCamera *o,float angle,float pitch,float radius,float blend,CameraTrace trace){
    float cp=cosf(pitch);
    Point back={cp*sinf(angle),sinf(pitch),cp*cosf(angle)};
    Camera view=o->view;
    view.forward=unit(add(add((Point){0},o->entry_forward,1-blend),back,-blend));
    view.right=unit(cross((Point){0,1,0},view.forward));
    view.up=cross(view.forward,view.right);
    // Include the sweep margin in the probe, so grazing a wall does not
    // introduce a sudden ten-centimetre jump as soon as the ray reaches it.
    Point arm=add((Point){0},back,radius+.10f);
    Point clear=sweep(o->pivot,arm,view.right,view.up,trace);
    view.distance=fminf(radius,sqrtf(dot(clear,clear)));
    view.eye=add(o->pivot,back,view.distance);
    return view;
}
void scene_pause_step(PauseCamera *o,float dt,CameraTrace trace){
    if(dt<=0)return;
    dt=fminf(.075f,dt);
    o->elapsed=fminf(1,o->elapsed+dt/.8f);
    float t=o->elapsed*o->elapsed*(3-2*o->elapsed);
    float pitch=o->entry_pitch+(.22f-o->entry_pitch)*t;
    Point arm=add(o->view.eye,o->pivot,-1);
    float previous=sqrtf(dot(arm,arm));
    float old_pitch=atan2f(arm.y,hypotf(arm.x,arm.z));
    if(o->orbiting)pitch=old_pitch+fmaxf(-2*dt,fminf(2*dt,pitch-old_pitch));
    if(previous<.65f)previous=1.15f;
    float radius=previous+(o->radius-previous)*(1-expf(-4*dt));
    // Check slightly ahead only a few times per second. Brake into a turn
    // before a corner forces a large zoom, but follow gentle changes in radius.
    o->lookahead-=dt;
    if(o->lookahead<=0 && o->orbiting){
        Camera ahead=pause_view(o,o->angle+.09f*o->direction,pitch,radius,t,trace);
        if(ahead.distance<fminf(previous-.04f,1.55f) || ahead.distance<previous-.28f)
            o->direction=-o->direction;
        o->lookahead=.14f;
    }
    float target=.20f*o->direction,accel=.75f*dt;
    o->speed+=fmaxf(-accel,fminf(accel,target-o->speed));
    float angle=o->angle+o->speed*dt;
    Camera next=pause_view(o,angle,pitch,radius,t,trace);
    // A zoomed view may have a wall directly behind the player. There is
    // no usable orbit to retain yet, so start on the nearest clear side.
    if(!o->orbiting && next.distance<.65f && dot(arm,arm)<.65f*.65f){
        static const int sides[]={1,-1,2,-2,3,-3,4};
        for(unsigned i=0;i<sizeof sides/sizeof sides[0];i++){
            float side=angle+sides[i]*.78539816f;
            Camera candidate=pause_view(o,side,pitch,radius,1,trace);
            if(candidate.distance<.65f)continue;
            angle=side;next=candidate;o->entry_forward=next.forward;break;
        }
    }
    float minimum=o->orbiting?fmaxf(.65f,previous-1.6f*dt):.65f;
    // At a low ceiling or railing, keep moving around Max at the last
    // safe elevation. The pitch can settle again once the obstruction clears.
    if(next.distance<minimum && o->orbiting && fabsf(pitch-old_pitch)>.0001f)
        next=pause_view(o,angle,old_pitch,radius,t,trace);
    // A thin jamb can fall between lookahead samples. Hold the last clear
    // view and ease away instead of cutting through the jamb or through Max.
    if(next.distance<minimum){
        if(o->speed!=0)o->direction=o->speed>0?-1:1;
        o->speed=0;o->lookahead=.35f;
        return;
    }
    o->angle=angle;o->view=next;o->orbiting=true;
}
void scene_camera(Camera *c,const Player *p,float dt){
    scene_camera_sweep(c,p,dt,scene_trace);
}
bool scene_camera_hides_player(const Camera *camera,const Player *player){
    if(camera->distance<=.40f)return true;
    // Looking up against a wall can put the eye inside the coat even when
    // the arm is long enough. Measure clearance along the body as well.
    Point d=add(camera->eye,player->position,-1);
    d.y-=fminf(player->crouched?1.02f:1.55f,fmaxf(.35f,d.y));
    return dot(d,d)<.36f*.36f;
}
// Probe through the clearance margin so a wall entering the end of the
// arm shortens it continuously. Return the usable fraction of this ray.
static float follow_clear(Point pivot,Point arm,Point right,Point up,CameraTrace trace){
    float len2=dot(arm,arm);
    Point probe=add(arm,arm,.10f/sqrtf(len2));
    Point clear=sweep(pivot,probe,right,up,trace);
    return fminf(1,dot(clear,arm)/len2);
}
void scene_camera_sweep(Camera *c,const Player *p,float dt,CameraTrace camera_trace) {
    float s=sinf(p->yaw),co=cosf(p->yaw),cp=cosf(p->pitch),sp=sinf(p->pitch);
    Point forward={s*cp,sp,co*cp},right={co,0,-s},up=cross(forward,right);
    Point pivot=p->position;
    pivot.y+=p->crouched?.91f:1.42f;
    // Rotate with the input immediately. Only filter height and recovery
    // from obstacles, in camera space, so turning cannot cut across Max.
    bool track=c->following && dt>0 && fabsf(pivot.y-c->follow_y)<1;
    float retain=track?expf(-13.f*dt):0;
    float lag=track?fmaxf(-.42f,fminf(.42f,(c->follow_y-pivot.y)*retain)):0;
    c->follow_y=pivot.y+lag;
    Point centered=add(add((Point){0},forward,-2.25f),up,.15f);
    Point target=add(add(add(pivot,centered,1),right,.62f),forward,8);
    centered.y+=lag;
    float side=.62f;
    float clear=follow_clear(pivot,add(centered,right,side),right,up,camera_trace);
    // Keep the central view as long as a jamb blocks the shoulder. Testing
    // the full arm first avoids repeatedly drifting into the same obstruction.
    if(clear<.87f){
        float middle=follow_clear(pivot,centered,right,up,camera_trace);
        if(middle>clear+.08f){side=0;clear=middle;}
    }
    if(track && side>c->side+.001f){
        float next=side+(c->side-side)*retain;
        float safe=follow_clear(pivot,add(centered,right,next),right,up,camera_trace);
        if(safe+.08f<clear){
            float middle=follow_clear(pivot,centered,right,up,camera_trace);
            if(middle>safe+.08f){next=0;safe=middle;}
        }
        side=next;clear=safe;
    }
    c->side=side;
    c->reach=track && clear>c->reach?clear+(c->reach-clear)*retain:clear;
    c->following=true;
    Point arm=add(centered,right,side);
    c->distance=sqrtf(dot(arm,arm))*c->reach;
    c->eye=add(pivot,arm,c->reach);
    // The reticle keeps its original sight line while the eye moves.
    c->forward=unit(add(target,c->eye,-1));
    c->right=unit(cross((Point){0,1,0},c->forward));
    c->up=cross(c->forward,c->right);
}
// The shoulder and the lens have different sight lines at close range. Use
// the selected target depth for both the reticle and the ensuing shot.
void scene_camera_converge(Camera *c,const Player *p,float distance,float weight){
    Point pivot=p->position;
    pivot.y+=p->crouched?.91f:1.42f;
    float cp=cosf(p->pitch);
    Point sight={sinf(p->yaw)*cp,sinf(p->pitch),cosf(p->yaw)*cp};
    Point target=add(pivot,sight,distance);
    Point focused=unit(add(target,c->eye,-1));
    c->forward=unit(add(c->forward,add(focused,c->forward,-1),weight));
    c->right=unit(cross((Point){0,1,0},c->forward));
    c->up=cross(c->forward,c->right);
}
void scene_scope(Camera *c,const Player *p) {
    c->following=false;
    float s=sinf(p->yaw),co=cosf(p->yaw),cp=cosf(p->pitch);
    c->eye=p->position;
    c->eye.y+=p->crouched?.99f:1.52f;
    c->forward=(Point){s*cp,sinf(p->pitch),co*cp};
    c->right=(Point){co,0,-s};
    c->up=cross(c->forward,c->right);
    c->distance=0;
}

bool scene_bodies(Point from,Point dir,float limit,const ShotTarget *targets,unsigned count,Hit *hit,int *actor) {
    bool found=false;
    *actor=-1;
    for (unsigned i=0;i<count;i++) {
        if (!targets[i].active) continue;
        float r=targets[i].radius>0?targets[i].radius:.30f;
        float base=targets[i].feet.y;
        float lo=targets[i].radius>0?targets[i].bottom+r:.28f;
        float hi=targets[i].radius>0?targets[i].top-r:1.51f;
        if(targets[i].crouched && hi>1)hi=fminf(hi,1.08f-r);
        hi=base+fmaxf(lo,hi);lo+=base;
        // Intersect the cylinder and rounded ends. A muzzle inside another
        // actor touches it immediately, including when pointed out of the body.
        float x=from.x-targets[i].feet.x,z=from.z-targets[i].feet.z;
        float y=from.y-fmaxf(lo,fminf(hi,from.y));
        float near=INFINITY,flat=x*x+z*z;
        if(flat+y*y<=r*r)near=0;
        else {
            float a=dir.x*dir.x+dir.z*dir.z,b=x*dir.x+z*dir.z;
            float disc=b*b-a*(flat-r*r);
            if(a>1e-8f && disc>=0){
                float t=(-b-sqrtf(disc))/a,h=from.y+t*dir.y;
                if(t>=0 && h>=lo && h<=hi)near=t;
            }
            for(unsigned end=0;end<2;end++){
                float dy=from.y-(end?hi:lo),projection=b+dy*dir.y;
                float root=projection*projection-(flat+dy*dy-r*r);
                if(root<0)continue;
                float t=-projection-sqrtf(root);
                if(t>=0 && t<near)near=t;
            }
        }
        if(near>=limit)continue;
        limit=near;
        hit->distance=near;hit->point=add(from,dir,near);
        Point center=targets[i].feet;center.y=fmaxf(lo,fminf(hi,hit->point.y));
        Point normal=add(hit->point,center,-1);
        hit->normal=dot(normal,normal)>1e-10f?unit(normal):add((Point){0},dir,-1);
        *actor=(int)i;hit->face=UINT32_MAX;found=true;
    }
    return found;
}
bool scene_cast(Point from,Point dir,float limit,const ShotTarget *targets,unsigned count,Hit *hit,int *actor) {
    bool found=scene_trace_mask(from,dir,limit,SCENE_SHOT,hit);
    if (found) limit=hit->distance;
    return scene_bodies(from,dir,limit,targets,count,hit,actor) || found;
}
bool scene_fire(Effects *effects,const Camera *c,Point shoulder,Point muzzle,Hit *hit,
                const ShotTarget *targets,unsigned count,int *actor) {
    effects->muzzle=muzzle;effects->flash=.075f;effects->flash_room=0;
    Hit aimed;
    Point target=scene_cast(c->eye,c->forward,100,targets,count,&aimed,actor)?aimed.point:add(c->eye,c->forward,100);
    Point path=add(target,muzzle,-1),reach=add(muzzle,shoulder,-1);
    *actor=-1;
    if (scene_trace_mask(shoulder,unit(reach),sqrtf(dot(reach,reach)),SCENE_SHOT,hit)) effects->muzzle=hit->point;
    else if (!scene_cast(muzzle,unit(path),sqrtf(dot(path,path))+.06f,targets,count,hit,actor)) return false;
    if (*actor<0) {
        Impact *mark=&effects->marks[effects->next++%SURFACE_MARKS];
        *mark=(Impact){.point=hit->point,.normal=hit->normal,.life=18};
    }
    return true;
}
bool scene_shot(Effects *fx,const Camera *c,Point shoulder,Point muzzle,Hit *hit) {
    int actor;
    return scene_fire(fx,c,shoulder,muzzle,hit,NULL,0,&actor);
}
void scene_age(Effects *effects,float dt) {
    effects->flash=fmaxf(0,effects->flash-dt);
    for (unsigned i=0;i<SURFACE_MARKS;i++) effects->marks[i].life=fmaxf(0,effects->marks[i].life-dt);
}

/* Clip a wall to the player's vertical extent before checking its horizontal
 * footprint. This also catches hanging objects such as the tutorial payphone. */
static unsigned clip_height(const Point *input,unsigned count,Point *out,float height,bool above) {
    unsigned n=0;
    if (!count) return 0;
    Point prev=input[count-1];
    bool inside=above?prev.y>=height:prev.y<=height;
    for (unsigned i=0;i<count;i++) {
        Point v=input[i];
        bool next=above?v.y>=height:v.y<=height;
        if (inside!=next) {
            float t=(height-prev.y)/(v.y-prev.y);
            out[n++]=(Point){prev.x+t*(v.x-prev.x),height,prev.z+t*(v.z-prev.z)};
        }
        if (next) out[n++]=v;
        prev=v;inside=next;
    }
    return n;
}
static float wall_distance(const Point *vertices,unsigned count,float x,float z) {
    float nearest=INFINITY;
    bool inside=false;
    for (unsigned i=0,j=count-1;i<count;j=i++) {
        Point a=vertices[j],b=vertices[i];
        float dx=b.x-a.x,dz=b.z-a.z,len=dx*dx+dz*dz;
        float t=len>0?((x-a.x)*dx+(z-a.z)*dz)/len:0;
        t=fmaxf(0,fminf(1,t));
        float ex=x-a.x-t*dx,ez=z-a.z-t*dz;
        nearest=fminf(nearest,ex*ex+ez*ez);
        if ((a.z>z)!=(b.z>z) && x<a.x+(z-a.z)*dx/dz) inside=!inside;
    }
    return inside?0:nearest;
}

static float wall_sweep_distance(const Point *wall,unsigned count,Point from,Point to){
    float nearest=fminf(wall_distance(wall,count,from.x,from.z),wall_distance(wall,count,to.x,to.z));
    float dx=to.x-from.x,dz=to.z-from.z,length=dx*dx+dz*dz;
    if(length<1.e-12f)return nearest;
    for(unsigned i=0,j=count-1;i<count;j=i++){
        Point a=wall[j],b=wall[i];
        float t=fminf(1,fmaxf(0,((a.x-from.x)*dx+(a.z-from.z)*dz)/length));
        float x=from.x+t*dx-a.x,z=from.z+t*dz-a.z;
        nearest=fminf(nearest,x*x+z*z);
        float ex=b.x-a.x,ez=b.z-a.z,det=dx*ez-dz*ex;
        if(fabsf(det)<1.e-8f)continue;
        float ax=a.x-from.x,az=a.z-from.z;
        float along=(ax*ez-az*ex)/det,edge=(ax*dz-az*dx)/det;
        if(along>=0 && along<=1 && edge>=0 && edge<=1)return 0;
    }
    return nearest;
}

static unsigned body_wall(const Triangle *t,const Player *body,bool airborne,Point wall[6]){
    Point vertices[3]={t->a,t->b,t->c},clipped[4];
    unsigned n=clip_height(vertices,3,clipped,body->position.y+(airborne?.035f:.34f),true);
    return clip_height(clipped,n,wall,body->position.y+(body->crouched?1.08f:1.70f),false);
}
float scene_overhead_distance(const Triangle *face,const Player *body){
    Point wall[6];unsigned n=body_wall(face,body,false,wall);
    return n?wall_distance(wall,n,body->position.x,body->position.z):INFINITY;
}
float scene_panel_distance(const Triangle *face,const Player *body){
    Point u=add(face->b,face->a,-1),v=add(face->c,face->a,-1),axis=cross(u,v);
    if(axis.y*axis.y>=.62f*.62f*dot(axis,axis))return INFINITY;
    return scene_overhead_distance(face,body);
}
bool scene_panel_blocks(const Triangle *face,const Player *body,Point target,bool airborne){
    Point u=add(face->b,face->a,-1),v=add(face->c,face->a,-1),axis=cross(u,v);
    if(axis.y*axis.y>=.62f*.62f*dot(axis,axis))return false;
    Point wall[6];unsigned count=body_wall(face,body,airborne,wall);
    if(!count)return false;
    float before=wall_distance(wall,count,body->position.x,body->position.z);
    float swept=wall_sweep_distance(wall,count,body->position,target);
    // A touching capsule may slide or retreat, while crossing the leaf moves closer.
    return swept<.22f*.22f && swept<before-1.e-8f;
}
bool scene_wall_overlap(unsigned first,unsigned count,const Player *body,bool airborne){
    Point p=body->position;
    for(unsigned i=first;i<first+count;){
        Bounds b=blocks[i/BLOCK_SIZE];unsigned end=(i/BLOCK_SIZE+1)*BLOCK_SIZE;
        if(end>first+count)end=first+count;
        if(p.x+.22f<b.low.x || p.x-.22f>b.high.x || p.z+.22f<b.low.z || p.z-.22f>b.high.z ||
           p.y+1.70f<b.low.y || p.y>b.high.y){i=end;continue;}
        for(;i<end;i++){
            if(fabsf(triangles[i].normal_y)>=.62f)continue;
            Point wall[6];unsigned n=body_wall(triangles+i,body,airborne,wall);
            if(n && wall_distance(wall,n,p.x,p.z)<.22f*.22f)return true;
        }
    }
    return false;
}
static bool try_step_lift(Player *body,float x,float z,bool airborne,bool *player_airborne,bool edge_step) {
    Point *p=&body->position;
    float floor_y=-INFINITY,edge_floor=-INFINITY;bool blocked=false,floor_flat=false;
    float lo_x=fminf(x,p->x)-.22f,hi_x=fmaxf(x,p->x)+.22f;
    float lo_z=fminf(z,p->z)-.22f,hi_z=fmaxf(z,p->z)+.22f;
    LocalSet *near=local_blocks((Point){lo_x,p->y-SCENE_STEP_DOWN-.01f,lo_z},(Point){hi_x,p->y+1.7f,hi_z});
    for (unsigned k=0,total=near?near->count:block_count;k<total;k++) {
      unsigned group=near?near->ids[k]:k;
      const Bounds bnd=blocks[group];
      if (hi_x<bnd.low.x || lo_x>bnd.high.x || hi_z<bnd.low.z || lo_z>bnd.high.z ||
          p->y+1.7f<bnd.low.y || p->y-SCENE_STEP_DOWN-.01f>bnd.high.y) continue;
      unsigned end=(group+1)*BLOCK_SIZE;
      if (end>triangle_count) end=triangle_count;
      unsigned bits=local_face_mask(near,k,group);
      for (unsigned i=group*BLOCK_SIZE;bits && i<end;i++,bits>>=1) {
        if(!(bits&1))continue;
        if(masks && !(masks[i]&SCENE_BODY)) continue;
        const Triangle *t=&triangles[i];
        const Point a=t->a,b=t->b,c=t->c;
        if ((hi_x<a.x && hi_x<b.x && hi_x<c.x) || (lo_x>a.x && lo_x>b.x && lo_x>c.x) ||
            (hi_z<a.z && hi_z<b.z && hi_z<c.z) || (lo_z>a.z && lo_z>b.z && lo_z>c.z)) continue;
        float bx=b.x-a.x,bz=b.z-a.z,cx=c.x-a.x,cz=c.z-a.z;
        if (t->normal_y>.62f) {
            float det=bx*cz-bz*cx;
            if (fabsf(det)<1e-7f) continue;
            float toe_x=x,toe_z=z;
            if(airborne && edge_step){
                float dx=x-p->x,dz=z-p->z,length=hypotf(dx,dz);
                if(length>.00001f){toe_x+=dx*.22f/length;toe_z+=dz*.22f/length;}
            }
            float u=((toe_x-a.x)*cz-(toe_z-a.z)*cx)/det, v=(bx*(toe_z-a.z)-bz*(toe_x-a.x))/det;
            bool edge=!airborne && (u<-.0001f || v<-.0001f || u+v>1.0001f);
            if(edge){
                // Support the capsule's footprint, not a single point between
                // its feet. Otherwise the narrow platform/train sill gap drops
                // Max onto the track before he can step into the open door.
                Point corners[3]={a,b,c};float nearest=.23f*.23f;
                for(unsigned edge=0;edge<3;edge++){
                    Point q=corners[edge],r=corners[(edge+1)%3];
                    float ex=r.x-q.x,ez=r.z-q.z,length=ex*ex+ez*ez;
                    float along=length>1.e-12f?fminf(1,fmaxf(0,((x-q.x)*ex+(z-q.z)*ez)/length)):0;
                    float px=q.x+along*ex,pz=q.z+along*ez,dx=x-px,dz=z-pz;
                    if(dx*dx+dz*dz>nearest)continue;
                    nearest=dx*dx+dz*dz;
                    u=((px-a.x)*cz-(pz-a.z)*cx)/det;
                    v=(bx*(pz-a.z)-bz*(px-a.x))/det;
                }
            }
            if (u>=-.0001f && v>=-.0001f && u+v<=1.0001f) {
                float y=a.y+u*(b.y-a.y)+v*(c.y-a.y);
                if(y<=p->y+(airborne?.20f:.32f)){
                    if(edge)edge_floor=fmaxf(edge_floor,y);
                    else if(y>floor_y){floor_y=y;floor_flat=t->normal_y>.99f;}
                }
            }
        } else if (fabsf(t->normal_y)<.62f) {
            if(scene_panel_blocks(t,body,(Point){x,p->y,z},airborne)){
                blocked=true;
                if(body_contact_count<sizeof body_contacts/sizeof *body_contacts)body_contacts[body_contact_count++]=i;
            }
        }
    }
    }
    // On a continuous incline the centre gives the tread height. A neighbouring
    // triangle's higher corner should only support the foot over a gap.
    // A lower floor or kill detector must not steal support while a foot
    // still overlaps the current flat ledge. Keep the centre on slopes.
    bool ledge=floor_flat && p->y-floor_y>.08f && fabsf(edge_floor-p->y)<.02f;
    if(floor_y<p->y-SCENE_STEP_DOWN || ledge)floor_y=fmaxf(floor_y,edge_floor);
    if(blocked){
        // Resolve the rounded capsule's lower edge onto a nearby ledge. Treating
        // the airborne body as a flat cylinder blocks the 1.5 m training wall
        // although the authored jump comes within one capsule radius of its top.
        float rise=floor_y-p->y;
        if(airborne && edge_step && rise>0 && rise<=.20f){
            Point head=*p;head.y+=body->crouched?1.06f:1.68f;Hit ceiling;
            if(!scene_trace(head,(Point){0,1,0},rise+.022f,&ceiling)){
                Player lifted=*body;lifted.position.y=floor_y+.002f;
                try_step_lift(&lifted,x,z,true,player_airborne,false);
                if(fabsf(lifted.position.x-x)<.00001f && fabsf(lifted.position.z-z)<.00001f)*body=lifted;
            }
        }
        return false;
    }
    if (airborne) *p=(Point){x,p->y,z};
    else if (floor_y>=p->y-SCENE_STEP_DOWN) {*p=(Point){x,floor_y,z};return true;}
    else if (player_airborne) { *player_airborne=true;*p=(Point){x,p->y,z}; }
    return false;
}

static void try_step(Player *p,float x,float z,bool airborne,bool *state){try_step_lift(p,x,z,airborne,state,true);}

void room_move(Player *p,float dx,float dz) {
    body_contact_count=0;
    if (dx) try_step(p,p->position.x+dx,p->position.z,false,NULL);
    if (dz) try_step(p,p->position.x,p->position.z+dz,false,NULL);
    // NPC motion must not leave contacts for the player's next script pass.
    body_contact_count=0;
}


// A portal may bisect a staircase. Resolve the receiving tread from above
// within the same step-up and step-down limits as horizontal movement.
bool scene_settle_step(Player *player,Jump *jump) {
    if(!try_step_lift(player,player->position.x,player->position.z,false,NULL,false))return false;
    *jump=(Jump){0};return true;
}

void scene_move_player(Player *p,Jump *j,float dx,float dz,float dt,bool takeoff) {
    scene_move_gravity(p,j,dx,dz,dt,takeoff,14.f,8.25f);
}
static bool local_body_trace(unsigned room,Point start,Point direction,float length,Hit *hit){
    (void)room;
    if(direction.y<0)return scene_floor_trace(start,length,hit);
    return scene_trace(start,direction,length,hit);
}
static void airborne_step(Player *p,Jump *j,float dx,float dz,float dt,float gravity,
                          unsigned room,RoomBodyTrace remote_trace){
    RoomBodyTrace trace=remote_trace?remote_trace:local_body_trace;
    float dy=(j->velocity-.5f*gravity*dt)*dt;
    j->velocity-=gravity*dt;
    Hit hit;
    if (dy>0) {
        Point head=p->position;head.y+=p->crouched?1.06f:1.68f;
        if (trace(room,head,(Point){0,1,0},dy+.02f,&hit)) {
            dy=fmaxf(0,hit.distance-.02f);
            j->velocity=0;
        }
        p->position.y+=dy;
    }
    if(remote_trace){p->position.x+=dx;p->position.z+=dz;}
    else{
        if(dx)try_step(p,p->position.x+dx,p->position.z,true,&j->airborne);
        if(dz)try_step(p,p->position.x,p->position.z+dz,true,&j->airborne);
    }
    if (dy<=0) {
        Point feet=p->position;feet.y+=.06f;
        if (trace(room,feet,(Point){0,-1,0},.065f-dy,&hit) && hit.normal.y>.62f) {
            p->position.y=hit.point.y;*j=(Jump){0};
        } else p->position.y+=dy;
    }
}

void scene_move_npc_grounded(Player *p,Jump *jump,float dx,float dz){
    body_contact_count=0;
    if(dx)try_step(p,p->position.x+dx,p->position.z,false,&jump->airborne);
    if(dz)try_step(p,p->position.x,p->position.z+dz,jump->airborne,&jump->airborne);
    body_contact_count=0;
}
void scene_move_npc_airborne(Player *p,Jump *j,float dx,float dz,float dt,float gravity,
                             unsigned room,RoomBodyTrace remote_trace){
    body_contact_count=0;
    airborne_step(p,j,dx,dz,dt,gravity,room,remote_trace);
    body_contact_count=0;
}
void scene_move_corpse(Player *p,Jump *j,HorizontalVelocity *air,Point inherited,float dt,float gravity,
                       unsigned room,RoomBodyTrace remote_trace){
    if(!j->airborne){
        // No walking step-down or takeoff impulse. A deck can disappear just
        // above another floor, and a corpse must settle on that floor.
        RoomBodyTrace trace=remote_trace?remote_trace:local_body_trace;
        Point from=p->position;from.y+=.12f;Hit hit;
        if(trace(room,from,(Point){0,-1,0},.14f,&hit) && hit.normal.y>.62f){
            p->position.y=hit.point.y;
            return;
        }
        *j=(Jump){.velocity=inherited.y,.airborne=true};
        *air=(HorizontalVelocity){inherited.x,inherited.z};
    }
    scene_move_npc_airborne(p,j,air->x*dt,air->z*dt,dt,gravity,room,remote_trace);
}
void scene_move_gravity(Player *p,Jump *j,float dx,float dz,float dt,bool takeoff,float gravity,float launch){
    body_contact_count=0;
    if (!j->airborne && !takeoff) {
        // A destroyed or withdrawn support must also release a stationary body.
        if (!dx && !dz) try_step(p,p->position.x,p->position.z,false,&j->airborne);
        if (dx) try_step(p,p->position.x+dx,p->position.z,false,&j->airborne);
        if (dz) try_step(p,p->position.x,p->position.z+dz,j->airborne,&j->airborne);
        return;
    }
    if (!j->airborne) { j->airborne=true;j->velocity=launch; }
    airborne_step(p,j,dx,dz,dt,gravity,0,NULL);
}
