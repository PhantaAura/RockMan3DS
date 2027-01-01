#ifndef PSX_BOTUI_H
#define PSX_BOTUI_H

#define UI_VERSION "v1.6.0 r19"

#include <3ds.h>
#include <citro3d.h>
#include <stdint.h>

/* Moji retains menu results after closing Data. Bit 31 and the five
 * task bits (27..23) describe live messages independently of the choice. */
static inline int psx_message_active(uint32_t flags) {
    return (flags & 0x8F800000u) != 0;
}

/* Shared QoL, performance & customizable controls flags (persisted in settings.cfg) */
extern int g_ui_center, g_3ds_eight_way;
extern int g_3ds_widescreen;      /* 1 = Native 400x240 widescreen, 0 = 4:3 original */
extern int g_3ds_stereo_enabled;  /* Hardware supports stereo output */
extern int g_3ds_modern_move;     /* 1 = Camera-relative 8-way Circle Pad, 0 = PS1 Tank */
extern int g_3ds_fast_text;       /* 1 = Instant non-voiced dialogue reveal, 0 = PS1 speed */
extern int g_3ds_lockon_toggle;   /* 1 = Tap R2/ZR to toggle Lock-On, 0 = Hold (PS1) */
extern int g_3ds_lockon_latched;  /* Current latched state when g_3ds_lockon_toggle == 1 */
extern int g_3ds_smooth_tex;      /* 0 = Crisp PS1 nearest, 1 = Smooth bilinear filtering */
extern int g_3ds_ui_theme;        /* 0 = Cobalt, 1 = Dark Mode, 2 = Dimmed, 3 = Screen Off */
extern int g_3ds_btn_preset;      /* 0 = 3DS Std, 1 = Swap A/B, 2 = Shooter */
extern int g_3ds_shoulder_mode;   /* 0 = L/R Orbit Camera, 1 = L/R Strafe */
extern int g_3ds_cstick_inv_x;    /* 0 = Normal C-Stick/Swipe X, 1 = Invert X */
extern int g_3ds_gyro_aim;        /* 0 = Off, 1 = Gyroscope aim assist during L2 Look */
extern int g_3ds_60fps;           /* 1 = Interpolated 60 FPS (New 3DS), 0 = Original 30 FPS */
extern int g_3ds_show_fps;        /* 0 = Clean native header (default), 1 = Show FPS pill */
extern int g_3ds_is_n3ds;         /* 1 = New 3DS / New 2DS XL (804 MHz), 0 = Old 3DS */
bool psx_app_pump(void);
extern int g_3ds_quit_requested;
extern int g_3ds_data_save_req;   /* Set to 1 when user taps Call Data (Save Anywhere) */
extern int g_3ds_swap_arm_req;    /* Set to 1 when user taps Equipped Arm quick-swap */
extern int g_3ds_fps_x10;         /* Live measured FPS * 10 from psx_gpu.c */
extern int g_3ds_touch_cam_dx;    /* Accumulated bottom-screen swipe camera delta X */
extern int g_3ds_touch_cam_dy;    /* Accumulated bottom-screen swipe camera delta Y */

/* Called from main_3ds.c psx_logf() so the optional Debug Log viewer shows recent lines */
void psx_botui_push_log(const char *line);

/* Initialize / shutdown bottom-screen citro3d UI (shares top-screen Picasso shader) */
int psx_ui_modal(void);
void psx_ui_cancel_look(void);
int psx_can_save_now(void);
void psx_ui_restore_light(void);
bool psx_botui_init(shaderProgram_s *prog, int u_proj, int u_eye);
void psx_ui_cancel_update(void);
void psx_botui_shutdown(void);
void psx_settings_load(void);
void psx_settings_save(void);

/* Process touchscreen input on the 320x240 bottom screen; returns synthesized PS1 pad bits */
uint16_t psx_botui_handle_touch(int held, int down, int up, int tx, int ty);

/* Render the native user interface onto the 320x240 bottom target */
void psx_botui_draw(C3D_RenderTarget *target, float slider_3d, uint32_t frame_count);
void psx_botui_invalidate(void);

#endif /* PSX_BOTUI_H */
