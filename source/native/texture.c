#include "texture.h"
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

static bool read_texture(FILE *file,C3D_Tex *tex,unsigned limit,bool require_limit,bool clothing) {
    TextureHeader h;
    if (fread(&h,sizeof h,1,file)!=1 || !valid_size(h.width) || !valid_size(h.height) ||
        (h.format!=GPU_RGBA8 && h.format!=GPU_RGB8 && h.format!=GPU_RGB565 && h.format!=GPU_RGBA4) || h.clamp>1 || h.reserved ||
        h.max_level>C3D_TexCalcMaxLevel(h.width,h.height)) return false;
    unsigned bytes_per_texel=h.format==GPU_RGBA8?4:h.format==GPU_RGB8?3:2;
    for(;;){
        size_t top=(size_t)h.width*h.height*bytes_per_texel;
        bool optional=clothing && (h.width>128 || h.height>128) && h.max_level;
        bool fits=h.width<=limit && h.height<=limit;
        if(!h.max_level && !fits && require_limit)return false;
        size_t required=C3D_TexCalcTotalSize(top,h.max_level)+3u*1024*1024;
        if(optional && fits)pose_bank_reserve_texture(linearSpaceFree(),required);
        if((fits || !h.max_level) && (!optional || required<=linearSpaceFree())){
            C3D_TexInitParams params={.width=h.width,.height=h.height,.format=h.format,
                                      .maxLevel=h.max_level,.type=GPU_TEX_2D};
            if(C3D_TexInitWithParams(tex,NULL,params))break;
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
        C3D_TexDelete(tex);
        return false;
    }
    C3D_TexFlush(tex);
    C3D_TexSetFilter(tex,GPU_LINEAR,GPU_LINEAR);
    C3D_TexSetFilterMipmap(tex,GPU_LINEAR);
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
    return read_texture(file,tex,enhanced_console()?1024:128,true,false);
}
bool native_texture_read_skin(FILE *file,C3D_Tex *tex){
    return read_texture(file,tex,enhanced_console()?512:256,true,true);
}
bool native_texture_read_limit(FILE *file,C3D_Tex *tex,unsigned limit){
    return read_texture(file,tex,limit,false,false);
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
