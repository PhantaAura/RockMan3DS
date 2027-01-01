#pragma once
/* Lightweight 3DS stub for renderer/game_renderer.h so game_data.h
 * doesn't drag desktop Vulkan headers into 3DS builds. */
struct PixelRect {
    int x = 0, y = 0, width = 0, height = 0;
};
class GameRenderer;
