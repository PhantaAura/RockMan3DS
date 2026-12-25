#include "psyq/libgte.h"
#include "psyq/inline_c.h"
#include <math.h>
#include <stdint.h>
#include <string.h>

/* Compact, accurate fixed-point PS1 GTE state & libgte implementation. */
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

static PsxGte g_gte;
static int16_t g_sin_tab[4096];
static int g_sin_inited = 0;

static void init_sin_tab(void) {
    for (int i = 0; i < 4096; i++) {
        double rad = (double)i * (2.0 * 3.14159265358979323846 / 4096.0);
        g_sin_tab[i] = (int16_t)lround(sin(rad) * 4096.0);
    }
    g_sin_inited = 1;
}

static inline int32_t clamp_i32(int64_t v, int32_t lo, int32_t hi) {
    if (v < lo) return lo;
    if (v > hi) return hi;
    return (int32_t)v;
}

static inline uint32_t pack_xy(int16_t x, int16_t y) {
    return ((uint32_t)(uint16_t)y << 16) | (uint32_t)(uint16_t)x;
}

void InitGeom(void) {
    if (!g_sin_inited) init_sin_tab();
    memset(&g_gte, 0, sizeof(g_gte));
    g_gte.ofx = 0;
    g_gte.ofy = 0;
    g_gte.h = 1000;
    g_gte.zsf3 = 0x0155; /* 4096 / 12 = avg3 / 4 (exact PS1 OTZ scale) */
    g_gte.zsf4 = 0x0100; /* 4096 / 16 = avg4 / 4 (exact PS1 OTZ scale) */
    g_gte.dqa = -0x100;
    g_gte.dqb = 0x01400000;
}

void SetGeomOffset(long ofx, long ofy) {
    g_gte.ofx = (int32_t)(ofx << 16);
    g_gte.ofy = (int32_t)(ofy << 16);
}

void SetGeomScreen(long h) {
    g_gte.h = (uint16_t)h;
}

void SetFogNear(long a, long h) {
    if (a <= 0) a = 1;
    if (h <= 0) h = 1;
    /* Sony PsyQ SetFogNear(a, h): DQB = 0x01400000 (320 << 16), DQA = -(320 * a) / h.
     * Gives ir0 = 0 at z = a and ir0 = 4096 (100% fog) at z = 5 * a. */
    g_gte.dqa = (int16_t)clamp_i32((-(int64_t)320 * (int64_t)a) / (int64_t)h, -32768, 32767);
    g_gte.dqb = 0x01400000;
}

void SetFarColor(long rfc, long gfc, long bfc) {
    /* GTE RFC/GFC/BFC are 4.12 fixed-point (0..255 << 4). */
    g_gte.fc[0] = (int32_t)(rfc << 4);
    g_gte.fc[1] = (int32_t)(gfc << 4);
    g_gte.fc[2] = (int32_t)(bfc << 4);
}

void SetBackColor(long rbk, long gbk, long bbk) {
    /* GTE RBK/GBK/BBK are 4.12 fixed-point (0..255 << 4). */
    g_gte.bk[0] = (int32_t)(rbk << 4);
    g_gte.bk[1] = (int32_t)(gbk << 4);
    g_gte.bk[2] = (int32_t)(bbk << 4);
}

void SetColorMatrix(MATRIX *m) {
    if (m) memcpy(g_gte.lcm, m->m, sizeof(g_gte.lcm));
}

void SetLightMatrix(MATRIX *m) {
    if (m) memcpy(g_gte.llm, m->m, sizeof(g_gte.llm));
}

void SetRotMatrix(MATRIX *m) { gte_c_SetRotMatrix(m); }
void SetTransMatrix(MATRIX *m) { gte_c_SetTransMatrix(m); }

void gte_c_SetRotMatrix(const void *m) {
    if (!m) return;
    const MATRIX *mm = (const MATRIX *)m;
    memcpy(g_gte.rt, mm->m, sizeof(g_gte.rt));
}

