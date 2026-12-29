#include "3ds.h"
#include "citro3d.h"
#include "texture.h"
#include "ui.h"
#include "world_depth.h"
WorldDepth world_depth={.near_clip=.08f,.far_clip=1000};
size_t native_detail_reserve(size_t bytes){return bytes;}
void native_detail_release(void){}
void native_world_texture_delete(C3D_Tex*t){(void)t;}
bool native_texture_upgrade(FILE*f,C3D_Tex*t,size_t bytes){(void)bytes;return native_texture_read_limit(f,t,1024,false);}
void* native_asset_alloc(size_t n){return malloc(n);}
bool native_texture_read_limit(FILE*f,C3D_Tex*t,unsigned limit,bool relight){(void)relight;(void)limit;struct{uint16_t w,h;uint8_t fmt,mip,clamp,reserved;}h;if(fread(&h,sizeof h,1,f)!=1)return false;unsigned bpp=h.fmt==0?4:h.fmt==1?3:2;long bytes=0;for(unsigned i=0;i<=h.mip;i++)bytes+=(h.w>>i)*(h.h>>i)*bpp;*t=(C3D_Tex){.width=h.w,.height=h.h,.fmt=h.fmt};return fseek(f,bytes,SEEK_CUR)==0;}
bool native_texture_read(FILE*f,C3D_Tex*t){return native_texture_read_limit(f,t,1024,false);}
bool native_texture_to_vram(C3D_Tex*t,size_t keep){(void)t;(void)keep;return false;}
void ui_loading_progress(unsigned p){(void)p;}
void alpha_close(void){}
