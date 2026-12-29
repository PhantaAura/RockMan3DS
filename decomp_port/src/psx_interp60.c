/* RockMan3DS — True 60 FPS Interpolated Frame Renderer for New 3DS.
 *
 * Mega Man Legends runs its simulation & audio at fixed 30 Hz (Vsync_wait = 2).
 * On New 3DS (804 MHz + L2 cache), this module renders a true midpoint (t = 0.5)
 * interpolated 3D frame on VBlank 1 between tick T-1 and tick T:
 *   - Interpolates Camera (pos, dist, yaw, pitch -> exact view matrix via func_80037FB4)
 *   - Interpolates Mega Man & Player_work[0..1] skeletal joints (pos + 15 joint pos/mtx)
 *   - Interpolates WORK_5A4[4] bosses/NPCs (24 parts) & WORK_3C0[16] enemies/NPCs (11 parts)
 *   - Interpolates SHL_WORK[32] & PL_SHL_WORK[16] projectiles
 *   - Preserves 2D HUD, billboard queue, skybox scroll counters, and exact Tick T transforms
 *   - Automatically skips interpolation on camera cuts, stage transitions, or heavy frames
 *     (adaptive 60/30 fallback so gameplay speed, physics, and XA audio stay 100% PS1-exact).
 */
#include <3ds.h>
#include "psx_mem.h"
#include "psx_botui.h"
#include "psyq/libgpu.h"
#include "display.h"
#include "game.h"
#include "scene.h"
#include "moji.h"
#include "code_8006430C.h"
#include <math.h>
#include "player.h"
#include "code_8001F828.h"
#include "code_80027678.h"
#include "code_8002E7A8.h"
#include "code_80037FB4.h"
#include <stdlib.h>
#include <string.h>

extern volatile uint32 Vsync_count;
extern int g_psx_in_interp_frame;
extern void psx_vsync_wait_step(void);
extern void psx_draw_midframe(u_long *, const DRAWENV *, const DISPENV *);

static VECTOR g_rec_cam_pos;
static sint32 g_rec_cam_dist  = 0;
static sint32 g_rec_cam_yaw   = 0;
static sint32 g_rec_cam_pitch = 0;
static int    g_rec_cam_valid = 0;
static int    g_cam_rec_mute  = 0;

void psx_interp60_record_cam(const void *pos, int dist, int ang_y, int ang_x) {
    if (g_cam_rec_mute || !pos) return;
    memcpy(&g_rec_cam_pos, pos, sizeof(VECTOR));
    g_rec_cam_dist  = (sint32)dist;
    g_rec_cam_yaw   = (sint32)ang_y;
    g_rec_cam_pitch = (sint32)ang_x;
    g_rec_cam_valid = 1;
}

extern uint32 D_800988FC;
extern sint32 D_80098970;
extern sint32 D_80098A78;
extern sint32 D_80098824;
extern sint32 D_80098810;
extern ROOM_MODEL D_800BBA90[11];
extern WORK_5A4 D_800C3580[4];
extern WORK_3C0 D_8009F108[16];
extern SHL_WORK D_8009CF88[32];
extern PL_SHL_WORK D_800BFB20[16];
extern u_long D_800A4D40[2][0x1000];
extern u_long D_8009BF88[2][0x200];
extern u_long D_8009AE48[2][0x200];

extern void func_80037FB4(VECTOR *pos, sint32 dist, sint32 ang_y, sint32 ang_x);
extern void Map_draw(void);
extern void Room_model_update(void);
extern void Obj_draw_all(void);
extern void Model_draw_all(void);

typedef struct {
    uint8_t active;
    SVECTOR pos;
    SVECTOR joint_pos[15];
    MATRIX  joint_mtx[15];
} PlSnap;

typedef struct {
    uint8_t active;
    uint8_t id;
    SVECTOR pos;
    CHILD_POS pos_180[24];
    MATRIX  mtx_240[24];
} W5A4Snap;