void gte_c_SetTransMatrix(const void *m) {
    if (!m) return;
    const MATRIX *mm = (const MATRIX *)m;
    g_gte.tr[0] = (int32_t)mm->t[0];
    g_gte.tr[1] = (int32_t)mm->t[1];
    g_gte.tr[2] = (int32_t)mm->t[2];
}

void gte_c_SetTransVector(const void *v) {
    if (!v) return;
    const VECTOR *vv = (const VECTOR *)v;
    g_gte.tr[0] = (int32_t)vv->vx;
    g_gte.tr[1] = (int32_t)vv->vy;
    g_gte.tr[2] = (int32_t)vv->vz;
}

void gte_c_ldv0(const void *v) {
    const SVECTOR *s = (const SVECTOR *)v;
    g_gte.v[0][0] = s->vx; g_gte.v[0][1] = s->vy; g_gte.v[0][2] = s->vz;
}

void gte_c_ldv3c(const void *v) {
    const SVECTOR *s = (const SVECTOR *)v;
    for (int i = 0; i < 3; i++) {
        g_gte.v[i][0] = s[i].vx; g_gte.v[i][1] = s[i].vy; g_gte.v[i][2] = s[i].vz;
    }
}

void gte_c_ldv3(const void *v0, const void *v1, const void *v2) {
    const SVECTOR *s0 = (const SVECTOR *)v0;
    const SVECTOR *s1 = (const SVECTOR *)v1;
    const SVECTOR *s2 = (const SVECTOR *)v2;
    g_gte.v[0][0] = s0->vx; g_gte.v[0][1] = s0->vy; g_gte.v[0][2] = s0->vz;
    g_gte.v[1][0] = s1->vx; g_gte.v[1][1] = s1->vy; g_gte.v[1][2] = s1->vz;
    g_gte.v[2][0] = s2->vx; g_gte.v[2][1] = s2->vy; g_gte.v[2][2] = s2->vz;
}

void gte_c_ldVXY0(uint32_t v) { g_gte.v[0][0] = (int16_t)(v & 0xFFFF); g_gte.v[0][1] = (int16_t)(v >> 16); }
void gte_c_ldVZ0(int32_t v)   { g_gte.v[0][2] = (int16_t)v; }
void gte_c_ldVXY1(uint32_t v) { g_gte.v[1][0] = (int16_t)(v & 0xFFFF); g_gte.v[1][1] = (int16_t)(v >> 16); }
void gte_c_ldVZ1(int32_t v)   { g_gte.v[1][2] = (int16_t)v; }
void gte_c_ldVXY2(uint32_t v) { g_gte.v[2][0] = (int16_t)(v & 0xFFFF); g_gte.v[2][1] = (int16_t)(v >> 16); }
void gte_c_ldVZ2(int32_t v)   { g_gte.v[2][2] = (int16_t)v; }

void gte_c_ldrgb(const void *c) { memcpy(g_gte.rgbc, c, 4); }
void gte_c_lddp(int32_t p)      { g_gte.ir0 = (int16_t)p; }

void gte_c_ldclmv(const void *mcol) {
    const int16_t *p = (const int16_t *)mcol;
    g_gte.ir[0] = p[0];
    g_gte.ir[1] = p[3];
    g_gte.ir[2] = p[6];
}

void gte_c_stclmv(void *mcol) {
    int16_t *p = (int16_t *)mcol;
    p[0] = g_gte.ir[0];
    p[3] = g_gte.ir[1];
    p[6] = g_gte.ir[2];
}

void gte_c_ldsxy3(const void *p0, const void *p1, const void *p2) {
    uint32_t w0, w1, w2;
    memcpy(&w0, p0, 4); memcpy(&w1, p1, 4); memcpy(&w2, p2, 4);
    gte_c_ldSXY012(w0, w1, w2);
}

