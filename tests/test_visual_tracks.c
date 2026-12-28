#include "../source/native/animation_timing.h"
#include "../source/native/particle_track.h"
#include "../source/native/particle_layer.h"
#include "../source/native/lighting.h"
#include "../source/native/weapon_timing.h"
#include "../source/native/comic_panels.h"
#include "../source/native/comic_cues.h"
#include <assert.h>

static bool read_tracks(ParticleTracks *t,const unsigned char *data,size_t bytes){
    FILE *f=tmpfile();assert(f);
    assert(fwrite(data,1,bytes,f)==bytes);
    rewind(f);
    bool ok=particle_tracks_read(f,t,1,2,2);
    fclose(f);
    return ok;
}

static void sprites(void){
    assert(light_channel(0)==0 && light_channel(255)==255 && light_channel(128)==155);
    for(unsigned i=1;i<=255;i++){
        assert(light_channel(i)>=light_channel(i-1) && light_channel(i)<=255);
        assert(air_transmission(i/255.f)>air_transmission((i-1)/255.f));
    }
    assert(air_transmission(0)==0 && air_transmission(1)==1);
    float lo,hi,speed;
    assert(snow_span(12.5f,-12.5f,9,&lo,&hi) && lo==1.5f && hi==12.5f);
    assert(!snow_span(-12.5f,12.5f,21,&lo,&hi));
    float fall=snow_fall(.2f,.8f,5,&speed);
    assert(fall>6.9f && fall<7.1f && speed>1.55f && speed<1.57f);
    for(unsigned hz=20;hz<=60;hz+=10){
        ParticleDrag law={2,1,1,0};
        float dt=1.f/hz,v=0,y=0;
        for(unsigned i=0;i<5*hz;i++){
            v=particle_drag_speed(-particle_vertical_step(-v,.2f,dt),.4f,&law,dt);
            y+=v*dt;
        }
        assert(fabsf(fall-y)<.25f && fabsf(speed-v)<.06f);
    }
    assert(particle_first_step(.056f,1.f/30,true)==.028f);
    assert(particle_first_step(.056f,1.f/60,true)==0);
    for(unsigned immediate=0;immediate<2;immediate++){
        float life=.018f,dt=1.f/30;
        float age=particle_first_step(life,dt,immediate);
        assert(age==life*.5f && age+dt>life);
        assert(particle_first_step(.25f,dt,immediate)==(immediate?0:dt));
        assert(particle_first_step(life,0,immediate)==0);
    }
    ParticleTracks t={0};
    ParticleTint tint={.colors=2,.opacities=3,.rgb={{0,0,255},{255,128,0}},.alpha={0,220,10}};
    unsigned char data[8+sizeof tint+6+12+1]={'F','X','A','1',6};
    const uint16_t indices[]={0,5,6,0,1,2,63,64,127};
    memcpy(data+8,&tint,sizeof tint);
    memcpy(data+8+sizeof tint,indices,sizeof indices);
    size_t size=sizeof data-1;
    assert(read_tracks(&t,data,0) && !t.tint && !t.frames);
    assert(read_tracks(&t,data,size));
    assert(particle_tint(t.tint,0)==0x00ff0000u);
    assert(particle_tint(t.tint,.5f)==0xdc804080u);
    assert(particle_tint(t.tint,.75f)==0x734060bfu);
    assert(particle_tint(t.tint,1)==0x0a0080ffu);
    for(unsigned i=0;i<5;i++)assert(particle_frame(&t,0,(i+.5f)/5)==indices[3+i]);
    assert(particle_frame(&t,0,1)==64 && particle_frame(&t,1,1)==127);
    particle_tracks_close(&t);
    for(size_t n=1;n<size;n++)assert(!read_tracks(&t,data,n));
    assert(!read_tracks(&t,data,size+1));
    data[8]=17;assert(!read_tracks(&t,data,size));data[8]=2;
    data[9]=0;assert(!read_tracks(&t,data,size));data[9]=3;
    data[10+sizeof tint]=6;assert(!read_tracks(&t,data,size));data[10+sizeof tint]=5;
    data[size-2]=128;assert(!read_tracks(&t,data,size));
    assert(!t.tint && !t.frames && !t.offsets);
}

