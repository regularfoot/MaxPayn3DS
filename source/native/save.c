#define _POSIX_C_SOURCE 200809L
#include "save.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
// Global generations fit in the existing header and follow legacy per-slot
// generations even when loaded by an older build. The tag distinguishes them
// from legacy counters which cannot tell us the order across slots.
enum { SAVE_ORDER_TAG=0x40000000u,SAVE_ORDER_MASK=SAVE_ORDER_TAG-1 };
static uint32_t last_generation;

static bool ordered_generation(uint32_t g) {
    return (g&~SAVE_ORDER_MASK)==SAVE_ORDER_TAG;
}

static bool later_generation(uint32_t a,uint32_t b) {
    bool a_ordered=ordered_generation(a),b_ordered=ordered_generation(b);
    if(a_ordered!=b_ordered)return a_ordered;
    if(!a_ordered)return (int32_t)(a-b)>0;
    uint32_t delta=(a-b)&SAVE_ORDER_MASK;
    return delta && delta<SAVE_ORDER_TAG/2;
}

static uint32_t hash_update(uint32_t h,const void *data,size_t n) {
    const unsigned char *p=data;
    for(size_t i=0;i<n;i++) h=(h^p[i])*16777619u;
    return h;
}
uint32_t save_hash(const void *data,size_t n) {
    return hash_update(2166136261u,data,n);
}
const char *save_folder=SAVE_SHARED;
static void path_in(char *buf,const char *folder,unsigned slot,unsigned bank) {
    snprintf(buf,64,"%s/save%02u%c.dat",folder,slot,'a'+bank);
}
static void path(char *buf,unsigned slot,unsigned bank) {
    path_in(buf,save_folder,slot,bank);
}
static bool valid_stage(const char *stage) {
    return stage && stage[0] && strspn(stage,"abcdefghijklmnopqrstuvwxyz0123456789_-")==strlen(stage);
}
static bool inspect(const char *name,SaveHeader *h) {
    FILE *f=fopen(name,"rb");if(!f) return false;
    bool ok=fread(h,sizeof(*h),1,f)==1 && !memcmp(h->tag,"MPS1",4) && h->bytes && h->bytes<=SAVE_DATA_LIMIT &&
        memchr(h->stage,0,sizeof h->stage) && memchr(h->room,0,sizeof h->room) &&
        valid_stage(h->stage) &&
        !fseek(f,0,SEEK_END) && ftell(f)==(long)(sizeof(*h)+h->bytes);
    fclose(f);return ok;
}
static int newest(unsigned slot,SaveHeader *h) {
    if(slot>SAVE_BONUS) return -1;
    SaveHeader headers[2];char name[64];int best=-1;
    for(unsigned i=0;i<2;i++) {
        path(name,slot,i);
        if(inspect(name,&headers[i]) && (best<0 || later_generation(headers[i].generation,headers[best].generation))) best=i;
    }
    if(best>=0) *h=headers[best];
    return best;
}
bool save_info(unsigned slot,SaveHeader *h){return newest(slot,h)>=0;}
static bool check_payload(const char *name,const SaveHeader *h,bool *intact) {
    FILE *f=fopen(name,"rb");
    if(!f)return false;
    unsigned char buffer[2048];
    uint32_t hash=2166136261u;
    bool ok=fseek(f,sizeof(*h),SEEK_SET)==0;
    for(size_t left=h->bytes;ok && left;) {
        size_t chunk=left<sizeof buffer?left:sizeof buffer;
        ok=fread(buffer,1,chunk,f)==chunk;
        if(ok)hash=hash_update(hash,buffer,chunk);
        left-=chunk;
    }
    fclose(f);
    *intact=ok && hash==h->crc;
    return ok;
}
static bool copy_file(const char *from,const char *to) {
    char partial[64];snprintf(partial,sizeof partial,"%s/import.part",save_folder);
    FILE *in=fopen(from,"rb"),*out=in?fopen(partial,"wb"):NULL;
    char *buffer=malloc(32768);
    bool ok=in && out && buffer;
    for(size_t n;ok && (n=fread(buffer,1,32768,in))>0;)ok=fwrite(buffer,1,n,out)==n;
    if(in){if(ferror(in))ok=false;fclose(in);}
    if(out && fclose(out))ok=false;
    free(buffer);
    SaveHeader h;bool intact=false;
    ok=ok && inspect(partial,&h) && check_payload(partial,&h,&intact) && intact;
    // Renaming over an existing file fails on the SD card; what is there is damaged.
    if(ok){remove(to);ok=!rename(partial,to);}
    if(!ok)remove(partial);
    return ok;
}
void save_import(bool (*belongs)(const SaveHeader *),void (*begin)(void)) {
    char marker[64];snprintf(marker,sizeof marker,"%s/imported.dat",save_folder);
    FILE *f=fopen(marker,"rb");
    if(f){fclose(f);return;}
    bool done=true,begun=false;
    for(unsigned slot=0;slot<=SAVE_BONUS;slot++)for(unsigned bank=0;bank<2;bank++) {
        char from[64],to[64];SaveHeader h,there;bool intact;
        path_in(from,SAVE_SHARED,slot,bank);path(to,slot,bank);
        if(!inspect(from,&h))continue;
        if(!begun){begun=true;if(begin)begin();}
        if(inspect(to,&there) || !belongs(&h))continue;
        if(check_payload(from,&h,&intact) && intact && !copy_file(from,to))done=false;
    }
    if(done && (f=fopen(marker,"wb"))){fputc('1',f);fclose(f);}
}
static int loadable_bank(unsigned slot,SaveHeader *h) {
    int newest_bank=newest(slot,h);
    if(newest_bank<0)return -1;
    for(unsigned i=0;i<2;i++){
        int bank=(newest_bank+i)%2;
        char name[64];path(name,slot,bank);
        bool intact;
        if((!i || inspect(name,h)) && check_payload(name,h,&intact) && intact)return bank;
    }
    return -1;
}
// The intro reader finishes before the menu opens. During play the save
// worker owns writes and is drained before returning to either menu.
static SaveHeader menu_headers[SAVE_BONUS+1];
bool save_loadable_info(unsigned slot,SaveHeader *h){
    if(slot>SAVE_BONUS)return false;
    bool ok=loadable_bank(slot,h)>=0;
    menu_headers[slot]=ok?*h:(SaveHeader){0};
    return ok;
}
bool save_menu_info(unsigned slot,SaveHeader *h){
    if(slot>SAVE_BONUS)return false;
    if(!menu_headers[slot].bytes)return save_loadable_info(slot,h);
    *h=menu_headers[slot];
    return true;
}
bool save_loadable(unsigned slot){
    SaveHeader h;
    return save_loadable_info(slot,&h);
}

