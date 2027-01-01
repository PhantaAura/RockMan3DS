/* The 3D math of the PS1 library's gte_ macros. The flag's bits and where each step checks them follow psx-spx. */

#include <stdint.h>

#include "ps1_library/geometry_math.h"
#include "ps1_library/library_math.h"

GeometryMath g_geometry;

/* The flag's bits */
enum {
    kMac0Negative = 1u << 15,
    kMac0Positive = 1u << 16,
    kDivideOverflow = 1u << 17,
    kDepthLimited = 1u << 18,
    kScreenYLimited = 1u << 13,
    kScreenXLimited = 1u << 14,
    kIr0Limited = 1u << 12,
    /* The error bit, set when any of bits 30 to 23 or 18 to 13 is */
    kErrorBits = 0x7F87E000u,
};

/* MAC1 to MAC3 hold 44 bits while a step adds up its multiplied values. Past them the flag notes it and the sum
   wraps. */
static int64_t Mac44(int index, int64_t value)
{
    if (value > 0x7FFFFFFFFFFLL) {
        g_geometry.flag |= 1u << (31 - index);
    } else if (value < -0x80000000000LL) {
        g_geometry.flag |= 1u << (28 - index);
    }
    return (int64_t)((unsigned long long)value << 20) >> 20;
}

/* The sum shifted down by 12 for the steps that scale it, or by 0 */
static void SetMac(int index, int64_t value, int shift)
{
    Mac44(index, value);
    g_geometry.mac[index] = (int32_t)(value >> shift);
}

static void SetMac0(int64_t value)
{
    if (value > 0x7FFFFFFFLL) {
        g_geometry.flag |= kMac0Positive;
    } else if (value < -0x80000000LL) {
        g_geometry.flag |= kMac0Negative;
    }
    g_geometry.mac[0] = (int32_t)value;
}

static void SetIr(int index, int32_t value)
{
    if (value < -0x8000 || value > 0x7FFF) {
        value = value < 0 ? -0x8000 : 0x7FFF;
        g_geometry.flag |= 1u << (25 - index);
    }
    g_geometry.ir[index] = (int16_t)value;
}

static void Finish(void)
{
    if (g_geometry.flag & kErrorBits) {
        g_geometry.flag |= 0x80000000u;
    }
}

/* The rotation times a vector, plus the translation when asked, as MAC1 to MAC3 and IR1 to IR3. `sums` gets the three
   sums before their shift. */
static void Rotate(const int16_t *vector, int translate, int shift, int64_t sums[3])
{
    int i;
    for (i = 0; i < 3; ++i) {
        int64_t sum = translate ? (int64_t)g_geometry.tr[i] << 12 : 0;
        sum = Mac44(i + 1, sum + (int64_t)g_geometry.rt[i][0] * vector[0]);
        sum = Mac44(i + 1, sum + (int64_t)g_geometry.rt[i][1] * vector[1]);
        sum = Mac44(i + 1, sum + (int64_t)g_geometry.rt[i][2] * vector[2]);
        SetMac(i + 1, sum, shift);
        SetIr(i + 1, g_geometry.mac[i + 1]);
        sums[i] = sum;
    }
}

/* Where the point just turned and moved lies on the screen and how far away, from the sums before the chip cuts them
   to whole units. Nearer than half the projection distance, and behind the camera, the chip's division stops at
   0x1FFFF (in 16ths of 4096ths), just under 2. */
/* On 3DS, rendering uses exact PS1 integer SXY coordinates; skip desktop-only
 * double-precision Vulkan/frame-interpolation projection (~30k f64 divs/frame!). */
