#include "texture.h"
#include "lighting.h"
#include "pose_bank.h"
#include <3ds.h>
#include <stdint.h>
#include <string.h>

typedef struct {
    uint16_t width,height;
    uint8_t format,max_level,clamp,reserved;
} TextureHeader;
_Static_assert(sizeof(TextureHeader)==8,"texture file layout");

void *native_asset_alloc(size_t bytes){
    void *data=linearAlloc(bytes);
    while(!data && pose_bank_trim_cache())data=linearAlloc(bytes);
    return data;
}

static bool valid_size(unsigned size) {
    return size>=8 && size<=1024 && !(size&(size-1));
}

static bool enhanced_console(void);
static struct {u32 base,size,used;} detail;
static bool read_texture(FILE *file,C3D_Tex *tex,unsigned limit,bool require_limit,bool clothing,size_t upgrade_bytes,bool relight) {
    TextureHeader h;
    if (fread(&h,sizeof h,1,file)!=1 || !valid_size(h.width) || !valid_size(h.height) ||
        (h.format!=GPU_RGBA8 && h.format!=GPU_RGB8 && h.format!=GPU_RGB565 && h.format!=GPU_RGBA4) || h.clamp>1 || h.reserved ||
        h.max_level>C3D_TexCalcMaxLevel(h.width,h.height)) return false;
    unsigned bytes_per_texel=h.format==GPU_RGBA8?4:h.format==GPU_RGB8?3:2;
    bool pooled=upgrade_bytes && upgrade_bytes<=detail.size-detail.used;
    for(;;){
        size_t top=(size_t)h.width*h.height*bytes_per_texel;
        if(upgrade_bytes && upgrade_bytes!=sizeof h+C3D_TexCalcTotalSize(top,h.max_level))return false;
        if(pooled){
            // Read directly into GPU-addressable memory. Some large stages
            // cannot afford even one temporary copy of a 1024-wide strip.
            *tex=(C3D_Tex){.data=(void *)(detail.base+detail.used),.width=h.width,.height=h.height,
                .size=top,.fmt=h.format,.maxLevel=h.max_level,.param=GPU_TEXTURE_MODE(GPU_TEX_2D)};
            break;
        }
        bool optional=clothing && (h.width>128 || h.height>128) && h.max_level;
        bool fits=h.width<=limit && h.height<=limit;
        if(!h.max_level && !fits && require_limit)return false;
        size_t required=C3D_TexCalcTotalSize(top,h.max_level)+3u*1024*1024;
        if(optional && fits)pose_bank_reserve_texture(linearSpaceFree(),required);
        if((fits || !h.max_level) && (!optional || required<=linearSpaceFree())){
            C3D_TexInitParams params={.width=h.width,.height=h.height,.format=h.format,
                                      .maxLevel=h.max_level,.type=GPU_TEX_2D};
            if(C3D_TexInitWithParams(tex,NULL,params))break;
            if(upgrade_bytes)return false;
            if(!optional){
                if(!pose_bank_trim_cache())return false;
                continue;
            }
        }
        if(fseek(file,(long)top,SEEK_CUR))return false;
        h.width>>=1;h.height>>=1;h.max_level--;
    }
    uint32_t bytes=C3D_TexCalcTotalSize(tex->size,h.max_level);
    if (fread(tex->data,1,bytes,file)!=bytes) {
        if(!pooled)C3D_TexDelete(tex);
        return false;
    }
    if(pooled)detail.used+=(bytes+127)&~127u;
    if(relight && h.format==GPU_RGB8){
        // All mip levels are contiguous. Transform once, before the GPU flush.
        static uint8_t curve[256];
        if(!curve[255])for(unsigned i=0;i<256;i++)curve[i]=light_channel(i);
        uint8_t *p=tex->data;
        for(unsigned i=0;i<bytes;i++)p[i]=curve[p[i]];
    }
    C3D_TexFlush(tex);
    C3D_TexSetFilter(tex,GPU_LINEAR,GPU_LINEAR);
    C3D_TexSetFilterMipmap(tex,GPU_LINEAR);
    if(clothing && enhanced_console() && tex->fmt==GPU_RGB565 && tex->maxLevel)
        C3D_TexSetLodBias(tex,-.25f);
    GPU_TEXTURE_WRAP_PARAM wrap=h.clamp?GPU_CLAMP_TO_EDGE:GPU_REPEAT;
    C3D_TexSetWrap(tex,wrap,wrap);
    return true;
}

static bool enhanced_console(void){
    static bool checked,enhanced;
    if(!checked){APT_CheckNew3DS(&enhanced);checked=true;}
    return enhanced;
}
bool native_texture_read(FILE *file,C3D_Tex *tex){
    return read_texture(file,tex,enhanced_console()?1024:128,true,false,0,false);
}
bool native_texture_read_skin(FILE *file,C3D_Tex *tex){
    return read_texture(file,tex,enhanced_console()?512:256,true,true,0,false);
}
bool native_texture_read_limit(FILE *file,C3D_Tex *tex,unsigned limit,bool relight){
    return read_texture(file,tex,limit,false,false,0,relight);
}

