#include <cstring>
#include <vector>
#include <cmath>
#include <pspkernel.h>
#include <pspdisplay.h>
#include <pspgu.h>
#include <pspgum.h>
#include "Renderer.hpp"
#include "java/Frustum.hpp"
#include "textdf.h"
#include "atlas.h"

static unsigned int __attribute__((aligned(16))) list[262144];
static uint8_t charStartX[256];
static uint8_t charWidths[256];

static std::vector<Vertex3D> chunkMeshes[LOADED_X * LOADED_Z];

extern float cameraAngleX;
extern float cameraAngleY;

void InitGU(void) {
    sceGuInit();
    sceGuStart(GU_DIRECT, list);

    sceGuDrawBuffer(GU_PSM_8888, (void*)0, BUF_WIDTH);
    sceGuDispBuffer(SCR_WIDTH, SCR_HEIGHT, (void*)(BUF_WIDTH * SCR_HEIGHT * 4), BUF_WIDTH);
    sceGuDepthBuffer((void*)(BUF_WIDTH * SCR_HEIGHT * 8), BUF_WIDTH);

    sceGuOffset(2048 - (SCR_WIDTH / 2), 2048 - (SCR_HEIGHT / 2));
    sceGuViewport(2048, 2048, SCR_WIDTH, SCR_HEIGHT);
    sceGuScissor(0, 0, SCR_WIDTH, SCR_HEIGHT);
    sceGuEnable(GU_SCISSOR_TEST);

    sceGuDepthRange(65535, 0);
    sceGuDepthFunc(GU_GEQUAL);
    sceGuEnable(GU_DEPTH_TEST);

    sceGuFrontFace(GU_CCW);
    sceGuEnable(GU_CULL_FACE);

    sceGuEnable(GU_TEXTURE_2D);
    sceGuEnable(GU_BLEND);
    sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);

    sceGuTexMode(GU_PSM_8888, 0, 0, 0);
    sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGBA);
    sceGuTexFilter(GU_NEAREST, GU_NEAREST);

    sceGuFinish();
    sceGuSync(0, 0);

    sceDisplayWaitVblankStart();
    sceGuDisplay(GU_TRUE);
}

void BeginFrame(void) {
    sceGuStart(GU_DIRECT, list);
    sceGuEnable(GU_DEPTH_TEST);   // 2D drawing disables it; keep it on so the depth clear always applies
    sceGuClearColor(0xFFF8B080);
    sceGuClearDepth(0);
    sceGuClear(GU_COLOR_BUFFER_BIT | GU_DEPTH_BUFFER_BIT);
}

void EndFrame(void) {
    sceGuFinish();
    sceGuSync(0, 0);

    sceDisplayWaitVblankStart();
    sceGuSwapBuffers();
}

void TermGU(void) {
    sceGuTerm();
}

void DrawSprite(const unsigned int* pixels, int tex_w, int tex_h, int w, int h, int x, int y) {
    sceGuDisable(GU_DEPTH_TEST);
    sceGuDisable(GU_CULL_FACE);
    sceGuEnable(GU_TEXTURE_2D);

    sceGuTexImage(0, tex_w, tex_h, tex_w, pixels);

    Vertex2D* vertices = (Vertex2D*)sceGuGetMemory(2 * sizeof(Vertex2D));
    vertices[0] = { 0, 0, 0xFFFFFFFF, (short)x, (short)y, 0 };
    vertices[1] = { (short)w, (short)h, 0xFFFFFFFF, (short)(x + w), (short)(y + h), 0 };

    sceGuDrawArray(GU_SPRITES, GU_TEXTURE_16BIT | GU_COLOR_8888 | GU_VERTEX_16BIT | GU_TRANSFORM_2D, 2, 0, vertices);
}

void InitProportionalFont(void) {
    for (int c = 0; c < 256; c++) {
        int minCol = 8;
        int maxCol = 0;
        int gx = (c % 16) * 8;
        int gy = (c / 16) * 8;

        for (int py = 0; py < 8; py++) {
            for (int px = 0; px < 8; px++) {
                unsigned int pixel = textdf_pixels[(gy + py) * textdf_tex_width + (gx + px)];
                unsigned int alpha = (pixel >> 24) & 0xFF;

                if (alpha != 0) {
                    if (px < minCol) minCol = px;
                    if ((px + 1) > maxCol) maxCol = px + 1;
                }
            }
        }

        if (maxCol == 0) {
            charStartX[c] = 0;
            charWidths[c] = 3;
        } else {
            charStartX[c] = minCol;
            charWidths[c] = maxCol - minCol;
        }
    }
}

