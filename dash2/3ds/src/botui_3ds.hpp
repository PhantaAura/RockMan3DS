#pragma once
/* Native Nintendo 3DS Bottom-Screen UI for RockManDash2 (Mega Man Legends 2).
 * 1-to-1 visual, layout, icon, gesture, and feature parity with RockMan3DS v1.5.2:
 *   - Crisp antialiased 3DS shared system font + wide-bearing trim + bold pass
 *   - 100% authentic Capcom PS1 disc art decoded at runtime (BYOG):
 *       * Real 3D MegaMan Head (bone 1, auto-oriented front) & 3D Mega Buster (bone 7) from PL00P000.DAT + PL00T.DAT
 *       * Real PS1 Sub-Screen scrolling backdrop (INIT.DAT/GAME.DAT tpage 0x0d clut 0x7f92)
 *       * Real PS1 16x16 Item/Equipment icons & Zenny digits from INIT.DAT/GAME.DAT
 *       * Lazy-loaded real PS1 2D World Map from ST01T.DAT on Map Page 2!
 *   - Exact 5-tab rail (Status, Map, Equip, Finds, Options) + exact MML1 v1.5.2 screens & touch gestures:
 *       * Drag = touch orbit camera, Hold = touch Lock-On (R2), Double-tap = touch Look (L2)
 *       * Status: Call Data (Save Anywhere!) + Center + Swap + 8-segment LIFE/ENERGY + Completion bar
 *       * Map: Borderless Area Map + World Map (ST01T.DAT) + Prev / Locate / Next
 *       * Equip: Direct 1-tap shortcuts into MML2's Buster Parts, Special Weapons, Items, Key Items!
 *       * Finds: Area/Room Chest tracker + Overall 100% Completion (Page 1/2 & 2/2)
 *       * Options + Report/System + Recent Log + Export report/log!
 */
#include <3ds.h>
#include <citro3d.h>
#include <cstdint>
#include <vector>

