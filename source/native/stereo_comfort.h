#ifndef MP_STEREO_COMFORT_H
#define MP_STEREO_COMFORT_H
#include <math.h>
#include <stdbool.h>
#include <stdlib.h>

// The two images of a point at distance z are apart by
// STEREO_PIXELS * eyes * (screen - 1/z) pixels of the 400 pixel wide screen,
// where screen is one over the distance that appears on the screen itself.
// Negative values stand out of the screen. (0.064 m between the eyes; Citro3D
// scales that with the lens, so the angle of view plays no part.)
#define STEREO_PIXELS 12.8f
#define STEREO_SCREEN (1.f/3)
// How far a cutscene may stand out of the screen and reach into it. 5 and 4.5
// were easy on the eyes but looked flat.
#define STEREO_OUT 8.f
#define STEREO_IN 6.f
// A face in the middle of the picture is where people look. It stays close to
// the screen, or the eyes have to cross for as long as the shot lasts.
#define STEREO_FACE 3.f
#define STEREO_SAMPLES 160
typedef struct {float eyes,screen;} StereoDepth;
static inline float stereo_pixels(StereoDepth s,float z){return STEREO_PIXELS*s.eyes*(s.screen-1/z);}
// Leaves a shot that fits as it is. Otherwise moves the screen towards what
// is close, and the eyes together only as far as the shot's depth needs it.
// face is the distance of a face to look at, or 0.
static inline StereoDepth stereo_fit(float nearest,float farthest,float face){
    float a=1/fmaxf(.02f,nearest),b=1/fmaxf(fmaxf(.02f,nearest),farthest),c=face>0?1/fmaxf(.02f,face):0;
    StereoDepth s={1,STEREO_SCREEN};
    if((a-b)*STEREO_PIXELS>STEREO_OUT+STEREO_IN)s.eyes=(STEREO_OUT+STEREO_IN)/((a-b)*STEREO_PIXELS);
    if((c-b)*STEREO_PIXELS*s.eyes>STEREO_FACE+STEREO_IN)s.eyes=(STEREO_FACE+STEREO_IN)/((c-b)*STEREO_PIXELS);
    float k=STEREO_PIXELS*s.eyes;
    s.screen=fminf(b+STEREO_IN/k,fmaxf(fmaxf(a-STEREO_OUT/k,c-STEREO_FACE/k),s.screen));
    return s;
}
// Goes from one depth to another. Something at the edge of the picture that
// comes or goes must not make everything else jump: only a shot that breaks
// the limits is corrected fast. Parallax is linear in eyes and eyes * screen,
// so every step between two settings that keep the limits keeps them too.
static inline void stereo_follow(StereoDepth *now,StereoDepth goal,float nearest,float farthest,float face,float dt,bool *opening){
    float over=fmaxf(-STEREO_OUT-stereo_pixels(*now,nearest),stereo_pixels(*now,farthest)-STEREO_IN);
    if(face>0)over=fmaxf(over,-STEREO_FACE-stereo_pixels(*now,face));
    float k=1-expf(-dt*fmaxf(*opening?5.f:.7f,fminf(9.f,6*over)));
    float eyes=now->eyes+(goal.eyes-now->eyes)*k;
    float shift=now->eyes*now->screen+(goal.eyes*goal.screen-now->eyes*now->screen)*k;
    if(eyes>1e-4f)*now=(StereoDepth){eyes,shift/eyes};
    if(now->eyes>goal.eyes*.95f)*opening=false;
}
static int stereo_nearer(const void *a,const void *b){
    float x=*(const float *)a,y=*(const float *)b;return (x>y)-(x<y);
}
// The nearest and farthest things worth focusing on: a few samples at either
// end may be a sliver at the edge of the picture.
static inline bool stereo_range(float *z,unsigned n,float *nearest,float *farthest){
    if(n<20)return false;
    qsort(z,n,sizeof *z,stereo_nearer);
    *nearest=z[n/50];*farthest=z[n-1-n/50];return true;
}
#endif
