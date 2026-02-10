#ifndef TINYRT_BASE_H
#define TINYRT_BASE_H

#include <stdio.h>
#include <stdint.h>

typedef uint8_t  u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;
typedef int8_t   s8;
typedef int16_t  s16;
typedef int32_t  s32;
typedef int64_t  s64;
typedef s8       b8;
typedef s16      b16;
typedef s32      b32;
typedef s64      b64;
typedef float    f32;
typedef double   f64;

#define ARRAYSZ(a) sizeof(a) / sizeof(a[0])

#define Glue_(A,B) A##B
#define Glue(A,B) Glue_(A,B)
#define StaticAssert(C, ID) static u_char Glue(ID, __LINE__)[(C)?1:-1]

#define AlignPow2(A,B) (((A) + (B) - 1) & ~((B) - 1))

#endif