namespace od::rm2 {

enum UiMode : int {
    MODE_TITLE    = 0,
    MODE_PLAY     = 1,
    MODE_MENU     = 2,
    MODE_DIALOGUE = 3,
    MODE_CUTSCENE = 4,
};

/* Direct submenu jump targets triggered from the Equip tab (matching MML1's psx_touch_submenu!) */
enum EquipJump : int {
    JUMP_NONE        = 0,
    JUMP_BUSTER      = 1, // Status -> Equipment -> Buster Parts
    JUMP_WEAPONS     = 2, // Status -> Equipment -> Special Weapons
    JUMP_ITEMS       = 3, // Status -> Items -> Items
    JUMP_KEY_ITEMS   = 4, // Status -> Items -> Key Items
};

struct Settings3DS {
    bool widescreen = true;       // 400x240 vs 320x240
    bool stereo3d = true;         // Hardware Stereo 3D slider
    bool modernControls = true;   // 3D analog + free orbit camera vs PS1 tank
    bool fps60 = false;           // Legacy settings key, interpolation is disabled
    bool smoothTex = false;       // Bilinear vs sharp PS1 nearest
    bool updateAlerts = false;
    bool showFps = false;         // FPS readout in bottom status objective strip
    bool audioMute = false;       // Quick mute toggle
    bool gyroAim = false;         // 3DS gyro fine camera aim
    bool invertCamX = false;      // Invert C-Stick / touch camera X
    int  btnPreset = 0;           // 0=Standard, 1=Swap A/B, 2=Shooter
    int  shoulderMode = 0;        // 0=Orbit/Turn, 1=Strafe
    bool lockonToggle = false;    // false=Hold, true=Toggle
    int  uiTheme = 0;             // 0=Blue, 1=Dark, 2=Dim, 3=Off (backlight off)
    bool bottomGauges = true;     // Show 8-segment LIFE & ENERGY gauges on Status
    bool bottomMotion = true;     // Smooth animated diagonal PS1 background
    bool isNew3DS = false;
};

struct MapExitDot {
    float x = 0.0f;
    float z = 0.0f;
};

struct RoomMapCache {
    int stage = -1;
    int sub = -1;
    int x0 = 0, z0 = 0;
    int w = 0, h = 0;
    int minX = 0, maxX = -1, minZ = 0, maxZ = -1;
    std::vector<uint8_t> cells;
    std::vector<MapExitDot> exits;
    bool valid() const { return w > 0 && h > 0 && maxX >= minX && maxZ >= minZ; }
};

struct StageFindEntry {
    uint8_t room = 0;
    uint8_t type = 0;       // 0=Buster parts, 1=Special weapons, 2=Gear & keys, 3=Items, 4=Zenny/Other
    uint16_t openedFlag = 0;
    uint32_t content = 0;
    bool collected = false;
    char rewardName[40]{};  // Decoded directly from disc's PS1 item name bank once collected!
};

struct StageFindIndex {
    static constexpr int kFindTypes = 5;
    int stage = -1;
    int roomCount = 0;
    std::vector<StageFindEntry> entries;
    int found = 0;
    int total = 0;
    int roomLeft = 0;
    int available[kFindTypes]{};
    int collected[kFindTypes]{};
};

struct HudSnapshot {
    UiMode mode = MODE_TITLE;
    int menuKind = 0;             // 0=Menu, 1=Map, 2=Items, 3=Equipment, 4=Options, 5=Shop, 6=Dev Room, 7=Call Data
    int stage = 0;
    int sub = 0;
    int hp = 0;
    int maxHp = 0;
    int zenny = 0;
    int specialWeapon = 0;
    int activeSpecial = 0;
    bool specialAllowed = false;
    bool canSwapArm = false;
    bool canCallData = false;
    int energy = 0;
    int energyMax = 0;
    bool energyInfinite = false;
    int canteenLevel = 0;
    int canteenMax = 0;
    static constexpr int kCheckGroups = 10;
    int checkDone[kCheckGroups]{};
    int checkLimit[kCheckGroups]{};
    int completionTotal = 0;
    int completionLimit = 0;
    int roomChestsTotal = 0;
    int roomChestsFound = 0;
    uint16_t roomChestOpenedMask = 0;
    float playerCellX = 0.0f;
    float playerCellZ = 0.0f;
    float playerYawRad = 0.0f;
    int fps = 0;
    int linearFreeKB = 0;
    int heapUsedKB = 0;
    bool audioReady = false;
    uint32_t frameTick = 0;
};

struct SaveSlotInfo {
    bool used = false;
    bool damaged = false;
    uint8_t stage = 0;
    uint8_t area = 0;
    uint32_t playTime = 0;
};

struct BotActions {
    float touchCamDx = 0.0f;
    float touchCamDy = 0.0f;
    bool centerCam = false;
    bool callData = false;
    int  saveSlotReq = -1;        // 0..4 when user picks a slot in Call Data Save Anywhere modal
    bool swapArm = false;
    bool toggleLockLatch = false;
    EquipJump equipJump = JUMP_NONE;
    uint16_t padPulse = 0;        // Includes Touch Keypad, Start/Next/Skip, Touch Lock-On (R2), Touch Look (L2)
    bool settingsChanged = false;
};

class BotUI3DS {
public:
    bool init(shaderProgram_s* prog2d, int uProj2d, int uEye2d);
    void loadGameArt(); // Decodes real PS1 3D head/buster, backdrop, item icons & digits from bound disc
    void shutdown();

    void loadSettings(Settings3DS& s);
    void saveSettings(const Settings3DS& s);
    void restoreBacklight();
    void cancelTouchLook() { touchLook_ = false; }

