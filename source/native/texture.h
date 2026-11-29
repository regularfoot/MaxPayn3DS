#ifndef MP_NATIVE_TEXTURE_H
#define MP_NATIVE_TEXTURE_H
#include <citro3d.h>
#include <stdio.h>

void *native_asset_alloc(size_t bytes);
bool native_texture_read(FILE *file,C3D_Tex *tex);
bool native_texture_read_skin(FILE *file,C3D_Tex *tex);
bool native_texture_read_or_share(FILE *file,C3D_Tex *tex,const C3D_Tex *candidate,bool *shared);
bool native_texture_read_limit(FILE *file,C3D_Tex *tex,unsigned limit);
#endif