typedef struct {
    uint8_t active;
    uint8_t id;
    SVECTOR pos;
    CHILD_POS pos_180[13];
    MATRIX  mtx_1E8[11];
} W3C0Snap;

typedef struct {
    uint8_t active;
    uint8_t id;
    SVECTOR pos;
} ShlSnap;

typedef struct {
    VECTOR cam_pos;
    sint32 cam_dist;
    sint32 cam_yaw;
    sint32 cam_pitch;
    PlSnap   pl[2];
    W5A4Snap w5a4[4];
    W3C0Snap w3c0[16];
    ShlSnap  shl[32];
    ShlSnap  pl_shl[16];
} InterpState;

static InterpState g_prev;
static InterpState g_curr;
static int g_prev_valid = 0;
static uint8_t g_prev_stage = 0xFF;
static uint8_t g_prev_area  = 0xFF;
static uint8_t g_prev_r1    = 0xFF;
static uint16_t g_prev_tick = 0;

static inline sint32 lerp_i32(sint32 a, sint32 b) {
    return (a + b) >> 1;
}

static inline sint16 lerp_i16(sint16 a, sint16 b) {
    return (sint16)(((sint32)a + (sint32)b) >> 1);
}

static inline sint32 lerp_ang12(sint32 a, sint32 b) {
    sint32 diff = ((b - a + 0x800) & 0xFFF) - 0x800;
    return (a + (diff >> 1)) & 0xFFF;
}

static inline int pos_near(const SVECTOR *a, const SVECTOR *b, int max_delta) {
    int dx = abs((int)a->vx - (int)b->vx);
    int dy = abs((int)a->vy - (int)b->vy);
    int dz = abs((int)a->vz - (int)b->vz);
    return (dx + dy + dz) < max_delta;
}

static void lerp_mtx3x3(MATRIX *dst, const MATRIX *a, const MATRIX *b) {
    /* Orthonormalize the midpoint basis while retaining each joint's scale.
     * Leave the current pose intact for degenerate or near-opposite bases. */
    float m[3][3], scale[3];
    for (int r=0; r<3; ++r) {
        float len=0;
        for (int c=0; c<3; ++c) {
            m[r][c] = a->m[r][c] + b->m[r][c];
            len += (float)b->m[r][c]*b->m[r][c];
        }
        scale[r] = sqrtf(len);
        for (int j=0; j<r; ++j) {
            float dot=0;
            for (int c=0; c<3; ++c) dot += m[r][c]*m[j][c];
            for (int c=0; c<3; ++c) m[r][c] -= dot*m[j][c];
        }
        len=0;
        for (int c=0; c<3; ++c) len += m[r][c]*m[r][c];
        if (len < 64 || scale[r] > 32767) return;
        float inv=1.0f/sqrtf(len);
        for (int c=0; c<3; ++c) m[r][c]*=inv;
    }
    for (int r=0; r<3; ++r)
        for (int c=0; c<3; ++c) dst->m[r][c] = (sint16)lroundf(m[r][c]*scale[r]);
}