unsigned save_autosave_slot(const char *stage) {
    return !strcmp(stage,"tutorial")?SAVE_TRAINING:!strcmp(stage,"end_combat")?SAVE_BONUS:0;
}

// The worker is drained before a load, a manual write or a death retry.
// Only successful reads and completed writes belong to this playthrough.
typedef struct { unsigned slot,bank;uint32_t generation; } RetryPoint;
static RetryPoint retry_points[2*(SAVE_BONUS+1)];
static unsigned retry_count;

void save_begin_run(void) {
    retry_count=0;
}

static void remember_point(unsigned slot,unsigned bank,uint32_t generation) {
    unsigned i=0;
    while(i<retry_count && (retry_points[i].slot!=slot || retry_points[i].bank!=bank))i++;
    // At most one entry per physical bank, including when a slot is overwritten.
    if(i==retry_count)retry_count++;
    memmove(retry_points+1,retry_points,i*sizeof(*retry_points));
    retry_points[0]=(RetryPoint){slot,bank,generation};
}

int save_latest(unsigned automatic_slot) {
    for(unsigned i=0;i<retry_count;i++){
        const RetryPoint *p=retry_points+i;
        SaveHeader h;
        int bank=loadable_bank(p->slot,&h);
        if(bank==(int)p->bank && h.generation==p->generation &&
           save_autosave_slot(h.stage)==automatic_slot)return (int)p->slot;
    }
    return -1;
}

