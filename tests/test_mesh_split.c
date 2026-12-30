#include <assert.h>
#include <stdint.h>
#include <stdio.h>
typedef struct {float x,y,z;} Point;
typedef struct {Point pos;float uv[2],light[2];} Vertex;
typedef struct {uint16_t base,light;int32_t prop;uint32_t count;} Batch;
#include "../source/native/mesh_split.h"

static int by_id(const void *a,const void *b){
    float x=((const Vertex*)a)->uv[0],y=((const Vertex*)b)->uv[0];return (x>y)-(x<y);
}
int main(void){
    enum {T=5000};
    static Vertex v[3*T],scratch[3*T];
    srand(1);
    for(unsigned t=0;t<T;t++){
        Point at={rand()%4000*.01f,rand()%800*.01f,rand()%3000*.01f};
        for(unsigned k=0;k<3;k++)v[3*t+k]=(Vertex){{at.x+(k==1),at.y,at.z+(k==2)},{t,k},{0,0}};
    }
    // Every triangle at one place cannot be divided and must not loop.
    MeshSplit s={.scratch=scratch};
    static Vertex same[3*300];
    assert(split_group(&s,(Batch){7,9,3,900},same,900,0) && s.count==1 && s.list[0].count==900);
    s.count=0;
    assert(split_group(&s,(Batch){7,9,3,3*T},v,3*T,0) && s.count>20);
    unsigned total=0;double boxes=0;
    for(unsigned i=0;i<s.count;i++){
        const Batch *b=s.list+i;
        assert(b->base==7 && b->light==9 && b->prop==3 && b->count && b->count%3==0);
        Point lo=v[total].pos,hi=lo;
        for(unsigned j=total;j<total+b->count;j++){
            Point p=v[j].pos;
            if(p.x<lo.x)lo.x=p.x;
            if(p.x>hi.x)hi.x=p.x;
            if(p.z<lo.z)lo.z=p.z;
            if(p.z>hi.z)hi.z=p.z;
            // Whole triangles, and the order within a part is kept.
            if(j%3)assert(v[j].uv[0]==v[j-1].uv[0] && v[j].uv[1]==j%3);
            else if(j>total)assert(v[j].uv[0]>v[j-1].uv[0]);
        }
        boxes+=(hi.x-lo.x)*(hi.z-lo.z)*b->count;total+=b->count;
    }
    assert(total==3*T && boxes/total<.2*41*31);
    qsort(v,3*T,sizeof *v,by_id);
    for(unsigned i=0;i<3*T;i++)assert(v[i].uv[0]==i/3);
    free(s.list);printf("%u parts hold every triangle once\n",s.count);
}