void DrawText(int startX, int startY, const char* text, unsigned int color) {
    if (!text || text[0] == '\0') return;

    sceGuDisable(GU_DEPTH_TEST);
    sceGuDisable(GU_CULL_FACE);
    sceGuEnable(GU_TEXTURE_2D);

    int len = (int)std::strlen(text);
    sceGuTexImage(0, textdf_tex_width, textdf_tex_height, textdf_tex_width, textdf_pixels);

    Vertex2D* vertices = (Vertex2D*)sceGuGetMemory(len * 2 * sizeof(Vertex2D));
    int curX = startX;
    int curY = startY;
    int quadCount = 0;

    for (int i = 0; i < len; i++) {
        unsigned char c = (unsigned char)text[i];

        if (c == '\n') {
            curX = startX;
            curY += 10;
            continue;
        }

        uint8_t sx = charStartX[c];
        uint8_t w  = charWidths[c];
        int u = (c % 16) * 8 + sx;
        int v = (c / 16) * 8;

        vertices[quadCount * 2]     = { (short)u, (short)v, color, (short)curX, (short)curY, 0 };
        vertices[quadCount * 2 + 1] = { (short)(u + w), (short)(v + 8), color, (short)(curX + w), (short)(curY + 8), 0 };

        curX += w + 2;
        quadCount++;
    }

    if (quadCount > 0) {
        sceGuDrawArray(GU_SPRITES, GU_TEXTURE_16BIT | GU_COLOR_8888 | GU_VERTEX_16BIT | GU_TRANSFORM_2D, quadCount * 2, 0, vertices);
    }
}

void DrawTextShadow(int x, int y, const char* text) {
    DrawText(x + 1, y + 1, text, TEXT_SHADOW_GRAY);
    DrawText(x,     y,     text, TEXT_COLOR_WHITE);
}

static inline bool isBlockSolidLocal(const Chunk& chunk, int x, int y, int z) {
    if (y < 0 || y >= CHUNK_HEIGHT) return false;

    if (x >= 0 && x < CHUNK_WIDTH && z >= 0 && z < CHUNK_WIDTH) {
        return chunk.blocks[y][z][x] != 0;
    }

    int wx = (chunk.chunkX * CHUNK_WIDTH) + x;
    int wz = (chunk.chunkZ * CHUNK_WIDTH) + z;

    if (wx < -CHUNK_WIDTH || wx >= CHUNK_WIDTH * 2 || wz < -CHUNK_WIDTH || wz >= CHUNK_WIDTH * 2) {
        return false;
    }

    return isSolidAt((float)wx + 0.5f, (float)y + 0.5f, (float)wz + 0.5f);
}

static inline uint8_t getEffectiveLightLocal(const Chunk& chunk, int x, int y, int z) {
    if (y >= CHUNK_HEIGHT || y < 0) return 15;

    if (x >= 0 && x < CHUNK_WIDTH && z >= 0 && z < CHUNK_WIDTH) {
        uint8_t raw = chunk.light[y][z][x];
        uint8_t sky   = (raw >> 4) & 0x0F;
        uint8_t block = raw & 0x0F;
        return (sky > block) ? sky : block;
    }
    return 15;
}

static inline unsigned int applyLightColor(int baseShade, uint8_t lightLevel) {
    int val = (baseShade * (lightLevel + 2)) / 17;
    if (val > 31) val = 31;
    uint8_t c = (uint8_t)((val * 255) / 31);
    return 0xFF000000 | (c << 16) | (c << 8) | c;
}

struct FaceDef3D {
    int dx, dy, dz;
    int baseShade;
    float v[4][3];
    float uv[4][2];
};

