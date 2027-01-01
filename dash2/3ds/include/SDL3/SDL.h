#ifndef ELYSIUM_3DS_SDL3_SHIM_H
#define ELYSIUM_3DS_SDL3_SHIM_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SDL_LOG_CATEGORY_APPLICATION 0
void SDL_Log(const char *fmt, ...);
void SDL_LogError(int category, const char *fmt, ...);
void SDL_LogDebug(int category, const char *fmt, ...);
const char *SDL_GetError(void);
uint64_t SDL_GetTicks(void);

#ifdef __cplusplus
}
#endif

#endif