void *save_read(unsigned slot,SaveHeader *h) {
    int bank=newest(slot,h);if(bank<0) return NULL;
    for(int i=0;i<2;i++) {
        char name[64];path(name,slot,(bank+i)%2);
        if(!inspect(name,h)) continue;
        FILE *f=fopen(name,"rb");if(!f) continue;
        void *data=malloc(h->bytes);
        bool ok=data && !fseek(f,sizeof(*h),SEEK_SET) && fread(data,1,h->bytes,f)==h->bytes && save_hash(data,h->bytes)==h->crc;
        fclose(f);
        if(ok){remember_point(slot,(bank+i)%2,h->generation);return data;}
        free(data);
    }
    return NULL;
}
static uint32_t next_generation(void) {
    if(!last_generation){
        last_generation=SAVE_ORDER_TAG;
        bool found=false;
        for(unsigned slot=0;slot<=SAVE_BONUS;slot++){
            SaveHeader h;
            if(newest(slot,&h)>=0 && ordered_generation(h.generation) &&
               (!found || later_generation(h.generation,last_generation))){
                last_generation=h.generation;
                found=true;
            }
        }
    }
    last_generation=SAVE_ORDER_TAG|((last_generation+1)&SAVE_ORDER_MASK);
    return last_generation;
}
bool save_write(unsigned slot,const char *stage,const char *room,uint32_t sig,const void *data,size_t size) {
    SaveHeader old={0};
    if(slot>SAVE_BONUS || !data || !size || size>SAVE_DATA_LIMIT || !room ||
       !valid_stage(stage) || strlen(stage)>=sizeof old.stage)return false;
    SaveHeader h={.tag={'M','P','S','1'},.signature=sig,.bytes=size,.crc=save_hash(data,size)};
    int current=newest(slot,&old);h.generation=next_generation();
    snprintf(h.stage,sizeof h.stage,"%s",stage);snprintf(h.room,sizeof h.room,"%s",room);
    unsigned bank=current==0?1:0;
    char name[64];path(name,slot,bank);
    SaveHeader fallback;
    if(current>=0 && inspect(name,&fallback)) {
        char latest[64];path(latest,slot,(unsigned)current);
        bool intact;
        if(!check_payload(latest,&old,&intact))return false;
        // Keep the fallback when the newest bank already has a damaged payload.
        if(!intact){bank=(unsigned)current;path(name,slot,bank);}
    }
    menu_headers[slot]=(SaveHeader){0};
    FILE *f=fopen(name,"wb");if(!f) return false;
    bool ok=fwrite(&h,sizeof h,1,f)==1 && fwrite(data,1,size,f)==size && fflush(f)==0;
    if(ok && fsync(fileno(f))!=0)ok=false;
    if(fclose(f)!=0) ok=false;
    // A reported success must be a complete checkpoint readable from the SD,
    // including when replacing one bank of an existing manual or automatic slot.
    SaveHeader written;
    bool intact=false;
    if(ok)ok=inspect(name,&written) && !memcmp(&written,&h,sizeof h) &&
             check_payload(name,&written,&intact) && intact;
    if(ok){
        remember_point(slot,bank,h.generation);
        menu_headers[slot]=written;
    }
    // A flush/close failure can leave a complete-looking file. Do not let
    // that rejected generation shadow the untouched good bank on restart.
    else remove(name);
    return ok;
}

static const char completion_path[]="sdmc:/3ds/maxpayne/completed.dat";
bool save_completed(void) {
    char tag[8];FILE *f=fopen(completion_path,"rb");if(!f)return false;
    bool ok=fread(tag,sizeof tag,1,f)==1 && !memcmp(tag,"MPCLEAR1",8) && fgetc(f)==EOF;
    fclose(f);return ok;
}
bool save_completion(void) {
    if(save_completed())return true;
    FILE *f=fopen(completion_path,"wb");if(!f)return false;
    bool ok=fwrite("MPCLEAR1",8,1,f)==1;
    return fclose(f)==0 && ok;
}

unsigned save_unlocked_modes(void) {
    unsigned mask=1;
    if(save_completed())mask|=(1u<<1)|(1u<<3);
    for(unsigned i=1;i<4;i++) {
        char path[64];snprintf(path,sizeof path,"sdmc:/3ds/maxpayne/mode%u.dat",i);
        FILE *f=fopen(path,"rb");if(!f)continue;
        if(fgetc(f)==(int)i && fgetc(f)==EOF)mask|=1u<<i;
        fclose(f);
    }
    return mask;
}
bool save_unlock_mode(unsigned mode) {
    if(mode==0 || mode>=4)return false;
    if(save_unlocked_modes()&(1u<<mode))return true;
    char path[64];snprintf(path,sizeof path,"sdmc:/3ds/maxpayne/mode%u.dat",mode);
    FILE *f=fopen(path,"wb");if(!f)return false;
    bool ok=fputc(mode,f)!=EOF;return fclose(f)==0 && ok;
}

bool save_race_time(unsigned seconds,unsigned *best) {
    static const char *paths[]={"sdmc:/3ds/maxpayne/racea.dat","sdmc:/3ds/maxpayne/raceb.dat"};
    unsigned previous=0,bank=0;
    for(unsigned i=0;i<2;i++){
        FILE *f=fopen(paths[i],"rb");if(!f)continue;
        uint32_t data[3];bool valid=fread(data,sizeof data,1,f)==1 && fgetc(f)==EOF && data[0]==0x314d594e &&
            data[1] && data[2]==save_hash(data,8);fclose(f);
        if(valid && (!previous || data[1]<previous)){previous=data[1];bank=1-i;}
    }
    *best=previous;
    if(!seconds || (previous && previous<=seconds))return true;
    uint32_t data[3]={0x314d594e,seconds,0};data[2]=save_hash(data,8);
    FILE *f=fopen(paths[bank],"wb");if(!f)return false;
    bool ok=fwrite(data,sizeof data,1,f)==1 && fflush(f)==0;if(fclose(f)!=0)ok=false;
    if(ok)*best=seconds;
    return ok;
}