#ifndef __3DS__
static void PushPrecisePoint(const int64_t sums[3])
{
    const double z = (double)sums[2] / 4096.0;
    const double scale = 2.0 * z > (double)g_geometry.h ? (double)g_geometry.h / z : 0x1FFFF / 65536.0;
    int i;
    for (i = 0; i < 2; ++i) {
        g_geometry.screenX[i] = g_geometry.screenX[i + 1];
        g_geometry.screenY[i] = g_geometry.screenY[i + 1];
        g_geometry.distance[i] = g_geometry.distance[i + 1];
    }
    g_geometry.screenX[2] = (float)((double)sums[0] / 4096.0 * scale + (double)g_geometry.ofx / 65536.0);
    g_geometry.screenY[2] = (float)((double)sums[1] / 4096.0 * scale + (double)g_geometry.ofy / 65536.0);
    g_geometry.distance[2] = z > 0 ? (float)z : 0.0f;
}
#else
static inline void PushPrecisePoint(const int64_t sums[3]) { (void)sums; }
#endif

/* One point turned, moved and put on the screen. The depth cue (MAC0 and IR0) comes from the last point only. */
static void Project(const int16_t *vector, int last)
{
    int64_t sums[3];
    int64_t z;
    uint32_t n;
    int64_t screen;
    int32_t x, y;
    Rotate(vector, 1, 12, sums);
    z = sums[2] >> 12;
    g_geometry.sz[0] = g_geometry.sz[1];
    g_geometry.sz[1] = g_geometry.sz[2];
    g_geometry.sz[2] = g_geometry.sz[3];
    if (z < 0 || z > 0xFFFF) {
        g_geometry.flag |= kDepthLimited;
        g_geometry.sz[3] = z < 0 ? 0 : 0xFFFF;
    } else {
        g_geometry.sz[3] = (uint16_t)z;
    }
    if (g_geometry.h < (uint32_t)g_geometry.sz[3] * 2) {
        n = ProjectionDivide(g_geometry.h, g_geometry.sz[3]);
    } else {
        n = 0x1FFFF;
        g_geometry.flag |= kDivideOverflow;
    }
    screen = (int64_t)n * g_geometry.ir[1] + g_geometry.ofx;
    SetMac0(screen);
    x = (int32_t)(screen >> 16);
    if (x < -0x400 || x > 0x3FF) {
        x = x < 0 ? -0x400 : 0x3FF;
        g_geometry.flag |= kScreenXLimited;
    }
    screen = (int64_t)n * g_geometry.ir[2] + g_geometry.ofy;
    SetMac0(screen);
    y = (int32_t)(screen >> 16);
    if (y < -0x400 || y > 0x3FF) {
        y = y < 0 ? -0x400 : 0x3FF;
        g_geometry.flag |= kScreenYLimited;
    }
    g_geometry.sxy[0] = g_geometry.sxy[1];
    g_geometry.sxy[1] = g_geometry.sxy[2];
    g_geometry.sxy[2] = (uint16_t)x | (uint32_t)(uint16_t)y << 16;
    PushPrecisePoint(sums);
    if (last) {
        int64_t cue = (int64_t)n * g_geometry.dqa + g_geometry.dqb;
        SetMac0(cue);
        cue >>= 12;
        if (cue < 0 || cue > 0x1000) {
            cue = cue < 0 ? 0 : 0x1000;
            g_geometry.flag |= kIr0Limited;
        }
        g_geometry.ir[0] = (int16_t)cue;
    }
}

void GeometryProjectPoint(void)
{
    g_geometry.flag = 0;
    Project(g_geometry.v[0], 1);
    Finish();
}

void GeometryProjectPoints(void)
{
    g_geometry.flag = 0;
    Project(g_geometry.v[0], 0);
    Project(g_geometry.v[1], 0);
    Project(g_geometry.v[2], 1);
    Finish();
}