static void capture_state(InterpState *st) {
    st->cam_pos   = g_rec_cam_pos;
    st->cam_dist  = g_rec_cam_dist;
    st->cam_yaw   = g_rec_cam_yaw;
    st->cam_pitch = g_rec_cam_pitch;

    for (int i = 0; i < 2; i++) {
        const PL_WORK *p = &Player_work[i];
        st->pl[i].active = ((sint8)p->be_flag & p->flags & 2) ? 1 : 0;
        if (st->pl[i].active) {
            st->pl[i].pos = p->pos;
            memcpy(st->pl[i].joint_pos, p->joint_pos, sizeof(st->pl[i].joint_pos));
            memcpy(st->pl[i].joint_mtx, p->joint_mtx, sizeof(st->pl[i].joint_mtx));
        }
    }
    for (int i = 0; i < 4; i++) {
        const WORK_5A4 *w = &D_800C3580[i];
        st->w5a4[i].active = ((sint8)w->be_flag & w->flags & 2) ? 1 : 0;
        if (st->w5a4[i].active) {
            st->w5a4[i].id = w->id;
            st->w5a4[i].pos = w->pos;
            memcpy(st->w5a4[i].pos_180, w->pos_180, sizeof(st->w5a4[i].pos_180));
            memcpy(st->w5a4[i].mtx_240, w->mtx_240, sizeof(st->w5a4[i].mtx_240));
        }
    }
    for (int i = 0; i < 16; i++) {
        const WORK_3C0 *w = &D_8009F108[i];
        st->w3c0[i].active = ((sint8)w->be_flag & w->flags & 2) ? 1 : 0;
        if (st->w3c0[i].active) {
            st->w3c0[i].id = w->id;
            st->w3c0[i].pos = w->pos;
            memcpy(st->w3c0[i].pos_180, w->pos_180, sizeof(st->w3c0[i].pos_180));
            memcpy(st->w3c0[i].mtx_1E8, w->mtx_1E8, sizeof(st->w3c0[i].mtx_1E8));
        }
    }
    for (int i = 0; i < 32; i++) {
        const SHL_WORK *s = &D_8009CF88[i];
        st->shl[i].active = (s->be_flag != 0) ? 1 : 0;
        if (st->shl[i].active) {
            st->shl[i].id = s->id;
            st->shl[i].pos = s->pos;
        }
    }
    for (int i = 0; i < 16; i++) {
        const PL_SHL_WORK *s = &D_800BFB20[i];
        st->pl_shl[i].active = (s->be_flag != 0) ? 1 : 0;
        if (st->pl_shl[i].active) {
            st->pl_shl[i].id = s->id;
            st->pl_shl[i].pos = s->pos;
        }
    }
}