    void invalidate() { forceRedraw_ = 2; }
    void pushLog(const char* line);
    void setRoomMap(RoomMapCache&& map) { roomMap_ = std::move(map); forceRedraw_ = 2; }
    void setStageFinds(StageFindIndex&& finds) { finds_ = std::move(finds); findOpen_ = false; findPage_ = 0; forceRedraw_ = 2; }
    StageFindIndex& stageFinds() { return finds_; }

    void openCallData(const SaveSlotInfo slots[5]);
    void updateCallDataSlots(const SaveSlotInfo slots[5], int savedSlot, bool ok);
    void closeCallData();
    bool isCallDataOpen() const { return tab_ == TAB_CALLDATA; }

    BotActions updateTouch(u32 kDown, u32 kHeld, u32 kUp, const touchPosition& touch,
                           const HudSnapshot& snap, Settings3DS& s);
    void render(C3D_RenderTarget* target, float slider3d, const HudSnapshot& snap, const Settings3DS& s);

private:
    enum Tab { TAB_STATUS = 0, TAB_MAP = 1, TAB_EQUIP = 2, TAB_FINDS = 3, TAB_OPTIONS = 4, TAB_REPORT = 5, TAB_CALLDATA = 6 };
    enum OptPage { OPT_HOME = 0, OPT_CONTROLS = 1, OPT_VIDEO = 2, OPT_BOTTOM = 3, OPT_LOG = 4, OPT_UPDATES = 5, OPT_MODS = 6 };

    struct Vert {
        float x, y;
        float u, v;
        uint8_t r, g, b, a;
        float depth;
    };
    struct Span {
        uint32_t first;
        uint32_t count;
        int texMode; // -1=solid, -2=fallback 5x7, -3=linear atlas (3D/symbols/bg), -4=world map, -5=nearest PS1 icons/digits, >=0=sysfont
    };

    bool initSystemFont();
    bool initFallbackFont();
    bool initAtlas();
    void ensureWorldMapLoaded();
    void setBacklightOff(bool off);
    bool exportSessionReport(const HudSnapshot& snap, const Settings3DS& s, bool includeLog);

    void emitQuad(float x0, float y0, float x1, float y1,
                  float u0, float v0, float u1, float v1,
                  uint32_t cTop, uint32_t cBot, int texMode);
    void rect(float x, float y, float w, float h, uint32_t rgb, uint8_t a = 255);
    void atlasSprite(float x, float y, float w, float h, float u, float v, float tw, float th, bool edgeInset = true);
    void pixelSprite(float x, float y, float w, float h, float u, float v, float tw, float th);
    void symbol(int symId, float x, float y, float size);
    void ps1ItemIcon(int kind, float x, float y, float size);
    void windowFrame(float x, float y, float w, float h, uint32_t fill, uint8_t a, bool selected);
    void panel(float x, float y, float w, float h, bool down);
    void button(float x, float y, float w, float h, const char* text, int id);
    float layoutText(float x, float y, float scale, const char* s, bool draw, uint32_t rgb, uint8_t a);
    void label(float x, float y, float w, float scale, const char* s, uint32_t rgb, bool centered);
    void statusGauge(float y, const char* name, int val, int maxVal, bool energy, bool infinite);
    void completionBar(float x, float y, float w, int done, int limit);
    void percentText(char* out, size_t sz, int done, int limit) const;

    void drawRail();
    void drawContent(const HudSnapshot& snap, const Settings3DS& s);
    void drawStatus(const HudSnapshot& snap, const Settings3DS& s);
    void drawMap(const HudSnapshot& snap);
    void drawEquip(const HudSnapshot& snap);
    void drawFinds(const HudSnapshot& snap);
    void drawRoomFinds(const HudSnapshot& snap);
    void drawUpdates(const Settings3DS&);
    void drawOptions(const Settings3DS& s);
    void drawReport(const HudSnapshot& snap, const Settings3DS& s);
    void drawCallData();

    static constexpr uint32_t kMaxVerts = 24576;
    static constexpr uint32_t kMaxSpans = kMaxVerts / 6;

