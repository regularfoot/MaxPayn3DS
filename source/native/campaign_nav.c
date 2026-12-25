#include "campaign_nav.h"
#include "campaign_file.h"
#include "director.h"
#include "scene.h"
#include <float.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
typedef struct {Point pos;uint16_t room,count;uint32_t first;} Node;
static Node *nodes;
static uint16_t *edges,*queue,*parent;
static unsigned count;
static int exit_owner[DIRECTOR_EXITS];
static NavPassage passage_guard;
void campaign_nav_guard(NavPassage guard){passage_guard=guard;}
void campaign_nav_reset(NavAgent *agent){*agent=(NavAgent){.next=-1};}
void campaign_nav_event(NavAgent *agent,const char *op){
    if(!strcmp(op,"c_teleport") || !strcmp(op,"c_goto") || !strcmp(op,"c_gotoplayer") ||
       !strcmp(op,"c_gotoandshoot") || !strcmp(op,"c_patrol"))campaign_nav_reset(agent);
}
void campaign_nav_close(void) {passage_guard=NULL;free(nodes);free(edges);free(queue);free(parent);nodes=NULL;edges=queue=parent=NULL;count=0;}
bool campaign_nav_open(const char *stage) {
    char name[64];snprintf(name,sizeof name,"%s.nav",stage);
    FILE *f=campaign_file(name);if(!f)return false;
    struct {char tag[4];uint32_t nodes,edges;} h;
    bool ok=fread(&h,sizeof h,1,f)==1 && !memcmp(h.tag,"MPN1",4) && h.nodes<65535 && h.edges<500000;
    if(ok && h.nodes) {
        nodes=malloc(h.nodes*sizeof(Node));edges=malloc((h.edges?h.edges:1)*2);
        queue=malloc(h.nodes*2);parent=malloc(h.nodes*2);
        ok=nodes && edges && queue && parent && fread(nodes,sizeof(Node),h.nodes,f)==h.nodes && fread(edges,2,h.edges,f)==h.edges;
        for(unsigned i=0;ok && i<h.nodes;i++) ok=nodes[i].first<=h.edges && nodes[i].count<=h.edges-nodes[i].first;
        for(unsigned i=0;ok && i<h.edges;i++) ok=edges[i]<h.nodes;
        count=h.nodes;
    }
    if(ok)ok=fgetc(f)==EOF;
    fclose(f);if(!ok){campaign_nav_close();return false;}
    for(unsigned i=0;i<DIRECTOR_EXITS;i++)exit_owner[i]=-1;
    for(unsigned i=0;i<director.count;i++) if(director.def[i].exit!=DIRECTOR_NONE)exit_owner[director.def[i].exit]=i;
    return true;
}
static int closest(Point p,unsigned room) {
    int best=-1;float cost=FLT_MAX;
    for(unsigned i=0;i<count;i++) {
        const Node *n=nodes+i;if(n->room!=room)continue;
        float x=n->pos.x-p.x,y=n->pos.y-p.y-1.f,z=n->pos.z-p.z,d=x*x+y*y+z*z;
        if(d<cost){cost=d;best=i;}
    }
    return best;
}
bool campaign_nav_recover_below_room(Point *feet,unsigned room){
    float lowest=FLT_MAX,cost=FLT_MAX;int best=-1;
    for(unsigned i=0;i<count;i++){
        const Node *n=nodes+i;if(n->room!=room)continue;
        lowest=fminf(lowest,n->pos.y-1.f);
        float x=n->pos.x-feet->x,z=n->pos.z-feet->z,d=x*x+z*z;
        if(d<cost){cost=d;best=i;}
    }
    // Only repair a saved scripted actor already below every navigation floor.
    // Ordinary falls and jumps within the room retain their saved motion.
    if(best<0 || feet->y>=lowest-2.f)return false;
    *feet=nodes[best].pos;feet->y-=1.f;return true;
}
static bool connected(unsigned a,unsigned b) {
    for(unsigned i=0;i<DIRECTOR_EXITS;i++) if(exit_owner[i]>=0 && director.exits[i]) {
        const EntityDef *e=director.def+exit_owner[i];if(e->pair>=DIRECTOR_EXITS) continue;
        int other=exit_owner[e->pair];
        if(e->room==a && other>=0 && director.def[other].room==b)return true;
    }
    return false;
}
static int route(int start,int goal,bool allow_closed) {
    if(start<0 || goal<0 || start==goal)return -1;
    memset(parent,0xff,count*2);queue[0]=start;parent[start]=start;
    unsigned head=0,tail=1;
    while(head<tail && parent[goal]==UINT16_MAX) {
        unsigned i=queue[head++];Node n=nodes[i];
        for(unsigned k=0;k<n.count;k++) {
            unsigned j=edges[n.first+k];
            if(parent[j]!=UINT16_MAX || (!allow_closed && n.room!=nodes[j].room && !connected(n.room,nodes[j].room)))continue;
            parent[j]=i;queue[tail++]=j;
        }
    }
    if(parent[goal]==UINT16_MAX && allow_closed) {
        int nearest=-1;float cost=FLT_MAX;
        for(unsigned k=0;k<tail;k++) {
            int id=queue[k];if(nodes[id].room!=nodes[goal].room)continue;
            Point a=nodes[id].pos,b=nodes[goal].pos;
            float dx=a.x-b.x,dy=a.y-b.y,dz=a.z-b.z,d=dx*dx+dy*dy+dz*dz;
            if(d<cost){nearest=id;cost=d;}
        }
        goal=nearest;
    }
    if(goal<0 || goal==start || parent[goal]==UINT16_MAX)return -1;
    while(parent[goal]!=start)goal=parent[goal];
    return goal;
}
// The original node network samples an area, rather than a capsule centre
// line. Near a corner its straight edge can graze a wall (Mickey's courtyard).
// Try a small parallel offset, but only after walking BOTH legs against real
// body collision. Never repair a path by crossing a wall or an unsupported gap.
static bool clear_leg(Player *body,Point target){
    float dx=target.x-body->position.x,dz=target.z-body->position.z,length=hypotf(dx,dz);
    unsigned steps=(unsigned)ceilf(length/.1f);
    if(steps>32)return false;
    for(unsigned i=steps;i;i--){
        float x=(target.x-body->position.x)/i,z=(target.z-body->position.z)/i;
        if(!scene_move_npc_direct(body,x,z) && !scene_move_npc_step(body,x,z,target.y))return false;
    }
    return fabsf(body->position.y-target.y)<=.05f;
}
bool campaign_nav_short_leg(Point from,Point target,bool crouched){
    Player probe={.position=from,.crouched=crouched};
    return clear_leg(&probe,target);
}
bool campaign_nav_direct(NavAgent *agent,Player *body,Point target,float distance,float step,
                         float eye_height,bool ordered){
    // Keep an authored detour once the capsule has hit an obstacle. A clear
    // eye ray on the next step can send an escort straight back into it.
    // Fresh movement orders reset the route in campaign_nav_event.
    if(ordered && agent->following)return false;
    Point eye=body->position;
    float dx=target.x-eye.x,dy=target.y-eye.y,dz=target.z-eye.z;
    if(fabsf(dy)>=.7f || step<=0)return false;
    eye.y+=eye_height;
    Hit wall;float length=fmaxf(.001f,hypotf(distance,dy));
    if(scene_trace(eye,(Point){dx/length,dy/length,dz/length},length,&wall))return false;
    // Long camera routes thread actors past triggers for other cast members.
    // Only skip the graph when the whole short floor leg is clear.
    if(ordered && !director.controls && distance>2.f && !agent->direct_leg){
        agent->direct_leg=campaign_nav_short_leg(body->position,target,body->crouched);
        if(!agent->direct_leg)return false;
    }
    float scale=step/fmaxf(.001f,distance);
    if(!scene_move_npc_direct(body,dx*scale,dz*scale))return false;
    body->yaw=atan2f(dx,dz);agent->following=false;
    return true;
}
static bool corner_clearance(NavAgent *agent,Point from,Point target,bool crouched){
    float dx=target.x-from.x,dz=target.z-from.z,length=hypotf(dx,dz);
    if(length<.12f || length>2.5f || fabsf(from.y-target.y)>.05f)return false;
    const float offsets[]={.35f,-.35f,.5f,-.5f};
    for(unsigned i=0;i<sizeof offsets/sizeof *offsets;i++){
        // Step along one axis first. A diagonal sidestep can push its X leg
        // into the very corner it is trying to leave, especially at 60 Hz.
        float x=fabsf(dx)>fabsf(dz)?0:offsets[i],z=fabsf(dx)>fabsf(dz)?offsets[i]:0;
        Point side={from.x+x,from.y,from.z+z},end={target.x+x,target.y,target.z+z};
        Player body={.position=from,.crouched=crouched};
        if(!clear_leg(&body,side) || !clear_leg(&body,end))continue;
        agent->clearance[0]=side;agent->clearance[1]=body.position;
        agent->clearance_step=1;agent->remaining=.35f;return true;
    }
    return false;
}
bool campaign_nav_drop_target(const NavAgent *agent,unsigned room,Point *target){
    if(!director.controls || !agent->following || agent->clearance_step || agent->riding ||
       agent->carried || (unsigned)agent->next>=count || nodes[agent->next].room!=room)return false;
    *target=nodes[agent->next].pos;target->y-=1.f;
    return true;
}
bool campaign_nav_step(NavAgent *agent,Point *from,uint16_t *room,Point target,unsigned target_room,float dt,float stride,unsigned visible,float *yaw,bool crouched) {
    agent->portal_travel=0;
    if(!director.controls)agent->clearance_step=0;
    if(!count)return false;
    bool following=agent->following && agent->goal_room==target_room && agent->next>=0;
    int reached=-1;
    if(following){
        const Node *n=nodes+agent->next;
        Point at=n->pos;at.y-=1.f;
        if(agent->clearance_step)at=agent->clearance[agent->clearance_step-1];
        if(n->room==*room && hypotf(at.x-from->x,at.z-from->z)<=.12f && fabsf(at.y-from->y)<=.6f){
            if(agent->clearance_step==1)agent->clearance_step=2;
            else {reached=agent->next;following=false;agent->clearance_step=0;}
        }
    }
    if(!following){
        agent->clearance_step=0;
        int start=reached>=0?reached:closest(*from,*room),goal=closest(target,target_room);
        int next=route(start,goal,false);
        if(next<0)next=route(start,goal,true);
        if(next>=0 && nodes[next].room!=*room && hypotf(nodes[start].pos.x-from->x,nodes[start].pos.z-from->z)>.5f)next=start;
        agent->next=next;agent->goal_room=target_room;agent->following=next>=0;agent->remaining=.35f;
    }
    int next=agent->next;
    if(next>=0){
        Node n=nodes[next];target=n.pos;target.y-=1.f;
        if(agent->clearance_step)target=agent->clearance[agent->clearance_step-1];
        if(n.room!=*room){
            if(!connected(*room,n.room)){agent->following=false;return false;}
            if(passage_guard){
                if(passage_guard(room,from,n.room,target,crouched,stride,yaw,&agent->portal_travel))return true;
                agent->following=false;return false;
            }
            *room=n.room;*from=target;return true;
        }
    } else if(*room!=target_room)return false;
    float dx=target.x-from->x,dz=target.z-from->z,d=hypotf(dx,dz);
    if(d<.12f){agent->remaining=0;return false;}
    *yaw=atan2f(dx,dz);float step=fminf(d,stride)/d;
    /* Scripted blocking follows the authored AI graph. Its walkable edges also
       span gaps in the render mesh, for example the helicopter pad approach. */
    if(*room==visible && director.controls){
        Player p={.position=*from,.crouched=crouched};room_move(&p,dx*step,dz*step);
        if(hypotf(p.position.x-from->x,p.position.z-from->z)<.0001f)
            scene_move_npc_step(&p,dx*step,dz*step,target.y);
        float moved=hypotf(p.position.x-from->x,p.position.z-from->z);*from=p.position;
        if(moved>.0001f){agent->remaining=.35f;return true;}
        agent->remaining-=dt;
        if(agent->remaining<=0){
            if(agent->clearance_step || next<0 || !corner_clearance(agent,*from,target,crouched))agent->following=false;
        }
        return false;
    }
    from->x+=dx*step;from->z+=dz*step;from->y+=(target.y-from->y)*step;return true;
}
