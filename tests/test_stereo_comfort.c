#include "stereo_comfort.h"
#include <assert.h>
#include <stdio.h>

int main(void){
    // Shots that fit already keep the depth of play.
    StereoDepth s=stereo_fit(1.62f,8.9f,0);assert(s.eyes==1 && s.screen==STEREO_SCREEN);
    // Every other one stays inside the limits, from a telephone to a skyline.
    for(float n=.02f;n<80;n*=1.1f)for(float f=n;f<200;f*=1.2f){
        s=stereo_fit(n,f,0);
        assert(s.eyes>0 && s.eyes<=1 && s.screen>0);
        assert(stereo_pixels(s,n)>=-STEREO_OUT-.01f && stereo_pixels(s,f)<=STEREO_IN+.01f);
        // The eyes come together only when moving the screen is not enough.
        assert(s.eyes==1 || stereo_pixels(s,f)-stereo_pixels(s,n)>STEREO_OUT+STEREO_IN-.05f);
    }
    // A face to look at stays near the screen, whatever is in front of or behind it.
    for(float n=.2f;n<4;n*=1.1f)for(float h=n;h<6;h*=1.1f)for(float f=h;f<200;f*=1.4f){
        s=stereo_fit(n,f,h);StereoDepth o=stereo_fit(n,f,0);
        assert(stereo_pixels(s,n)>=-STEREO_OUT-.01f && stereo_pixels(s,f)<=STEREO_IN+.01f && stereo_pixels(s,h)>=-STEREO_FACE-.01f);
        if(stereo_pixels(o,h)>=-STEREO_FACE)assert(fabsf(s.eyes-o.eyes)<1e-6f && fabsf(s.screen-o.screen)<1e-6f);
    }
    // The first shot of the prologue, ten times a second or so: furniture passes
    // at the edge and the camera ends at a face. The door behind stays calm.
    static const float shot[][3]={{.56f,12.5f,4.22f},{.51f,12.5f,4.15f},{.43f,12.5f,4.09f},{.41f,12.5f,4.03f},{.38f,12.5f,3.97f},
        {.38f,12.5f,3.9f},{.39f,12.5f,3.84f},{.44f,12.5f,3.7f},{.48f,11.6f,3.63f},{.48f,11.5f,3.56f},{.53f,11.6f,3.41f},{.52f,11.6f,3.33f},
        {.59f,11.6f,3.2f},{.6f,11.6f,3.16f},{.66f,11.6f,3.06f},{.66f,13,2.87f},{.66f,11.6f,2.8f},{.81f,11.6f,2.72f},{.81f,11.6f,2.65f},
        {1.24f,11.6f,2.57f},{1.24f,11.6f,2.5f},{1.46f,11.6f,2.43f},{1.76f,11.6f,2.35f},{1.9f,11.6f,2.2f},{1.9f,11.6f,2.05f},{1.9f,10.2f,1.89f},
        {1.96f,10.2f,1.73f},{1.96f,10.2f,1.65f},{1.8f,10.2f,1.36f},{1.73f,10.2f,1.23f},{1.13f,10.2f,1.11f},{.87f,10.2f,.97f},{.75f,10.2f,.79f},{.71f,10.2f,.7f}};
    StereoDepth now={0,stereo_fit(shot[0][0],shot[0][1],shot[0][2]).screen};bool opening=true;float fastest=0,calm=0;
    for(unsigned i=0;i<sizeof shot/sizeof *shot;i++)for(unsigned k=0;k<9;k++){
        const float *a=shot[i],*b=shot[i+1<sizeof shot/sizeof *shot?i+1:i],q[]={a[0],a[1],a[2]+(b[2]-a[2])*(float)k/9};float before=stereo_pixels(now,4.5f);
        stereo_follow(&now,stereo_fit(q[0],q[1],q[2]),q[0],q[1],q[2],1/60.f,&opening);
        if(i>4){float v=fabsf(stereo_pixels(now,4.5f)-before)*60;if(i<27)calm=fmaxf(calm,v);fastest=fmaxf(fastest,v);}
        if(i>4 && k==8)assert(stereo_pixels(now,q[0])>-STEREO_OUT-3 && stereo_pixels(now,q[1])<STEREO_IN+1 && stereo_pixels(now,q[2])>-STEREO_FACE-1.5f);
    }
    printf("a door behind the action moves at most %.1f pixels a second, %.1f while the camera reaches a face\n",calm,fastest);fflush(stdout);
    assert(calm<3 && fastest<6 && stereo_pixels(now,.7f)>-STEREO_FACE-1);
    float z[STEREO_SAMPLES],n,f;
    for(unsigned i=0;i<STEREO_SAMPLES;i++)z[i]=2+i*.01f;
    z[7]=.05f;assert(stereo_range(z,STEREO_SAMPLES,&n,&f) && n>1.9f && f<3.6f); // a sliver at the edge
    assert(!stereo_range(z,5,&n,&f));
    puts("cutscene depth stays easy on the eyes");return 0;
}
