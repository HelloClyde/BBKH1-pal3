/* Source-level compatibility types only; no 9588 firmware addresses. */
#ifndef H1PAL3_BDA_TYPES_H
#define H1PAL3_BDA_TYPES_H
#include <stdint.h>
typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef int16_t s16;
typedef int32_t s32;
typedef unsigned int bda_size_t;
typedef void *bda_handle_t;
typedef int (*bda_wndproc_t)(bda_handle_t, u32, u32, u32);
#endif
