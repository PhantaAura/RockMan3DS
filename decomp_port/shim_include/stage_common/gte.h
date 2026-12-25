#ifndef STAGE_COMMON_GTE_H
#define STAGE_COMMON_GTE_H

/* Declare the C GTE runtime entry points directly without pulling in psyq/libgte.h
 * (stage_common/stage.h defines its own STCOM_MATRIX / STCOM_SVECTOR types). */
#include <stdint.h>

void *psx_translate_ptr(uint32_t psx_addr);
void gte_c_SetRotMatrix(const void *m);
void gte_c_SetTransMatrix(const void *m);
void gte_c_ldv0(const void *v);
void gte_c_rt(void);
void gte_c_stlvnl(void *v);
void gte_c_rtps(void);
void gte_c_stsxy(void *p);

#define STCOM_GTE_SET_MATRIX(p) do { const void *_mp = psx_translate_ptr((uint32_t)(uintptr_t)(p)); gte_c_SetRotMatrix(_mp); gte_c_SetTransMatrix(_mp); } while (0)
#define STCOM_GTE_LDV0(p)       gte_c_ldv0((const void *)(p))
#define STCOM_GTE_RTV0TR()      gte_c_rt()
#define STCOM_GTE_STLVNL(p)     gte_c_stlvnl((void *)(p))
#define STCOM_GTE_RTPS()        gte_c_rtps()
#define STCOM_GTE_STSXY(p)      gte_c_stsxy((void *)(p))

#endif /* STAGE_COMMON_GTE_H */
