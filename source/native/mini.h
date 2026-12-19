#define GAME_PATH "/3ds/maxpayne/maxpayne.3dsx"
#define EXPECTED_LANG MP_TEXT("ru","en")

static bool mount_game(void) {
    Handle h;
    u32 hdr[11], rom[10], got=0;
    u64 size=0;
    if(R_FAILED(FSUSER_OpenFileDirectly(&h, ARCHIVE_SDMC, fsMakePath(PATH_EMPTY,""),
                fsMakePath(PATH_ASCII,GAME_PATH), FS_OPEN_READ, 0))) return false;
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
    char lang[2];
    FILE *f=fopen("romfs:/language.txt","rb");
    bool valid=f && fread(lang,1,2,f)==2 && !memcmp(lang,EXPECTED_LANG,2);
    if(f)fclose(f);
    if(!valid)romfsExit();
    return valid;
}