void gte_c_ldSXY012(uint32_t s0, uint32_t s1, uint32_t s2) {
    g_gte.sxy[0][0] = (int16_t)(s0 & 0xFFFF); g_gte.sxy[0][1] = (int16_t)(s0 >> 16);
    g_gte.sxy[1][0] = (int16_t)(s1 & 0xFFFF); g_gte.sxy[1][1] = (int16_t)(s1 >> 16);
    g_gte.sxy[2][0] = (int16_t)(s2 & 0xFFFF); g_gte.sxy[2][1] = (int16_t)(s2 >> 16);
}

void gte_c_ldsz3(int32_t z1, int32_t z2, int32_t z3) {
    g_gte.sz[1] = (uint16_t)z1; g_gte.sz[2] = (uint16_t)z2; g_gte.sz[3] = (uint16_t)z3;
}

void gte_c_ldsz4(int32_t z0, int32_t z1, int32_t z2, int32_t z3) {
    g_gte.sz[0] = (uint16_t)z0; g_gte.sz[1] = (uint16_t)z1;
    g_gte.sz[2] = (uint16_t)z2; g_gte.sz[3] = (uint16_t)z3;
}

static void gte_rtp_one(int idx, int calc_dp) {
    int64_t vx = g_gte.v[idx][0], vy = g_gte.v[idx][1], vz = g_gte.v[idx][2];
    int64_t x = ((int64_t)g_gte.tr[0] << 12) + g_gte.rt[0][0]*vx + g_gte.rt[0][1]*vy + g_gte.rt[0][2]*vz;
    int64_t y = ((int64_t)g_gte.tr[1] << 12) + g_gte.rt[1][0]*vx + g_gte.rt[1][1]*vy + g_gte.rt[1][2]*vz;
    int64_t z = ((int64_t)g_gte.tr[2] << 12) + g_gte.rt[2][0]*vx + g_gte.rt[2][1]*vy + g_gte.rt[2][2]*vz;

    g_gte.mac[0] = (int32_t)(x >> 12);
    g_gte.mac[1] = (int32_t)(y >> 12);
    g_gte.mac[2] = (int32_t)(z >> 12);
    g_gte.ir[0]  = (int16_t)clamp_i32(g_gte.mac[0], -32768, 32767);
    g_gte.ir[1]  = (int16_t)clamp_i32(g_gte.mac[1], -32768, 32767);
    g_gte.ir[2]  = (int16_t)clamp_i32(g_gte.mac[2], -32768, 32767);

    int32_t sz3 = clamp_i32(z >> 12, 0, 65535);
    g_gte.sz[0] = g_gte.sz[1];
    g_gte.sz[1] = g_gte.sz[2];
    g_gte.sz[2] = g_gte.sz[3];
    g_gte.sz[3] = (uint16_t)sz3;

    uint32_t div = 0x1FFFFu;
    if ((uint32_t)sz3 > ((uint32_t)g_gte.h >> 1)) {
        /* Single-precision VFPv2 hardware vdiv.f32 (24-bit mantissa > 17-bit GTE div, 10x faster than 64-bit soft-div!) */
        float fdiv = ((float)((uint32_t)g_gte.h << 16) / (float)sz3) + 0.5f;
        div = (fdiv >= 131071.0f) ? 0x1FFFFu : (uint32_t)fdiv;
    }

    int32_t sx = clamp_i32(((int64_t)g_gte.ir[0] * (int64_t)div + g_gte.ofx) >> 16, -1024, 1023);
    int32_t sy = clamp_i32(((int64_t)g_gte.ir[1] * (int64_t)div + g_gte.ofy) >> 16, -1024, 1023);

    g_gte.sxy[0][0] = g_gte.sxy[1][0]; g_gte.sxy[0][1] = g_gte.sxy[1][1];
    g_gte.sxy[1][0] = g_gte.sxy[2][0]; g_gte.sxy[1][1] = g_gte.sxy[2][1];
    g_gte.sxy[2][0] = (int16_t)sx;     g_gte.sxy[2][1] = (int16_t)sy;

    if (calc_dp) {
        int64_t mac0 = (int64_t)g_gte.dqa * (int64_t)div + g_gte.dqb;
        g_gte.mac0 = (int32_t)mac0;
        g_gte.ir0  = (int16_t)clamp_i32(mac0 >> 12, 0, 4096);
    }
}

