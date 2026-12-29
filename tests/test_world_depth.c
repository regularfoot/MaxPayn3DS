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
    // Up to a millimetre from the eye. Nearer openings fill the screen.
    const float guard=1.f/4096;
    for(float depth=.9998f;depth<80;depth*=1.0001f){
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
// The vertex shader's numbers: 16 bits of mantissa.
static float shader_number(float v){
    int e;float m=frexpf(v,&e);return ldexpf(truncf(m*131072)/131072,e);
}
static void test_aperture_rounding(void){
    // An opening that faces the eye: beyond the margin, no corner may round
    // to the other side of an eye that is still in front of it.
    unsigned seed=1;
    for(unsigned i=0;i<200000;i++){
        float r[8];for(unsigned k=0;k<8;k++){seed=seed*1103515245u+12345u;r[k]=(seed>>16&32767)/16383.5f-1;}
        float size=4+396*fabsf(r[0]),eye[3]={size*r[1],size*r[2],size*r[3]};
        float n[3]={r[4],r[5],r[6]},l=sqrtf(n[0]*n[0]+n[1]*n[1]+n[2]*n[2]);if(l<.1f)continue;
        float margin=aperture_rounding(eye[0],eye[1],eye[2]),offset=0,sum=0;
        for(unsigned k=0;k<3;k++){n[k]/=l;offset-=n[k]*eye[k];}
        for(unsigned k=0;k<3;k++)sum=shader_number(sum+shader_number(shader_number(n[k])*shader_number(eye[k]+n[k]*margin)));
        assert(shader_number(sum+shader_number(offset))>0);
    }
    assert(aperture_rounding(400,20,400)<.07f);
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
    test_sampling();
    test_cast_bounds();
    test_aperture_overlap();
    test_aperture_rounding();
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