void GeometryFacing(void)
{
    const int64_t x0 = (int16_t)g_geometry.sxy[0], y0 = (int16_t)(g_geometry.sxy[0] >> 16);
    const int64_t x1 = (int16_t)g_geometry.sxy[1], y1 = (int16_t)(g_geometry.sxy[1] >> 16);
    const int64_t x2 = (int16_t)g_geometry.sxy[2], y2 = (int16_t)(g_geometry.sxy[2] >> 16);
    g_geometry.flag = 0;
    /* A face with a corner behind the camera has no place on the screen, so the chip's area decides as on the PS1 */
    if (g_geometry.preciseFacing && g_geometry.distance[0] > 0 && g_geometry.distance[1] > 0 &&
        g_geometry.distance[2] > 0) {
        const double sx0 = g_geometry.screenX[0], sy0 = g_geometry.screenY[0];
        const double sx1 = g_geometry.screenX[1], sy1 = g_geometry.screenY[1];
        const double sx2 = g_geometry.screenX[2], sy2 = g_geometry.screenY[2];
        /* Corners far off the screen can make an area past MAC0's 32 bits, which keeps its sign here */
        double area = sx0 * sy1 + sx1 * sy2 + sx2 * sy0 - sx0 * sy2 - sx1 * sy0 - sx2 * sy1;
        area = area > 2147483647.0 ? 2147483647.0 : area < -2147483648.0 ? -2147483648.0 : area;
        SetMac0((int64_t)area);
    } else {
        SetMac0(x0 * y1 + x1 * y2 + x2 * y0 - x0 * y2 - x1 * y0 - x2 * y1);
    }
    Finish();
}

static void SetOtz(int64_t sum)
{
    sum >>= 12;
    if (sum < 0 || sum > 0xFFFF) {
        sum = sum < 0 ? 0 : 0xFFFF;
        g_geometry.flag |= kDepthLimited;
    }
    g_geometry.otz = (uint16_t)sum;
}

void GeometryAverageDepth3(void)
{
    const int64_t sum = (int64_t)g_geometry.zsf3 * (g_geometry.sz[1] + g_geometry.sz[2] + g_geometry.sz[3]);
    g_geometry.flag = 0;
    SetMac0(sum);
    SetOtz(sum);
    Finish();
}

void GeometryAverageDepth4(void)
{
    const int64_t sum =
        (int64_t)g_geometry.zsf4 * (g_geometry.sz[0] + g_geometry.sz[1] + g_geometry.sz[2] + g_geometry.sz[3]);
    g_geometry.flag = 0;
    SetMac0(sum);
    SetOtz(sum);
    Finish();
}

void GeometryTransform(int vector, int translate, int shift)
{
    int16_t in[3];
    int64_t sums[3];
    int i;
    for (i = 0; i < 3; ++i) {
        in[i] = vector == 3 ? g_geometry.ir[i + 1] : g_geometry.v[vector][i];
    }
    g_geometry.flag = 0;
    Rotate(in, translate, shift, sums);
    Finish();
}

/* MAC1 to MAC3 / 16 as a color with the packet's command byte, pushed onto the color list */
static void PushColor(void)
{
    uint32_t color = (uint32_t)g_geometry.rgbc[3] << 24;
    int i;
    for (i = 0; i < 3; ++i) {
        int32_t channel = g_geometry.mac[i + 1] >> 4;
        if (channel < 0 || channel > 0xFF) {
            channel = channel < 0 ? 0 : 0xFF;
            g_geometry.flag |= 1u << (21 - i);
        }
        color |= (uint32_t)channel << (8 * i);
    }
    g_geometry.rgb[0] = g_geometry.rgb[1];
    g_geometry.rgb[1] = g_geometry.rgb[2];
    g_geometry.rgb[2] = color;
}

/* The color moved toward the far color by IR0 / 4096, then pushed onto the color list */
void GeometryFogColor(void)
{
    int64_t start[3];
    int i;
    g_geometry.flag = 0;
    for (i = 0; i < 3; ++i) {
        start[i] = (int64_t)g_geometry.rgbc[i] << 16;
        SetMac(i + 1, ((int64_t)g_geometry.fc[i] << 12) - start[i], 12);
        SetIr(i + 1, g_geometry.mac[i + 1]);
    }
    for (i = 0; i < 3; ++i) {
        SetMac(i + 1, (int64_t)g_geometry.ir[i + 1] * g_geometry.ir[0] + start[i], 12);
    }
    for (i = 0; i < 3; ++i) {
        SetIr(i + 1, g_geometry.mac[i + 1]);
    }
    PushColor();
    Finish();
}