void gte_c_rtps(void) { gte_rtp_one(0, 1); }
void gte_c_rtpt(void) { gte_rtp_one(0, 0); gte_rtp_one(1, 0); gte_rtp_one(2, 1); }

static void gte_mvmva_rt(int16_t vx, int16_t vy, int16_t vz, int use_tr) {
    int64_t tx = use_tr ? ((int64_t)g_gte.tr[0] << 12) : 0;
    int64_t ty = use_tr ? ((int64_t)g_gte.tr[1] << 12) : 0;
    int64_t tz = use_tr ? ((int64_t)g_gte.tr[2] << 12) : 0;
    g_gte.mac[0] = (int32_t)((tx + (int64_t)g_gte.rt[0][0]*vx + (int64_t)g_gte.rt[0][1]*vy + (int64_t)g_gte.rt[0][2]*vz) >> 12);
    g_gte.mac[1] = (int32_t)((ty + (int64_t)g_gte.rt[1][0]*vx + (int64_t)g_gte.rt[1][1]*vy + (int64_t)g_gte.rt[1][2]*vz) >> 12);
    g_gte.mac[2] = (int32_t)((tz + (int64_t)g_gte.rt[2][0]*vx + (int64_t)g_gte.rt[2][1]*vy + (int64_t)g_gte.rt[2][2]*vz) >> 12);
    g_gte.ir[0] = (int16_t)clamp_i32(g_gte.mac[0], -32768, 32767);
    g_gte.ir[1] = (int16_t)clamp_i32(g_gte.mac[1], -32768, 32767);
    g_gte.ir[2] = (int16_t)clamp_i32(g_gte.mac[2], -32768, 32767);
}

void gte_c_rt(void)   { gte_mvmva_rt(g_gte.v[0][0], g_gte.v[0][1], g_gte.v[0][2], 1); }
void gte_c_rtv0(void) { gte_mvmva_rt(g_gte.v[0][0], g_gte.v[0][1], g_gte.v[0][2], 0); }
void gte_c_rtir(void) { gte_mvmva_rt(g_gte.ir[0], g_gte.ir[1], g_gte.ir[2], 0); }

void gte_c_dpcs(void) {
    uint8_t out[4];
    for (int c = 0; c < 3; c++) {
        int64_t base = (int64_t)g_gte.rgbc[c] << 16;
        int64_t diff = ((int64_t)g_gte.fc[c] << 12) - base;
        int32_t ir = clamp_i32(diff >> 12, -32768, 32767);
        int64_t res = (base + (int64_t)g_gte.ir0 * ir) >> 12;
        g_gte.mac[c] = (int32_t)res;
        g_gte.ir[c] = (int16_t)clamp_i32(res, 0, 32767);
        out[c] = (uint8_t)clamp_i32(res >> 4, 0, 255);
    }
    out[3] = g_gte.rgbc[3];
    memcpy(g_gte.rgb_fifo[0], g_gte.rgb_fifo[1], 4);
    memcpy(g_gte.rgb_fifo[1], g_gte.rgb_fifo[2], 4);
    memcpy(g_gte.rgb_fifo[2], out, 4);
}

void gte_c_nclip(void) {
    int64_t sx0 = g_gte.sxy[0][0], sy0 = g_gte.sxy[0][1];
    int64_t sx1 = g_gte.sxy[1][0], sy1 = g_gte.sxy[1][1];
    int64_t sx2 = g_gte.sxy[2][0], sy2 = g_gte.sxy[2][1];
    g_gte.mac0 = (int32_t)(sx0*sy1 + sx1*sy2 + sx2*sy0 - sx0*sy2 - sx1*sy0 - sx2*sy1);
}

