/* Test the real AI node crossing with physical-passage denial and recovery. */
#include "../source/native/campaign_nav.c"
#include <assert.h>
Director director;
FILE *campaign_file(const char *name){(void)name;return NULL;}
static unsigned obstruction;
bool scene_trace(Point p,Point dir,float length,Hit *hit){(void)p;(void)dir;(void)length;(void)hit;return false;}
void room_move(Player *p,float x,float z){
    float next=p->position.x+x;
    bool wall=obstruction && fmaxf(next,p->position.x)>.8f && fminf(next,p->position.x)<1.6f &&
        p->position.z<(obstruction==1?.22f:2.f);
    if(!wall)p->position.x=next;
    p->position.z+=z;
}
bool scene_move_npc_direct(Player *p,float x,float z){
    Player candidate=*p;room_move(&candidate,x,z);
    if(hypotf(candidate.position.x-p->position.x-x,candidate.position.z-p->position.z-z)>.001f)return false;
    *p=candidate;return hypotf(x,z)>.001f;
}
bool scene_move_npc_step(Player *p,float x,float z,float height){(void)p;(void)x;(void)z;(void)height;return false;}
static unsigned calls;
static bool open_door;
static bool passage(uint16_t *room,Point *from,unsigned destination,Point target,bool crouched,
                    float stride,float *yaw,float *travel){
    calls++;
    assert(*room==0 && destination==1 && from->y==0 && target.x==1 && target.y==0 && crouched);
    if(!open_door)return false;
    *travel=stride;*yaw=1.5707963f;from->x+=stride;
    if(from->x>=.25f)*room=destination;
    return true;
}
int main(void){
    // A close cinematic mark can be approached immediately. A wall, change
    // of floor or distant mark must leave the actor on the authored route.
    Point feet={0,0,0};
    assert(campaign_nav_short_leg(feet,(Point){3.1f,0,.4f},false));
    assert(!campaign_nav_short_leg(feet,(Point){5,0,0},false));
    assert(!campaign_nav_short_leg(feet,(Point){2,1,0},false));
    obstruction=1;
    assert(!campaign_nav_short_leg(feet,(Point){3,0,0},false));
    obstruction=0;

    EntityDef exits[2]={{.room=0,.exit=0,.pair=1},{.room=1,.exit=1,.pair=0}};
    director.def=exits;director.count=2;director.controls=true;
    director.exits[0]=director.exits[1]=true;
    for(unsigned i=0;i<DIRECTOR_EXITS;i++)exit_owner[i]=-1;
    exit_owner[0]=0;exit_owner[1]=1;
    count=2;nodes=calloc(2,sizeof *nodes);edges=calloc(2,sizeof *edges);
    queue=calloc(2,sizeof *queue);parent=calloc(2,sizeof *parent);
    assert(nodes && edges && queue && parent);
    nodes[0]=(Node){.pos={0,1,0},.room=0,.count=1,.first=0};
    nodes[1]=(Node){.pos={1,1,0},.room=1,.count=1,.first=1};edges[0]=1;edges[1]=0;
    NavAgent ledge={.following=true,.next=1};Point landing;
    assert(!campaign_nav_drop_target(&ledge,0,&landing));
    assert(campaign_nav_drop_target(&ledge,1,&landing) && landing.y==0);
    director.controls=false;assert(!campaign_nav_drop_target(&ledge,1,&landing));
    director.controls=true;ledge.riding=true;assert(!campaign_nav_drop_target(&ledge,1,&landing));
    ledge.riding=false;ledge.clearance_step=1;assert(!campaign_nav_drop_target(&ledge,1,&landing));
    campaign_nav_guard(passage);
    NavAgent a={0};Point from={0},target={1,0,0};uint16_t room=0;float yaw=0;
    assert(!campaign_nav_step(&a,&from,&room,target,1,.05f,.1f,0,&yaw,true));
    assert(calls==1 && room==0 && from.x==0 && !a.following);
    open_door=true;
    assert(campaign_nav_step(&a,&from,&room,target,1,.05f,.1f,0,&yaw,true));
    assert(calls==2 && room==0 && fabsf(from.x-.1f)<.0001f);
    assert(campaign_nav_step(&a,&from,&room,target,1,.05f,.1f,0,&yaw,true));
    assert(campaign_nav_step(&a,&from,&room,target,1,.05f,.1f,0,&yaw,true));
    assert(calls==4 && room==1 && fabsf(from.x-.3f)<.0001f && a.portal_travel>0);
    assert(campaign_nav_step(&a,&from,&room,target,1,.05f,.1f,0,&yaw,true));
    assert(fabsf(from.x-.4f)<.0001f && a.portal_travel==0);
    from=(Point){0};room=0;a=(NavAgent){0};director.controls=false;
    assert(campaign_nav_step(&a,&from,&room,target,1,.05f,.19f,0,&yaw,true));
    assert(calls==5 && room==0 && fabsf(from.x-.19f)<.0001f);
    from=(Point){0};room=0;a=(NavAgent){0};director.controls=true;
    director.exits[0]=director.exits[1]=false;open_door=true;
    assert(!campaign_nav_step(&a,&from,&room,target,1,.05f,.1f,0,&yaw,true));
    assert(calls==5 && room==0 && from.x==0);
    campaign_nav_close();
    // An enemy can be teleported/newly ordered while its previous target was
    // in this same room. The old next node must not send it back the other way.
    count=4;nodes=calloc(count,sizeof *nodes);edges=calloc(6,sizeof *edges);
    queue=calloc(count,sizeof *queue);parent=calloc(count,sizeof *parent);
    assert(nodes && edges && queue && parent);
    const uint16_t line[]={1,0,2,1,3,2};memcpy(edges,line,sizeof line);
    nodes[0]=(Node){.pos={0,1,0},.room=0,.count=1,.first=0};
    nodes[1]=(Node){.pos={1,1,0},.room=0,.count=2,.first=1};
    nodes[2]=(Node){.pos={2,1,0},.room=0,.count=2,.first=3};
    nodes[3]=(Node){.pos={3,1,0},.room=0,.count=1,.first=5};
    const char *commands[]={"c_teleport","c_goto","c_gotoplayer","c_gotoandshoot","c_patrol"};
    for(unsigned i=0;i<sizeof commands/sizeof *commands;i++){
        a=(NavAgent){.next=1,.following=true,.goal_room=0};room=0;from=(Point){2,0,0};target=(Point){3,0,0};
        campaign_nav_event(&a,commands[i]);
        assert(campaign_nav_step(&a,&from,&room,target,0,.05f,.19f,0,&yaw,false));
        assert(fabsf(from.x-2.19f)<.0001f && yaw>0); // Towards the new target, not the cached node behind him.
    }
    from=(Point){1.1f,-40.f,0};
    assert(campaign_nav_recover_below_room(&from,0));
    assert(from.x==1 && from.y==0 && from.z==0);
    from=(Point){1.1f,-1.f,0};
    assert(!campaign_nav_recover_below_room(&from,0) && from.y==-1);
    from=(Point){1.1f,-40.f,0};
    assert(!campaign_nav_recover_below_room(&from,2));
    // The target is visible over a low wall. Once the direct capsule hits
    // the wall, the first node takes the escort back and sideways. A new
    // line of sight each tick must not undo the preceding detour step.
    nodes[1].pos=(Point){0,1,.5f};nodes[2].pos=(Point){2.4f,1,.5f};
    obstruction=1;room=0;a=(NavAgent){0};
    Player escort={0};target=(Point){3,0,0};
    bool took_route=false;
    for(unsigned i=0;i<80;i++){
        Point start=escort.position;
        float distance=hypotf(target.x-start.x,target.z-start.z);
        if(distance<=.12f)break;
        if(!campaign_nav_direct(&a,&escort,target,distance,.125f,1.55f,true)){
            campaign_nav_step(&a,&escort.position,&room,target,0,1.f/30,.125f,0,&escort.yaw,false);
            took_route|=a.following;
        }
        assert(hypotf(escort.position.x-start.x,escort.position.z-start.z)<=.126f);
        assert(!(escort.position.x>.8f && escort.position.x<1.6f && escort.position.z<.22f));
    }
    assert(took_route && hypotf(target.x-escort.position.x,target.z-escort.position.z)<=.12f);
    // Active pursuit can still take a clear shortcut to a moving player.
    a.following=true;target=(Point){4,0,0};
    assert(campaign_nav_direct(&a,&escort,target,hypotf(4-escort.position.x,escort.position.z),.1f,1.55f,false));
    assert(!a.following);
    campaign_nav_close();
    // A sampled node is beside a protruding corner. The capsule must walk
    // around it, then continue the original graph; it cannot cross the wall.
    count=3;nodes=calloc(count,sizeof *nodes);edges=calloc(4,sizeof *edges);
    queue=calloc(count,sizeof *queue);parent=calloc(count,sizeof *parent);
    assert(nodes && edges && queue && parent);
    const uint16_t corner_edges[]={1,0,2,1};memcpy(edges,corner_edges,sizeof corner_edges);
    nodes[0]=(Node){.pos={0,1,0},.room=0,.count=1,.first=0};
    nodes[1]=(Node){.pos={1.3f,1,0},.room=0,.count=2,.first=1};
    nodes[2]=(Node){.pos={2.4f,1,1},.room=0,.count=1,.first=3};
    a=(NavAgent){0};room=0;from=(Point){0};target=(Point){2.4f,0,1};obstruction=1;
    bool detour=false;
    for(unsigned i=0;i<200 && hypotf(target.x-from.x,target.z-from.z)>.12f;i++){
        Point before=from;
        campaign_nav_step(&a,&from,&room,target,0,.05f,.1f,0,&yaw,false);
        detour|=a.clearance_step!=0;
        assert(hypotf(from.x-before.x,from.z-before.z)<=.101f);
        assert(!(from.x>.8f && from.x<1.6f && from.z<.22f));
    }
    assert(detour && hypotf(target.x-from.x,target.z-from.z)<=.12f);
    // No collision-free local bypass exists through a closed wall. Stay on
    // this side, then resume normally once its physical collision is removed.
    a=(NavAgent){0};from=(Point){0};obstruction=2;
    for(unsigned i=0;i<100;i++)campaign_nav_step(&a,&from,&room,target,0,.05f,.1f,0,&yaw,false);
    assert(from.x<=.8f && !a.clearance_step);
    obstruction=0;
    for(unsigned i=0;i<100;i++)campaign_nav_step(&a,&from,&room,target,0,.05f,.1f,0,&yaw,false);
    assert(hypotf(target.x-from.x,target.z-from.z)<=.12f);
    campaign_nav_close();
    puts("New script orders and teleports discard old routes even when the destination room is unchanged.");
    puts("AI waits for a physical doorway, resumes after opening and preserves scripted blocking.");
    puts("Blocked node edges use a physically checked local bypass; closed walls remain impassable.");
    return 0;
}
