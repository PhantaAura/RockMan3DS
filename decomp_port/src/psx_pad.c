#include <3ds.h>
#include "psx_mem.h"
#include "psx_botui.h"
#include "psyq/libapi.h"
#include "pad.h"
#include "game.h"
#include "player.h"
#include "scene.h"
#include "moji.h"
#include "code_80037FB4.h"
#include "code_8006430C.h"
#include "code_8002E7A8.h"
#include "sound.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

extern uint32_t psx_gpu_frame_count(void);
extern sint32 func_8003A154(sint32 target, sint32 step, sint32 limit);

static int g_cam_cstick_x = 0;
static int g_cam_lr_turn = 0;
static int g_cam_recenter = 0;

/* Free-orbit + Kingdom Hearts 358/2 Days touch-swipe camera controller (hooked in Camera_update).
 * In 8-Way 3D mode: keeps camera yaw steady when running left/right/toward camera, while
 * bottom-screen touch swipe, C-Stick, and L/R smoothly orbit the camera (L+R re-centers behind Mega Man).
 * In PS1 Tank mode: preserves exact original PS1 camera follow + optional touch swipe! */
int32_t psx_camera_orbit_yaw(int32_t cur_ang, int32_t target_ang, int32_t step) {
    int tdx = g_3ds_touch_cam_dx;
    g_3ds_touch_cam_dx = 0;
    if (g_3ds_cstick_inv_x) tdx = -tdx;

    if ((!g_3ds_modern_move && !g_cam_recenter) || (PAD_NOW(Joy1) & PAD_R2)) {
        if (tdx != 0 && !(PAD_NOW(Joy1) & PAD_R2)) {
            int turn = tdx * 12;
            if (turn > 0x120) turn = 0x120;
            if (turn < -0x120) turn = -0x120;
            Player_work[0].ang.vy = (sint16)((Player_work[0].ang.vy + turn) & 0xFFF);
        }
        return func_8003A154(target_ang, step, 0x200);
    }

    int32_t ang = cur_ang & 0xFFF;
    if (g_cam_recenter) {
        int32_t diff = (((target_ang & 0xFFF) - ang + 0x800) & 0xFFF) - 0x800;
        const int32_t snap = 0x90;
        if (diff > snap) diff = snap;
        else if (diff < -snap) diff = -snap;
        ang = (ang + diff) & 0xFFF;
    } else {
        int32_t delta = 0;
        /* 1. Kingdom Hearts 358/2 Days bottom-screen touch swipe (1:1 analog feel!) */
        if (tdx != 0) {
            int sw = tdx * 15;
            if (sw > 0x160) sw = 0x160;
            if (sw < -0x160) sw = -0x160;
            delta += sw;
        }
        /* 2. New 3DS C-Stick / CPP analog camera orbit */
        if (g_cam_cstick_x > 16 || g_cam_cstick_x < -16) {
            delta += (g_cam_cstick_x * 3) / 4;
        }
        /* 3. L / R shoulder camera orbit (when Shoulder Mode = Turn Cam) */
        delta += g_cam_lr_turn;
        ang = (ang + delta) & 0xFFF;
    }
    return ang;
}

static uint8_t *g_pad_buf_a = NULL;
static long g_pad_len_a = 0;
static uint8_t *g_pad_buf_b = NULL;
static long g_pad_len_b = 0;
static int g_pad_started = 0;
static int g_irrst_ready = 0;
static int g_gyro_ready  = 0;
static int g_autopress_mode = -1; /* 0=off, 1=title, 2=newgame, 3=data_test */

long InitPAD(char *bufA, long lenA, char *bufB, long lenB) {
    g_pad_buf_a = (uint8_t *)bufA;
    g_pad_len_a = lenA;
    g_pad_buf_b = (uint8_t *)bufB;
    g_pad_len_b = lenB;
    if (g_pad_buf_a && g_pad_len_a >= 8) {
        g_pad_buf_a[0] = 0x00; /* connected */
        g_pad_buf_a[1] = 0x41; /* digital pad */
        g_pad_buf_a[2] = 0xFF;
        g_pad_buf_a[3] = 0xFF;
        memset(g_pad_buf_a + 4, 0x80, 4);
    }
    if (g_pad_buf_b && g_pad_len_b >= 8) {
        g_pad_buf_b[0] = 0xFF; /* disconnected */
        g_pad_buf_b[1] = 0xFF;
        g_pad_buf_b[2] = 0xFF;
        g_pad_buf_b[3] = 0xFF;
    }
    if (!g_irrst_ready) {
        if (R_SUCCEEDED(irrstInit())) {
            g_irrst_ready = 1;
        }
    }
    return 1;
}