void gte_c_avsz3(void) {
    int64_t m = (int64_t)g_gte.zsf3 * ((int64_t)g_gte.sz[1] + g_gte.sz[2] + g_gte.sz[3]);
    g_gte.mac0 = (int32_t)m;
    g_gte.otz = (uint16_t)clamp_i32(m >> 12, 0, 65535);
}

void gte_c_avsz4(void) {
    int64_t m = (int64_t)g_gte.zsf4 * ((int64_t)g_gte.sz[0] + g_gte.sz[1] + g_gte.sz[2] + g_gte.sz[3]);
    g_gte.mac0 = (int32_t)m;
    g_gte.otz = (uint16_t)clamp_i32(m >> 12, 0, 65535);
}

void gte_c_stlvnl(void *v) {
    int32_t *p = (int32_t *)v;
    p[0] = g_gte.mac[0]; p[1] = g_gte.mac[1]; p[2] = g_gte.mac[2];
}

void gte_c_stsxy(void *p)  { uint32_t w = pack_xy(g_gte.sxy[2][0], g_gte.sxy[2][1]); memcpy(p, &w, 4); }
void gte_c_stsxy0(void *p) { uint32_t w = pack_xy(g_gte.sxy[0][0], g_gte.sxy[0][1]); memcpy(p, &w, 4); }
void gte_c_stsxy1(void *p) { uint32_t w = pack_xy(g_gte.sxy[1][0], g_gte.sxy[1][1]); memcpy(p, &w, 4); }

void gte_c_stsxy3c(void *p) {
    uint32_t *d = (uint32_t *)p;
    d[0] = pack_xy(g_gte.sxy[0][0], g_gte.sxy[0][1]);
    d[1] = pack_xy(g_gte.sxy[1][0], g_gte.sxy[1][1]);
    d[2] = pack_xy(g_gte.sxy[2][0], g_gte.sxy[2][1]);
}

void gte_c_stsxy3(void *p0, void *p1, void *p2) {
    gte_c_stsxy0(p0); gte_c_stsxy1(p1); gte_c_stsxy(p2);
}

void gte_c_stsxy3_ft3(void *p) {
    uint8_t *b = (uint8_t *)p;
    gte_c_stsxy0(b + 8); gte_c_stsxy1(b + 16); gte_c_stsxy(b + 24);
}

void gte_c_stsxy3_gt3(void *p) {
    uint8_t *b = (uint8_t *)p;
    gte_c_stsxy0(b + 8); gte_c_stsxy1(b + 20); gte_c_stsxy(b + 32);
}

void gte_c_stsz3(void *z1, void *z2, void *z3) {
    int32_t a = g_gte.sz[1], b = g_gte.sz[2], c = g_gte.sz[3];
    memcpy(z1, &a, 4); memcpy(z2, &b, 4); memcpy(z3, &c, 4);
}

void gte_c_stsz4(void *z0, void *z1, void *z2, void *z3) {
    int32_t a = g_gte.sz[0], b = g_gte.sz[1], c = g_gte.sz[2], d = g_gte.sz[3];
    memcpy(z0, &a, 4); memcpy(z1, &b, 4); memcpy(z2, &c, 4); memcpy(z3, &d, 4);
}

void gte_c_stsz3c(void *z) {
    int32_t *d = (int32_t *)z;
    d[0] = g_gte.sz[1]; d[1] = g_gte.sz[2]; d[2] = g_gte.sz[3];
}

