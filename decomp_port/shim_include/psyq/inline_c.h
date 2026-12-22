#ifndef PSYQ_INLINE_C_H
#define PSYQ_INLINE_C_H

#include_next "psyq/libgte.h"
#include <stdint.h>

/* C GTE runtime backing all PsyQ inline_c.h macros */
void gte_c_SetRotMatrix(const void *m);
void gte_c_SetTransMatrix(const void *m);
void gte_c_SetTransVector(const void *v);
void gte_c_ldv0(const void *v);
void gte_c_ldv3c(const void *v);
void gte_c_ldv3(const void *v0, const void *v1, const void *v2);
void gte_c_ldVXY0(uint32_t v);
void gte_c_ldVZ0(int32_t v);
void gte_c_ldVXY1(uint32_t v);
void gte_c_ldVZ1(int32_t v);
void gte_c_ldVXY2(uint32_t v);
void gte_c_ldVZ2(int32_t v);
void gte_c_ldrgb(const void *c);
void gte_c_lddp(int32_t p);
void gte_c_ldclmv(const void *mcol);
void gte_c_stclmv(void *mcol);
void gte_c_ldsxy3(const void *p0, const void *p1, const void *p2);
void gte_c_ldSXY012(uint32_t s0, uint32_t s1, uint32_t s2);
void gte_c_ldsz3(int32_t z1, int32_t z2, int32_t z3);
void gte_c_ldsz4(int32_t z0, int32_t z1, int32_t z2, int32_t z3);

void gte_c_rtps(void);
void gte_c_rtpt(void);
void gte_c_rt(void);
void gte_c_rtv0(void);
void gte_c_rtir(void);
void gte_c_dpcs(void);
void gte_c_nclip(void);
void gte_c_avsz3(void);
void gte_c_avsz4(void);

void gte_c_stlvnl(void *v);
void gte_c_stsxy(void *p);
void gte_c_stsxy0(void *p);
void gte_c_stsxy1(void *p);
void gte_c_stsxy3c(void *p);
void gte_c_stsxy3(void *p0, void *p1, void *p2);
void gte_c_stsxy3_ft3(void *p);
void gte_c_stsxy3_gt3(void *p);
void gte_c_stsz3(void *z1, void *z2, void *z3);
void gte_c_stsz4(void *z0, void *z1, void *z2, void *z3);
void gte_c_stsz3c(void *z);
void gte_c_stszotz(void *p);
void gte_c_stotz(void *p);
void gte_c_stopz(void *p);
void gte_c_stdp(void *p);
void gte_c_strgb(void *c);
uint16_t gte_c_getSZ1(void);
uint16_t gte_c_getSZ2(void);
uint16_t gte_c_getSZ3(void);
int32_t  gte_c_getOPZ(void);

#define gte_SetRotMatrix(r0)    gte_c_SetRotMatrix(r0)
#define gte_SetTransMatrix(r0)  gte_c_SetTransMatrix(r0)
#define gte_SetTransVector(r0)  gte_c_SetTransVector(r0)
#define gte_ldv0(r0)            gte_c_ldv0(r0)
#define gte_ldv3c(r0)           gte_c_ldv3c(r0)
#define gte_ldv3(r0, r1, r2)    gte_c_ldv3(r0, r1, r2)
#define gte_ldVXY0(r0)          gte_c_ldVXY0((uint32_t)(r0))
#define gte_ldVZ0(r0)           gte_c_ldVZ0((int32_t)(r0))
#define gte_ldVXY1(r0)          gte_c_ldVXY1((uint32_t)(r0))
#define gte_ldVZ1(r0)           gte_c_ldVZ1((int32_t)(r0))
#define gte_ldVXY2(r0)          gte_c_ldVXY2((uint32_t)(r0))
#define gte_ldVZ2(r0)           gte_c_ldVZ2((int32_t)(r0))
#define gte_ldrgb(r0)           gte_c_ldrgb(r0)
#define gte_lddp(r0)            gte_c_lddp((int32_t)(r0))
#define gte_ldclmv(r0)          gte_c_ldclmv(r0)
#define gte_stclmv(r0)          gte_c_stclmv(r0)
#define gte_ldsxy3(r0, r1, r2)  gte_c_ldsxy3(r0, r1, r2)
#define gte_ldSXY012(r0,r1,r2)  gte_c_ldSXY012((uint32_t)(r0), (uint32_t)(r1), (uint32_t)(r2))
#define gte_ldsz3(r0, r1, r2)   gte_c_ldsz3((int32_t)(r0), (int32_t)(r1), (int32_t)(r2))
#define gte_ldsz4(r0,r1,r2,r3)  gte_c_ldsz4((int32_t)(r0), (int32_t)(r1), (int32_t)(r2), (int32_t)(r3))

