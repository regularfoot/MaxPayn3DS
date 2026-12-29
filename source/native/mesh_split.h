#ifndef MP_MESH_SPLIT_H
#define MP_MESH_SPLIT_H
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

// The converter groups a room's triangles by texture alone, so the box of a
// group is often the whole room. Divide large groups by place: what lies
// outside the view, or beside the doorway it is seen through, is then left out.
// Include after Vertex (with .pos) and Batch (with .count) are defined.
enum { SPLIT_TRIANGLES=64, SPLIT_LEVELS=12 };
typedef struct {Batch *list;unsigned count,capacity;Vertex *scratch;} MeshSplit;
static bool split_add(MeshSplit *s,Batch b,unsigned vertices){
    if(s->count==s->capacity){
        unsigned next=s->capacity?2*s->capacity:256;
        Batch *more=realloc(s->list,next*sizeof *more);if(!more)return false;
        s->list=more;s->capacity=next;
    }
    b.count=vertices;s->list[s->count++]=b;return true;
}
static float split_middle(const Vertex *v,unsigned axis){
    const float *a=&v[0].pos.x,*b=&v[1].pos.x,*c=&v[2].pos.x;
    return (a[axis]+b[axis]+c[axis])*(1.f/3);
}
// Keeps the order of the triangles within each part.
static bool split_group(MeshSplit *s,Batch b,Vertex *v,unsigned vertices,unsigned level){
    if(vertices<=3*SPLIT_TRIANGLES || level==SPLIT_LEVELS)return split_add(s,b,vertices);
    float size=0,middle=0;unsigned axis=0;
    for(unsigned k=0;k<3;k++){
        float low=split_middle(v,k),high=low;
        for(unsigned i=3;i<vertices;i+=3){
            float at=split_middle(v+i,k);
            if(at<low)low=at;
            if(at>high)high=at;
        }
        if(high-low>size){size=high-low;middle=.5f*(low+high);axis=k;}
    }
    if(size<2)return split_add(s,b,vertices);
    unsigned near=0,far=0;
    for(unsigned i=0;i<vertices;i+=3){
        if(split_middle(v+i,axis)<middle){memmove(v+near,v+i,3*sizeof *v);near+=3;}
        else {memcpy(s->scratch+far,v+i,3*sizeof *v);far+=3;}
    }
    memcpy(v+near,s->scratch,far*sizeof *v);
    if(!near || !far)return split_add(s,b,vertices);
    return split_group(s,b,v,near,level+1) && split_group(s,b,v+near,far,level+1);
}
#endif