void gte_c_stszotz(void *p) { int32_t v = (int32_t)(g_gte.sz[3] >> 2); memcpy(p, &v, 4); }
void gte_c_stotz(void *p)   { int32_t v = (int32_t)g_gte.otz; memcpy(p, &v, 4); }
void gte_c_stopz(void *p)   { int32_t v = g_gte.mac0; memcpy(p, &v, 4); }
void gte_c_stdp(void *p)    { int32_t v = g_gte.ir0; memcpy(p, &v, 4); }
void gte_c_strgb(void *c)   { memcpy(c, g_gte.rgb_fifo[2], 4); }
uint16_t gte_c_getSZ1(void) { return g_gte.sz[1]; }
uint16_t gte_c_getSZ2(void) { return g_gte.sz[2]; }
uint16_t gte_c_getSZ3(void) { return g_gte.sz[3]; }
int32_t  gte_c_getOPZ(void) { return g_gte.mac0; }

/* --- libgte C math helpers --- */
#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

long SquareRoot0(long a) {
    if (a <= 0) return 0;
    return (long)sqrtf((float)a);
}

int rsin(int a) {
    if (!g_sin_inited) init_sin_tab();
    return (int)g_sin_tab[a & 0xFFF];
}

int rcos(int a) {
    if (!g_sin_inited) init_sin_tab();
    return (int)g_sin_tab[(a + 1024) & 0xFFF];
}

int ccos(int a) { return rcos(a); }

int catan(int a) {
    float rad = atanf((float)a * (1.0f / 4096.0f));
    return (int)lroundf(rad * (4096.0f / (2.0f * (float)M_PI)));
}

long ratan2(long y, long x) {
    /* PsyQ ratan2(y, x) returns signed angle in -2048..2047 (4096 = 360 deg). */
    float rad = atan2f((float)y, (float)x);
    long a = (long)lroundf(rad * (4096.0f / (2.0f * (float)M_PI)));
    if (a == 2048) a = -2048;
    return a;
}

static void mat_mul(const MATRIX *a, const MATRIX *b, MATRIX *out) {
    MATRIX tmp;
    for (int r = 0; r < 3; r++) {
        for (int c = 0; c < 3; c++) {
            int64_t sum = (int64_t)a->m[r][0]*b->m[0][c] +
                          (int64_t)a->m[r][1]*b->m[1][c] +
                          (int64_t)a->m[r][2]*b->m[2][c];
            tmp.m[r][c] = (short)(sum >> 12);
        }
    }
    memcpy(out->m, tmp.m, sizeof(tmp.m));
}

static void make_rx(int a, MATRIX *m) {
    int s = rsin(a), c = rcos(a);
    memset(m->m, 0, sizeof(m->m));
    m->m[0][0] = 4096;
    m->m[1][1] = (short)c;  m->m[1][2] = (short)-s;
    m->m[2][1] = (short)s;  m->m[2][2] = (short)c;
}

static void make_ry(int a, MATRIX *m) {
    int s = rsin(a), c = rcos(a);
    memset(m->m, 0, sizeof(m->m));
    m->m[0][0] = (short)c;  m->m[0][2] = (short)s;
    m->m[1][1] = 4096;
    m->m[2][0] = (short)-s; m->m[2][2] = (short)c;
}

static void make_rz(int a, MATRIX *m) {
    int s = rsin(a), c = rcos(a);
    memset(m->m, 0, sizeof(m->m));
    m->m[0][0] = (short)c;  m->m[0][1] = (short)-s;
    m->m[1][0] = (short)s;  m->m[1][1] = (short)c;
    m->m[2][2] = 4096;
}

/* PsyQ RotMatrixX/Y/Z pre-multiply the existing 3x3 matrix in-place: m = R * m. */
MATRIX *RotMatrixX(long r, MATRIX *m) {
    MATRIX rx;
    make_rx((int)r, &rx);
    mat_mul(&rx, m, m);
    return m;
}

MATRIX *RotMatrixY(long r, MATRIX *m) {
    MATRIX ry;
    make_ry((int)r, &ry);
    mat_mul(&ry, m, m);
    return m;
}

