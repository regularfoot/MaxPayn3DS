#ifndef AUDIT_3DS_H
#define AUDIT_3DS_H
#include <stdint.h>
#include <stdlib.h>
#include <stdbool.h>
typedef uint64_t u64;
typedef uint32_t u32;
#define SYSCLOCK_ARM11 268123480
static inline void*linearAlloc(size_t n){return malloc(n);}
static inline void linearFree(void*p){free(p);}
static inline void*vramAlloc(size_t n){(void)n;return NULL;}
static inline void vramFree(void*p){(void)p;}
static inline size_t vramSpaceFree(void){return 0;}
static inline void GSPGPU_FlushDataCache(void*p,size_t n){(void)p;(void)n;}
static inline u64 svcGetSystemTick(void){return 0;}
#endif
