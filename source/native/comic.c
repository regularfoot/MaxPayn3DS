#include "campaign_file.h"
#include "comic.h"
#include "comic_panels.h"
#include "comic_cues.h"
#include "ui.h"
#include "audio_bank.h"
#include <3ds.h>
#include <stdlib.h>
#include <string.h>

enum { CHANNEL=3, BUFFERS=3, SAMPLES=2048, RATE=22050, PAGE_BYTES=2*PAGE_WIDTH*PAGE_HEIGHT };
typedef struct {
    FILE *file;
    int16_t *pcm;
    ndspWaveBuf wave[BUFFERS];
    unsigned next,queued,start[BUFFERS];
    unsigned limit; // samples to play, 0 for the whole recording
} Narration;

static bool all_queued(const Narration *voice) {
    return feof(voice->file) || (voice->limit && voice->queued>=voice->limit);
}
static void fill_audio(Narration *voice) {
    while (voice->file && !all_queued(voice) && !ferror(voice->file)) {
        unsigned i=voice->next;
        ndspWaveBuf *wave=&voice->wave[i];
        if (wave->status==NDSP_WBUF_QUEUED || wave->status==NDSP_WBUF_PLAYING) break;
        int16_t *samples=voice->pcm+i*SAMPLES;
        size_t count=SAMPLES;
        if (voice->limit && voice->limit-voice->queued<count) count=voice->limit-voice->queued;
        count=fread(samples,sizeof(*samples),count,voice->file);
        if (!count) break;
        DSP_FlushDataCache(samples,count*sizeof(*samples));
        *wave=(ndspWaveBuf){.data_pcm16=samples,.nsamples=count};
        voice->start[i]=voice->queued;
        voice->queued+=count;
        ndspChnWaveBufAdd(CHANNEL,wave);
        voice->next=(i+1)%BUFFERS;
    }
}

static unsigned page_time(const Narration *voice,u64 begin,unsigned previous){
    if(voice->file && voice->queued){
        unsigned played=voice->queued;
        unsigned sequence=ndspChnGetWaveBufSeq(CHANNEL);
        for(unsigned i=0;i<BUFFERS;i++){
            const ndspWaveBuf *wave=voice->wave+i;
            unsigned status=wave->status;
            if(status!=NDSP_WBUF_PLAYING && status!=NDSP_WBUF_QUEUED)continue;
            unsigned at=voice->start[i];
            if(status==NDSP_WBUF_PLAYING && wave->sequence_id==sequence){
                unsigned pos=ndspChnGetSamplePos(CHANNEL);
                if(pos<=wave->nsamples && sequence==ndspChnGetWaveBufSeq(CHANNEL))at+=pos;
            }
            if(at<played)played=at;
        }
        // A refill can briefly leave only queued buffers. Do not jump ahead
        // of the dialogue on slow SD reads or immediately after a zoom.
        if(played<voice->queued || (!all_queued(voice) && !ferror(voice->file))){
            unsigned ms=(u64)played*1000/RATE;
            return ms>previous?ms:previous;
        }
    }
    // Title cards have no narration. Keep them playable without a DSP too.
    unsigned ms=(svcGetSystemTick()-begin)*1000/SYSCLOCK_ARM11;
    return ms>previous?ms:previous;
}

// The last sample has been heard. A failed read never counts as the end.
static bool narration_over(const Narration *voice){
    if(!voice->file || !voice->queued || !all_queued(voice) || ferror(voice->file))return false;
    for(unsigned i=0;i<BUFFERS;i++){
        unsigned status=voice->wave[i].status;
        if(status==NDSP_WBUF_QUEUED || status==NDSP_WBUF_PLAYING)return false;
    }
    return true;
}
// Pages turn by themselves, like the playback of the Windows version: shortly
// after the narration, or once a page without one has been on screen a while.
enum { TURN_AFTER_VOICE=1000, TURN_SILENT_PAGE=4000 };

