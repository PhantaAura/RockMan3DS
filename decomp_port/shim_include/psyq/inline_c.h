#ifndef PSYQ_INLINE_C_H
#define PSYQ_INLINE_C_H

#include_next "psyq/libgte.h"
#include <stdint.h>

#ifndef PSX_GTE_STRUCT_DEFINED
#define PSX_GTE_STRUCT_DEFINED
typedef struct {
    int16_t rt[3][3];
    int32_t tr[3];
    int16_t llm[3][3];
    int32_t bk[3];
    int16_t lcm[3][3];
    int32_t fc[3];
    int32_t ofx, ofy; /* 16.16 fixed */
    uint16_t h;
    int16_t dqa;
    int32_t dqb;
    int16_t zsf3, zsf4;

    int16_t v[3][3];
    uint8_t rgbc[4];
    uint16_t otz;
    int16_t ir0;
    int16_t ir[3];
    int16_t sxy[3][2]; /* [0]=SXY0, [1]=SXY1, [2]=SXY2 */
    uint16_t sz[4];    /* [0]=SZ0 .. [3]=SZ3 */
    uint8_t rgb_fifo[3][4];
    int32_t mac0;
    int32_t mac[3];
} PsxGte;

extern PsxGte g_psx_gte;
#endif

/* Non-inline C GTE runtime symbols (retained in psx_gte.c for ABI compatibility) */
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

/* --- Hot-path inline GTE helpers (eliminates ~40k+ cross-TU calls/frame on Old 3DS) --- */
static __inline__ int32_t gte_inl_clamp64(int64_t v, int32_t lo, int32_t hi) {
    if (v < lo) return lo;
    if (v > hi) return hi;
    return (int32_t)v;
}

