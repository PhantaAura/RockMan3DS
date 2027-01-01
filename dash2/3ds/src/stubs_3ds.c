/* Desktop-only Elysium hooks (frame interpolation, PC HD UI replacement,
 * mouse/pointer helpers, tracing) stubbed to authentic PS1 defaults on 3DS,
 * plus SDL_Log -> sdmc:/3ds/RockManDash2/boot.log. */
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

/* ---- Logging (SDL3 shim) with 5-deep crash-log rotation (boot.log..boot_prev4.log) ---- */
#include <sys/stat.h>
static FILE *g_log_file = NULL;

void elysium_log_open(const char *path)
{
    if (g_log_file) {
        fclose(g_log_file);
        g_log_file = NULL;
    }
    static const char *const kLogs[5] = {
        "sdmc:/3ds/RockManDash2/boot.log",
        "sdmc:/3ds/RockManDash2/boot_prev.log",
        "sdmc:/3ds/RockManDash2/boot_prev2.log",
        "sdmc:/3ds/RockManDash2/boot_prev3.log",
        "sdmc:/3ds/RockManDash2/boot_prev4.log"
    };
    struct stat st;
    if (strcmp(path, kLogs[0]) == 0 && stat(kLogs[0], &st) == 0 && st.st_size > 0) {
        for (int i = 4; i > 0; --i) {
            if (stat(kLogs[i - 1], &st) != 0) continue;
            if (i == 4 && stat(kLogs[i], &st) == 0 && remove(kLogs[i]) != 0) break;
            if (rename(kLogs[i - 1], kLogs[i]) != 0) break;
        }
    }
    /* Append fallback ensures crash evidence is never destroyed if rotation fails */
    g_log_file = fopen(path, "a");
    if (g_log_file) {
        setvbuf(g_log_file, NULL, _IOLBF, 0);
    }
}

void elysium_log_close(void)
{
    if (g_log_file) {
        fflush(g_log_file);
        fclose(g_log_file);
        g_log_file = NULL;
    }
}

extern void botui_3ds_push_log(const char *line);

void elysium_logf(const char *fmt, ...)
{
    char buf[192];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    botui_3ds_push_log(buf);
    if (!g_log_file) return;
    fputs(buf, g_log_file);
    fputc('\n', g_log_file);
    fflush(g_log_file);
}

void SDL_Log(const char *fmt, ...)
{
    va_list ap;
    if (!g_log_file) return;
    va_start(ap, fmt);
    vfprintf(g_log_file, fmt, ap);
    va_end(ap);
    fputc('\n', g_log_file);
    fflush(g_log_file);
}

void SDL_LogError(int category, const char *fmt, ...)
{
    va_list ap;
    (void)category;
    if (!g_log_file) return;
    fputs("ERR: ", g_log_file);
    va_start(ap, fmt);
    vfprintf(g_log_file, fmt, ap);
    va_end(ap);
    fputc('\n', g_log_file);
    fflush(g_log_file);
}

void SDL_LogDebug(int category, const char *fmt, ...)
{
    (void)category;
    (void)fmt;
}

const char *SDL_GetError(void) { return "3ds"; }

/* ---- Global language & display flags ---- */
uint8_t g_englishVersion = 1;
uint8_t g_englishVoices = 1;
int g_groundDetail = 0;

/* Native 400x240 widescreen (5:3 -> 40 px extra on each side of 320px).
 * Map view constants match Elysium's set_map_view_width(1.25f). */
int g_screenExtraWidth = 40;
int g_mapViewEdgeAngle = 0x133;   /* ~1.20 * 0x100 for 5:3 FOV */
int g_mapViewSlope = 0x85;        /* ~1.25 * 0x6A */
int g_mapViewMargin256 = 320;     /* 1.25 * 256 */
int g_mapViewCameraMove = 0;

void elysium_set_widescreen(int wide)
{
    if (wide) {
        g_screenExtraWidth = 40;
        g_mapViewEdgeAngle = 0x133;
        g_mapViewSlope = 0x85;
        g_mapViewMargin256 = 320;
    } else {
        g_screenExtraWidth = 0;
        g_mapViewEdgeAngle = 0x100;
        g_mapViewSlope = 0x6A;
        g_mapViewMargin256 = 256;
    }
}

void WidenMapView(void) {}

/* ---- PS1 hardware polygon span test (TrianglesLeftOut) ---- */
static inline int pkt_x(uint32_t w) { return (int32_t)(w << 21) >> 21; }
static inline int pkt_y(uint32_t w) { return (int32_t)(w << 5) >> 21; }

