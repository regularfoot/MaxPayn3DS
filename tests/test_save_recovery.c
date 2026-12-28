#define _POSIX_C_SOURCE 200809L
#include <assert.h>
#include <stdbool.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>

// Inject a failure after the complete payload has reached stdio. The bank
// would pass both size and checksum checks if left in place.
static bool fail_sync;
static int sync_checkpoint(int fd){return fail_sync?-1:fsync(fd);}
#define fsync sync_checkpoint
#include "../source/native/save.c"
#undef fsync

static void check_slot_recovery(unsigned slot){
    SaveHeader h;
    char first[64],second[64];
    path(first,slot,0);path(second,slot,1);
    assert(save_write(slot,"p1_l1-1","first",1,"one",4));
    assert(save_menu_info(slot,&h) && h.signature==1);
    assert(save_write(slot,"p3_l3-3","second",2,"two",4));
    assert(save_menu_info(slot,&h) && h.signature==2);
    assert(!save_write(slot,"","bad",3,"bad",4));
    assert(!save_write(slot,"../bad","bad",3,"bad",4));
    assert(!save_write(slot,"p1_l1-1","bad",3,NULL,4));
    assert(inspect(first,&h) && h.signature==1);
    FILE *f=fopen(second,"rb+");
    assert(f && !fseek(f,sizeof h,SEEK_SET) && fputc('!',f)!=EOF && !fclose(f));
    assert(save_info(slot,&h) && h.signature==2);
    assert(save_loadable_info(slot,&h) && h.signature==1 && !strcmp(h.room,"first"));
    assert(save_menu_info(slot,&h) && h.signature==1);
    fail_sync=true;
    assert(!save_write(slot,"p3_l5-1","failed",3,"bad",4));
    fail_sync=false;
    assert(save_menu_info(slot,&h) && h.signature==1);
    assert(save_latest(0)==(int)slot);
    save_begin_run();
    assert(save_latest(0)==-1 && save_loadable_info(slot,&h) && h.signature==1);
    char *data=save_read(slot,&h);
    assert(data && !strcmp(data,"one") && h.signature==1);
    free(data);
    assert(save_write(slot,"p3_l5-1","retry",4,"new",4));
    assert(save_loadable_info(slot,&h) && h.signature==4);
    assert(!remove(first) && !remove(second));
}

static unsigned begun;
static void begin(void){begun++;}
static bool pc_save(const SaveHeader *h){return h->signature<100;}
static void check_import(void){
    const char *pc=SAVE_SHARED "/pc";SaveHeader h;char name[64];
    assert(!mkdir(pc,0700));
    // One slot can hold a save of each version; the older one is Xbox here.
    assert(save_write(0,"p1_l1-1","x",100,"xbox",5) && save_write(0,"part1_level1","p",1,"pc 1",5));
    assert(save_write(3,"tutorial","x",101,"xbox",5));
    assert(save_write(4,"tutorial","p",2,"pc 2",5) && save_write(4,"tutorial","p",3,"pc 3",5));
    path(name,4,1);FILE *f=fopen(name,"rb+");
    assert(f && !fseek(f,sizeof h,SEEK_SET) && fputc('!',f)!=EOF && !fclose(f)); // damaged
    save_folder=pc;save_begin_run();memset(menu_headers,0,sizeof menu_headers);
    save_import(pc_save,begin);assert(begun==1);
    assert(save_loadable_info(0,&h) && h.signature==1);
    path(name,0,0);assert(!inspect(name,&h)); // the Xbox one stayed behind
    assert(!save_loadable(3) && save_loadable_info(4,&h) && h.signature==2);
    path(name,4,1);assert(!inspect(name,&h));
    // Only once, so a deleted save stays deleted, and what is newer stays.
    assert(save_write(0,"part1_level2","p",5,"newer",6));
    path(name,4,0);assert(!remove(name));
    save_import(pc_save,begin);assert(begun==1 && !save_loadable(4));
    assert(!remove(SAVE_SHARED "/pc/imported.dat"));
    save_import(pc_save,begin);assert(begun==2);
    assert(save_loadable_info(0,&h) && h.signature==5 && save_loadable_info(4,&h) && h.signature==2);
    for(unsigned i=0;i<=SAVE_BONUS;i++)for(unsigned b=0;b<2;b++){path(name,i,b);remove(name);}
    assert(!remove(SAVE_SHARED "/pc/imported.dat") && !rmdir(pc)); // nothing half written is left
    save_folder=SAVE_SHARED;
    path(name,0,0);assert(inspect(name,&h) && h.signature==100); // originals untouched
    path(name,4,1);assert(inspect(name,&h));
    for(unsigned i=0;i<=SAVE_BONUS;i++)for(unsigned b=0;b<2;b++){path(name,i,b);remove(name);}
}

int main(void){
    char dir[64];
    snprintf(dir,sizeof dir,"test-save-%ld",(long)getpid());
    assert(!mkdir(dir,0700) && !chdir(dir));
    assert(!mkdir("sdmc:",0700) && !mkdir("sdmc:/3ds",0700) && !mkdir("sdmc:/3ds/maxpayne",0700));
    for(unsigned slot=0;slot<SAVE_COUNT;slot++)check_slot_recovery(slot);
    check_import();
    assert(!rmdir("sdmc:/3ds/maxpayne") && !rmdir("sdmc:/3ds") && !rmdir("sdmc:"));
    assert(!chdir("..") && !rmdir(dir));
    puts("Save menu, failed SD sync, reload and retry agree across all campaign slots.");
    return 0;
}
