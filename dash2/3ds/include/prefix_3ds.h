#ifndef ELYSIUM_3DS_PREFIX_H
#define ELYSIUM_3DS_PREFIX_H

/* On arm-none-eabi (newlib ILP32), <stdint.h> defines int32_t/uint32_t as
 * long/unsigned long, whereas Elysium's PS1 C headers mix int/unsigned int
 * with int32_t/uint32_t (assuming LP64/LLP64 where int32_t is int).
 * Aliasing int32_t/uint32_t to int/unsigned int after pulling in <stdint.h>
 * matches the exact 32-bit ARM ABI while keeping all 1,874 C files clean. */
#include <stddef.h>
#include <stdint.h>

typedef int elysium_i32_t;
typedef unsigned int elysium_u32_t;
#define int32_t elysium_i32_t
#define uint32_t elysium_u32_t

#endif