static void apply_midpoint(const InterpState *a, const InterpState *b) {
    VECTOR mid_cam;
    mid_cam.vx = lerp_i32(a->cam_pos.vx, b->cam_pos.vx);
    mid_cam.vy = lerp_i32(a->cam_pos.vy, b->cam_pos.vy);
    mid_cam.vz = lerp_i32(a->cam_pos.vz, b->cam_pos.vz);
    sint32 mid_dist  = lerp_i32(a->cam_dist, b->cam_dist);
    sint32 mid_yaw   = lerp_ang12(a->cam_yaw, b->cam_yaw);
    sint32 mid_pitch = lerp_ang12(a->cam_pitch, b->cam_pitch);
    func_80037FB4(&mid_cam, mid_dist, mid_yaw, mid_pitch);

    for (int i = 0; i < 2; i++) {
        if (a->pl[i].active && b->pl[i].active && pos_near(&a->pl[i].pos, &b->pl[i].pos, 1024)) {
            PL_WORK *p = &Player_work[i];
            p->pos.vx = lerp_i16(a->pl[i].pos.vx, b->pl[i].pos.vx);
            p->pos.vy = lerp_i16(a->pl[i].pos.vy, b->pl[i].pos.vy);
            p->pos.vz = lerp_i16(a->pl[i].pos.vz, b->pl[i].pos.vz);
            for (int j = 0; j < 15; j++) {
                p->joint_pos[j].vx = lerp_i16(a->pl[i].joint_pos[j].vx, b->pl[i].joint_pos[j].vx);
                p->joint_pos[j].vy = lerp_i16(a->pl[i].joint_pos[j].vy, b->pl[i].joint_pos[j].vy);
                p->joint_pos[j].vz = lerp_i16(a->pl[i].joint_pos[j].vz, b->pl[i].joint_pos[j].vz);
                lerp_mtx3x3(&p->joint_mtx[j], &a->pl[i].joint_mtx[j], &b->pl[i].joint_mtx[j]);
            }
        }
    }
    for (int i = 0; i < 4; i++) {
        if (a->w5a4[i].active && b->w5a4[i].active && a->w5a4[i].id == b->w5a4[i].id &&
            pos_near(&a->w5a4[i].pos, &b->w5a4[i].pos, 1024)) {
            WORK_5A4 *w = &D_800C3580[i];
            w->pos.vx = lerp_i16(a->w5a4[i].pos.vx, b->w5a4[i].pos.vx);
            w->pos.vy = lerp_i16(a->w5a4[i].pos.vy, b->w5a4[i].pos.vy);
            w->pos.vz = lerp_i16(a->w5a4[i].pos.vz, b->w5a4[i].pos.vz);
            for (int j = 0; j < 24; j++) {
                w->pos_180[j].x = (uint16)lerp_i16((sint16)a->w5a4[i].pos_180[j].x, (sint16)b->w5a4[i].pos_180[j].x);
                w->pos_180[j].y = (uint16)lerp_i16((sint16)a->w5a4[i].pos_180[j].y, (sint16)b->w5a4[i].pos_180[j].y);
                w->pos_180[j].z = (uint16)lerp_i16((sint16)a->w5a4[i].pos_180[j].z, (sint16)b->w5a4[i].pos_180[j].z);
                lerp_mtx3x3(&w->mtx_240[j], &a->w5a4[i].mtx_240[j], &b->w5a4[i].mtx_240[j]);
            }
        }
    }
    for (int i = 0; i < 16; i++) {
        if (a->w3c0[i].active && b->w3c0[i].active && a->w3c0[i].id == b->w3c0[i].id &&
            pos_near(&a->w3c0[i].pos, &b->w3c0[i].pos, 1024)) {
            WORK_3C0 *w = &D_8009F108[i];
            w->pos.vx = lerp_i16(a->w3c0[i].pos.vx, b->w3c0[i].pos.vx);
            w->pos.vy = lerp_i16(a->w3c0[i].pos.vy, b->w3c0[i].pos.vy);
            w->pos.vz = lerp_i16(a->w3c0[i].pos.vz, b->w3c0[i].pos.vz);
            for (int j = 0; j < 13; j++) {
                w->pos_180[j].x = (uint16)lerp_i16((sint16)a->w3c0[i].pos_180[j].x, (sint16)b->w3c0[i].pos_180[j].x);
                w->pos_180[j].y = (uint16)lerp_i16((sint16)a->w3c0[i].pos_180[j].y, (sint16)b->w3c0[i].pos_180[j].y);
                w->pos_180[j].z = (uint16)lerp_i16((sint16)a->w3c0[i].pos_180[j].z, (sint16)b->w3c0[i].pos_180[j].z);
            }
            for (int j = 0; j < 11; j++) {
                lerp_mtx3x3(&w->mtx_1E8[j], &a->w3c0[i].mtx_1E8[j], &b->w3c0[i].mtx_1E8[j]);
            }
        }
    }
    for (int i = 0; i < 32; i++) {
        if (a->shl[i].active && b->shl[i].active && a->shl[i].id == b->shl[i].id &&
            pos_near(&a->shl[i].pos, &b->shl[i].pos, 1024)) {
            SHL_WORK *s = &D_8009CF88[i];
            s->pos.vx = lerp_i16(a->shl[i].pos.vx, b->shl[i].pos.vx);
            s->pos.vy = lerp_i16(a->shl[i].pos.vy, b->shl[i].pos.vy);
            s->pos.vz = lerp_i16(a->shl[i].pos.vz, b->shl[i].pos.vz);
        }
    }
    for (int i = 0; i < 16; i++) {
        if (a->pl_shl[i].active && b->pl_shl[i].active && a->pl_shl[i].id == b->pl_shl[i].id &&
            pos_near(&a->pl_shl[i].pos, &b->pl_shl[i].pos, 1024)) {
            PL_SHL_WORK *s = &D_800BFB20[i];
            s->pos.vx = lerp_i16(a->pl_shl[i].pos.vx, b->pl_shl[i].pos.vx);
            s->pos.vy = lerp_i16(a->pl_shl[i].pos.vy, b->pl_shl[i].pos.vy);
            s->pos.vz = lerp_i16(a->pl_shl[i].pos.vz, b->pl_shl[i].pos.vz);
        }
    }
}

