#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

// Appends the distinct vertices of a triangle list to vertices, which holds *used
// of them, and lists their numbers. from may lie in vertices, but not before *used.
// table has slots entries, a power of two and more than count.
static inline void mesh_share(void *vertices,unsigned stride,unsigned *used,const void *from,unsigned count,uint16_t *list,uint16_t *table,unsigned slots){
    uint8_t *to=vertices;uint32_t word[8];
    memset(table,255,slots*sizeof *table);
    for(unsigned i=0;i<count;i++){
        uint32_t hash=2166136261u;
        memcpy(word,(const uint8_t*)from+i*stride,stride);
        for(unsigned k=0;k<stride/4;k++)hash=(hash^word[k]^(word[k]>>15))*16777619u;
        unsigned slot=(hash^(hash>>16))&(slots-1);
        while(table[slot]!=UINT16_MAX && memcmp(to+table[slot]*stride,word,stride))slot=(slot+1)&(slots-1);
        if(table[slot]==UINT16_MAX){table[slot]=*used;memcpy(to+*used*stride,word,stride);++*used;}
        list[i]=table[slot];
    }
}
// Reorders the triangles of an index list so that neighbours follow each other
// and the GPU finds most corners in its small vertex cache (Sander, Nehab and
// Barczak, "Fast Triangle Reordering for Vertex Locality", 2007). The triangles
// and their winding stay the same. Only for surfaces whose order does not matter.
enum { MESH_CACHE=12 };
static inline bool mesh_order(uint16_t *indices,unsigned count){
    if(count<6)return true;
    unsigned low=UINT16_MAX,high=0,triangles=count/3;
    for(unsigned i=0;i<count;i++){if(indices[i]<low)low=indices[i];if(indices[i]>high)high=indices[i];}
    unsigned points=high-low+1;
    // first: start of each point's triangles in uses. seen: when it last entered the cache.
    uint32_t *first=calloc(points+1,4),*seen=calloc(points,4),*uses=malloc(4*count);
    uint16_t *left=calloc(points,2),*stack=malloc(2*count),*out=malloc(2*count);uint8_t *done=calloc(triangles,1);
    bool ok=first && seen && uses && left && stack && out && done;
    if(ok){
        for(unsigned i=0;i<count;i++)left[indices[i]-low]++;
        for(unsigned i=0;i<points;i++)first[i+1]=first[i]+left[i];
        for(unsigned i=count;i--;){unsigned v=indices[i]-low;uses[first[v]+--left[v]]=i/3;}
        for(unsigned i=0;i<points;i++)left[i]=first[i+1]-first[i];
        unsigned time=MESH_CACHE+1,depth=0,cursor=0,written=0;int fan=indices[0]-low;
        while(fan>=0){
            unsigned start=written;
            for(unsigned k=first[fan];k<first[fan+1];k++){
                unsigned t=uses[k];if(done[t])continue;
                done[t]=1;
                for(unsigned j=0;j<3;j++){
                    unsigned v=indices[3*t+j]-low;
                    out[written++]=v+low;stack[depth++]=v;left[v]--;
                    if(time-seen[v]>MESH_CACHE)seen[v]=time++;
                }
            }
            // Next: the oldest corner that stays cached while its triangles are drawn.
            int best=-1;unsigned age=0;
            for(unsigned i=start;i<written;i++){
                unsigned v=out[i]-low;if(!left[v])continue;
                unsigned a=time-seen[v],p=a+2*left[v]<=MESH_CACHE?a:0;
                if(best<0 || p>age){best=v;age=p;}
            }
            while(best<0 && depth){unsigned v=stack[--depth];if(left[v])best=v;}
            while(best<0 && cursor<points){if(left[cursor])best=cursor;cursor++;}
            fan=best;
        }
        ok=written==count;
        if(ok)memcpy(indices,out,2*count);
    }
    free(first);free(seen);free(uses);free(left);free(stack);free(out);free(done);
    return ok;
}