static inline int reach3(int a, int b, int c)
{
    int mn = a < b ? (a < c ? a : c) : (b < c ? b : c);
    int mx = a > b ? (a > c ? a : c) : (b > c ? b : c);
    return mx - mn;
}

uint32_t TrianglesLeftOut(const uint32_t *corner, size_t corners, size_t stride)
{
    uint32_t mask = 0;
    uint32_t c0 = corner[0], c1 = corner[stride], c2 = corner[stride * 2];
    if (reach3(pkt_x(c0), pkt_x(c1), pkt_x(c2)) >= 1024 ||
        reach3(pkt_y(c0), pkt_y(c1), pkt_y(c2)) >= 512) {
        mask |= 1u;
    }
    if (corners == 4) {
        uint32_t c3 = corner[stride * 3];
        if (reach3(pkt_x(c1), pkt_x(c2), pkt_x(c3)) >= 1024 ||
            reach3(pkt_y(c1), pkt_y(c2), pkt_y(c3)) >= 512) {
            mask |= 2u;
        }
    }
    return mask;
}

/* ---- Desktop HD UI hooks: return 0 / NULL / -1 so authentic PS1 UI draws ---- */
int RunOptionsPage(void *menu) { (void)menu; return 0; }
void UseGameOptions(void) {}
int DrawTitleUI(const void *title, int part) { (void)title; (void)part; return 0; }
int TitleUIPointedChoice(int choice) { (void)choice; return -1; }
int DrawChoicesUI(const void *list, int page, const UIChoice *choices, int count, int level, int active)
{ (void)list; (void)page; (void)choices; (void)count; (void)level; (void)active; return 0; }
int DrawSubScreenTabsUI(const void *menu) { (void)menu; return 0; }
int SubScreenGridTile(int column, int row, int tile) { (void)column; (void)row; return tile; }
int DrawItemListUI(const void *menu, uint32_t flags) { (void)menu; (void)flags; return 0; }
int DrawPartsListUI(const void *menu, int x, int y, int visibleRows, int kind, uint32_t flags,
                    const uint8_t *equipped, int equippedCount)
{ (void)menu; (void)x; (void)y; (void)visibleRows; (void)kind; (void)flags; (void)equipped; (void)equippedCount; return 0; }
int DrawCurrentEquipmentUI(const void *menu, int x, int y, uint32_t flags, int count, const short *items,
                           const uint8_t *textColors, const void *spots)
{ (void)menu; (void)x; (void)y; (void)flags; (void)count; (void)items; (void)textColors; (void)spots; return 0; }
int DrawRatingBarsUI(const void *menu, int x, int y, int count, uint32_t flags, const char *levels,
                     const char *maxLevels, int infinite)
{ (void)menu; (void)x; (void)y; (void)count; (void)flags; (void)levels; (void)maxLevels; (void)infinite; return 0; }
void DrawListRowsUI(int x, int top, int width, int rows, int focused)
{ (void)x; (void)top; (void)width; (void)rows; (void)focused; }
void DrawListScrollBar(uint32_t *layer, int x, int top, int height, int rows, int shown, int first_shown, int arrow, int focused)
{ (void)layer; (void)x; (void)top; (void)height; (void)rows; (void)shown; (void)first_shown; (void)arrow; (void)focused; }
int DrawSubScreenBarUI(int left, int page, int hints, int screen)
{ (void)left; (void)page; (void)hints; (void)screen; return 0; }
int DrawSubScreenStatusUI(void) { return 0; }
int SubScreenUIPointedChoice(int level) { (void)level; return -1; }
int SubScreenUIPointedItem(int *row, int *column) { (void)row; (void)column; return 0; }
int SubScreenUIListScroll(void) { return 0; }
int SubScreenUIMapDrag(int *right, int *lower) { (void)right; (void)lower; return 0; }
int PointerOnArea(int left, int top, int right, int bottom, int hand)
{ (void)left; (void)top; (void)right; (void)bottom; (void)hand; return 0; }
int PointerWentBack(void) { return 0; }
int PointerInUse(void) { return 0; }
int PointerWheel(void) { return 0; }
void PressNextFrame(uint16_t buttons) { (void)buttons; }
int DrawShopListUI(const void *shop, uint32_t listMode) { (void)shop; (void)listMode; return 0; }
int DrawDiaryListUI(const void *menu) { (void)menu; return 0; }
int DrawWeaponListUI(const void *menu, const short *items, int left, int top, int visibleRows, const signed char *sway)
{ (void)menu; (void)items; (void)left; (void)top; (void)visibleRows; (void)sway; return 0; }
int ListPointer(const void *menu, short *cursor, short *scroll) { (void)menu; (void)cursor; (void)scroll; return 0; }
int ListShown(void) { return 0; }
int DrawWeaponStatsUI(const void *menu, int x, int y, int weapon, const char *current, const char *maxima,
                      int previewStat, int unlimitedEnergy)
{ (void)menu; (void)x; (void)y; (void)weapon; (void)current; (void)maxima; (void)previewStat; (void)unlimitedEnergy; return 0; }
int DrawWeaponPreviewUI(int x, int y) { (void)x; (void)y; return 0; }
int DrawBevelBoxUI(int x, int y, int width, int height) { (void)x; (void)y; (void)width; (void)height; return 0; }
int DrawGaugeUI(const void *gauge, int index) { (void)gauge; (void)index; return 0; }
void DrawLeavingGaugeUI(int index) { (void)index; }
uint32_t *DrawMinimapArrowUI(uint32_t *packet, int x, int y, int angle)
{ (void)packet; (void)x; (void)y; (void)angle; return NULL; }
int DrawRepairCounterUI(int value, uint32_t color) { (void)value; (void)color; return 0; }
int DrawRaceSpeedUI(const void *sprite, int x, int y, int bar) { (void)sprite; (void)x; (void)y; (void)bar; return 0; }
int DrawRaceCountdownUI(const void *sprite, int x, int y, uint32_t image)
{ (void)sprite; (void)x; (void)y; (void)image; return 0; }
int DrawScreenFadeUI(int level, uint32_t page, int width, int height)
{ (void)level; (void)page; (void)width; (void)height; return 0; }
int DrawScreenTintUI(uint32_t color, int width, int height) { (void)color; (void)width; (void)height; return 0; }
int DrawWipeRingUI(int inner, int outer, int x, int y, int shift, uint32_t page, uint32_t ic, uint32_t oc)
{ (void)inner; (void)outer; (void)x; (void)y; (void)shift; (void)page; (void)ic; (void)oc; return 0; }
int DrawWipeDimUI(const void *packets) { (void)packets; return 0; }
int DrawWipeBandsUI(int band, int width, int height, uint32_t page)
{ (void)band; (void)width; (void)height; (void)page; return 0; }
int DrawWipeAreaUI(const uint32_t *rect) { (void)rect; return 0; }
int DrawClosingCircleUI(int count, int start, int x, int y, int shift, uint32_t page)
{ (void)count; (void)start; (void)x; (void)y; (void)shift; (void)page; return 0; }
int DrawMissionBannerUI(const void *letters, const void *images, int count, int mode, uint32_t page, int x, int y)
{ (void)letters; (void)images; (void)count; (void)mode; (void)page; (void)x; (void)y; return 0; }
int DrawMapFloorLabelsUI(int up, int down) { (void)up; (void)down; return 0; }
int DrawMessageBoxWindowUI(const void *window, int textShown) { (void)window; (void)textShown; return 0; }
int DrawMessageBoxArrowUI(const void *window, int x, int y, int step)
{ (void)window; (void)x; (void)y; (void)step; return 0; }
int DrawMessageBoxHandUI(const void *window, int x, int y, uint16_t palette, int light)
{ (void)window; (void)x; (void)y; (void)palette; (void)light; return 0; }
void MessageBoxJumped(const void *window) { (void)window; }
void MessageBoxesJumped(void) {}
void BeginMessageBoxText(const void *window) { (void)window; }
void EndMessageBoxText(void) {}
void MessageBoxClicks(const void *window) { (void)window; }
int MessageBoxPointedChoice(const void *window, int choice) { (void)window; return choice; }
int MessageBoxWantsPointer(void) { return 0; }
int AddMessageLetter(uint32_t glyph, const uint8_t *text, int advance, uint8_t layer)
{ (void)glyph; (void)text; (void)advance; (void)layer; return 0; }
int AddMessageReading(uint32_t glyph, uint32_t index, uint8_t layer)
{ (void)glyph; (void)index; (void)layer; return 0; }
void SetMessageTextAlignment(int alignment) { (void)alignment; }
void DrawSubtitles(void) {}

