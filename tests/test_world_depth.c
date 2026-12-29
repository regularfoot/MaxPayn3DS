#include "../source/native/world_depth.h"
#include "../source/native/sampling.h"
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
static void test_cast_bounds(void){
    assert(!cast_in_view(12,0,140,cast_slope(1)));
    assert(!cast_in_view(12,0,-140,cast_slope(1)));
    assert(cast_in_view(140,0,0,cast_slope(1)));
    assert(cast_in_view(.08f,2,2,cast_slope(.2f)));
    assert(!cast_in_view(10,0,28,cast_slope(1)));
    assert(cast_in_view(10,0,28,cast_slope(2.5f)));
    for(unsigned deg=10;deg<=180;deg++){
        float scale=deg/62.f, slope=cast_slope(scale), edge=tanf(camera_fov(scale)*.5f);
        for(float depth=.08f;depth<300;depth*=1.5f){
            float y=depth*edge+2, x=(depth+.064f)*edge*(400.f/240.f)+2;
            assert(cast_in_view(depth,x,y,slope));
            assert(cast_in_view(depth,-x,-y,slope));
        }
    }
}
// No point of a body may show in the window when the body is left out.
static void test_cast_in_window(void){
    unsigned state=1,kept=0,dropped=0;
#define RANDOM(lo,hi) ((lo)+((hi)-(lo))*((state=state*1103515245u+12345u)>>8&0xffff)/65535.f)
    for(unsigned n=0;n<200000;n++){
        float x=RANDOM(-1,1),y=RANDOM(-.6f,.6f);
        CastWindow clip={x,x+RANDOM(0,.6f),y,y+RANDOM(0,.4f)};
        float depth=RANDOM(-3,60),side=RANDOM(-40,40),height=RANDOM(-20,20);
        if(cast_in_window(&clip,depth,side,height)){kept++;continue;}
        dropped++;
        for(unsigned k=0;k<24;k++){
            float dx=RANDOM(-3,3),dy=RANDOM(-3,3),dz=RANDOM(-3,3);
            if(dx*dx+dy*dy+dz*dz>9)continue;
            float px=(side+dx)/(depth+dz),py=(height+dy)/(depth+dz);
            assert(px<clip.left || px>clip.right || py<clip.bottom || py>clip.top);
        }
    }
    assert(kept>10000 && dropped>10000);
}
static void test_cast_windows(void){
    CastWindow view=cast_window(cast_slope(1));
    CastWindow left={INFINITY,-INFINITY,INFINITY,-INFINITY};
    assert(cast_project(&left,10,-8,-2));
    assert(cast_project(&left,10,-5,2));
    assert(cast_intersect(&view,left));
    // Two individually visible openings can have disjoint stencil masks.
    CastWindow right={INFINITY,-INFINITY,INFINITY,-INFINITY};
    assert(cast_project(&right,20,10,-3));
    assert(cast_project(&right,20,12,3));
    assert(!cast_intersect(&view,right));
    view=cast_window(cast_slope(1));
    assert(cast_intersect(&view,right));
    CastWindow near={INFINITY,-INFINITY,INFINITY,-INFINITY};
    assert(!cast_project(&near,-1,0,0));
    assert(!cast_project(&near,.08f,1,1));
    for(unsigned deg=30;deg<=155;deg++){
        float s=cast_slope(deg/62.f);
        for(float depth=.26f;depth<200;depth*=1.6f){
            // A corner grazing the outer stereo eye must remain visible.
            CastWindow edge={INFINITY,-INFINITY,INFINITY,-INFINITY};
            view=cast_window(s);
            assert(cast_project(&edge,depth,view.right*depth+.064f,view.top*depth));
            assert(cast_intersect(&view,edge));
        }
    }
}
static void test_sampling(void){
    Sampling s={0};
    assert(sampling_double(&s,false,100)); // ignore timing from the previous level
    for(unsigned i=0;i<60;i++){
        assert(sampling_double(&s,false,15));
        assert(sampling_double(&s,false,10));
    }
    assert(sampling_double(&s,false,14));
    assert(sampling_double(&s,false,14));
    assert(!sampling_double(&s,false,15));
    for(unsigned i=0;i<119;i++)assert(!sampling_double(&s,false,6));
    assert(!sampling_double(&s,false,8));
    for(unsigned i=0;i<119;i++)assert(!sampling_double(&s,false,5));
    assert(sampling_double(&s,false,7));
    assert(!sampling_double(&s,false,20));
    for(unsigned i=0;i<180;i++)assert(!sampling_double(&s,true,1));
    assert(sampling_double(&s,false,30)); // ignore previous stereo interval
}
int main(void){
    test_cast_windows();
    test_cast_in_window();
    test_sampling();
    test_cast_bounds();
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