    shaderProgram_s* prog2d_ = nullptr;
    int uProj2d_ = -1;
    int uEye2d_ = -1;
    C3D_Mtx proj_{};
    Vert* vbo_ = nullptr;
    uint32_t vertCount_ = 0;
    Span* spans_ = nullptr;
    uint32_t spanCount_ = 0;

    C3D_Tex* sysfontSheets_ = nullptr;
    int sysfontNumSheets_ = 0;
    bool sysfontReady_ = false;
    C3D_Tex fallbackFont_{};
    bool fallbackReady_ = false;
    C3D_Tex atlasTex_{};
    bool atlasReady_ = false;
    C3D_Tex pixelTex_{};   // Dedicated 128x64 GPU_NEAREST sheet for crisp 16x16 PS1 item icons & 8x16 Zenny digits!
    bool pixelTexReady_ = false;
    C3D_Tex worldMapTex_{};
    int worldMapState_ = 0; // 0=not tried, 1=loaded, -1=unavailable

    bool hasHeadArt_ = false;
    bool hasDataArt_ = false;
    bool hasBusterArt_ = false;
    bool hasBgArt_ = false;
    bool hasItemIcons_ = false;
    bool hasPs1Digits_ = false;
    int canteenIconKind_ = 5;
    int keyItemIconKind_ = 9;
    int zennyIconKind_ = 6;
    bool lcdReady_ = false;
    SaveSlotInfo callDataSlots_[5]{};
    int callDataMsgSlot_ = -1;
    int callDataStatus_ = 0; // 0=idle, 1=saved ok, -1=failed
    uint32_t callDataGen_ = 0;
    uint32_t lastCallDataGen_ = 0;
    bool backlightOff_ = false;
    bool ready_ = false;

    Tab tab_ = TAB_STATUS;
    OptPage optPage_ = OPT_HOME;
    int mapPage_ = 0;          // 0=Area Map, 1=World Map (ST01T.DAT)
    int findsWorldView_ = 0;   // 0=Area/Room Finds, 1=Overall 1/2, 2=Overall 2/2
    bool findOpen_ = false;    // MML1 exact room_view drill-down!
    int findRoom_ = 0;
    int findPage_ = 0;
    int exportResult_ = 0;     // 0=none, 1=saved, -1=failed

    // Exact MML1 v1.5.2 touch gesture state (drag camera / hold lock-on / double-tap look!)
    int pressedId_ = -1;
    UiMode originMode_ = MODE_TITLE;
    int startX_ = 0, startY_ = 0;
    int lastX_ = 0, lastY_ = 0;
    bool drag_ = false;
    int holdTicks_ = 0;
    int tapWait_ = 0;
    bool touchLook_ = false;
    int forceRedraw_ = 2;

    uint32_t bgTileFirst_ = 0;
    uint32_t bgTileEnd_ = 0;
    int prevBgPhase_ = 0;

    HudSnapshot lastSnap_{};
    Tab lastTab_ = TAB_STATUS;
    OptPage lastOptPage_ = OPT_HOME;
    int lastMapPage_ = 0;
    int lastFindsWorld_ = 0;
    bool lastFindOpen_ = false;
    int lastFindRoom_ = 0;
    int lastFindsPage_ = 0;
    int lastFindsFound_ = -1;
    int lastFindsTotal_ = -1;
    int lastExport_ = 0;
    int lastPressed_ = -1;
    bool lastTouchLook_ = false;
    bool lastOff_ = false;
    int lastTheme_ = -1;
    bool lastGauges_ = true;
    bool lastMotion_ = true;
    uint32_t lastLogGen_ = 0;

    RoomMapCache roomMap_;
    StageFindIndex finds_;

    static constexpr int kLogLines = 22;
    static constexpr int kLogLen = 46;
    char logRing_[kLogLines][kLogLen]{};
    int logHead_ = 0;
    uint32_t logGen_ = 0;
};

} // namespace od::rm2
