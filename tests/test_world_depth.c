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
static void test_aperture_overlap(void){
    const ApertureDepth ranges[]=APERTURE_DEPTH_RANGES;
    // Allow a guard band at both clip boundaries. The previous projection
    // alone misses the strip around Z/W = -1 observed at a bedroom doorway.
    const float guard=1.f/4096;
    for(float depth=.9998f;depth<4000;depth*=1.0001f){
        bool covered=false;
        for(unsigned i=0;i<sizeof ranges/sizeof ranges[0];i++){
            float z=ranges[i].scale*(ranges[i].offset-depth);
            if(z>=-1+guard && z<=-guard)covered=true;
        }
        assert(covered);
    }
    // Away from the seam only the normal depth-tested pass may reveal a
    // neighbouring room behind doors, walls or railings.
    for(unsigned i=0;i<sizeof ranges/sizeof ranges[0];i++)
        assert(ranges[i].scale>0 && ranges[i].offset>.997f);
}
static void test_wide_lens(void){
    const float rad=3.14159265f/180,normal=62*rad;
    assert(camera_lens_scale(normal,normal)==1);
    assert(camera_lens_scale(normal,normal*.5f)==1);
    for(unsigned degrees=63;degrees<=155;degrees++){
        float fov=degrees*rad,k=camera_lens_scale(normal,fov);
        float half_height=.08f*k*tanf(fov*.5f);
        float half_width=(.08f+.032f)*k*tanf(fov*.5f)*400/240;
        assert(k>0 && k<1 && half_height<.08f && half_width<.12f);
        assert(fabsf(half_height-.08f*tanf(normal*.5f))<.00001f);
    }
}
int main(void){
    test_aperture_overlap();
    test_wide_lens();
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
