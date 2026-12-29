#pragma once
#include <citro3d.h>
// Two copies of a vertex buffer that changes every frame. The GPU draws frame N
// from one while the CPU fills the other for N+1. C3D_FrameBegin(N) has already
// waited for N-1, the last frame that could have read the page being filled.
typedef struct {void *data[2];C3D_BufInfo info[2];unsigned at;} VertexPages;
// Owners that only got one page. While there are any, the renderer must wait
// for the GPU before it prepares a frame.
extern unsigned single_vertex_pages;
static inline void vertex_pages_open(VertexPages *p,void *first,const C3D_BufInfo *binding,size_t bytes,size_t stride,int attributes,u64 order){
    *p=(VertexPages){.data={first,NULL}};p->info[0]=*binding;
    void *second=linearSpaceFree()>bytes+(1u<<20)?linearAlloc(bytes):NULL;
    BufInfo_Init(&p->info[1]);
    if(second && BufInfo_Add(&p->info[1],second,(ptrdiff_t)stride,attributes,order)<0){linearFree(second);second=NULL;}
    p->data[1]=second;if(!second)single_vertex_pages++;
}
static inline void *vertex_pages_flip(VertexPages *p,C3D_BufInfo *binding){
    if(p->data[1])p->at^=1;
    *binding=p->info[p->at];return p->data[p->at];
}
static inline void vertex_pages_close(VertexPages *p){
    if(!p->data[0])return;
    linearFree(p->data[0]);
    if(p->data[1])linearFree(p->data[1]);else single_vertex_pages--;
    *p=(VertexPages){0};
}
