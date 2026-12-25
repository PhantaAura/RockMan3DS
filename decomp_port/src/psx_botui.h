#ifndef PSX_BOTUI_H
#define PSX_BOTUI_H

#include <3ds.h>
#include <citro3d.h>
#include <stdint.h>

/* Shared QoL state flags */
extern int g_3ds_widescreen;      /* 1 = Native 400x240 widescreen, 0 = 4:3 original */
extern int g_3ds_stereo_enabled;  /* 1 = Follow 3DS 3D depth slider, 0 = Force 2D */
extern int g_3ds_modern_move;     /* 1 = Camera-relative 8-way Circle Pad, 0 = PS1 Tank */
extern int g_3ds_show_log;        /* 0 = Mega Man Legends Bottom UI, 1 = Debug Log */
extern int g_3ds_data_save_req;   /* Set to 1 when user taps CALL DATA (SAVE) */

/* Called from main_3ds.c psx_logf() so the optional LOG overlay shows recent lines */
void psx_botui_push_log(const char *line);

/* Initialize / shutdown bottom-screen citro3d UI (shares top-screen Picasso shader) */
void psx_botui_init(shaderProgram_s *prog, int u_proj, int u_eye);
void psx_botui_shutdown(void);

/* Process touchscreen input on the 320x240 bottom screen; returns synthesized PS1 pad bits */
uint16_t psx_botui_handle_touch(int held, int down, int tx, int ty);

/* Render the Mega Man Legends Flutter/Data Comm-Link UI onto the 320x240 bottom target */
void psx_botui_draw(C3D_RenderTarget *target, float slider_3d, uint32_t frame_count);

#endif /* PSX_BOTUI_H */