static void restore_entities(const InterpState *b) {
    for (int i = 0; i < 2; i++) {
        if (b->pl[i].active) {
            PL_WORK *p = &Player_work[i];
            p->pos = b->pl[i].pos;
            memcpy(p->joint_pos, b->pl[i].joint_pos, sizeof(p->joint_pos));
            memcpy(p->joint_mtx, b->pl[i].joint_mtx, sizeof(p->joint_mtx));
        }
    }
    for (int i = 0; i < 4; i++) {
        if (b->w5a4[i].active) {
            WORK_5A4 *w = &D_800C3580[i];
            w->pos = b->w5a4[i].pos;
            memcpy(w->pos_180, b->w5a4[i].pos_180, sizeof(w->pos_180));
            memcpy(w->mtx_240, b->w5a4[i].mtx_240, sizeof(w->mtx_240));
        }
    }
    for (int i = 0; i < 16; i++) {
        if (b->w3c0[i].active) {
            WORK_3C0 *w = &D_8009F108[i];
            w->pos = b->w3c0[i].pos;
            memcpy(w->pos_180, b->w3c0[i].pos_180, sizeof(w->pos_180));
            memcpy(w->mtx_1E8, b->w3c0[i].mtx_1E8, sizeof(w->mtx_1E8));
        }
    }
    for (int i = 0; i < 32; i++) {
        if (b->shl[i].active) D_8009CF88[i].pos = b->shl[i].pos;
    }
    for (int i = 0; i < 16; i++) {
        if (b->pl_shl[i].active) D_800BFB20[i].pos = b->pl_shl[i].pos;
    }
}

/* Count simulation intervals rather than interpolated frames. A busy
 * GPU can take two vblanks per draw even when Vsync_count is zero. */
static u64 sample_start;
static unsigned sample_count, cooldown;
static int midpoint_budget(u64 now, int eligible) {
    if (cooldown) {
        --cooldown;
        return 0;
    }
    if (!eligible) {
        sample_count = 0;
        return 0;
    }
    if (sample_count == 4) {
        sample_count = 0;
        /* Below 27 simulation ticks/sec, retry after 90 ticks. */
        if (now - sample_start > (u64)SYSCLOCK_ARM11 * 4 / 27) {
            cooldown = 89;
            return 0;
        }
    }
    if (sample_count++ == 0) sample_start = now;
    return 1;
}

void psx_interp60_reset(void) {
    sample_count = cooldown = 0;
    g_prev_valid = g_rec_cam_valid = 0;
}

