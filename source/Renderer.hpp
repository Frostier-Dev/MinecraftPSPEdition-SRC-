#ifndef RENDERER_HPP
#define RENDERER_HPP

#include <stdint.h>
#include "Minecraft.hpp"

#define SCR_WIDTH  480
#define SCR_HEIGHT 272
#define BUF_WIDTH  512

#define TEXT_COLOR_WHITE 0xFFFFFFFF
#define TEXT_SHADOW_GRAY 0xFF7A7A7A

#define ATLAS_SIZE_PX 32
#define TILE_SIZE_PX  16
#define TILES_PER_ROW (ATLAS_SIZE_PX / TILE_SIZE_PX)

struct Vertex2D {
    short u, v;
    unsigned int color;
    short x, y, z;
};

struct Vertex3D {
    float u, v;
    unsigned int color;
    float x, y, z;
};

void InitGU(void);
void BeginFrame(void);
void EndFrame(void);
void DrawSprite(const unsigned int* pixels, int tex_w, int tex_h, int w, int h, int x, int y);
void InitProportionalFont(void);
void DrawText(int startX, int startY, const char* text, unsigned int color);
void DrawTextShadow(int x, int y, const char* text);
void TermGU(void);
void DrawRect(int x, int y, int w, int h, unsigned int color);

void Renderer_RenderWorld(void);
void Renderer_DrawBlockHighlight(int bx, int by, int bz);

#endif