static __inline__ int32_t gte_inl_clamp32(int32_t v, int32_t lo, int32_t hi) {
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

static __inline__ uint32_t gte_inl_pack_xy(int16_t x, int16_t y) {
    return ((uint32_t)(uint16_t)y << 16) | (uint32_t)(uint16_t)x;
}

static __inline__ void gte_inl_SetRotMatrix(const void *m) {
    if (m) __builtin_memcpy(g_psx_gte.rt, ((const MATRIX *)m)->m, sizeof(g_psx_gte.rt));
}

static __inline__ void gte_inl_SetTransMatrix(const void *m) {
    if (m) {
        const MATRIX *mm = (const MATRIX *)m;
        g_psx_gte.tr[0] = (int32_t)mm->t[0];
        g_psx_gte.tr[1] = (int32_t)mm->t[1];
        g_psx_gte.tr[2] = (int32_t)mm->t[2];
    }
}

static __inline__ void gte_inl_SetTransVector(const void *v) {
    if (v) {
        const VECTOR *vv = (const VECTOR *)v;
        g_psx_gte.tr[0] = (int32_t)vv->vx;
        g_psx_gte.tr[1] = (int32_t)vv->vy;
        g_psx_gte.tr[2] = (int32_t)vv->vz;
    }
}

static __inline__ void gte_inl_ldv0(const void *v) {
    const SVECTOR *s = (const SVECTOR *)v;
    g_psx_gte.v[0][0] = s->vx;
    g_psx_gte.v[0][1] = s->vy;
    g_psx_gte.v[0][2] = s->vz;
}

static __inline__ void gte_inl_ldv3c(const void *v) {
    const SVECTOR *s = (const SVECTOR *)v;
    g_psx_gte.v[0][0] = s[0].vx; g_psx_gte.v[0][1] = s[0].vy; g_psx_gte.v[0][2] = s[0].vz;
    g_psx_gte.v[1][0] = s[1].vx; g_psx_gte.v[1][1] = s[1].vy; g_psx_gte.v[1][2] = s[1].vz;
    g_psx_gte.v[2][0] = s[2].vx; g_psx_gte.v[2][1] = s[2].vy; g_psx_gte.v[2][2] = s[2].vz;
}

static __inline__ void gte_inl_ldv3(const void *v0, const void *v1, const void *v2) {
    const SVECTOR *s0 = (const SVECTOR *)v0;
    const SVECTOR *s1 = (const SVECTOR *)v1;
    const SVECTOR *s2 = (const SVECTOR *)v2;
    g_psx_gte.v[0][0] = s0->vx; g_psx_gte.v[0][1] = s0->vy; g_psx_gte.v[0][2] = s0->vz;
    g_psx_gte.v[1][0] = s1->vx; g_psx_gte.v[1][1] = s1->vy; g_psx_gte.v[1][2] = s1->vz;
    g_psx_gte.v[2][0] = s2->vx; g_psx_gte.v[2][1] = s2->vy; g_psx_gte.v[2][2] = s2->vz;
}

static __inline__ void gte_inl_ldVXY0(uint32_t v) { g_psx_gte.v[0][0] = (int16_t)(v & 0xFFFFu); g_psx_gte.v[0][1] = (int16_t)(v >> 16); }
static __inline__ void gte_inl_ldVZ0(int32_t v)   { g_psx_gte.v[0][2] = (int16_t)v; }
static __inline__ void gte_inl_ldVXY1(uint32_t v) { g_psx_gte.v[1][0] = (int16_t)(v & 0xFFFFu); g_psx_gte.v[1][1] = (int16_t)(v >> 16); }
static __inline__ void gte_inl_ldVZ1(int32_t v)   { g_psx_gte.v[1][2] = (int16_t)v; }
static __inline__ void gte_inl_ldVXY2(uint32_t v) { g_psx_gte.v[2][0] = (int16_t)(v & 0xFFFFu); g_psx_gte.v[2][1] = (int16_t)(v >> 16); }
static __inline__ void gte_inl_ldVZ2(int32_t v)   { g_psx_gte.v[2][2] = (int16_t)v; }
static __inline__ void gte_inl_ldrgb(const void *c) { __builtin_memcpy(g_psx_gte.rgbc, c, 4); }
static __inline__ void gte_inl_lddp(int32_t p)      { g_psx_gte.ir0 = (int16_t)p; }

static __inline__ void gte_inl_ldclmv(const void *mcol) {
    const int16_t *p = (const int16_t *)mcol;
    g_psx_gte.ir[0] = p[0]; g_psx_gte.ir[1] = p[3]; g_psx_gte.ir[2] = p[6];
}

static __inline__ void gte_inl_stclmv(void *mcol) {
    int16_t *p = (int16_t *)mcol;
    p[0] = g_psx_gte.ir[0]; p[3] = g_psx_gte.ir[1]; p[6] = g_psx_gte.ir[2];
}

static __inline__ void gte_inl_ldSXY012(uint32_t s0, uint32_t s1, uint32_t s2) {
    g_psx_gte.sxy[0][0] = (int16_t)(s0 & 0xFFFFu); g_psx_gte.sxy[0][1] = (int16_t)(s0 >> 16);
    g_psx_gte.sxy[1][0] = (int16_t)(s1 & 0xFFFFu); g_psx_gte.sxy[1][1] = (int16_t)(s1 >> 16);
    g_psx_gte.sxy[2][0] = (int16_t)(s2 & 0xFFFFu); g_psx_gte.sxy[2][1] = (int16_t)(s2 >> 16);
}

static __inline__ void gte_inl_ldsxy3(const void *p0, const void *p1, const void *p2) {
    uint32_t w0, w1, w2;
    __builtin_memcpy(&w0, p0, 4); __builtin_memcpy(&w1, p1, 4); __builtin_memcpy(&w2, p2, 4);
    gte_inl_ldSXY012(w0, w1, w2);
}

static __inline__ void gte_inl_ldsz3(int32_t z1, int32_t z2, int32_t z3) {
    g_psx_gte.sz[1] = (uint16_t)z1; g_psx_gte.sz[2] = (uint16_t)z2; g_psx_gte.sz[3] = (uint16_t)z3;
}

static __inline__ void gte_inl_ldsz4(int32_t z0, int32_t z1, int32_t z2, int32_t z3) {
    g_psx_gte.sz[0] = (uint16_t)z0; g_psx_gte.sz[1] = (uint16_t)z1;
    g_psx_gte.sz[2] = (uint16_t)z2; g_psx_gte.sz[3] = (uint16_t)z3;
}

static __inline__ void gte_inl_rtps(void) {
    int32_t vx = g_psx_gte.v[0][0], vy = g_psx_gte.v[0][1], vz = g_psx_gte.v[0][2];
    int64_t x = ((int64_t)g_psx_gte.tr[0] << 12) + (int64_t)(int32_t)g_psx_gte.rt[0][0]*vx + (int64_t)(int32_t)g_psx_gte.rt[0][1]*vy + (int64_t)(int32_t)g_psx_gte.rt[0][2]*vz;
    int64_t y = ((int64_t)g_psx_gte.tr[1] << 12) + (int64_t)(int32_t)g_psx_gte.rt[1][0]*vx + (int64_t)(int32_t)g_psx_gte.rt[1][1]*vy + (int64_t)(int32_t)g_psx_gte.rt[1][2]*vz;
    int64_t z = ((int64_t)g_psx_gte.tr[2] << 12) + (int64_t)(int32_t)g_psx_gte.rt[2][0]*vx + (int64_t)(int32_t)g_psx_gte.rt[2][1]*vy + (int64_t)(int32_t)g_psx_gte.rt[2][2]*vz;

    int32_t mx = (int32_t)(x >> 12);
    int32_t my = (int32_t)(y >> 12);
    int32_t mz = (int32_t)(z >> 12);
    int32_t ir0 = gte_inl_clamp32(mx, -32768, 32767);
    int32_t ir1 = gte_inl_clamp32(my, -32768, 32767);
    int32_t ir2 = gte_inl_clamp32(mz, -32768, 32767);
    g_psx_gte.mac[0] = mx; g_psx_gte.mac[1] = my; g_psx_gte.mac[2] = mz;
    g_psx_gte.ir[0] = (int16_t)ir0; g_psx_gte.ir[1] = (int16_t)ir1; g_psx_gte.ir[2] = (int16_t)ir2;

    int32_t sz3 = gte_inl_clamp64(z >> 12, 0, 65535);
    g_psx_gte.sz[0] = g_psx_gte.sz[1];
    g_psx_gte.sz[1] = g_psx_gte.sz[2];
    g_psx_gte.sz[2] = g_psx_gte.sz[3];
    g_psx_gte.sz[3] = (uint16_t)sz3;

    uint32_t div = 0x1FFFFu;
    if ((uint32_t)sz3 > ((uint32_t)g_psx_gte.h >> 1)) {
        float fdiv = ((float)((uint32_t)g_psx_gte.h << 16) / (float)sz3) + 0.5f;
        div = (fdiv >= 131071.0f) ? 0x1FFFFu : (uint32_t)fdiv;
    }

    int32_t sx = gte_inl_clamp64(((int64_t)ir0 * (int64_t)(int32_t)div + g_psx_gte.ofx) >> 16, -1024, 1023);
    int32_t sy = gte_inl_clamp64(((int64_t)ir1 * (int64_t)(int32_t)div + g_psx_gte.ofy) >> 16, -1024, 1023);
    g_psx_gte.sxy[0][0] = g_psx_gte.sxy[1][0]; g_psx_gte.sxy[0][1] = g_psx_gte.sxy[1][1];
    g_psx_gte.sxy[1][0] = g_psx_gte.sxy[2][0]; g_psx_gte.sxy[1][1] = g_psx_gte.sxy[2][1];
    g_psx_gte.sxy[2][0] = (int16_t)sx;         g_psx_gte.sxy[2][1] = (int16_t)sy;

    int64_t mac0 = (int64_t)(int32_t)g_psx_gte.dqa * (int64_t)(int32_t)div + g_psx_gte.dqb;
    g_psx_gte.mac0 = (int32_t)mac0;
    g_psx_gte.ir0  = (int16_t)gte_inl_clamp64(mac0 >> 12, 0, 4096);
}

static __inline__ void gte_inl_rtpt(void) {
    int32_t r00 = g_psx_gte.rt[0][0], r01 = g_psx_gte.rt[0][1], r02 = g_psx_gte.rt[0][2];
    int32_t r10 = g_psx_gte.rt[1][0], r11 = g_psx_gte.rt[1][1], r12 = g_psx_gte.rt[1][2];
    int32_t r20 = g_psx_gte.rt[2][0], r21 = g_psx_gte.rt[2][1], r22 = g_psx_gte.rt[2][2];
    int64_t tx = (int64_t)g_psx_gte.tr[0] << 12;
    int64_t ty = (int64_t)g_psx_gte.tr[1] << 12;
    int64_t tz = (int64_t)g_psx_gte.tr[2] << 12;
    uint32_t h_half = (uint32_t)g_psx_gte.h >> 1;
    float fh = (float)((uint32_t)g_psx_gte.h << 16);
    int32_t ofx = g_psx_gte.ofx, ofy = g_psx_gte.ofy;
    int32_t mx = 0, my = 0, mz = 0, ir0 = 0, ir1 = 0, ir2 = 0;
    uint32_t last_div = 0x1FFFFu;
    int i;

    g_psx_gte.sz[0] = g_psx_gte.sz[3];
    for (i = 0; i < 3; i++) {
        int32_t vx = g_psx_gte.v[i][0], vy = g_psx_gte.v[i][1], vz = g_psx_gte.v[i][2];
        int64_t x = tx + (int64_t)r00*vx + (int64_t)r01*vy + (int64_t)r02*vz;
        int64_t y = ty + (int64_t)r10*vx + (int64_t)r11*vy + (int64_t)r12*vz;
        int64_t z = tz + (int64_t)r20*vx + (int64_t)r21*vy + (int64_t)r22*vz;
        mx = (int32_t)(x >> 12);
        my = (int32_t)(y >> 12);
        mz = (int32_t)(z >> 12);
        ir0 = gte_inl_clamp32(mx, -32768, 32767);
        ir1 = gte_inl_clamp32(my, -32768, 32767);
        ir2 = gte_inl_clamp32(mz, -32768, 32767);
        int32_t sz = gte_inl_clamp64(z >> 12, 0, 65535);
        g_psx_gte.sz[i + 1] = (uint16_t)sz;
        uint32_t div = 0x1FFFFu;
        if ((uint32_t)sz > h_half) {
            float fdiv = (fh / (float)sz) + 0.5f;
            div = (fdiv >= 131071.0f) ? 0x1FFFFu : (uint32_t)fdiv;
        }
        last_div = div;
        g_psx_gte.sxy[i][0] = (int16_t)gte_inl_clamp64(((int64_t)ir0 * (int64_t)(int32_t)div + ofx) >> 16, -1024, 1023);
        g_psx_gte.sxy[i][1] = (int16_t)gte_inl_clamp64(((int64_t)ir1 * (int64_t)(int32_t)div + ofy) >> 16, -1024, 1023);
    }
    g_psx_gte.mac[0] = mx; g_psx_gte.mac[1] = my; g_psx_gte.mac[2] = mz;
    g_psx_gte.ir[0] = (int16_t)ir0; g_psx_gte.ir[1] = (int16_t)ir1; g_psx_gte.ir[2] = (int16_t)ir2;
    {
        int64_t mac0 = (int64_t)(int32_t)g_psx_gte.dqa * (int64_t)(int32_t)last_div + g_psx_gte.dqb;
        g_psx_gte.mac0 = (int32_t)mac0;
        g_psx_gte.ir0  = (int16_t)gte_inl_clamp64(mac0 >> 12, 0, 4096);
    }
}

static __inline__ void gte_inl_mvmva_rt(int32_t vx, int32_t vy, int32_t vz, int use_tr) {
    int64_t tx = use_tr ? ((int64_t)g_psx_gte.tr[0] << 12) : 0;
    int64_t ty = use_tr ? ((int64_t)g_psx_gte.tr[1] << 12) : 0;
    int64_t tz = use_tr ? ((int64_t)g_psx_gte.tr[2] << 12) : 0;
    int32_t m0 = (int32_t)((tx + (int64_t)(int32_t)g_psx_gte.rt[0][0]*vx + (int64_t)(int32_t)g_psx_gte.rt[0][1]*vy + (int64_t)(int32_t)g_psx_gte.rt[0][2]*vz) >> 12);
    int32_t m1 = (int32_t)((ty + (int64_t)(int32_t)g_psx_gte.rt[1][0]*vx + (int64_t)(int32_t)g_psx_gte.rt[1][1]*vy + (int64_t)(int32_t)g_psx_gte.rt[1][2]*vz) >> 12);
    int32_t m2 = (int32_t)((tz + (int64_t)(int32_t)g_psx_gte.rt[2][0]*vx + (int64_t)(int32_t)g_psx_gte.rt[2][1]*vy + (int64_t)(int32_t)g_psx_gte.rt[2][2]*vz) >> 12);
    g_psx_gte.mac[0] = m0; g_psx_gte.mac[1] = m1; g_psx_gte.mac[2] = m2;
    g_psx_gte.ir[0] = (int16_t)gte_inl_clamp32(m0, -32768, 32767);
    g_psx_gte.ir[1] = (int16_t)gte_inl_clamp32(m1, -32768, 32767);
    g_psx_gte.ir[2] = (int16_t)gte_inl_clamp32(m2, -32768, 32767);
}

static __inline__ void gte_inl_nclip(void) {
    /* sxy is clamped to [-1024, 1023], so exact 2D cross product fits cleanly in int32_t */
    int32_t sx0 = g_psx_gte.sxy[0][0], sy0 = g_psx_gte.sxy[0][1];
    int32_t sx1 = g_psx_gte.sxy[1][0], sy1 = g_psx_gte.sxy[1][1];
    int32_t sx2 = g_psx_gte.sxy[2][0], sy2 = g_psx_gte.sxy[2][1];
    g_psx_gte.mac0 = (sx1 - sx0) * (sy2 - sy0) - (sx2 - sx0) * (sy1 - sy0);
}

static __inline__ void gte_inl_avsz3(void) {
    int32_t sum = (int32_t)g_psx_gte.sz[1] + (int32_t)g_psx_gte.sz[2] + (int32_t)g_psx_gte.sz[3];
    int64_t m = (int64_t)(int32_t)g_psx_gte.zsf3 * (int64_t)sum;
    g_psx_gte.mac0 = (int32_t)m;
    g_psx_gte.otz = (uint16_t)gte_inl_clamp64(m >> 12, 0, 65535);
}

static __inline__ void gte_inl_avsz4(void) {
    int32_t sum = (int32_t)g_psx_gte.sz[0] + (int32_t)g_psx_gte.sz[1] + (int32_t)g_psx_gte.sz[2] + (int32_t)g_psx_gte.sz[3];
    int64_t m = (int64_t)(int32_t)g_psx_gte.zsf4 * (int64_t)sum;
    g_psx_gte.mac0 = (int32_t)m;
    g_psx_gte.otz = (uint16_t)gte_inl_clamp64(m >> 12, 0, 65535);
}

static __inline__ void gte_inl_stlvnl(void *v) {
    int32_t *p = (int32_t *)v;
    p[0] = g_psx_gte.mac[0]; p[1] = g_psx_gte.mac[1]; p[2] = g_psx_gte.mac[2];
}

static __inline__ void gte_inl_stsxy(void *p)  { uint32_t w = gte_inl_pack_xy(g_psx_gte.sxy[2][0], g_psx_gte.sxy[2][1]); __builtin_memcpy(p, &w, 4); }
static __inline__ void gte_inl_stsxy0(void *p) { uint32_t w = gte_inl_pack_xy(g_psx_gte.sxy[0][0], g_psx_gte.sxy[0][1]); __builtin_memcpy(p, &w, 4); }
static __inline__ void gte_inl_stsxy1(void *p) { uint32_t w = gte_inl_pack_xy(g_psx_gte.sxy[1][0], g_psx_gte.sxy[1][1]); __builtin_memcpy(p, &w, 4); }

static __inline__ void gte_inl_stsxy3c(void *p) {
    uint32_t *d = (uint32_t *)p;
    d[0] = gte_inl_pack_xy(g_psx_gte.sxy[0][0], g_psx_gte.sxy[0][1]);
    d[1] = gte_inl_pack_xy(g_psx_gte.sxy[1][0], g_psx_gte.sxy[1][1]);
    d[2] = gte_inl_pack_xy(g_psx_gte.sxy[2][0], g_psx_gte.sxy[2][1]);
}

static __inline__ void gte_inl_stsxy3(void *p0, void *p1, void *p2) {
    gte_inl_stsxy0(p0); gte_inl_stsxy1(p1); gte_inl_stsxy(p2);
}

static __inline__ void gte_inl_stsxy3_ft3(void *p) {
    uint8_t *b = (uint8_t *)p;
    gte_inl_stsxy0(b + 8); gte_inl_stsxy1(b + 16); gte_inl_stsxy(b + 24);
}

static __inline__ void gte_inl_stsxy3_gt3(void *p) {
    uint8_t *b = (uint8_t *)p;
    gte_inl_stsxy0(b + 8); gte_inl_stsxy1(b + 20); gte_inl_stsxy(b + 32);
}

static __inline__ void gte_inl_stsz3(void *z1, void *z2, void *z3) {
    int32_t a = g_psx_gte.sz[1], b = g_psx_gte.sz[2], c = g_psx_gte.sz[3];
    __builtin_memcpy(z1, &a, 4); __builtin_memcpy(z2, &b, 4); __builtin_memcpy(z3, &c, 4);
}

static __inline__ void gte_inl_stsz4(void *z0, void *z1, void *z2, void *z3) {
    int32_t a = g_psx_gte.sz[0], b = g_psx_gte.sz[1], c = g_psx_gte.sz[2], d = g_psx_gte.sz[3];
    __builtin_memcpy(z0, &a, 4); __builtin_memcpy(z1, &b, 4); __builtin_memcpy(z2, &c, 4); __builtin_memcpy(z3, &d, 4);
}

static __inline__ void gte_inl_stsz3c(void *z) {
    int32_t *d = (int32_t *)z;
    d[0] = g_psx_gte.sz[1]; d[1] = g_psx_gte.sz[2]; d[2] = g_psx_gte.sz[3];
}

static __inline__ void gte_inl_stszotz(void *p) { int32_t v = (int32_t)(g_psx_gte.sz[3] >> 2); __builtin_memcpy(p, &v, 4); }
static __inline__ void gte_inl_stotz(void *p)   { int32_t v = (int32_t)g_psx_gte.otz; __builtin_memcpy(p, &v, 4); }
static __inline__ void gte_inl_stopz(void *p)   { int32_t v = g_psx_gte.mac0; __builtin_memcpy(p, &v, 4); }
static __inline__ void gte_inl_stdp(void *p)    { int32_t v = g_psx_gte.ir0; __builtin_memcpy(p, &v, 4); }
static __inline__ void gte_inl_strgb(void *c)   { __builtin_memcpy(c, g_psx_gte.rgb_fifo[2], 4); }

#define gte_SetRotMatrix(r0)    gte_inl_SetRotMatrix(r0)
#define gte_SetTransMatrix(r0)  gte_inl_SetTransMatrix(r0)
#define gte_SetTransVector(r0)  gte_inl_SetTransVector(r0)
#define gte_ldv0(r0)            gte_inl_ldv0(r0)
#define gte_ldv3c(r0)           gte_inl_ldv3c(r0)
#define gte_ldv3(r0, r1, r2)    gte_inl_ldv3(r0, r1, r2)
#define gte_ldVXY0(r0)          gte_inl_ldVXY0((uint32_t)(r0))
#define gte_ldVZ0(r0)           gte_inl_ldVZ0((int32_t)(r0))
#define gte_ldVXY1(r0)          gte_inl_ldVXY1((uint32_t)(r0))
#define gte_ldVZ1(r0)           gte_inl_ldVZ1((int32_t)(r0))
#define gte_ldVXY2(r0)          gte_inl_ldVXY2((uint32_t)(r0))
#define gte_ldVZ2(r0)           gte_inl_ldVZ2((int32_t)(r0))
#define gte_ldrgb(r0)           gte_inl_ldrgb(r0)
#define gte_lddp(r0)            gte_inl_lddp((int32_t)(r0))
#define gte_ldclmv(r0)          gte_inl_ldclmv(r0)
#define gte_stclmv(r0)          gte_inl_stclmv(r0)
#define gte_ldsxy3(r0, r1, r2)  gte_inl_ldsxy3(r0, r1, r2)
#define gte_ldSXY012(r0,r1,r2)  gte_inl_ldSXY012((uint32_t)(r0), (uint32_t)(r1), (uint32_t)(r2))
#define gte_ldsz3(r0, r1, r2)   gte_inl_ldsz3((int32_t)(r0), (int32_t)(r1), (int32_t)(r2))
#define gte_ldsz4(r0,r1,r2,r3)  gte_inl_ldsz4((int32_t)(r0), (int32_t)(r1), (int32_t)(r2), (int32_t)(r3))

#define gte_nop()               ((void)0)
#define gte_rtps()              gte_inl_rtps()
#define gte_rtps_b()            gte_inl_rtps()
#define gte_rtpt()              gte_inl_rtpt()
#define gte_rtpt_b()            gte_inl_rtpt()
#define gte_rt()                gte_inl_mvmva_rt(g_psx_gte.v[0][0], g_psx_gte.v[0][1], g_psx_gte.v[0][2], 1)
#define gte_rt_b()              gte_inl_mvmva_rt(g_psx_gte.v[0][0], g_psx_gte.v[0][1], g_psx_gte.v[0][2], 1)
#define gte_rtv0()              gte_inl_mvmva_rt(g_psx_gte.v[0][0], g_psx_gte.v[0][1], g_psx_gte.v[0][2], 0)
#define gte_rtir()              gte_inl_mvmva_rt(g_psx_gte.ir[0], g_psx_gte.ir[1], g_psx_gte.ir[2], 0)
#define gte_dpcs()              gte_c_dpcs()
#define gte_dpcs_b()            gte_c_dpcs()
#define gte_nclip()             gte_inl_nclip()
#define gte_nclip_b()           gte_inl_nclip()
#define gte_avsz3()             gte_inl_avsz3()
#define gte_avsz3_b()           gte_inl_avsz3()
#define gte_avsz4()             gte_inl_avsz4()
#define gte_avsz4_b()           gte_inl_avsz4()

#define gte_stlvnl(r0)          gte_inl_stlvnl(r0)
#define gte_stsxy(r0)           gte_inl_stsxy(r0)
#define gte_stsxy0(r0)          gte_inl_stsxy0(r0)
#define gte_stsxy1(r0)          gte_inl_stsxy1(r0)
#define gte_stsxy3c(r0)         gte_inl_stsxy3c(r0)
#define gte_stsxy3(r0, r1, r2)  gte_inl_stsxy3(r0, r1, r2)
#define gte_stsxy3_ft3(r0)      gte_inl_stsxy3_ft3(r0)
#define gte_stsxy3_ft4(r0)      gte_inl_stsxy3_ft3(r0)
#define gte_stsxy3_g3(r0)       gte_inl_stsxy3_ft3(r0)
#define gte_stsxy3_g4(r0)       gte_inl_stsxy3_ft3(r0)
#define gte_stsxy3_gt3(r0)      gte_inl_stsxy3_gt3(r0)
#define gte_stsxy3_gt4(r0)      gte_inl_stsxy3_gt3(r0)
#define gte_stsz3(r0, r1, r2)   gte_inl_stsz3(r0, r1, r2)
#define gte_stsz4(r0,r1,r2,r3)  gte_inl_stsz4(r0, r1, r2, r3)
#define gte_stsz3c(r0)          gte_inl_stsz3c(r0)
#define gte_stszotz(r0)         gte_inl_stszotz(r0)
#define gte_stotz(r0)           gte_inl_stotz(r0)
#define gte_stopz(r0)           gte_inl_stopz(r0)
#define gte_stdp(r0)            gte_inl_stdp(r0)
#define gte_strgb(r0)           gte_inl_strgb(r0)
#define gte_getSZ1(r0)          ((r0) = g_psx_gte.sz[1])
#define gte_getSZ2(r0)          ((r0) = g_psx_gte.sz[2])
#define gte_getSZ3(r0)          ((r0) = g_psx_gte.sz[3])

#define gte_MulMatrix0(r1, r2, r3) \
    do { \
        gte_SetRotMatrix(r1); \
        gte_ldclmv(r2); gte_rtir(); gte_stclmv(r3); \
        gte_ldclmv((char *)(r2) + 2); gte_rtir(); gte_stclmv((char *)(r3) + 2); \
        gte_ldclmv((char *)(r2) + 4); gte_rtir(); gte_stclmv((char *)(r3) + 4); \
    } while (0)

#endif /* PSYQ_INLINE_C_H */
