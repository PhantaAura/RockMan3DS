#ifndef COMMON_H
#define COMMON_H
#include "include_asm.h"
#include <stdint.h>

/* When libctru <3ds.h> is included first in 3DS runtime shims, s8/u8/s16/u16/s32/u32
 * are already typedef'd in <3ds/types.h> (which defines BIT(n)). */
#ifndef BIT
typedef signed char s8;
typedef unsigned char u8;
typedef signed short s16;
typedef unsigned short u16;
typedef signed int s32;
typedef unsigned int u32;
#endif

typedef unsigned char uint8;
typedef signed char sint8;
typedef unsigned short uint16;
typedef signed short sint16;
typedef unsigned int uint32;
typedef signed int sint32;

typedef unsigned char u_char;
typedef unsigned short u_short;
typedef unsigned int u_int;
typedef unsigned long u_long;

#ifndef NULL
#define NULL ((void *)0)
#endif

#endif /* COMMON_H */