MATRIX *RotMatrixZ(long r, MATRIX *m) {
    MATRIX rz;
    make_rz((int)r, &rz);
    mat_mul(&rz, m, m);
    return m;
}

MATRIX *RotMatrix(SVECTOR *r, MATRIX *m) {
    MATRIX rx, ry, rz, tmp;
    make_rx(r->vx, &rx);
    make_ry(r->vy, &ry);
    make_rz(r->vz, &rz);
    /* Exact Sony PsyQ libgte RotMatrix = Rx * Ry * Rz (verified against Pl_joint_mtx_set / PS1 pose) */
    mat_mul(&rx, &ry, &tmp);
    mat_mul(&tmp, &rz, m);
    return m;
}

MATRIX *RotMatrixYXZ(SVECTOR *r, MATRIX *m) {
    MATRIX rx, ry, rz, tmp;
    make_rx(r->vx, &rx);
    make_ry(r->vy, &ry);
    make_rz(r->vz, &rz);
    /* Exact Sony PsyQ libgte RotMatrixYXZ = Ry * Rx * Rz (verified against code_80037FB4 camera) */
    mat_mul(&ry, &rx, &tmp);
    mat_mul(&tmp, &rz, m);
    return m;
}

MATRIX *MulMatrix(MATRIX *m0, MATRIX *m1) {
    mat_mul(m0, m1, m0);
    return m0;
}

MATRIX *MulMatrix0(MATRIX *m0, MATRIX *m1, MATRIX *m2) {
    mat_mul(m0, m1, m2);
    return m2;
}

MATRIX *MulMatrix2(MATRIX *m0, MATRIX *m1) {
    mat_mul(m0, m1, m1);
    return m1;
}

MATRIX *ScaleMatrix(MATRIX *m, VECTOR *v) {
    for (int r = 0; r < 3; r++) {
        m->m[r][0] = (short)(((int64_t)m->m[r][0] * v->vx) >> 12);
        m->m[r][1] = (short)(((int64_t)m->m[r][1] * v->vy) >> 12);
        m->m[r][2] = (short)(((int64_t)m->m[r][2] * v->vz) >> 12);
    }
    return m;
}

MATRIX *TransposeMatrix(MATRIX *m0, MATRIX *m1) {
    MATRIX tmp;
    for (int r = 0; r < 3; r++)
        for (int c = 0; c < 3; c++)
            tmp.m[r][c] = m0->m[c][r];
    memcpy(m1->m, tmp.m, sizeof(tmp.m));
    return m1;
}

VECTOR *ApplyMatrix(MATRIX *m, SVECTOR *v0, VECTOR *v1) {
    int64_t x = v0->vx, y = v0->vy, z = v0->vz;
    v1->vx = (long)(((int64_t)m->m[0][0]*x + (int64_t)m->m[0][1]*y + (int64_t)m->m[0][2]*z) >> 12);
    v1->vy = (long)(((int64_t)m->m[1][0]*x + (int64_t)m->m[1][1]*y + (int64_t)m->m[1][2]*z) >> 12);
    v1->vz = (long)(((int64_t)m->m[2][0]*x + (int64_t)m->m[2][1]*y + (int64_t)m->m[2][2]*z) >> 12);
    return v1;
}

VECTOR *ApplyMatrixLV(MATRIX *m, VECTOR *v0, VECTOR *v1) {
    int64_t x = v0->vx, y = v0->vy, z = v0->vz;
    v1->vx = (long)(((int64_t)m->m[0][0]*x + (int64_t)m->m[0][1]*y + (int64_t)m->m[0][2]*z) >> 12);
    v1->vy = (long)(((int64_t)m->m[1][0]*x + (int64_t)m->m[1][1]*y + (int64_t)m->m[1][2]*z) >> 12);
    v1->vz = (long)(((int64_t)m->m[2][0]*x + (int64_t)m->m[2][1]*y + (int64_t)m->m[2][2]*z) >> 12);
    return v1;
}