/* ---- Tracing & Frame-Interpolation no-op hooks ---- */
void WriteGameTrace(unsigned mode, unsigned play, int demoOffset, const uint16_t *pad)
{ (void)mode; (void)play; (void)demoOffset; (void)pad; }

void HookScreenPoint(const void *stored, uint32_t position, float x, float y, float distance)
{ (void)stored; (void)position; (void)x; (void)y; (void)distance; }
void CopyScreenPoint(void *to, const void *from) { memcpy(to, from, sizeof(uint32_t)); }
void CopyScreenPoints(void *to, const void *from, size_t bytes) { memcpy(to, from, bytes); }
int StoredScreenPoint(const void *at, uint32_t position, float *x, float *y, float *distance)
{ (void)at; (void)position; (void)x; (void)y; (void)distance; return 0; }
void HookDecalPacket(const void *packet, int tolerance) { (void)packet; (void)tolerance; }
void HookCornersMadeOnScreen(const void *packet, unsigned corners) { (void)packet; (void)corners; }
void HookCornersMadeFrom(const void *packet, unsigned corners, const void *point)
{ (void)packet; (void)corners; (void)point; }
void HookCornersMadeBetween(const void *packet, unsigned corners, const void *first, const void *second, int part, int parts)
{ (void)packet; (void)corners; (void)first; (void)second; (void)part; (void)parts; }
int HookCornerPart(int axis, int part) { (void)axis; return part; }
void HookCornersMadeBetweenParts(const void *packet, unsigned corners, const void *first, const void *second, int parts)
{ (void)packet; (void)corners; (void)first; (void)second; (void)parts; }
void HookScreenPointMadeFrom(const void *made, const void *point) { (void)made; (void)point; }
void HookScreenPointMoved(const void *point) { (void)point; }
void HookFixedOnScreen(const void *shape) { (void)shape; }
void HookModelPackets(const void *owner, int fogStep) { (void)owner; (void)fogStep; }
void HookFoggedMapPackets(const void *first, const void *end, int step) { (void)first; (void)end; (void)step; }
void HookShadowCaster(const void *queued, const struct EntityBody *caster) { (void)queued; (void)caster; }
void HookShadowPacket(const void *packet, const void *queued) { (void)packet; (void)queued; }
int HookShadowTooHigh(const void *queued, int too_high) { (void)queued; return too_high; }
void HookPlatform(const void *entity, int kind) { (void)entity; (void)kind; }