#define gte_nop()               ((void)0)
#define gte_rtps()              gte_c_rtps()
#define gte_rtps_b()            gte_c_rtps()
#define gte_rtpt()              gte_c_rtpt()
#define gte_rtpt_b()            gte_c_rtpt()
#define gte_rt()                gte_c_rt()
#define gte_rt_b()              gte_c_rt()
#define gte_rtv0()              gte_c_rtv0()
#define gte_rtir()              gte_c_rtir()
#define gte_dpcs()              gte_c_dpcs()
#define gte_dpcs_b()            gte_c_dpcs()
#define gte_nclip()             gte_c_nclip()
#define gte_nclip_b()           gte_c_nclip()
#define gte_avsz3()             gte_c_avsz3()
#define gte_avsz3_b()           gte_c_avsz3()
#define gte_avsz4()             gte_c_avsz4()
#define gte_avsz4_b()           gte_c_avsz4()

#define gte_stlvnl(r0)          gte_c_stlvnl(r0)
#define gte_stsxy(r0)           gte_c_stsxy(r0)
#define gte_stsxy0(r0)          gte_c_stsxy0(r0)
#define gte_stsxy1(r0)          gte_c_stsxy1(r0)
#define gte_stsxy3c(r0)         gte_c_stsxy3c(r0)
#define gte_stsxy3(r0, r1, r2)  gte_c_stsxy3(r0, r1, r2)
#define gte_stsxy3_ft3(r0)      gte_c_stsxy3_ft3(r0)
#define gte_stsxy3_ft4(r0)      gte_c_stsxy3_ft3(r0)
#define gte_stsxy3_g3(r0)       gte_c_stsxy3_ft3(r0)
#define gte_stsxy3_g4(r0)       gte_c_stsxy3_ft3(r0)
#define gte_stsxy3_gt3(r0)      gte_c_stsxy3_gt3(r0)
#define gte_stsxy3_gt4(r0)      gte_c_stsxy3_gt3(r0)
#define gte_stsz3(r0, r1, r2)   gte_c_stsz3(r0, r1, r2)
#define gte_stsz4(r0,r1,r2,r3)  gte_c_stsz4(r0, r1, r2, r3)
#define gte_stsz3c(r0)          gte_c_stsz3c(r0)
#define gte_stszotz(r0)         gte_c_stszotz(r0)
#define gte_stotz(r0)           gte_c_stotz(r0)
#define gte_stopz(r0)           gte_c_stopz(r0)
#define gte_stdp(r0)            gte_c_stdp(r0)
#define gte_strgb(r0)           gte_c_strgb(r0)
#define gte_getSZ1(r0)          ((r0) = gte_c_getSZ1())
#define gte_getSZ2(r0)          ((r0) = gte_c_getSZ2())
#define gte_getSZ3(r0)          ((r0) = gte_c_getSZ3())

#define gte_MulMatrix0(r1, r2, r3) \
    do { \
        gte_SetRotMatrix(r1); \
        gte_ldclmv(r2); gte_rtir(); gte_stclmv(r3); \
        gte_ldclmv((char *)(r2) + 2); gte_rtir(); gte_stclmv((char *)(r3) + 2); \
        gte_ldclmv((char *)(r2) + 4); gte_rtir(); gte_stclmv((char *)(r3) + 4); \
    } while (0)

#endif /* PSYQ_INLINE_C_H */