static void scripted_pose(void){
    AnimationTimeline clock={.weight=1};
    animation_request(&clock,(AnimationSource){1,2,2},1,1.9375f,.25f,NULL);
    AnimationEvaluation e=animation_script_step(&clock,2,.125f);
    assert(e.time==2 && e.snapshot==.5f);
    e=animation_script_step(&clock,2,0);
    assert(e.time==2 && e.snapshot==.5f);
    e=animation_script_step(&clock,2,.125f);
    assert(e.time==2 && e.current==1 && !clock.stage);
    animation_request(&clock,(AnimationSource){2,1,.25f},1,.9375f,.25f,NULL);
    e=animation_script_step(&clock,.3125f,.125f);
    assert(e.time==.3125f && e.current==.5f);
}

static void burst_sampling(void){
    ParticleLayer layer={0};
    for(unsigned i=0;i<8;i++)layer.keys[i].emitted=4000.f*i/7;
    for(unsigned rate=15;rate<=240;rate+=15){
        unsigned total=0;
        float period=.01f,scale=period/5,phase=.5f;
        for(unsigned tick=0;tick<4;tick++){
            float begin=(float)tick/rate,end=(float)(tick+1)/rate;
            int n=particle_emission_count(&layer,begin,end,period,5,phase,1);
            float base=floorf(particle_integral(&layer,begin,period)*scale+phase)+1-phase;
            for(int j=0;j<n;j++,total++){
                float key=particle_birth_key(&layer,(base+j)/scale);
                assert(fabsf(key-(total+.5f)*7/8)<.00001f);
            }
        }
        assert(total==8);
    }
    layer.keys[0].emitted=layer.keys[1].emitted=layer.keys[2].emitted=0;
    assert(particle_birth_key(&layer,10)>2 && particle_birth_key(&layer,10)<3);
    assert(particle_birth_key(&layer,5000)==7);
}

static void reload_input(void){
    int pending=-1;
    assert(!reload_requested(&pending,8,true,true,true,false));
    for(int i=0;i<60;i++)assert(!reload_requested(&pending,8,false,true,true,false));
    assert(reload_requested(&pending,8,false,true,false,false));
    assert(!reload_requested(&pending,8,false,true,false,false));
    assert(!reload_requested(&pending,1,true,true,true,false));
    assert(!reload_requested(&pending,2,false,true,false,false));
    assert(!reload_requested(&pending,2,true,true,true,false));
    assert(!reload_requested(&pending,2,false,false,false,false));
    assert(!reload_requested(&pending,2,false,true,false,false));
    assert(!reload_requested(&pending,2,true,true,true,true));
    assert(!reload_requested(&pending,2,false,true,false,false));
}

static void comic(void){
    // "One way or the other, I was going to find out" belongs to the cutscene.
    assert(comic_cue_ms("p1l1b_002")==11800);
    assert(!comic_cue_ms("p1l1b_001") && !comic_cue_ms("p1l1b_002cine") && !comic_cue_ms(""));
    static uint16_t screen[PAGE_WIDTH*PAGE_HEIGHT];
    static const uint16_t data[]={
        0x4e47,0x3150,2, 1,0,255,
        0,0,200,240, 2,0,0,1000,255,
        200,0,400,240, 3,0,0,2000,0,3000,255
    };
    FILE *f=tmpfile();assert(f);
    assert(fwrite(data,1,sizeof data,f)==sizeof data);rewind(f);
    ComicPage page={0};assert(comic_read_panels(f,&page));
    bool dirty=false;
    assert(comic_advance(&page,500,&dirty) && dirty);
    memset(screen,255,sizeof screen);
    comic_shade(screen,&page,1,0,0);
    assert(screen[0]==0x8410 && screen[200*240-1]==0x8410 && !screen[200*240]);
    assert(comic_advance(&page,1000,&dirty));
    dirty=false;assert(comic_advance(&page,1900,&dirty) && !dirty);
    memset(screen,255,sizeof screen);
    comic_shade(screen,&page,2,350,240);
    assert(screen[50*240-1]==65535 && !screen[50*240]);
    assert(!comic_advance(&page,3000,&dirty) && dirty);
    memset(screen,255,sizeof screen);
    comic_shade(screen,&page,1,0,0);
    for(unsigned i=0;i<PAGE_WIDTH*PAGE_HEIGHT;i++)assert(screen[i]==65535);
    rewind(f);fseek(f,12,SEEK_SET);fputc(1,f);rewind(f);
    assert(!comic_read_panels(f,&page));fclose(f);
}

int main(void){
    sprites();scripted_pose();burst_sampling();reload_input();comic();
    puts("Particle sequences, burst timing, reload input, pose holds and comic panels verified.");
    return 0;
}