void BeginScreenOverlay(uint32_t *table_place) { (void)table_place; }
void EndScreenOverlay(void) {}
void BeginScreenSide(uint32_t *table_place, int side) { (void)table_place; (void)side; }
void EndScreenSide(void) {}
void BeginScrollSlide(uint32_t *table_place, int lower) { (void)table_place; (void)lower; }
void EndScrollSlide(void) {}
void BeginShiftedDrawing(void) {}
void EndShiftedDrawing(int right, int lower) { (void)right; (void)lower; }
void BeginMinimapMotion(uint32_t *table_place, void (*drawer)(void), int x) { (void)table_place; (void)drawer; (void)x; }
void EndMinimapMotion(void) {}
void MinimapDrawArea(int x, int width) { (void)x; (void)width; }
void MinimapScroll(int shift, int ox, int oy, int lx, int hx, int ly, int hy)
{ (void)shift; (void)ox; (void)oy; (void)lx; (void)hx; (void)ly; (void)hy; }
void BeginMinimapPart(const void *packet, int arrow) { (void)packet; (void)arrow; }
void EndMinimapPart(const void *packet) { (void)packet; }

void FIFrameStart(const void *p) { (void)p; }
void FIFrameArea(unsigned a) { (void)a; }
void FIPaletteStrips(const void *a, const void *b) { (void)a; (void)b; }
void FIPaletteFade(const void *f, int r, int rs, const void *a, const void *b, unsigned bl)
{ (void)f; (void)r; (void)rs; (void)a; (void)b; (void)bl; }
void AddFIModelPart(const void *a, const void *b, const void *c, const void *d, const void *e, int k)
{ (void)a; (void)b; (void)c; (void)d; (void)e; (void)k; }
void BeginFIMapTile(int a, int b, int c, int d) { (void)a; (void)b; (void)c; (void)d; }
void BeginFIMapPiece(const void *a, int b) { (void)a; (void)b; }
void EndFIMapItem(void) {}
void BeginFIBackgroundLayer(const void *a) { (void)a; }
void EndFIBackgroundLayer(void) {}
void BeginFIGradient(const void *a, int b) { (void)a; (void)b; }
void EndFIGradient(void) {}
void BeginFIRainbow(const void *a, const void *b, int c) { (void)a; (void)b; (void)c; }
void EndFIRainbow(void) {}
void BeginFIScrollingBackground(unsigned a, unsigned b) { (void)a; (void)b; }
void EndFIScrollingBackground(void) {}
void FIScrolledCopy(const void *o, int a, int b, int c, int d, int e, int f, unsigned g, int h, int i)
{ (void)o; (void)a; (void)b; (void)c; (void)d; (void)e; (void)f; (void)g; (void)h; (void)i; }
void FIRotatedCopy(const void *o, int a, int b, int c, int d, int e, int f, unsigned g, int h)
{ (void)o; (void)a; (void)b; (void)c; (void)d; (void)e; (void)f; (void)g; (void)h; }
void BeginFIWeather(const void *w) { (void)w; }
void AddFIWeatherParticle(int i, const int16_t *p) { (void)i; (void)p; }
void FIWeatherParticleStarted(void) {}
void EndFIWeather(void) {}
void BeginFISnowstorm(const void *o, int a, int b, int c, int d, int e, int f)
{ (void)o; (void)a; (void)b; (void)c; (void)d; (void)e; (void)f; }
void EndFISnowstorm(void) {}
void BeginFISpinningWipe(const void *w, int a, int b) { (void)w; (void)a; (void)b; }
void EndFISpinningWipe(void) {}
void BeginFIRipple(const void *r, int a, int b) { (void)r; (void)a; (void)b; }
void EndFIRipple(void) {}
void BeginFIStormBand(const void *a, const void *b, int c, int d, int e, const void *f)
{ (void)a; (void)b; (void)c; (void)d; (void)e; (void)f; }
void EndFIStormBand(const void *e) { (void)e; }
void BeginFIEffectPass(const void *a, const void *b) { (void)a; (void)b; }
void AddFIEffectItem(const void *a, const void *b) { (void)a; (void)b; }
void EndFIEffectPass(const void *a) { (void)a; }
void FIEffectPlace(const void *a, int b, int c) { (void)a; (void)b; (void)c; }
void FIEffectPlacePair(const void *a, int b, int c, int d) { (void)a; (void)b; (void)c; (void)d; }
void FIEffectsCarried(const void *a, const void *b) { (void)a; (void)b; }
void FIEffectColorsJumped(const void *a, int b) { (void)a; (void)b; }
void FIEffectSizeJumped(const void *a, int b) { (void)a; (void)b; }
void FINewestFlash(const void *a, const void *b) { (void)a; (void)b; }
void BeginFIObjectTurn(const void *a, int b) { (void)a; (void)b; }
void EndFIObjectTurn(void) {}
const void *FIObjectBeingUpdated(void) { return NULL; }
void FIPointPiece(int a, int b) { (void)a; (void)b; }
void FILockOnArrows(const void *a, int b, int c, unsigned d, unsigned e, const void *f)
{ (void)a; (void)b; (void)c; (void)d; (void)e; (void)f; }
void BeginFIPulsingShapes(const void *a, const void *b) { (void)a; (void)b; }
void AddFIPulsingShape(const void *a, const void *b) { (void)a; (void)b; }
void EndFIPulsingShapes(const void *a) { (void)a; }
void BeginFILaserBeam(const void *a, const void *b, int c, int d) { (void)a; (void)b; (void)c; (void)d; }
void EndFILaserBeam(void) {}
void BeginFIHitSparks(const void *a, unsigned b) { (void)a; (void)b; }
void AddFIHitSparkRay(const void *a, const void *b) { (void)a; (void)b; }
void EndFIHitSparks(void) {}
void BeginFIStatusTrail(const void *a, const void *b, int c, int d, int e, unsigned f, int g)
{ (void)a; (void)b; (void)c; (void)d; (void)e; (void)f; (void)g; }
void AddFIStatusTrailPoint(const void *a, int b) { (void)a; (void)b; }
void EndFIStatusTrail(void) {}
void BeginFIRayBurst(const void *a, unsigned b) { (void)a; (void)b; }
void AddFIRayBurstRay(unsigned a, unsigned b, unsigned c, int d) { (void)a; (void)b; (void)c; (void)d; }
void EndFIRayBurst(void) {}
void BeginFIBlastRing(const void *a, int b, int c, unsigned d, int e) { (void)a; (void)b; (void)c; (void)d; (void)e; }
void AddFIBlastRingSegment(unsigned a) { (void)a; }
void EndFIBlastRing(void) {}
void BeginFIBlackHole(const void *a, int b, int c, int d, unsigned e) { (void)a; (void)b; (void)c; (void)d; (void)e; }
void EndFIBlackHole(const void *a) { (void)a; }
void BeginFITeleportLight(const void *a, int b, int c, const uint32_t *d) { (void)a; (void)b; (void)c; (void)d; }
void EndFITeleportLight(void) {}
void BeginFISeraLaserBeam(const void *a, const void *b, int c, int d) { (void)a; (void)b; (void)c; (void)d; }
void EndFISeraLaserBeam(void) {}
void BeginFIRingColumn(const void *a, int b, int c) { (void)a; (void)b; (void)c; }
void EndFIRingColumn(void) {}
void BeginFIStarFlash(const void *a, const short *b) { (void)a; (void)b; }
void EndFIStarFlash(void) {}
void FIGlowTrail(const void *a, const short *b, int c, int d, const void *e, int f, unsigned g, const void *h)
{ (void)a; (void)b; (void)c; (void)d; (void)e; (void)f; (void)g; (void)h; }
void BeginFIGroundShockwave(const void *a, int b, int c, int d, int e, int f, int g, const void *h)
{ (void)a; (void)b; (void)c; (void)d; (void)e; (void)f; (void)g; (void)h; }
void EndFIGroundShockwave(void) {}
void BeginFITongue(const void *a, int b, int c, int d, const void *e, int f, int g, int h, int i,
                   const void *j, const void *k, const void *l)
{ (void)a; (void)b; (void)c; (void)d; (void)e; (void)f; (void)g; (void)h; (void)i; (void)j; (void)k; (void)l; }
void EndFITongue(void) {}
void BeginFIRibbonTrail(const void *a, const short *b, const short *c, const short *d, int e, int f, int g, int h, int i)
{ (void)a; (void)b; (void)c; (void)d; (void)e; (void)f; (void)g; (void)h; (void)i; }
void EndFIRibbonTrail(void) {}
void BeginFIChargeArcs(const void *a, int b, unsigned c, unsigned d) { (void)a; (void)b; (void)c; (void)d; }
void AddFIChargeArcBolt(unsigned a) { (void)a; }
void FIChargeArcsBall(int a, const void *b, unsigned c) { (void)a; (void)b; (void)c; }
void EndFIChargeArcs(void) {}
void BeginFIBladeArmBeam(const void *a, int b, int c, int d, const short *e, const unsigned short *f, const unsigned short *g)
{ (void)a; (void)b; (void)c; (void)d; (void)e; (void)f; (void)g; }
void EndFIBladeArmBeam(void) {}
void BeginFIShield(const void *a, int b, int c, int d, int e, int f)
{ (void)a; (void)b; (void)c; (void)d; (void)e; (void)f; }
void EndFIShield(void) {}
void BeginFIDrillSpin(const void *a, const int16_t *b, const int16_t *c, int d, uint32_t e)
{ (void)a; (void)b; (void)c; (void)d; (void)e; }
void EndFIDrillSpin(void) {}
void BeginFICrusherRings(const void *a, int b, int c, int d, const int16_t *e, int f, int g, int h)
{ (void)a; (void)b; (void)c; (void)d; (void)e; (void)f; (void)g; (void)h; }
void EndFICrusherRings(void) {}
void BeginFISpray(const void *a) { (void)a; }
void AddFISprayStreak(int a, const int16_t *b, const int16_t *c, int d) { (void)a; (void)b; (void)c; (void)d; }
void EndFISpray(void) {}
void BeginFIWorldMap(const void *a, int b, int c) { (void)a; (void)b; (void)c; }
void EndFIWorldMap(void) {}
void FIObjectCreated(const void *a) { (void)a; }
void FIObjectPlaced(const void *a) { (void)a; }
void FIObjectCarried(const void *a, const void *b) { (void)a; (void)b; }
void FIObjectOnFloor(const void *a, int b) { (void)a; (void)b; }
void FIOrbitCamera(const int *a, int b, unsigned c, unsigned d, unsigned e)
{ (void)a; (void)b; (void)c; (void)d; (void)e; }
void FICameraShake(int a) { (void)a; }
void FISceneCamera(int a) { (void)a; }
void FISceneCameraExact(void) {}
void FISceneCameraGlide(int track, const struct CameraGlide *glide, const int *value, int easing)
{ (void)track; (void)glide; (void)value; (void)easing; }
void FICameraCut(void) {}
void FISceneCameraCommand(void) {}
void FIAreaShift(int a, int b) { (void)a; (void)b; }
void FICameraUpdate(void) {}
