// Synthetic raw animation frames: no disc data is required.
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
static size_t fail_alloc_at;
static void *cache_malloc(size_t bytes){return fail_alloc_at && bytes>=fail_alloc_at?NULL:malloc(bytes);}
#define malloc cache_malloc
#include "../source/native/pose_bank.c"
#undef malloc
FILE *campaign_file(const char *name){(void)name;return NULL;}
static Matrix expected[3][65][2];
static void fixture(void){
    pose_bank_close();file=tmpfile();assert(file);bone_count=2;clip_count=3;
    clips=calloc(4,sizeof *clips);assert(clips);
    const unsigned lengths[]={19,37,65};
    for(unsigned c=0;c<3;c++){
        clips[c+1]=(ClipInfo){.offset=(unsigned)ftell(file),.frames=lengths[c]};
        for(unsigned f=0;f<lengths[c];f++){
            for(unsigned b=0;b<2;b++)for(unsigned r=0;r<3;r++)for(unsigned k=0;k<4;k++)
                expected[c][f][b].row[r][k]=(float)(c*10000+f*100+b*20+r*4+k);
            assert(fwrite(expected[c][f],sizeof expected[c][f],1,file)==1);
        }
    }
    fflush(file);
}
static void verify(void){
    for(unsigned pass=0;pass<3;pass++)for(unsigned c=1;c<=3;c++)for(unsigned f=0;f<clips[c].frames;f++){
        Matrix result[2];assert(pose_bank_read_local(c,f,2,result));
        assert(!memcmp(result,expected[c-1][f],sizeof result));
    }
    Matrix out[2];assert(!pose_bank_read_local(1,19,2,out));assert(!pose_bank_read_local(1,0,3,out));
}
int main(void){
    fixture();verify();uint64_t legacy=frame_reads;assert(legacy);
    fixture();assert(prepare_frame_pool(FRAME_CACHE_LIMIT));assert(frames_per_page==16 && page_limit==64);
    verify();assert(frame_reads<legacy);assert(pose_bank_cache_stats().cache_bytes==frame_pool_bytes);
    size_t bytes=frame_pool_bytes;
    resident[1]=malloc(19*sizeof expected[0][0]);assert(resident[1]);
    memcpy(resident[1],expected[0],19*sizeof expected[0][0]);resident_bytes=19*sizeof expected[0][0];
    assert(pose_bank_trim_cache()==bytes && !frame_pool && frames_per_page==4 && page_limit==48);
    FILE *saved=file;file=NULL;Matrix result[2];assert(pose_bank_read_local(1,18,2,result));
    assert(!memcmp(result,expected[0][18],sizeof result));file=saved;verify();
    assert(pose_bank_trim_cache()==19*sizeof expected[0][0] && !resident[1] && !resident_bytes);
    assert(!pose_bank_trim_cache());verify();
    fixture();assert(prepare_frame_pool(64*8*2*48));assert(frames_per_page==8);verify();
    fixture();assert(!prepare_frame_pool(1));assert(frames_per_page==4);verify();
    fixture();fail_alloc_at=64*16*2*48;
    assert(prepare_frame_pool(FRAME_CACHE_LIMIT) && frames_per_page==8);verify();
    fixture();fail_alloc_at=1024;
    assert(!prepare_frame_pool(FRAME_CACHE_LIMIT) && !frame_pool);verify();
    fail_alloc_at=0;pose_bank_close();pose_bank_close();
    puts("Pose cache: exact frames, page ends, reduced reads, memory budgets, allocation fallback and eviction passed");
}
