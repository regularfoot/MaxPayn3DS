#include "../source/native/world_depth.h"
#include <assert.h>
#include <stdio.h>

static float sampled(float z,float n,float f,float start,float end,bool linear){
    float d=(linear?z/f:n*(f-z)/(z*(f-n)))*128;
    float index=fminf(127,floorf(d));
    float a=fog_clear(fog_distance(index/128,n,f,linear),start,end);
    float b=fog_clear(fog_distance((index+1)/128,n,f,linear),start,end);
    return a+(b-a)*(d-index);
}
int main(void){
    assert(fog_use_linear(.08f,291,0,85));
    assert(sampled(48,.08f,291,0,85,false)<.17f);
    assert(fabsf(sampled(48,.08f,291,0,85,true)-37.f/85)<.0001f);
    assert(fabsf(fog_distance(0,.32f,2400,false)-2400)<.001f);
    assert(!fog_use_linear(.08f,135,200,300));
    assert(!fog_use_linear(.08f,135,0,0));
    const float ramps[][3]={{291,0,85},{135,45,90},{135,5,100},{2400,55,600}};
    for(unsigned r=0;r<sizeof ramps/sizeof *ramps;r++){
        float f=ramps[r][0],start=ramps[r][1],end=ramps[r][2];
        assert(fog_use_linear(.08f,f,start,end));
        float previous=1;
        for(int i=0;i<=2000;i++){
            float z=f*i/2000,clear=sampled(z,.08f,f,start,end,true);
            assert(clear<=previous+.00001f);
            assert(fabsf(clear-fog_clear(z,start,end))<=f/(512*(end-start))+.00001f);
            previous=clear;
        }
    }
    puts("Fog tracks the authored ramp across distant rooms and preserves the skyline projection.");
}
