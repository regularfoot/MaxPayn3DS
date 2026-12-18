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

int main(void){
    char dir[64];
    snprintf(dir,sizeof dir,"test-save-%ld",(long)getpid());
    assert(!mkdir(dir,0700) && !chdir(dir));
    assert(!mkdir("sdmc:",0700) && !mkdir("sdmc:/3ds",0700) && !mkdir("sdmc:/3ds/maxpayne",0700));
    for(unsigned slot=0;slot<SAVE_COUNT;slot++)check_slot_recovery(slot);
    assert(!rmdir("sdmc:/3ds/maxpayne") && !rmdir("sdmc:/3ds") && !rmdir("sdmc:"));
    assert(!chdir("..") && !rmdir(dir));
    puts("Save menu, failed SD sync, reload and retry agree across all campaign slots.");
    return 0;
}
