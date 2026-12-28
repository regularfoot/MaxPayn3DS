#include "data.h"
#include "campaign_file.h"
#include "director.h"
#include "language.h"
#include "save.h"
#include <3ds.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#define ROOT "/3ds/maxpayne/"

static const char *const folders[]={"sdmc:" ROOT "pc","sdmc:" ROOT "xbox"};
static const char *const campaigns[]={"sdmc:" ROOT "pc/campaign/","sdmc:" ROOT "xbox/campaign/","sdmc:" ROOT "campaign/"};
static const char last_path[]="sdmc:" ROOT "version.dat";

static bool right_language(void) {
    char lang[2];
    FILE *f=fopen("romfs:/language.txt","rb");
    bool ok=f && fread(lang,1,2,f)==2 && !memcmp(lang,MP_TEXT("ru","en"),2);
    if(f)fclose(f);
    return ok;
}
// Mounts the resources at the end of a 3DSX, also under another file name.
static bool mount_3dsx(const char *path) {
    Handle h;
    u32 hdr[11], rom[10], got=0;
    u64 size=0;
    if(R_FAILED(FSUSER_OpenFileDirectly(&h, ARCHIVE_SDMC, fsMakePath(PATH_EMPTY,""),
                fsMakePath(PATH_ASCII,path), FS_OPEN_READ, 0))) return false;
    if (R_FAILED(FSFILE_GetSize(h,&size)) ||
        R_FAILED(FSFILE_Read(h,&got,0,hdr,sizeof hdr)) || got!=sizeof hdr ||
        memcmp(hdr,"3DSX",4) || (hdr[1]&0xffff)<sizeof hdr ||
        hdr[10]<sizeof hdr || hdr[10]+(u64)sizeof rom>size ||
        R_FAILED(FSFILE_Read(h,&got,hdr[10],rom,sizeof rom)) || got!=sizeof rom ||
        rom[0]!=sizeof rom || rom[9]>(16u<<20) || hdr[10]+(u64)rom[9]>=size) {
        FSFILE_Close(h);
        return false;
    }
    for (unsigned i=1;i<9;i+=2) {
        if(rom[i]<sizeof rom || !rom[i+1] || rom[i]>rom[9] || rom[i+1]>rom[9]-rom[i]) {
            FSFILE_Close(h);
            return false;
        }
    }
    // The RomFS driver owns the SD file handle for the duration of this mount.
    if(R_FAILED(romfsMountFromFile(h,hdr[10],"romfs"))) return false;
    if(right_language())return true;
    romfsExit();
    return false;
}
bool data_open(DataVersion v) {
    campaign_folder=campaigns[v];
    save_folder=v==DATA_OWN?SAVE_SHARED:folders[v];
    if(v==DATA_PC)return mount_3dsx(ROOT "pc/basic.dat");
    if(v==DATA_XBOX)return mount_3dsx(ROOT "xbox/basic.dat");
#ifdef MP_MINI_CIA
    return mount_3dsx(ROOT "maxpayne.3dsx");
#else
    return R_SUCCEEDED(romfsInit());
#endif
}
void data_close(void) {romfsExit();}
unsigned data_find(void) {
    unsigned found=0;
    for(DataVersion v=DATA_PC;v<DATA_OWN;v++) {
        if(!data_open(v))continue;
        FILE *map=campaign_file("part0_level1.mpc");
        if(map){fclose(map);found|=1u<<v;}
        data_close();
    }
    return found;
}
DataVersion data_last(DataVersion otherwise) {
    FILE *f=fopen(last_path,"rb");
    if(!f)return otherwise;
    int c=fgetc(f);fclose(f);
    return c=='p'?DATA_PC:c=='x'?DATA_XBOX:otherwise;
}
void data_remember(DataVersion v) {
    if(v==data_last(DATA_OWN))return;
    FILE *f=fopen(last_path,"wb");
    if(f){fputc(v==DATA_PC?'p':'x',f);fclose(f);}
}
static bool belongs(const SaveHeader *h) {return director_stage_matches(h->stage,h->signature);}
void data_import_saves(DataVersion v,void (*begin)(void)) {
    if(v!=DATA_OWN)save_import(belongs,begin);
}
