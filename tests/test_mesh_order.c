#include "../source/native/mesh_order.h"
#include <assert.h>
#include <stdio.h>

static int by_value(const void *a,const void *b){uint64_t x=*(const uint64_t*)a,y=*(const uint64_t*)b;return (x>y)-(x<y);}
static uint64_t *triangles(const uint16_t *list,unsigned count){
    uint64_t *keys=malloc(count/3*sizeof *keys);
    for(unsigned i=0;i<count/3;i++){
        const uint16_t *t=list+3*i;unsigned k=t[0]<=t[1] && t[0]<=t[2]?0:t[1]<=t[2]?1:2;
        keys[i]=(uint64_t)t[k]<<32|(uint64_t)t[(k+1)%3]<<16|t[(k+2)%3]; // Rotation is free, winding is not.
    }
    qsort(keys,count/3,sizeof *keys,by_value);return keys;
}
static unsigned misses(const uint16_t *list,unsigned count,unsigned size){
    unsigned cache[32],used=0,n=0;memset(cache,255,sizeof cache);
    for(unsigned i=0;i<count;i++){
        unsigned j=0;while(j<size && cache[j]!=list[i])j++;
        if(j==size){cache[used++%size]=list[i];n++;}
    }
    return n;
}
static void check(uint16_t *list,unsigned count,bool better){
    uint64_t *before=triangles(list,count);unsigned old=misses(list,count,MESH_CACHE);
    assert(mesh_order(list,count));
    uint64_t *after=triangles(list,count);unsigned now=misses(list,count,MESH_CACHE);
    assert(!memcmp(before,after,count/3*sizeof *before));
    if(better)assert(now*2<old);
    free(before);free(after);
}
int main(void){
    enum { SIDE=40, COUNT=6*SIDE*SIDE };
    static uint16_t grid[COUNT];unsigned n=0;
    for(unsigned y=0;y<SIDE;y++)for(unsigned x=0;x<SIDE;x++){
        unsigned a=60000+y*(SIDE+1)+x,b=a+1,c=a+SIDE+1,d=c+1;uint16_t t[]={a,b,c,b,d,c};memcpy(grid+n,t,sizeof t);n+=6;
    }
    srand(1);
    for(unsigned i=COUNT/3;i-->1;){
        unsigned j=rand()%(i+1);uint16_t t[3];memcpy(t,grid+3*i,6);memcpy(grid+3*i,grid+3*j,6);memcpy(grid+3*j,t,6);
    }
    check(grid,COUNT,true);
    // Unconnected, repeated and degenerate triangles all survive.
    uint16_t odd[]={9,8,7,1,2,3,1,2,3,5,5,5,3,2,1,65535,0,4};check(odd,18,false);
    uint16_t one[]={2,0,1};check(one,3,false);
    static uint16_t noise[3000];for(unsigned i=0;i<3000;i++)noise[i]=rand()%200;
    check(noise,3000,false);
    puts("mesh order ok");return 0;
}