static bool show_page(FILE *file) {
    return fread(gfxGetFramebuffer(GFX_TOP,GFX_LEFT,NULL,NULL),2,PAGE_WIDTH*PAGE_HEIGHT,file)==PAGE_WIDTH*PAGE_HEIGHT;
}
static void show_zoom(const uint16_t *pixels,int x,int y) {
    uint16_t *screen=(uint16_t *)gfxGetFramebuffer(GFX_TOP,GFX_LEFT,NULL,NULL);
    // Both assets store pixels in bottom-up columns, just like the 3DS LCD.
    const uint16_t *first=pixels+x*(2*PAGE_HEIGHT)+PAGE_HEIGHT-y;
    for(unsigned column=0;column<PAGE_WIDTH;column++)
        memcpy(screen+column*PAGE_HEIGHT,first+column*(2*PAGE_HEIGHT),PAGE_HEIGHT*2);
}
static int pan(int position,int change,int end) {
    position+=change;
    return position<0?0:position>end?end:position;
}

static FILE *page_asset(const char *folder,const char *name) {
    char path[144];
    snprintf(path,sizeof path,"%s/%s.565",folder,name);
    return campaign_file(path);
}

// Opening and reading a page takes far longer than the music has in store, so
// a thread fetches each page while the one before it is still being read.
typedef struct {
    const char *const *names;
    unsigned page,ms,cue;
    char shown[64]; // its picture, without the caption a cutscene speaks
    bool voiced,ok;
    uint16_t *image;
    ComicPage panels;
    FILE *file,*zoom,*voice;
    Thread thread;
    volatile bool done;
} Loader;
static unsigned elapsed(u64 since){return (unsigned)((svcGetSystemTick()-since)*1000/SYSCLOCK_ARM11);}
static void load_page(void *arg){
    Loader *l=arg;u64 begin=svcGetSystemTick();
    char path[144],layout[96],*shown=l->shown;
    if(l->names){
        const char *name=l->names[l->page];
        if(strlen(name)>50 || strspn(name,"abcdefghijklmnopqrstuvwxyz0123456789_-")!=strlen(name))goto done;
        snprintf(path,sizeof path,"pages/%s.565",name);
        snprintf(shown,sizeof l->shown,"%s",name);
    }else{
        snprintf(path,sizeof path,"romfs:/page%u.565",l->page);
        snprintf(shown,sizeof l->shown,"p1l0a_%03u",l->page);
    }
    l->cue=comic_cue_ms(shown);
    if(l->cue){
        size_t end=strlen(shown);
        strcpy(shown+end,"cine");
        l->file=page_asset("pages",shown);
        if(!l->file){l->cue=0;shown[end]=0;}
    }
    snprintf(layout,sizeof layout,"pages/%s.pan",shown);
    if(!l->file)l->file=l->names?campaign_file(path):fopen(path,"rb");
    l->ok=l->file!=NULL;
    if(!l->ok)goto done;
    // With no memory for a copy the page is read straight to the screen later.
    l->image=malloc(PAGE_BYTES);
    if(l->image){
        l->ok=fread(l->image,1,PAGE_BYTES,l->file)==PAGE_BYTES;
        fclose(l->file);l->file=NULL;
        if(!l->ok)goto done;
    }
    FILE *timeline=campaign_file(layout);
    if(timeline){
        if(!comic_read_panels(timeline,&l->panels))l->panels.count=0;
        fclose(timeline);
    }
    if(l->names)l->zoom=page_asset("pages-zoom",shown);
    if(l->voiced){
        strcpy(strrchr(path,'.'),".pcm");
        l->voice=l->names?bank_voice_file(path):fopen(path,"rb");
        // Have the first words in the file's buffer.
        int c=l->voice?fgetc(l->voice):EOF;
        if(c!=EOF)ungetc(c,l->voice);
    }
done:
    l->ms=elapsed(begin);l->done=true;
}
static void start_loading(Loader *l,const char *const *names,unsigned page,bool voiced){
    *l=(Loader){.names=names,.page=page,.voiced=voiced};
    s32 priority=0x30;svcGetThreadPriority(&priority,CUR_THREAD_HANDLE);
    l->thread=threadCreate(load_page,l,16*1024,priority+1,-2,false);
    if(!l->thread)load_page(l);
}
static void finish_loading(Loader *l){
    while(!l->done){bank_tick();gspWaitForVBlank();}
    if(l->thread){threadJoin(l->thread,U64_MAX);threadFree(l->thread);l->thread=NULL;}
}
static void drop_page(Loader *l){
    free(l->image);l->image=NULL;
    FILE **files[]={&l->file,&l->zoom,&l->voice};
    for(unsigned i=0;i<3;i++)if(*files[i]){fclose(*files[i]);*files[i]=NULL;}
}