void psx_interp60_midframe(void) {
    if (!g_3ds_60fps || !g_3ds_is_n3ds) {
        psx_interp60_reset();
        return;
    }
    if (Scene_work.unk00 || psx_message_active(Moji_flag) || D_80098910.active_0 || Game_work.routine_1 != 2 ||
        psx_ui_modal() || D_80098824 != 0 || D_80098810 != 0 || Game_work.routine_0 != 3 || g_psx_scratchpad[1] != 2 || !g_rec_cam_valid) {
        psx_interp60_reset();
        return;
    }

    capture_state(&g_curr);

    uint16_t cur_tick = *((uint16_t *)(g_psx_scratchpad + 0x0002));
    int can_interp = 0;
    if (g_prev_valid &&
        g_prev_stage == Game_work.stage_no &&
        g_prev_area  == Game_work.area_no &&
        g_prev_r1    == Game_work.routine_1 &&
        (uint16_t)(g_prev_tick + 1u) == cur_tick &&
        Vsync_count == 0) {
        /* Reject camera cuts / teleports so cutscene cuts stay razor-sharp */
        int cam_d = abs(g_curr.cam_pos.vx - g_prev.cam_pos.vx) +
                    abs(g_curr.cam_pos.vy - g_prev.cam_pos.vy) +
                    abs(g_curr.cam_pos.vz - g_prev.cam_pos.vz);
        int dyaw = abs(((g_curr.cam_yaw - g_prev.cam_yaw + 0x800) & 0xFFF) - 0x800);
        int dpitch = abs(((g_curr.cam_pitch - g_prev.cam_pitch + 0x800) & 0xFFF) - 0x800);
        if (cam_d < 3000 && dyaw < 512 && dpitch < 384) {
            can_interp = 1;
        }
    }

    if (midpoint_budget(svcGetSystemTick(), can_interp)) {
        /* Pace strictly to VBlank 1 (16.67 ms midpoint between Full T-1 and Full T) */
        psx_vsync_wait_step();

        if (!g_prev_valid || g_psx_scratchpad[0] > 1) return;
        uint8_t buf = g_psx_scratchpad[0];
        static uint8_t scratch[sizeof(g_psx_scratchpad)];
        memcpy(scratch, g_psx_scratchpad, sizeof(scratch));
        static u_long saved_ot[0x1400];
        memcpy(saved_ot, D_800A4D40[buf], 0x4000);
        memcpy(saved_ot+0x1000, D_8009BF88[buf], 0x800);
        memcpy(saved_ot+0x1200, D_8009AE48[buf], 0x800);
        u_long saved_disp_ot[8];
        memcpy(saved_disp_ot, Disp_env_ptr->ot, sizeof(saved_disp_ot));
        void *saved_prim_ptr = *((void **)(g_psx_scratchpad + 0x0070));
        uint32_t saved_bb_cnt = D_800988FC;
        sint32 saved_room_cnt = D_80098970;
        sint32 saved_room_scr = D_80098A78;
        ROOM_MODEL saved_rooms[11];
        memcpy(saved_rooms, D_800BBA90, sizeof(saved_rooms));
        CAMERA_WORK saved_cam = D_800A3958.work;
        uint8_t saved_scr_cam[0x34];
        memcpy(saved_scr_cam, g_psx_scratchpad + 0x0008, sizeof(saved_scr_cam));

        g_psx_in_interp_frame = 1;
        g_cam_rec_mute = 1;
        apply_midpoint(&g_prev, &g_curr);

        Map_draw();
        Room_model_update();
        Obj_draw_all();
        Model_draw_all();
        ((P_TAG *)(D_800A4D40[buf]))->addr = (u_long)(((P_TAG *)(&Disp_env_ptr->ot[4]))->addr);
        ((P_TAG *)(&Disp_env_ptr->ot[4]))->addr = (u_long)(&D_800A4D40[buf][0x1000] - 1);

        psx_draw_midframe(&Disp_env_ptr->ot[7], &Disp_env_ptr->draw, &Disp_env_ptr->disp);
        g_psx_in_interp_frame = 0;

        /* Restore exact Tick T transforms, camera, skybox, billboard queue, and OT state */
        func_80037FB4(&g_curr.cam_pos, g_curr.cam_dist, g_curr.cam_yaw, g_curr.cam_pitch);
        g_cam_rec_mute = 0;
        D_800A3958.work = saved_cam;
        memcpy(g_psx_scratchpad + 0x0008, saved_scr_cam, sizeof(saved_scr_cam));
        restore_entities(&g_curr);

        memcpy(Disp_env_ptr->ot, saved_disp_ot, sizeof(saved_disp_ot));
        *((void **)(g_psx_scratchpad + 0x0070)) = saved_prim_ptr;
        D_800988FC = saved_bb_cnt;
        D_80098970 = saved_room_cnt;
        D_80098A78 = saved_room_scr;
        memcpy(D_800BBA90, saved_rooms, sizeof(saved_rooms));
        memcpy(g_psx_scratchpad, scratch, sizeof(scratch));
        memcpy(D_800A4D40[buf], saved_ot, 0x4000);
        memcpy(D_8009BF88[buf], saved_ot+0x1000, 0x800);
        memcpy(D_8009AE48[buf], saved_ot+0x1200, 0x800);
    }

    g_prev = g_curr;
    g_prev_stage = Game_work.stage_no;
    g_prev_area  = Game_work.area_no;
    g_prev_r1    = Game_work.routine_1;
    g_prev_tick  = cur_tick;
    g_prev_valid = 1;
}