static const FaceDef3D FACES_3D[6] = {
    {  0,  1,  0, 31, {{0,1,0}, {0,1,1}, {1,1,1}, {1,1,0}}, {{0,0}, {0,1}, {1,1}, {1,0}} },
    {  0, -1,  0, 15, {{0,0,0}, {1,0,0}, {1,0,1}, {0,0,1}}, {{0,0}, {1,0}, {1,1}, {0,1}} },
    {  0,  0,  1, 25, {{0,1,1}, {0,0,1}, {1,0,1}, {1,1,1}}, {{0,0}, {0,1}, {1,1}, {1,0}} },
    {  0,  0, -1, 25, {{1,1,0}, {1,0,0}, {0,0,0}, {0,1,0}}, {{0,0}, {0,1}, {1,1}, {1,0}} },
    {  1,  0,  0, 19, {{1,1,1}, {1,0,1}, {1,0,0}, {1,1,0}}, {{0,0}, {0,1}, {1,1}, {1,0}} },
    { -1,  0,  0, 19, {{0,1,0}, {0,0,0}, {0,0,1}, {0,1,1}}, {{0,0}, {0,1}, {1,1}, {1,0}} }
};

static void rebuildChunkMeshPSP(Chunk& chunk, int idx) {
    std::vector<Vertex3D>& mesh = chunkMeshes[idx];
    mesh.clear();

    const float tileFracX = (float)TILE_SIZE_PX / (float)atlas_tex_width;
    const float tileFracY = (float)TILE_SIZE_PX / (float)atlas_tex_height;

    for (int y = 0; y < CHUNK_HEIGHT; y++) {
        for (int z = 0; z < CHUNK_WIDTH; z++) {
            for (int x = 0; x < CHUNK_WIDTH; x++) {
                uint8_t id = chunk.blocks[y][z][x];
                if (id == 0) continue;

                const Texture& tex = textureregister[id];

                for (int f = 0; f < 6; f++) {
                    const FaceDef3D& fd = FACES_3D[f];
                    int nx = x + fd.dx;
                    int ny = y + fd.dy;
                    int nz = z + fd.dz;

                    if (isBlockSolidLocal(chunk, nx, ny, nz)) continue;

                    uint8_t tile = (f == 0) ? tex.topimg
                                 : (f == 1) ? (tex.uniqueface ? tex.topimg : tex.bottomimg)
                                            : (tex.uniqueface ? tex.topimg : tex.side0img);

                    float u0 = (tile % TILES_PER_ROW) * tileFracX;
                    float v0 = (tile / TILES_PER_ROW) * tileFracY;

                    uint8_t light = getEffectiveLightLocal(chunk, nx, ny, nz);
                    unsigned int col = applyLightColor(fd.baseShade, light);

                    Vertex3D q[4];
                    for (int c = 0; c < 4; c++) {
                        q[c].u = u0 + fd.uv[c][0] * tileFracX;
                        q[c].v = v0 + fd.uv[c][1] * tileFracY;
                        q[c].color = col;
                        q[c].x = (float)x + fd.v[c][0];
                        q[c].y = (float)y + fd.v[c][1];
                        q[c].z = (float)z + fd.v[c][2];
                    }

                    mesh.push_back(q[0]);
                    mesh.push_back(q[1]);
                    mesh.push_back(q[2]);
                    mesh.push_back(q[0]);
                    mesh.push_back(q[2]);
                    mesh.push_back(q[3]);
                }
            }
        }
    }

    if (!mesh.empty()) {
        sceKernelDcacheWritebackInvalidateAll();
    }
    chunk.displayListId = idx;
    chunk.dirty = false;
}

void Renderer_DrawBlockHighlight(int bx, int by, int bz) {
    sceGuDisable(GU_TEXTURE_2D);
    sceGuDisable(GU_CULL_FACE);

    sceGumMatrixMode(GU_MODEL);
    sceGumPushMatrix();
    ScePspFVector3 pos = { (float)bx, (float)by, (float)bz };
    sceGumTranslate(&pos);

    const float minV = -0.005f;
    const float maxV =  1.005f;
    const unsigned int col = 0x55FFFFFF;

    Vertex3D* v = (Vertex3D*)sceGuGetMemory(36 * sizeof(Vertex3D));
    int k = 0;
    for (int f = 0; f < 6; f++) {
        const FaceDef3D& fd = FACES_3D[f];
        Vertex3D q[4];
        for (int c = 0; c < 4; c++) {
            q[c].u = 0; q[c].v = 0; q[c].color = col;
            q[c].x = fd.v[c][0] > 0.5f ? maxV : minV;
            q[c].y = fd.v[c][1] > 0.5f ? maxV : minV;
            q[c].z = fd.v[c][2] > 0.5f ? maxV : minV;
        }
        v[k++] = q[0]; v[k++] = q[1]; v[k++] = q[2];
        v[k++] = q[0]; v[k++] = q[2]; v[k++] = q[3];
    }

    sceGumDrawArray(GU_TRIANGLES, GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_3D, 36, 0, v);

    sceGumPopMatrix();
    sceGuEnable(GU_TEXTURE_2D);
    sceGuEnable(GU_CULL_FACE);
}