/* IR1 to IR3 times IR0, then pushed onto the color list */
void GeometryScale(int shift)
{
    int i;
    g_geometry.flag = 0;
    for (i = 0; i < 3; ++i) {
        SetMac(i + 1, (int64_t)g_geometry.ir[0] * g_geometry.ir[i + 1], shift);
        SetIr(i + 1, g_geometry.mac[i + 1]);
    }
    PushColor();
    Finish();
}

/* IR1 to IR3 squared */
void GeometrySquare(int shift)
{
    int i;
    g_geometry.flag = 0;
    for (i = 0; i < 3; ++i) {
        SetMac(i + 1, (int64_t)g_geometry.ir[i + 1] * g_geometry.ir[i + 1], shift);
        SetIr(i + 1, g_geometry.mac[i + 1]);
    }
    Finish();
}

/* The bits from the top that equal the sign bit, 32 for 0 and -1 */
void GeometryCountLeadingBits(int32_t value)
{
    uint32_t bits = value < 0 ? ~(uint32_t)value : (uint32_t)value;
    uint32_t count = 0;
    while (count < 32 && !(bits & 0x80000000u)) {
        bits <<= 1;
        ++count;
    }
    g_geometry.lzcr = count;
}

void GeometryLoadVector(int index, const void *vector)
{
    const int16_t *in = (const int16_t *)vector;
    g_geometry.v[index][0] = in[0];
    g_geometry.v[index][1] = in[1];
    g_geometry.v[index][2] = in[2];
}

void GeometryLoadRotation(const void *matrix)
{
    const int16_t *in = (const int16_t *)matrix;
    int i;
    for (i = 0; i < 9; ++i) {
        g_geometry.rt[i / 3][i % 3] = in[i];
    }
}

void GeometryLoadTranslation(const void *vector)
{
    const int32_t *in = (const int32_t *)vector;
    g_geometry.tr[0] = in[0];
    g_geometry.tr[1] = in[1];
    g_geometry.tr[2] = in[2];
}

/* Each point is loaded from a place in memory, so it lies where the point stored there does, else at its whole
   pixels */
void GeometryLoadScreenPoints(const uint32_t *first, const uint32_t *second, const uint32_t *third)
{
    const uint32_t *from[3] = {first, second, third};
    int i;
    for (i = 0; i < 3; ++i) {
        g_geometry.sxy[i] = *from[i];
        if (!StoredScreenPoint(from[i], g_geometry.sxy[i], &g_geometry.screenX[i], &g_geometry.screenY[i],
                               &g_geometry.distance[i])) {
            g_geometry.screenX[i] = (float)(int16_t)g_geometry.sxy[i];
            g_geometry.screenY[i] = (float)(int16_t)(g_geometry.sxy[i] >> 16);
            g_geometry.distance[i] = 0;
        }
    }
}

void GeometryLoadColor(const void *color)
{
    const uint8_t *in = (const uint8_t *)color;
    g_geometry.rgbc[0] = in[0];
    g_geometry.rgbc[1] = in[1];
    g_geometry.rgbc[2] = in[2];
    g_geometry.rgbc[3] = in[3];
}

/* The PS1 library's SetDQA and SetDQB (US 0x80060C68 and 0x80060C78) */
void SetDQA(int iDqa)
{
    g_geometry.dqa = (int16_t)iDqa;
}

void SetDQB(int iDqb)
{
    g_geometry.dqb = iDqb;
}

/* The PS1 library's InitGeom (US 0x8005ED20) turns the chip on with these settings, AVSZ3's factor a 12th of 4096 and
   AVSZ4's a 16th */
void InitGeom(void)
{
    g_geometry.zsf3 = 341;
    g_geometry.zsf4 = 256;
    g_geometry.h = 1000;
    g_geometry.dqa = -4194;
    g_geometry.dqb = 0x1400000;
    g_geometry.ofx = 0;
    g_geometry.ofy = 0;
}