SVECTOR *ApplyMatrixSV(MATRIX *m, SVECTOR *v0, SVECTOR *v1) {
    VECTOR tmp;
    ApplyMatrix(m, v0, &tmp);
    v1->vx = (short)tmp.vx; v1->vy = (short)tmp.vy; v1->vz = (short)tmp.vz;
    return v1;
}

void RotTrans(SVECTOR *v0, VECTOR *v1, long *flag) {
    gte_c_ldv0(v0);
    gte_c_rt();
    gte_c_stlvnl(v1);
    if (flag) *flag = 0;
}

void OuterProduct0(VECTOR *v0, VECTOR *v1, VECTOR *v2) {
    int64_t x = (int64_t)v0->vy*v1->vz - (int64_t)v0->vz*v1->vy;
    int64_t y = (int64_t)v0->vz*v1->vx - (int64_t)v0->vx*v1->vz;
    int64_t z = (int64_t)v0->vx*v1->vy - (int64_t)v0->vy*v1->vx;
    v2->vx = (long)x; v2->vy = (long)y; v2->vz = (long)z;
}

void OuterProduct12(VECTOR *v0, VECTOR *v1, VECTOR *v2) {
    int64_t x = (int64_t)v0->vy*v1->vz - (int64_t)v0->vz*v1->vy;
    int64_t y = (int64_t)v0->vz*v1->vx - (int64_t)v0->vx*v1->vz;
    int64_t z = (int64_t)v0->vx*v1->vy - (int64_t)v0->vy*v1->vx;
    v2->vx = (long)(x >> 12); v2->vy = (long)(y >> 12); v2->vz = (long)(z >> 12);
}

void VectorNormal(VECTOR *v0, VECTOR *v1) {
    float x = (float)v0->vx, y = (float)v0->vy, z = (float)v0->vz;
    float len = sqrtf(x*x + y*y + z*z);
    if (len < 1e-4f) { v1->vx = v1->vy = v1->vz = 0; return; }
    float inv = 4096.0f / len;
    v1->vx = (long)lroundf(x * inv);
    v1->vy = (long)lroundf(y * inv);
    v1->vz = (long)lroundf(z * inv);
}

long VectorNormalS(VECTOR *v0, SVECTOR *v1) {
    VECTOR tmp;
    VectorNormal(v0, &tmp);
    v1->vx = (short)tmp.vx; v1->vy = (short)tmp.vy; v1->vz = (short)tmp.vz;
    return (long)sqrtf((float)v0->vx*(float)v0->vx + (float)v0->vy*(float)v0->vy + (float)v0->vz*(float)v0->vz);
}

void NormalColorCol(SVECTOR *v0, CVECTOR *v1, CVECTOR *v2) {
    /* Approximate local lighting color calculation */
    int64_t l[3];
    for (int i = 0; i < 3; i++) {
        l[i] = clamp_i32(((int64_t)g_gte.llm[i][0]*v0->vx + (int64_t)g_gte.llm[i][1]*v0->vy + (int64_t)g_gte.llm[i][2]*v0->vz) >> 12, 0, 32767);
    }
    int64_t col[3];
    for (int c = 0; c < 3; c++) {
        int64_t v = ((int64_t)g_gte.bk[c] << 12) + g_gte.lcm[c][0]*l[0] + g_gte.lcm[c][1]*l[1] + g_gte.lcm[c][2]*l[2];
        col[c] = clamp_i32(v >> 12, 0, 32767);
    }
    v2->r = (u_char)clamp_i32(((int64_t)v1->r * col[0]) >> 12, 0, 255);
    v2->g = (u_char)clamp_i32(((int64_t)v1->g * col[1]) >> 12, 0, 255);
    v2->b = (u_char)clamp_i32(((int64_t)v1->b * col[2]) >> 12, 0, 255);
    v2->cd = v1->cd;
}
