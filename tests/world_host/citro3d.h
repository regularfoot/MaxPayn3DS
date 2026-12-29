// CPU matrix implementation; GPU calls are unused in collision-only tests.
#ifndef AUDIT_CITRO3D_H
#define AUDIT_CITRO3D_H
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <math.h>
#include <string.h>
typedef struct {float x,y,z,w;} C3D_FVec;
typedef struct {C3D_FVec r[4];} C3D_Mtx;
typedef struct {unsigned width,height,fmt;void*data;size_t size;unsigned maxLevel;} C3D_Tex;
typedef struct {int unused;} C3D_BufInfo,C3D_AttrInfo,C3D_TexEnv,C3D_FogLut;
typedef unsigned GPU_TESTFUNC;
enum{GPU_ALWAYS,GPU_EQUAL,GPU_GREATER,GPU_LEQUAL,GPU_GEQUAL,GPU_CULL_NONE,GPU_CULL_FRONT_CCW,GPU_BLEND_ADD,GPU_SRC_ALPHA,GPU_ONE_MINUS_SRC_ALPHA,GPU_ONE,GPU_ZERO,GPU_STENCIL_KEEP,GPU_STENCIL_REPLACE,GPU_TRIANGLES,GPU_VERTEX_SHADER,GPU_WRITE_ALL,GPU_WRITE_COLOR,GPU_LOGICOP_COPY,GPU_SCISSOR_DISABLE,GPU_SCISSOR_NORMAL,C3D_UNSIGNED_SHORT};
typedef struct {unsigned width,height;} C3D_FrameBuf;
static inline C3D_FrameBuf*C3D_GetFrameBuf(void){static C3D_FrameBuf f={240,400};return &f;}
enum{GPU_RGBA8=0,GPU_RGB8=1,GPU_RGB565=3,GPU_RGBA4=4};
static inline C3D_FVec FVec4_New(float x,float y,float z,float w){return(C3D_FVec){x,y,z,w};}
static inline C3D_FVec FVec3_New(float x,float y,float z){return FVec4_New(x,y,z,0);}
static inline C3D_FVec FVec4_Add(C3D_FVec a,C3D_FVec b){return FVec4_New(a.x+b.x,a.y+b.y,a.z+b.z,a.w+b.w);}
static inline C3D_FVec FVec4_Subtract(C3D_FVec a,C3D_FVec b){return FVec4_New(a.x-b.x,a.y-b.y,a.z-b.z,a.w-b.w);}
static inline C3D_FVec FVec4_Scale(C3D_FVec a,float s){return FVec4_New(a.x*s,a.y*s,a.z*s,a.w*s);}
#define FVec3_Add FVec4_Add
#define FVec3_Subtract FVec4_Subtract
#define FVec3_Scale FVec4_Scale
static inline float FVec3_Dot(C3D_FVec a,C3D_FVec b){return a.x*b.x+a.y*b.y+a.z*b.z;}
static inline float FVec3_Magnitude(C3D_FVec a){return sqrtf(FVec3_Dot(a,a));}
static inline C3D_FVec FVec3_Cross(C3D_FVec a,C3D_FVec b){return FVec3_New(a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x);}
static inline void Mtx_Identity(C3D_Mtx*m){memset(m,0,sizeof*m);m->r[0].x=m->r[1].y=m->r[2].z=m->r[3].w=1;}
static inline C3D_FVec Mtx_MultiplyFVec4(const C3D_Mtx*m,C3D_FVec v){const float*a=(const float*)m;float b[4]={v.x,v.y,v.z,v.w},r[4]={0};for(unsigned i=0;i<4;i++)for(unsigned j=0;j<4;j++)r[i]+=a[4*i+j]*b[j];return FVec4_New(r[0],r[1],r[2],r[3]);}
static inline C3D_FVec Mtx_MultiplyFVecH(const C3D_Mtx*m,C3D_FVec v){v.w=1;return Mtx_MultiplyFVec4(m,v);}
static inline void Mtx_Multiply(C3D_Mtx*out,const C3D_Mtx*a,const C3D_Mtx*b){C3D_Mtx c;float*r=(float*)&c;const float*x=(const float*)a,*y=(const float*)b;for(unsigned i=0;i<4;i++)for(unsigned j=0;j<4;j++){r[i*4+j]=0;for(unsigned k=0;k<4;k++)r[i*4+j]+=x[i*4+k]*y[k*4+j];}*out=c;}
static inline float Mtx_Inverse(C3D_Mtx*m){double a[4][8];const float*v=(float*)m;double det=1;for(unsigned i=0;i<4;i++)for(unsigned j=0;j<8;j++)a[i][j]=j<4?v[i*4+j]:j==i+4;for(unsigned c=0;c<4;c++){unsigned p=c;for(unsigned r=c+1;r<4;r++)if(fabs(a[r][c])>fabs(a[p][c]))p=r;if(fabs(a[p][c])<1e-12)return 0;if(p!=c){for(unsigned j=0;j<8;j++){double q=a[p][j];a[p][j]=a[c][j];a[c][j]=q;}det=-det;}double d=a[c][c];det*=d;for(unsigned j=0;j<8;j++)a[c][j]/=d;for(unsigned r=0;r<4;r++)if(r!=c){double f=a[r][c];for(unsigned j=0;j<8;j++)a[r][j]-=f*a[c][j];}}float*out=(float*)m;for(unsigned i=0;i<4;i++)for(unsigned j=0;j<4;j++)out[i*4+j]=a[i][j+4];return det;}
static inline void BufInfo_Init(C3D_BufInfo*b){(void)b;}
static inline int BufInfo_Add(C3D_BufInfo*b,const void*v,unsigned a,unsigned c,unsigned d){(void)b;(void)v;(void)a;(void)c;(void)d;return 0;}
#define GPUCMD_AddWrite(...) ((void)0)
#define GX_TextureCopy(...) ((void)0)
#define C3D_TexCalcTotalSize(size,levels) ((size)+0*(levels))
#define C3D_TexDelete(...) ((void)0)
#define C3D_TexSetLodBias(...) ((void)0)
#define C3D_SetBufInfo(...) ((void)0)
#define C3D_TexBind(...) ((void)0)
#define C3D_DepthMap(...) ((void)0)
#define C3D_DepthTest(...) ((void)0)
#define C3D_DrawArrays(...) ((void)0)
#define C3D_DrawElements(...) ((void)0)
#define C3D_SetScissor(...) ((void)0)
#define C3D_SyncTextureCopy(...) ((void)0)
#define C3D_FVUnifMtx4x4(...) ((void)0)
#define C3D_StencilTest(...) ((void)0)
#define C3D_StencilOp(...) ((void)0)
#define C3D_CullFace(...) ((void)0)
#define C3D_ColorLogicOp(...) ((void)0)
#define C3D_AlphaBlend(...) ((void)0)
#define C3D_AlphaTest(...) ((void)0)
#define C3D_FogLutBind(...) ((void)0)
#endif
