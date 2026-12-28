/* Language selection must not replace records held by active/queued voices. */
#include <assert.h>
#include "../source/native/audio_bank.c"
Director director;
UiSettings ui_settings={.volume=4,.music=3};
FILE *campaign_file(const char *name){return fopen(name,"rb");}
void director_pose(unsigned id,Point *p,Point *forward,Point *up){(void)id;(void)forward;(void)up;if(p)*p=(Point){0};}
bool campaign_bone_frame(unsigned id,const char *bone,Point *p,Point *direction,Point *vertical){
    (void)direction;(void)vertical;
    if(id || strcmp(bone,"head"))return false;
    *p=(Point){1,2,3};return true;
}
bool campaign_sound_path(unsigned room,Point ear,unsigned source_room,Point source,const bool *enabled,Point *apparent,float *distance){
    (void)room;(void)ear;(void)source_room;(void)enabled;*apparent=source;*distance=0;return true;
}
static void verify_resident_loop(void){
    static Record ambient[2]={
        {.key="dynamic/loop",.at=0,.bytes=99072,.gain=1,.flags=1},
        {.key="dynamic/loop",.at=0,.bytes=99072,.gain=1,.flags=1}
    };
    bank=tmpfile();assert(bank);
    for(unsigned i=0;i<ambient[0].bytes;i++)assert(fputc(i&255,bank)!=EOF);
    assert(fflush(bank)==0);
    records=ambient;record_count=2;prefixes=calloc(2,sizeof(*prefixes));assert(prefixes);
    bank_preload("dynamic","loop");
    assert(prefix_bytes==ambient[0].bytes);
    assert(prefixes[0].data==prefixes[1].data && prefixes[0].bytes==ambient[0].bytes);
    Voice voice={.clip=ambient,.offset=ambient[0].bytes-4096};
    unsigned char tail[4096];
    assert(read_voice(&voice,tail,sizeof tail)==sizeof tail);
    for(unsigned i=0;i<sizeof tail;i++)assert(tail[i]==((voice.offset+i)&255));
    // Wrap to the first samples using RAM, even while the SD reader is unavailable.
    voice.offset=0;assert(read_voice(&voice,tail,sizeof tail)==sizeof tail);
    bank_clear();free(prefixes);prefixes=NULL;records=NULL;record_count=0;
    fclose(bank);bank=NULL;
}

static void verify_spatial_stops(void){
    static Record loop={.key="actor/loop",.bytes=4096,.flags=3,.gain=1};
    EntityState entities[2]={0};
    EntityDef defs[2]={0};
    director.state=entities;director.def=defs;director.count=2;
    records=&loop;record_count=1;ready=true;
    bank_attached_sound(0,"actor","loop",(Point){0},true,true,"head");
    bank_attached_sound(0,"actor","loop",(Point){0},true,true,"gun");
    bank_attached_sound(1,"actor","loop",(Point){0},true,true,"head");
    assert(scene_count==3);
    float pan,level;
    assert(sound_levels(&sounds[0].emitter,&pan,&level) && pan>0);
    uint8_t saved[3*sizeof(SavedAmbient)];
    assert(bank_ambient_size()==sizeof saved);
    bank_store_ambient(saved);
    assert(bank_restore_ambient(saved,sizeof saved));
    voices[1]=(Voice){.clip=&loop,.emitter=sounds[0].emitter};
    voices[2]=(Voice){.clip=&loop,.emitter=sounds[1].emitter};
    voices[3]=(Voice){.clip=&loop,.emitter={.owner=0}};
    bank_stop_spatial(0,"head");
    assert(scene_count==2 && !voices[1].clip && voices[2].clip && voices[3].clip);
    bank_stop_spatial(0,"");
    assert(scene_count==1 && sounds[0].emitter.owner==1 && !voices[2].clip && voices[3].clip);
    bank_clear();ready=false;
}

static void verify_interludes(void){
    static Record music[3]={
        {.key="music/graphic_novel",.bytes=1<<20,.flags=1,.gain=1},
        {.key="music/house",.bytes=1<<20,.flags=1,.gain=1},
        {.key="music/max_payne",.bytes=1<<20,.flags=1,.gain=1}
    };
    static int16_t samples[SAMPLES*BUFFERS];
    records=music;record_count=3;ready=true;
    voices[0]=(Voice){.clip=music+1,.offset=4096,.samples=samples};
    bank_interlude("graphic_novel",.5f);
    assert(voices[0].clip==music && !voices[0].offset && music_level==.5f);
    voices[0].offset=8192;
    bank_interlude(NULL,1);assert(voices[0].clip==music+1 && voices[0].offset==4096);
    bank_interlude(NULL,1);assert(voices[0].clip==music+1);
    // The menu has its own place, and so does the level each time.
    voices[0].offset=6000;
    bank_pause(true);bank_interlude("max_payne",1);
    assert(voices[0].clip==music+2 && !voices[0].offset);
    voices[0].offset=2048;
    bank_interlude(NULL,1);bank_pause(false);
    assert(voices[0].clip==music+1 && voices[0].offset==6000);
    // Silence stays silence, and an unknown piece changes nothing.
    bank_interlude("missing",1);assert(voices[0].clip==music+1 && !interlude);
    bank_music("none");assert(!voices[0].clip);
    bank_interlude("graphic_novel",.5f);assert(voices[0].clip==music && voices[0].offset==8192);
    bank_interlude(NULL,1);assert(!voices[0].clip);
    bank_interlude("max_payne",1);assert(voices[0].offset==2048);
    // A level that plays the same piece keeps its own place too.
    bank_interlude(NULL,1);voices[0].clip=music+2;voices[0].offset=512;
    bank_interlude("max_payne",1);bank_interlude(NULL,1);
    assert(voices[0].clip==music+2 && voices[0].offset==512);
    silence(0);voices[0].samples=NULL;records=NULL;record_count=0;ready=false;music_level=1;
}

int main(void){
    verify_resident_loop();
    verify_spatial_stops();
    verify_interludes();
    static Record clips[]={
        {.key="dialog/line",.at=100,.bytes=32,.gain=1,.flags=VOICE_EN},
        {.key="dialog/line",.at=200,.bytes=32,.gain=1,.flags=VOICE_RU},
        {.key="dialog/only_ru",.at=300,.bytes=32,.gain=1,.flags=VOICE_RU},
        {.key="weapons/fire",.at=400,.bytes=32,.gain=1,.flags=2}
    };
    records=clips;record_count=4;voice_languages=3;
    assert(bank_voice_languages()==3);
    ui_settings.voice=0;
    for(unsigned i=0;i<32;i++)assert(find_clip("dialog/line")==clips+1);
    voices[1].clip=clips+1;sounds=NULL;
    ui_settings.voice=1;
    for(unsigned i=0;i<32;i++)assert(find_clip("dialog/line")==clips);
    assert(voices[1].clip==clips+1); // An active Russian line keeps its original storage.
    assert(find_clip("dialog/only_ru")==clips+2); // Missing alternate is safe.
    assert(find_clip("weapons/fire")==clips+3); // Legacy/common sounds are independent.
    assert(!find_clip("missing/line"));
    puts("Voice selection, active-clip stability, legacy sound and missing-alternate fallback passed");
    return 0;
}