bool native_texture_to_vram(C3D_Tex *tex,size_t reserve){
    if((uintptr_t)tex->data-detail.base<detail.size)return false;
    size_t bytes=C3D_TexCalcTotalSize(tex->size,tex->maxLevel);
    void *fast=vramAlloc(bytes);if(!fast)return false;
    // libctru knows the free space only once something was allocated.
    if(vramSpaceFree()<reserve){vramFree(fast);return false;}
    C3D_SyncTextureCopy(tex->data,0,fast,0,bytes,8);
    linearFree(tex->data);tex->data=fast;
    return true;
}

// One optional, page-aligned linear mapping per enhanced stage. It never
// changes libctru's startup heap (shared with Old 3DS). A constrained HBL
// process may decline the mapping, in which case use the bounded fallback.
size_t native_detail_reserve(size_t bytes){
    if(!bytes || detail.base || !enhanced_console())return 0;
    u32 size=bytes>(8u<<20)?8u<<20:(bytes+4095)&~4095u;
    u32 base=0;
    if(R_FAILED(svcControlMemory(&base,0,0,size,MEMOP_ALLOC_LINEAR,MEMPERM_READWRITE)))return 0;
    detail.base=base;detail.size=size;detail.used=0;
    return size;
}
void native_detail_release(void){
    if(!detail.base)return;
    u32 ignored;
    if(R_SUCCEEDED(svcControlMemory(&ignored,detail.base,0,detail.size,MEMOP_FREE,0)))
        memset(&detail,0,sizeof detail);
    else detail.used=0;
}
void native_world_texture_delete(C3D_Tex *tex){
    if((uintptr_t)tex->data-detail.base>=detail.size)C3D_TexDelete(tex);
}
bool native_texture_upgrade(FILE *file,C3D_Tex *tex,size_t bytes){
    // Keep room for streamed actors, animation pages and the second eye.
    // Never evict mandatory resources or the pose cache for a detail mip.
    const unsigned reserve=3u<<20,eye_reserve=1536u<<10;
    if(bytes<=sizeof(TextureHeader) || bytes>(2u<<20))return false;
    if(bytes<=detail.size-detail.used || linearSpaceFree()>=reserve+bytes)
        return read_texture(file,tex,1024,true,false,bytes,false);
    if(linearSpaceFree()<bytes+(1u<<20) || vramSpaceFree()<eye_reserve+bytes)return false;
    C3D_Tex staging;
    if(!read_texture(file,&staging,1024,true,false,bytes,false))return false;
    C3D_TexInitParams params={.width=staging.width,.height=staging.height,.format=staging.fmt,
        .maxLevel=staging.maxLevel,.type=GPU_TEX_2D,.onVram=true};
    bool ok=C3D_TexInitWithParams(tex,NULL,params);
    if(ok){
        // Level -1 copies the complete, already tiled mip chain.
        C3D_TexLoadImage(tex,staging.data,GPU_TEXFACE_2D,-1);
        tex->param=staging.param;
    }
    C3D_TexDelete(&staging);
    return ok;
}

// Blending two mip levels halves the texture rate. With two eyes to fill, that
// alone took large rooms from 11 to 22 ms of GPU time on a New 3DS.
static bool blend_mips=true;
void native_texture_blend_mips(bool blend){blend_mips=blend;}
void native_texture_bind(int unit,C3D_Tex *tex){
    // With one level there is nothing to blend, yet the GPU would read it twice.
    if(tex)C3D_TexSetFilterMipmap(tex,blend_mips && tex->maxLevel?GPU_LINEAR:GPU_NEAREST);
    C3D_TexBind(unit,tex);
}

// MAX5 cast files embed their weapon textures. Reuse a resident material
// only when its sampler, dimensions and every authored mip match.
bool native_texture_read_or_share(FILE *file,C3D_Tex *tex,const C3D_Tex *candidate,bool *shared){
    *shared=false;
    if(!candidate)return native_texture_read(file,tex);
    long start=ftell(file);
    TextureHeader h;
    if(start<0 || fread(&h,sizeof h,1,file)!=1)return false;
    unsigned wrap=h.clamp?GPU_CLAMP_TO_EDGE:GPU_REPEAT;
    unsigned mask=GPU_TEXTURE_WRAP_S(3)|GPU_TEXTURE_WRAP_T(3);
    if(!h.reserved && h.clamp<=1 && h.width==candidate->width && h.height==candidate->height &&
       h.format==candidate->fmt && h.max_level==candidate->maxLevel &&
       (candidate->param&mask)==(GPU_TEXTURE_WRAP_S(wrap)|GPU_TEXTURE_WRAP_T(wrap))){
        size_t bytes=C3D_TexCalcTotalSize(candidate->size,h.max_level);
        uint8_t block[1024];
        for(size_t offset=0;offset<bytes;){
            size_t n=bytes-offset<sizeof block?bytes-offset:sizeof block;
            if(fread(block,1,n,file)!=n)return false;
            if(memcmp(block,(const uint8_t*)candidate->data+offset,n))break;
            offset+=n;
            if(offset==bytes){*tex=*candidate;*shared=true;return true;}
        }
    }
    return fseek(file,start,SEEK_SET)==0 && native_texture_read(file,tex);
}