static bool read_pages(unsigned first,unsigned last,const char *const *names,FILE *journal) {
    gfxSetScreenFormat(GFX_TOP,GSP_RGB565_OES);
    bool audio=R_SUCCEEDED(ndspInit());
    Narration voice={0};
    if (audio) {
        voice.pcm=linearAlloc(BUFFERS*SAMPLES*sizeof(*voice.pcm));
        ndspChnReset(CHANNEL);
        ndspChnSetFormat(CHANNEL,NDSP_FORMAT_MONO_PCM16);
        ndspChnSetRate(CHANNEL,RATE);
        float gain=.85f*ui_settings.volume/4.f,mix[12]={gain,gain};
        ndspChnSetMix(CHANNEL,mix);
    }
    bool ok=true,closed=false;
    gfxSet3D(false);
    static Loader next;
    u64 turned=svcGetSystemTick(),ticked;
    start_loading(&next,names,first,voice.pcm!=NULL);
    for (unsigned page=first;page<=last && !closed;page++) {
        finish_loading(&next);
        Loader now=next;next=(Loader){0};
        ok=now.ok && (now.image || show_page(now.file));
        if(!ok){drop_page(&now);break;}
        if(page<last)start_loading(&next,names,page+1,voice.pcm!=NULL);
        ComicPage panels=now.panels;
        uint16_t *base=now.image;
        FILE *zoom=now.zoom;
        // A missing legacy timeline or low memory falls back to the full page.
        if(!base)panels.count=0;
        bool dirty=true,opening=true;
        bool revealing=comic_advance(&panels,0,&dirty);
        uint16_t *pixels=NULL;
        int x=0,y=0;
        ComicView view=zoom?COMIC_ZOOM_AVAILABLE:COMIC_PAGE;
        if (voice.pcm) {
            voice.file=now.voice;
            voice.next=voice.queued=0;
            voice.limit=(u64)now.cue*RATE/1000;
            for (unsigned i=0;i<BUFFERS;i++) voice.wave[i]=(ndspWaveBuf){0};
            fill_audio(&voice);
        }
        unsigned stall=0;ticked=svcGetSystemTick();
        u64 begin=svcGetSystemTick();
        unsigned ms=0;
        u64 complete=0;
        ui_comic(page==last,first==last,view,revealing);
        if (journal) {fprintf(journal,"COMIC page=%u voice=%u panels=%u load_ms=%u turn_ms=%u\n",page,voice.file!=NULL,panels.count,now.ms,elapsed(turned));fflush(journal);}
        while (ok) {
            if (!aptMainLoop()) {closed=true;break;}
            fill_audio(&voice);bank_tick();
            unsigned gap=elapsed(ticked);ticked=svcGetSystemTick();
            if(gap>stall)stall=gap;
            if(dirty){
                bool enlarged=view==COMIC_ZOOM;
                uint16_t *screen=(uint16_t *)gfxGetFramebuffer(GFX_TOP,GFX_LEFT,NULL,NULL);
                if(enlarged)show_zoom(pixels,x,y);
                else if(base)memcpy(screen,base,PAGE_BYTES);
                else if(!opening){
                    FILE *original=page_asset("pages",now.shown);
                    ok=original && show_page(original);
                    if(original)fclose(original);
                    if(!ok)break;
                }
                if(revealing)comic_shade(screen,&panels,enlarged?2:1,enlarged?x:0,enlarged?y:0);
                gfxFlushBuffers();gfxScreenSwapBuffers(GFX_TOP,false);
                dirty=opening=false;
            }
            gspWaitForVBlank();
            hidScanInput();
            u32 down=hidKeysDown();
            if(down&KEY_TOUCH) {
                touchPosition tap;hidTouchRead(&tap);
                if(tap.px>=10 && tap.px<310 && tap.py>=128 && tap.py<168) down|=KEY_A;
                if(tap.px>=10 && tap.px<310 && tap.py>=180 && tap.py<220) down|=KEY_B;
                if(zoom && tap.py>=223)down|=KEY_X;
            }
            if(down&KEY_B){closed=true;break;}
            bool was_revealing=revealing;
            ComicView previous=view;
            if(zoom && (down&KEY_X)){
                if(!pixels){
                    const size_t count=4*PAGE_WIDTH*PAGE_HEIGHT;
                    pixels=malloc(count*sizeof(*pixels));
                    size_t got=0;
                    // In parts, or the music and the narration run dry meanwhile.
                    for(size_t n=1;pixels && got<count && n;got+=n){
                        n=fread(pixels+got,sizeof(*pixels),count-got<32768?count-got:32768,zoom);
                        fill_audio(&voice);bank_tick();
                    }
                    if(!pixels || got!=count){
                        free(pixels);pixels=NULL;
                        fclose(zoom);zoom=NULL;
                    }
                }
                if(view==COMIC_ZOOM)view=COMIC_ZOOM_AVAILABLE;
                else view=pixels?COMIC_ZOOM:COMIC_PAGE;
                if(pixels)dirty=true;
                down&=~KEY_A;
            }else if(view==COMIC_ZOOM){
                u32 held=hidKeysHeld();
                int nx=pan(x,6*(!!(held&KEY_DRIGHT)-!!(held&KEY_DLEFT)),PAGE_WIDTH);
                int ny=pan(y,6*(!!(held&KEY_DDOWN)-!!(held&KEY_DUP)),PAGE_HEIGHT);
                if(nx!=x || ny!=y){
                    x=nx;y=ny;dirty=true;
                }
            }
            if(down&KEY_A){
                if(!revealing)break;
                revealing=false;dirty=true;
            }else if(revealing){
                ms=page_time(&voice,begin,ms);
                revealing=comic_advance(&panels,ms,&dirty);
            }
            if(previous!=view || was_revealing!=revealing)
                ui_comic(page==last,first==last,view,revealing);
            // Someone looking closer keeps the page. Without sound it must be read.
            if(!revealing && view!=COMIC_ZOOM && voice.pcm && (!voice.file || narration_over(&voice))){
                u64 now=svcGetSystemTick();
                if(!complete)complete=now;
                if((now-complete)*1000/SYSCLOCK_ARM11>=(voice.file?TURN_AFTER_VOICE:TURN_SILENT_PAGE))break;
            }else complete=0;
        }
        turned=svcGetSystemTick();
        if (journal) fprintf(journal,"COMIC page=%u longest_frame_ms=%u\n",page,stall);
        free(pixels);
        if (audio) ndspChnWaveBufClear(CHANNEL);
        voice.file=NULL;now.zoom=zoom;
        drop_page(&now);
        if (!ok) break;
    }
    // Skipped, or a page could not be read: one more may still be on its way.
    if(next.thread || next.done)finish_loading(&next);
    drop_page(&next);
    if (audio) ndspExit();
    if (voice.pcm) linearFree(voice.pcm);
    return ok;
}

bool comic_read(unsigned first,unsigned last,FILE *journal) {return read_pages(first,last,NULL,journal);}
bool comic_campaign(const char *const *names,unsigned count,FILE *journal) {
    if(!count)return true;
    // The recording is as loud as the narration it plays under.
    bank_interlude("graphic_novel",.5f);
    bool ok=read_pages(0,count-1,names,journal);
    bank_interlude(NULL,1);return ok;
}