long StartPAD(void) {
    g_pad_started = 1;
    return 1;
}

void StopPAD(void) {
    g_pad_started = 0;
}

void ChangeClearPAD(long val) {
    (void)val;
}

void psx_pad_shutdown(void) {
    if (g_gyro_ready) {
        HIDUSER_DisableGyroscope();
        g_gyro_ready = 0;
    }
    if (g_irrst_ready) {
        irrstExit();
        g_irrst_ready = 0;
    }
}

static int player_has_control(void) {
    return (Game_work.routine_0 == 3 &&
            Game_work.routine_1 == 2 &&
            Scene_work.unk00 == 0 &&
            !psx_message_active(Moji_flag) &&
            D_80098910.active_0 == 0 &&
            Player_work[0].routine_0 == 1 &&
            !(Player_work[0].flags_BD & 0x60));
}

static int in_free_gameplay(void) {
    return player_has_control() && Player_work[0].routine_1 <= 8;
}

int psx_can_save_now(void) {
    return !psx_ui_modal() && in_free_gameplay() && Player_work[0].routine_1 <= 1;
}

void psx_pad_poll(void) {
    hidScanInput();
    if (g_irrst_ready) irrstScanInput();

    u32 k = hidKeysHeld();
    u32 kdown = hidKeysDown();
    u32 kup = hidKeysUp();
    circlePosition cpad = {0, 0};
    circlePosition cstick = {0, 0};
    touchPosition touch = {0, 0};
    hidCircleRead(&cpad);
    if (g_irrst_ready) irrstCstickRead(&cstick);
    if (k & KEY_TOUCH) hidTouchRead(&touch);

    if (!g_pad_started || !g_pad_buf_a || g_pad_len_a < 4) return;

    if (g_autopress_mode < 0) {
        FILE *f3 = fopen("sdmc:/3ds/RockMan3DS/autopress_data_test.flag", "rb");
        if (f3) {
            g_autopress_mode = 3;
            fclose(f3);
        } else {
            FILE *f2 = fopen("sdmc:/3ds/RockMan3DS/autopress_newgame.flag", "rb");
            if (f2) {
                g_autopress_mode = 2;
                fclose(f2);
            } else {
                FILE *f1 = fopen("sdmc:/3ds/RockMan3DS/autopress_title.flag", "rb");
                g_autopress_mode = f1 ? 1 : 0;
                if (f1) fclose(f1);
            }
        }
    }

    int modal = psx_ui_modal();
    /* Interactive Mega Man Legends Bottom-Screen UI + KH-style touch-swipe camera handling */
    uint16_t ui = psx_botui_handle_touch((k & KEY_TOUCH) != 0, (kdown & KEY_TOUCH) != 0, (kup & KEY_TOUCH) != 0, touch.px, touch.py);
    if (!g_3ds_gyro_aim && g_gyro_ready && R_SUCCEEDED(HIDUSER_DisableGyroscope()))
        g_gyro_ready = 0;
    if (modal || psx_ui_modal()) {
        g_pad_buf_a[2] = g_pad_buf_a[3] = 0xFF;
        g_cam_lr_turn = g_cam_recenter = g_cam_cstick_x = 0;
        g_3ds_touch_cam_dx = g_3ds_touch_cam_dy = g_3ds_lockon_latched = 0;
        return;
    }
    uint16_t psx = ui;
    if (k & KEY_SELECT) psx |= PAD_SELECT;
    if (k & KEY_START)  psx |= PAD_START;

    /* Shoulders + New 3DS C-Stick / Old 3DS Circle Pad Pro camera controls + Lock-On Toggle.
     * In 8-Way 3D free gameplay, C-Stick X and L/R (Turn Cam mode) drive the smooth free-orbit camera
     * directly (and L+R together smoothly re-center behind Mega Man!). */
    int cstk_x = g_3ds_cstick_inv_x ? -cstick.dx : cstick.dx;
    int free_gp = in_free_gameplay();
    /* R2 enters routine 14. Preserve the mapping until release without
     * enabling saves, weapon changes or free movement during targeting. */
    const int lock_gp = free_gp || (player_has_control() && Player_work[0].routine_1 == 14);
    const int old_lock_layout = !g_3ds_is_n3ds && !g_3ds_shoulder_mode && lock_gp;
    const u32 lock_key = KEY_ZR | (old_lock_layout ? KEY_R : 0);
    g_cam_cstick_x = free_gp ? cstk_x : 0;
    g_cam_lr_turn = 0;
    static int center_ticks;
    if (g_ui_center && free_gp) center_ticks = 16;
    g_ui_center = 0;
    if (!free_gp || cstk_x < -24 || cstk_x > 24 || (k & (old_lock_layout ? KEY_R : (KEY_L|KEY_R)))) center_ticks = 0;
    g_cam_recenter = center_ticks > 0;
    if (center_ticks) --center_ticks;

    if (g_3ds_lockon_toggle && lock_gp) {
        if (kdown & lock_key) g_3ds_lockon_latched = !g_3ds_lockon_latched;
        if (g_3ds_lockon_latched || cstick.dy < -36) psx |= PAD_R2;
    } else {
        g_3ds_lockon_latched = 0;
        if ((k & lock_key) || cstick.dy < -36) psx |= PAD_R2;
    }
    if ((k & KEY_ZL) || cstick.dy > 36) psx |= PAD_L2;

    if (lock_gp && ((psx & PAD_R2) || (kdown & lock_key))) {
        psx &= ~PAD_L2;
        psx_ui_cancel_look();
    }

    if (old_lock_layout) {
        if (kdown & KEY_L) center_ticks = 16;
        if ((k & KEY_L) || center_ticks > 0) g_cam_recenter = 1;
    } else if (g_3ds_modern_move && free_gp && !(psx & PAD_R2) && !g_3ds_shoulder_mode) {
        if ((k & KEY_L) && (k & KEY_R)) {
            g_cam_recenter = 1;
        } else {
            if (k & KEY_L) g_cam_lr_turn = -0x48;
            if (k & KEY_R) g_cam_lr_turn =  0x48;
        }
    } else if (g_3ds_shoulder_mode && free_gp) {
        if (k & KEY_L) psx |= PAD_LEFT;
        if (k & KEY_R) psx |= PAD_RIGHT;
    } else {
        if (k & KEY_L) psx |= PAD_L1;
        if (k & KEY_R) psx |= PAD_R1;
        if (cstk_x < -24) psx |= PAD_L1;
        if (cstk_x >  24) psx |= PAD_R1;
    }

    /* Customizable face button presets (0=3DS Std, 1=Swap A/B, 2=Shooter) */
    if (g_3ds_btn_preset == 1) {
        if (k & KEY_X) psx |= PAD_TRIANGLE;
        if (k & KEY_B) psx |= PAD_CIRCLE;
        if (k & KEY_A) psx |= PAD_CROSS;
        if (k & KEY_Y) psx |= PAD_SQUARE;
    } else if (g_3ds_btn_preset == 2) {
        if (k & KEY_A) psx |= PAD_TRIANGLE;
        if (k & KEY_X) psx |= PAD_CIRCLE;
        if (k & KEY_B) psx |= PAD_CROSS;
        if (k & KEY_Y) psx |= PAD_SQUARE;
    } else {
        if (k & KEY_X) psx |= PAD_TRIANGLE;
        if (k & KEY_A) psx |= PAD_CIRCLE;
        if (k & KEY_B) psx |= PAD_CROSS;
        if (k & KEY_Y) psx |= PAD_SQUARE;
    }

    /* Optional 3DS Gyroscope Aiming during First-Person Look (routine_1 == 0xE / holding L2 LOOK) */
    if (g_3ds_gyro_aim) {
        if (!g_gyro_ready) {
            if (R_SUCCEEDED(HIDUSER_EnableGyroscope())) g_gyro_ready = 1;
        }
        if (g_gyro_ready && Game_work.routine_0 == 3 && Game_work.routine_1 == 2 &&
            Scene_work.unk00 == 0 && !psx_message_active(Moji_flag) &&
            (Player_work[0].routine_1 == 0xE || (psx & PAD_L2))) {
            angularRate gyro = {0, 0, 0};
            hidGyroRead(&gyro);
            int dyaw   = -(int)gyro.y / 14;
            int dpitch =  (int)gyro.x / 18;
            if (dyaw > 64) dyaw = 64; else if (dyaw < -64) dyaw = -64;
            if (dpitch > 48) dpitch = 48; else if (dpitch < -48) dpitch = -48;
            Player_work[0].ang.vy = (sint16)((Player_work[0].ang.vy + dyaw) & 0xFFF);
            int np = Player_work[0].val_108 + dpitch;
            if (np >  0x200) np =  0x200;
            if (np < -0x200) np = -0x200;
            Player_work[0].val_108 = (sint16)np;
        }
    }

    /* Digital D-Pad always works as crisp classic input (and menu navigation) */
    if (k & KEY_DUP)    psx |= PAD_UP;
    if (k & KEY_DDOWN)  psx |= PAD_DOWN;
    if (k & KEY_DRIGHT) psx |= PAD_RIGHT;
    if (k & KEY_DLEFT)  psx |= PAD_LEFT;

    /* Bottom-screen touch swipe also aims smoothly during L2 First-Person Look! */
    if (Game_work.routine_0 == 3 && Game_work.routine_1 == 2 &&
        Scene_work.unk00 == 0 && !psx_message_active(Moji_flag) &&
        (Player_work[0].routine_1 == 0xE || (psx & PAD_L2))) {
        int tdx = g_3ds_touch_cam_dx;
        int tdy = g_3ds_touch_cam_dy;
        if (tdx != 0 || tdy != 0) {
            g_3ds_touch_cam_dx = 0;
            g_3ds_touch_cam_dy = 0;
            if (g_3ds_cstick_inv_x) tdx = -tdx;
            int dyaw = tdx * 12;
            int dpitch = tdy * 10;
            if (dyaw > 96) dyaw = 96; else if (dyaw < -96) dyaw = -96;
            if (dpitch > 64) dpitch = 64; else if (dpitch < -64) dpitch = -64;
            Player_work[0].ang.vy = (sint16)((Player_work[0].ang.vy + dyaw) & 0xFFF);
            int np = Player_work[0].val_108 + dpitch;
            if (np >  0x200) np =  0x200;
            if (np < -0x200) np = -0x200;
            Player_work[0].val_108 = (sint16)np;
        }
    } else {
        if (!free_gp) g_3ds_touch_cam_dx = 0;
        g_3ds_touch_cam_dy = 0;
    }

    /* Circle Pad: Smooth Camera-Relative 8-Way / 360 Analog Movement during free gameplay!
     * Disabled while Lock-On (PAD_R2) is active so Mega Man strafes around the locked target. */
    int cpad_mag2 = (int)cpad.dx * (int)cpad.dx + (int)cpad.dy * (int)cpad.dy;
    if (g_3ds_modern_move && free_gp && !(psx & (PAD_R2 | PAD_L2)) &&
        !(g_3ds_shoulder_mode && (k & (KEY_L | KEY_R)))) {
        if (cpad_mag2 > (30 * 30)) {
            int cam_fwd = ((int)D_800A3958.work.ang.vy + 0x800) & 0xFFF;
            /* In player.c (func_80042154), turning RIGHT increases ang.vy (+), LEFT decreases (-). */
            float rad = atan2f((float)cpad.dx, (float)cpad.dy);
            int stick_off = (int)lroundf(rad * (4096.0f / (2.0f * (float)M_PI)));
            if (g_3ds_eight_way) stick_off = ((stick_off+0x100)&0xE00);
            int desired = (cam_fwd + stick_off) & 0xFFF;
            int cur_ang = Player_work[0].ang.vy & 0xFFF;
            int diff = ((desired - cur_ang + 0x800) & 0xFFF) - 0x800;
            const int max_step = 0x160;
            if (diff > max_step) diff = max_step;
            else if (diff < -max_step) diff = -max_step;
            Player_work[0].ang.vy = (sint16)((cur_ang + diff) & 0xFFF);
            Player_work[0].unk116 = 0;
            psx |= PAD_UP;
        }
    } else {
        /* Classic Tank / Menu / Lock-On Circle Pad fallback */
        if (cpad.dy >  28) psx |= PAD_UP;
        if (cpad.dy < -28) psx |= PAD_DOWN;
        if (cpad.dx >  28) psx |= PAD_RIGHT;
        if (cpad.dx < -28) psx |= PAD_LEFT;
    }

    /* Quick-Swap Special Weapon QoL: tap ARM bar to equip/unequip developed special weapon live */
    if (g_3ds_swap_arm_req) {
        g_3ds_swap_arm_req = 0;
        PL_WORK *pp = &Player_work[0];
        if (in_free_gameplay() && pp->tbl_sel != 0 && pp->unk44E > 0) {
            if (pp->weapon_right_no == 0) {
                pp->unk44F = 1;
                pp->weapon_right_no = pp->tbl_sel;
            } else {
                pp->unk44F = 0;
                pp->weapon_right_no = 0;
            }
            Pl00_shot_enable_off(pp);
            Pl00_shot_enable_on(pp);
            Obj_work_flag_change(WORK_PL_SHL, WORK_KILL);
            pp->unk110 = 0;
            Sound_call(SE_DECISION, 1, 0);
            psx_logf("QUICK-SWAP ARM: weapon_right_no=%d", (int)pp->weapon_right_no);
        }
    }

    /* Data Anywhere QoL: launch Capcom's official Save Screen (Game routine 6) without healing,
     * and kill the orphaned Save Screen Moji text tasks the moment routine 6 returns to gameplay! */
    static int s_data_anywhere_active = 0;
    if (s_data_anywhere_active && Game_work.routine_0 != 6) {
        MojiTaskKill();
        s_data_anywhere_active = 0;
        psx_logf("DATA ANYWHERE: closed Save Screen cleanly");
    }
    if (g_3ds_data_save_req) {
        g_3ds_data_save_req = 0;
        if (psx_can_save_now() && !(psx & (PAD_L2 | PAD_R2))) {
            psx_logf("DATA ANYWHERE: opening official Save Screen (stage=%u area=%u, no heal)",
                     (unsigned)Game_work.stage_no, (unsigned)Game_work.area_no);
            func_800665E8();
            Game_work.routine_0 = 6;
            Game_work.routine_1 = 0;
            s_data_anywhere_active = 1;
        }
    }

    /* Optional test-only auto-press modes (disabled when no .flag files exist on SD) */
    if (g_autopress_mode == 3) {
        uint32_t fr = psx_gpu_frame_count();
        if (fr >= 155 && fr <= 165) psx |= PAD_START;
        else if (fr >= 265 && fr <= 272) psx |= PAD_START;
        else if (fr >= 325 && fr <= 332) psx |= PAD_CROSS;
        else if (fr >= 490 && fr <= 496) psx |= PAD_START;
        else if ((fr >= 640 && fr <= 645) || (fr >= 680 && fr <= 685) || (fr >= 715 && fr <= 720)) psx |= PAD_CROSS;
        else if (fr >= 735 && fr <= 755) psx |= PAD_UP;
        else if (fr == 765) g_3ds_data_save_req = 1; /* Trigger DATA ANYWHERE right in hallway! */
        else if (fr >= 810 && fr <= 815) psx |= PAD_CROSS; /* Select Memory Card 1 */
        else if (fr >= 870 && fr <= 875) psx |= PAD_CROSS; /* Select Save Slot 1 */
        else if (fr >= 910 && fr <= 915) psx |= PAD_CROSS; /* Confirm Save! */
    } else if (g_autopress_mode >= 1) {
        uint32_t fr = psx_gpu_frame_count();
        if (fr >= 155 && fr <= 165) {
            psx |= PAD_START;
        }
        if (g_autopress_mode >= 2) {
            if (fr >= 265 && fr <= 272) {
                psx |= PAD_START;
            } else if (fr >= 325 && fr <= 332) {
                psx |= PAD_CROSS;
            } else if (fr >= 490 && fr <= 496) {
                psx |= PAD_START;
            } else if ((fr >= 640 && fr <= 645) || (fr >= 680 && fr <= 685) || (fr >= 715 && fr <= 720)) {
                psx |= PAD_CROSS;
            } else if (fr >= 740 && fr <= 790) {
                psx |= PAD_UP;
                if (fr >= 760 && fr <= 764) psx |= PAD_SQUARE;
            }
        }
    }

    uint16_t raw = (uint16_t)(~psx);
    g_pad_buf_a[0] = 0x00;
    g_pad_buf_a[1] = 0x41;
    g_pad_buf_a[2] = (uint8_t)(raw & 0xFF);
    g_pad_buf_a[3] = (uint8_t)(raw >> 8);
}