void Renderer_RenderWorld(void) {
    sceGuEnable(GU_DEPTH_TEST);
    sceGuEnable(GU_CULL_FACE);
    sceGuEnable(GU_TEXTURE_2D);

    sceGumMatrixMode(GU_PROJECTION);
    sceGumLoadIdentity();
    sceGumPerspective(70.0f, (float)SCR_WIDTH / (float)SCR_HEIGHT, 0.2f, 80.0f);

    float pHeight = crouch ? 1.5f : 1.8f;
    float eyeHeight = pHeight * 0.85f;

    sceGumMatrixMode(GU_VIEW);
    sceGumLoadIdentity();
    sceGumRotateX(-cameraAngleY * (M_PI / 180.0f));
    sceGumRotateY(-cameraAngleX * (M_PI / 180.0f));
    ScePspFVector3 eyePos = { -local_player.x, -(local_player.y + eyeHeight), -local_player.z };
    sceGumTranslate(&eyePos);

    // The model matrix must start as identity every frame. If it is never initialised it can be
    // all zeros, which collapses every vertex to a point and nothing is drawn.
    sceGumMatrixMode(GU_MODEL);
    sceGumLoadIdentity();

    sceGuTexImage(0, atlas_tex_width, atlas_tex_height, atlas_tex_width, atlas_pixels);

    const CamFrustum cam = buildCamFrustum();

    for (int idx = 0; idx < LOADED_X * LOADED_Z; idx++) {
        Chunk& c = loadedChunks[idx / LOADED_Z][idx % LOADED_Z];
        if (!c.active || !c.loaded) continue;

        const float cx = c.chunkX * CHUNK_WIDTH + 8.0f;
        const float cz = c.chunkZ * CHUNK_WIDTH + 8.0f;
        if (!sphereInView(cam, cx, CHUNK_HEIGHT * 0.5f, cz, 20.0f)) continue;

        if (c.dirty || c.displayListId < 0) {
            rebuildChunkMeshPSP(c, idx);
        }

        const std::vector<Vertex3D>& mesh = chunkMeshes[idx];
        if (mesh.empty()) continue;

        sceGumMatrixMode(GU_MODEL);
        sceGumPushMatrix();
        ScePspFVector3 chunkOffset = { (float)(c.chunkX * CHUNK_WIDTH), 0.0f, (float)(c.chunkZ * CHUNK_WIDTH) };
        sceGumTranslate(&chunkOffset);

        sceGumDrawArray(GU_TRIANGLES, GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_3D,
                        (int)mesh.size(), 0, mesh.data());

        sceGumPopMatrix();
    }

    RaycastHit target = raycastBlock(4.5f);
    if (target.hit) {
        Renderer_DrawBlockHighlight(target.bx, target.by, target.bz);
    }
}

void DrawRect(int x, int y, int w, int h, unsigned int color) {
    sceGuDisable(GU_DEPTH_TEST);
    sceGuDisable(GU_CULL_FACE);
    sceGuDisable(GU_TEXTURE_2D);

    Vertex2D* v = (Vertex2D*)sceGuGetMemory(2 * sizeof(Vertex2D));
    *(v + 0) = { 0, 0, color, (short)x, (short)y, 0 };
    *(v + 1) = { 0, 0, color, (short)(x + w), (short)(y + h), 0 };

    sceGuDrawArray(GU_SPRITES, GU_TEXTURE_16BIT | GU_COLOR_8888 | GU_VERTEX_16BIT | GU_TRANSFORM_2D, 2, 0, v);
    sceGuEnable(GU_TEXTURE_2D);
}