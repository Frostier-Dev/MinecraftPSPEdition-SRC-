#include <cstdio>
#include <cstring>
#include <cmath>
#include <ctime>
#include <string>
#include <sys/stat.h>
#include <pspkernel.h>
#include <pspctrl.h>
#include <pspdisplay.h>
#include <pspiofilemgr.h>
#include "Minecraft.hpp"
#include "Renderer.hpp"
#include "SoundSYS.hpp"
#include "save.hpp"
#include "earthbg.h"

PSP_MODULE_INFO("Minecraft: PSP Edition", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);

enum class STATE { IM, GAME };
STATE cState = STATE::IM;

bool crouch = false;
int noshot = 0;
int noworlds = 0;

float cameraAngleX = 0.0f;
float cameraAngleY = 0.0f;
bool running_p = false;
float vel = 0.08f;
uint8_t bs = 3;

std::string worldtype = "flat";
uint8_t choaaa = 0;
bool readyaaa = true;
const char* statusMsg = nullptr;
bool ingame = true;

#define MENU_COUNT 6
static const char* const MENU_LABELS[MENU_COUNT] = {
    "Flat World", "Default World", "Exit Game",
    "Screenshot", "Export World", "Import World"
};
static const int MENU_Y[MENU_COUNT] = { 85, 97, 109, 131, 153, 165 };

int exit_callback(int arg1, int arg2, void* common) {
    ingame = false;
    return 0;
}

int CallbackThread(SceSize args, void* argp) {
    int cbid = sceKernelCreateCallback("Exit Callback", exit_callback, NULL);
    sceKernelRegisterExitCallback(cbid);
    sceKernelSleepThreadCB();
    return 0;
}

int SetupCallbacks(void) {
    int thid = sceKernelCreateThread("update_thread", CallbackThread, 0x11, 0xFA0, THREAD_ATTR_USER, 0);
    if (thid >= 0) {
        sceKernelStartThread(thid, 0, 0);
    }
    return thid;
}

#define SHOT_PATH_LEN 96
#define BMP_HDR_LEN 54

static bool takeScreenshot() {
    sceIoMkdir(saveDir(), 0777);

    char path[SHOT_PATH_LEN];
    struct stat st;
    while (noshot < 100) {
        std::snprintf(path, sizeof(path), "%s/screenshot-%02d.bmp", saveDir(), noshot);
        if (stat(path, &st) != 0) break;
        noshot++;
    }
    if (noshot >= 100) return false;

    FILE* imgOut = std::fopen(path, "wb");
    if (!imgOut) return false;

    const int w = 480;
    const int h = 272;
    const uint32_t imgSize = w * h * 3;
    const uint32_t fileSize = BMP_HDR_LEN + imgSize;

    uint8_t bmpHeader[BMP_HDR_LEN] = {
        'B', 'M',
        (uint8_t)(fileSize), (uint8_t)(fileSize >> 8), (uint8_t)(fileSize >> 16), (uint8_t)(fileSize >> 24),
        0, 0, 0, 0,
        BMP_HDR_LEN, 0, 0, 0,
        40, 0, 0, 0,
        (uint8_t)(w), (uint8_t)(w >> 8), 0, 0,
        (uint8_t)(h), (uint8_t)(h >> 8), 0, 0,
        1, 0,
        24, 0,
        0, 0, 0, 0,
        (uint8_t)(imgSize), (uint8_t)(imgSize >> 8), (uint8_t)(imgSize >> 16), (uint8_t)(imgSize >> 24),
        0x13, 0x0B, 0, 0,
        0x13, 0x0B, 0, 0,
        0, 0, 0, 0,
        0, 0, 0, 0
    };
    std::fwrite(bmpHeader, 1, BMP_HDR_LEN, imgOut);

    void* frameAddr = nullptr;
    int bufferWidth = 512, pixelFormat = 0;
    sceDisplayGetFrameBuf(&frameAddr, &bufferWidth, &pixelFormat, PSP_DISPLAY_SETBUF_NEXTFRAME);
    const uint32_t* vram = (const uint32_t*)((uintptr_t)frameAddr | 0x40000000);

    uint8_t lineBuffer[480 * 3];
    for (int y = h - 1; y >= 0; y--) {
        for (int x = 0; x < w; x++) {
            uint32_t abgr = vram[y * bufferWidth + x];
            lineBuffer[x * 3 + 0] = (abgr >> 16) & 0xFF;
            lineBuffer[x * 3 + 1] = (abgr >> 8)  & 0xFF;
            lineBuffer[x * 3 + 2] = (abgr)       & 0xFF;
        }
        std::fwrite(lineBuffer, 1, sizeof(lineBuffer), imgOut);
    }
    std::fclose(imgOut);

    noshot++;
    SaveSettings();
    return true;
}

struct KbColors {
    unsigned int border, field, face, hi, sh, press;
    unsigned int acc, accHi, accSh, accPr;
    unsigned int dng, dngHi, dngSh, dngPr;
};

static const KbColors KC = {
    0xFF121212, 0xFF1E1E1E, 0xFF626262, 0xFF9C9C9C, 0xFF3A3A3A, 0xFF4C4C4C,
    0xFF2B8F4C, 0xFF56C480, 0xFF17562A, 0xFF21723B,
    0xFF323AA8, 0xFF626EDB, 0xFF1A1E5E, 0xFF282E8A
};

#define BKSP_ROWS 7
#define SPACE_ROWS 3
#define KB_MAX_KEYS 64
#define KB_LABEL_LEN 8
#define KB_ROW_COUNT 4

static const char* const ICON_BKSP[BKSP_ROWS] = {
    "...X.......",
    "..XX.......",
    ".XXXXXXXXX.",
    "XXXXXXXXXXX",
    ".XXXXXXXXX.",
    "..XX.......",
    "...X......."
};
static const char* const ICON_SPACE[SPACE_ROWS] = {
    "X.............X",
    "X.............X",
    "XXXXXXXXXXXXXXX"
};

enum { KBK_CLEAR = 1, KBK_BKSP = 8, KBK_ENTER = 10, KBK_CANCEL = 27 };
enum { KBS_NORMAL = 0, KBS_ACCENT, KBS_DANGER };

struct KbKey {
    int16_t x, y, w, h;
    uint8_t code;
    uint8_t style;
    char label[KB_LABEL_LEN];
};

static KbKey kbKeys[KB_MAX_KEYS];
static int kbCount = 0;

static void kbDrawIcon(int x, int y, const char* const* rows, int nRows, unsigned int color) {
    for (int r = 0; r < nRows; r++) {
        for (int c = 0; rows[r][c]; c++) {
            if (rows[r][c] == 'X') {
                DrawRect(x + c, y + r, 1, 1, color);
            }
        }
    }
}

static void buildKeyboard() {
    static const int X0 = 113, Y0 = 88, PX = 23, PY = 26, KH = 24;
    static const char* const ROWS[KB_ROW_COUNT] = {
        "1234567890",
        "qwertyuiop/",
        "asdfghjkl.-",
        "zxcvbnm_:"
    };

    kbCount = 0;
    auto add = [&](int row, int col, int span, uint8_t code, const char* label, uint8_t style) {
        KbKey& k = kbKeys[kbCount++];
        k.x = X0 + col * PX;
        k.y = Y0 + row * PY;
        k.w = span * PX - 2;
        k.h = KH;
        k.code = code;
        k.style = style;
        std::snprintf(k.label, sizeof(k.label), "%s", label);
    };

    for (int r = 0; r < KB_ROW_COUNT; r++) {
        int col = 0;
        for (const char* p = ROWS[r]; *p; p++, col++) {
            char s[2] = { *p, 0 };
            add(r, col, 1, (uint8_t)*p, s, KBS_NORMAL);
        }
        if (r == 0) add(0, col, 1, KBK_BKSP,  "",   KBS_NORMAL);
        if (r == 3) add(3, col, 2, KBK_ENTER, "OK", KBS_ACCENT);
    }
    add(4, 0, 3, KBK_CANCEL, "Cancel", KBS_DANGER);
    add(4, 3, 5, ' ',        "",       KBS_NORMAL);
    add(4, 8, 3, KBK_CLEAR,  "Clear",  KBS_NORMAL);
}

static void kbDrawKey(const KbKey& k, bool selected, bool pressed) {
    unsigned int face, hi, sh, pr;
    switch (k.style) {
    case KBS_ACCENT: face = KC.acc; hi = KC.accHi; sh = KC.accSh; pr = KC.accPr; break;
    case KBS_DANGER: face = KC.dng; hi = KC.dngHi; sh = KC.dngSh; pr = KC.dngPr; break;
    default:         face = KC.face; hi = KC.hi;   sh = KC.sh;    pr = KC.press;  break;
    }

    const int ix = k.x + 1, iy = k.y + 1, iw = k.w - 2, ih = k.h - 2;

    DrawRect(k.x, k.y, k.w, k.h, selected ? 0xFF55FFFF : KC.border);
    DrawRect(ix, iy, iw, ih, pressed ? pr : face);

    if (!pressed) {
        DrawRect(ix,          iy,          iw, 1, hi);
        DrawRect(ix,          iy,          1, ih, hi);
        DrawRect(ix,          iy + ih - 2, iw, 2, sh);
        DrawRect(ix + iw - 2, iy,          2, ih, sh);
    } else {
        DrawRect(ix,          iy,          iw, 2, sh);
        DrawRect(ix,          iy,          2, ih, sh);
        DrawRect(ix,          iy + ih - 1, iw, 1, hi);
        DrawRect(ix + iw - 1, iy,          1, ih, hi);
    }

    const int off = pressed ? 1 : 0;
    const int cx = k.x + k.w / 2 + off;
    const int cy = k.y + k.h / 2 + off;

    if (k.code == KBK_BKSP) {
        kbDrawIcon(cx - 5 + 1, cy - 3 + 1, ICON_BKSP, BKSP_ROWS, KC.border);
        kbDrawIcon(cx - 5,     cy - 3,     ICON_BKSP, BKSP_ROWS, TEXT_COLOR_WHITE);
    } else if (k.code == ' ') {
        kbDrawIcon(cx - 7 + 1, cy - 1 + 1, ICON_SPACE, SPACE_ROWS, KC.border);
        kbDrawIcon(cx - 7,     cy - 1,     ICON_SPACE, SPACE_ROWS, TEXT_COLOR_WHITE);
    } else {
        int approxW = (int)std::strlen(k.label) * 6;
        const int tx = cx - approxW / 2;
        const int ty = cy - 4;
        DrawText(tx + 1, ty + 1, k.label, KC.border);
        DrawText(tx,     ty,     k.label, TEXT_COLOR_WHITE);
    }
}

static void kbDrawField(const std::string& path) {
    DrawRect(119, 60, 240, 22, KC.border);
    DrawRect(120, 61, 238, 20, KC.sh);
    DrawRect(121, 62, 236, 18, KC.field);

    std::string shown = path + "_";
    while (shown.size() > 36) shown.erase(0, 1);
    DrawText(124, 67, shown.c_str(), TEXT_COLOR_WHITE);
}

static int promptExportMode() {
    int selected = 0;
    SceCtrlData pad;
    unsigned int oldButtons = 0xFFFFFFFF;
    bool done = false;
    while (!done && ingame) {
        sceCtrlPeekBufferPositive(&pad, 1);
        const unsigned int down = pad.Buttons & ~oldButtons;
        oldButtons = pad.Buttons;
        if (down & (PSP_CTRL_UP | PSP_CTRL_DOWN)) selected = 1 - selected;

        BeginFrame();
        DrawSprite(earthbg_pixels, earthbg_tex_width, earthbg_tex_height, earthbg_width, earthbg_height, 0, 0);
        DrawTextShadow(207, 91, "Export World");
        DrawTextShadow(195, 111, "Choose file name");
        DrawTextShadow(180, 145, selected == 0 ? "> Default: world-XX" : "  Default: world-XX");
        DrawTextShadow(198, 165, selected == 1 ? "> Custom name" : "  Custom name");
        DrawTextShadow(178, 198, "X: select   O: cancel");
        EndFrame();

        if (down & PSP_CTRL_CROSS) done = true;
        if (down & PSP_CTRL_CIRCLE) { selected = -1; done = true; }
        sceDisplayWaitVblankStart();
    }
    do {
        sceCtrlPeekBufferPositive(&pad, 1);
        sceDisplayWaitVblankStart();
    } while ((pad.Buttons & (PSP_CTRL_CROSS | PSP_CTRL_CIRCLE)) && ingame);
    return selected;
}

static std::string promptWorldPath(const std::string& initial, const char* title) {
    std::string path = initial;
    const bool nameMode = initial.empty();
    bool done = false;
    bool cancelled = false;
    int selectedIdx = 0;

    buildKeyboard();

    SceCtrlData pad;
    unsigned int oldButtons = 0xFFFFFFFF;

    while (!done && ingame) {
        sceCtrlPeekBufferPositive(&pad, 1);
        unsigned int down = pad.Buttons & ~oldButtons;
        oldButtons = pad.Buttons;

        if (down & PSP_CTRL_CIRCLE) {
            cancelled = true;
            break;
        }
        if (down & PSP_CTRL_RIGHT) {
            selectedIdx = (selectedIdx + 1) % kbCount;
        } else if (down & PSP_CTRL_LEFT) {
            selectedIdx = (selectedIdx - 1 + kbCount) % kbCount;
        } else if (down & PSP_CTRL_DOWN) {
            selectedIdx = (selectedIdx + 11 < kbCount) ? selectedIdx + 11 : kbCount - 1;
        } else if (down & PSP_CTRL_UP) {
            selectedIdx = (selectedIdx - 11 >= 0) ? selectedIdx - 11 : 0;
        } else if (down & PSP_CTRL_CROSS) {
            SoundSYS::playClick();
            const KbKey& k = kbKeys[selectedIdx];
            switch (k.code) {
            case KBK_ENTER:  done = true; break;
            case KBK_CANCEL: cancelled = true; done = true; break;
            case KBK_BKSP:   if (!path.empty()) path.pop_back(); break;
            case KBK_CLEAR:  path.clear(); break;
            default: {
                const char ch = (char)k.code;
                const bool allowed = !nameMode ||
                    ((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
                     (ch >= '0' && ch <= '9') || ch == '_' || ch == '-' || ch == '.');
                if (allowed && path.size() < 40) path.push_back(ch);
                break;
            }
            }
        }

        BeginFrame();
        DrawSprite(earthbg_pixels, earthbg_tex_width, earthbg_tex_height, earthbg_width, earthbg_height, 0, 0);

        DrawTextShadow(119, 46,  title);
        DrawTextShadow(119, 226, "D-Pad: select   X: type   O: cancel");
        kbDrawField(path);

        for (int i = 0; i < kbCount; i++) {
            bool isSel = (i == selectedIdx);
            bool isPrs = isSel && (pad.Buttons & PSP_CTRL_CROSS);
            kbDrawKey(kbKeys[i], isSel, isPrs);
        }

        EndFrame();
    }

    // wait until X/O are released so the closing press doesn't leak into the menu/game
    do {
        sceCtrlPeekBufferPositive(&pad, 1);
        sceDisplayWaitVblankStart();
    } while ((pad.Buttons & (PSP_CTRL_CROSS | PSP_CTRL_CIRCLE)) && ingame);

    return cancelled ? std::string() : path;
}

bool checkPlayerCollision(float x, float y, float z, float w, float h) {
    float halfW = w * 0.5f;

    int minX = (int)std::floor(x - halfW);
    int maxX = (int)std::floor(x + halfW);
    int minY = (int)std::floor(y);
    int maxY = (int)std::floor(y + h - 0.01f);
    int minZ = (int)std::floor(z - halfW);
    int maxZ = (int)std::floor(z + halfW);

    for (int bx = minX; bx <= maxX; bx++) {
        for (int by = minY; by <= maxY; by++) {
            for (int bz = minZ; bz <= maxZ; bz++) {
                if (isSolidAt(bx + 0.5f, by + 0.5f, bz + 0.5f)) {
                    return true;
                }
            }
        }
    }
    return false;
}

void input(const SceCtrlData& pad, unsigned int keys_down, float& moveX, float& moveZ) {
    if (cState == STATE::GAME) {
        int ax = (int)pad.Lx - 128;
        int ay = (int)pad.Ly - 128;
        if (std::abs(ax) > 25) cameraAngleX -= (ax / 128.0f) * 3.0f;
        if (std::abs(ay) > 25) cameraAngleY -= (ay / 128.0f) * 2.5f;

        if (cameraAngleY > 89.0f)  cameraAngleY = 89.0f;
        if (cameraAngleY < -89.0f) cameraAngleY = -89.0f;

        float rad = cameraAngleX * (M_PI / 180.0f);

        if (pad.Buttons & PSP_CTRL_UP) {
            moveX -= sinf(rad) * vel;
            moveZ -= cosf(rad) * vel;
        }
        if (pad.Buttons & PSP_CTRL_DOWN) {
            moveX += sinf(rad) * vel;
            moveZ += cosf(rad) * vel;
        }
        if (pad.Buttons & PSP_CTRL_LEFT) {
            moveX -= cosf(rad) * vel;
            moveZ += sinf(rad) * vel;
        }
        if (pad.Buttons & PSP_CTRL_RIGHT) {
            moveX += cosf(rad) * vel;
            moveZ -= sinf(rad) * vel;
        }

        if (keys_down & PSP_CTRL_START) {
            cState = STATE::IM;
            statusMsg = nullptr;
        }
        if (keys_down & PSP_CTRL_SQUARE)   { crouch = !crouch; }
        if (keys_down & PSP_CTRL_CROSS)    { running_p = !running_p; }
        if ((keys_down & PSP_CTRL_CIRCLE) && local_player.is_on_ground) {
            local_player.vy = 0.16f;
            local_player.is_on_ground = false;
        }
        if (keys_down & PSP_CTRL_LTRIGGER) {
            RaycastHit target = raycastBlock(4.5f);
            if (target.hit) {
                const uint8_t id = getBlockIDAt(target.bx + 0.5f, target.by + 0.5f, target.bz + 0.5f);
                setBlockAt(target.bx, target.by, target.bz, 0);
                SoundSYS::PlayBlock(id);
            }
        }
        if (keys_down & PSP_CTRL_RTRIGGER) {
            RaycastHit target = raycastBlock(4.5f);
            if (target.hit) {
                float pHeight = crouch ? 1.5f : 1.8f;
                float halfW = local_player.width * 0.5f;

                bool insidePlayer =
                    (local_player.x + halfW > target.prevX) && (local_player.x - halfW < target.prevX + 1.0f) &&
                    (local_player.y + pHeight > target.prevY) && (local_player.y < target.prevY + 1.0f) &&
                    (local_player.z + halfW > target.prevZ) && (local_player.z - halfW < target.prevZ + 1.0f);

                if (!insidePlayer) {
                    setBlockAt(target.prevX, target.prevY, target.prevZ, bs);
                    SoundSYS::PlayBlock(bs);
                }
            }
        }
        if (keys_down & PSP_CTRL_SELECT) {
            bs = (bs % 3) + 1;   // 1 = grass, 2 = dirt, 3 = cobblestone
        }
    } else if (cState == STATE::IM) {
        if (keys_down & PSP_CTRL_DOWN) {
            if (choaaa < MENU_COUNT - 1) {
                choaaa++;
                statusMsg = nullptr;
            }
        } else if (keys_down & PSP_CTRL_UP) {
            if (choaaa > 0) {
                choaaa--;
                statusMsg = nullptr;
            }
        } else if (keys_down & PSP_CTRL_CROSS) {
            switch (choaaa) {
            case 0:
                SoundSYS::playClick();
                worldtype = "flat";
                readyaaa = true;
                cState = STATE::GAME;
                break;
            case 1:
                SoundSYS::playClick();
                worldtype = "noise";
                readyaaa = true;
                cState = STATE::GAME;
                break;
            case 2:
                SoundSYS::playClick();
                ingame = false;
                break;
            case 3:
                SoundSYS::playClick();
                statusMsg = takeScreenshot() ? "Screenshot saved" : "Screenshot failed";
                break;
            case 4:
                SoundSYS::playClick();
                {
                    const int mode = promptExportMode();
                    if (mode == 0) {
                        statusMsg = Export() ? "World exported" : "Export failed";
                    } else if (mode == 1) {
                        std::string name = promptWorldPath("", "Enter custom world name");
                        if (name.empty()) statusMsg = "Export cancelled";
                        else statusMsg = Export(name) ? "World exported" : "Export failed / name exists";
                    } else {
                        statusMsg = "Export cancelled";
                    }
                }
                break;
            case 5: {
                SoundSYS::playClick();
                std::string chosenPath = promptWorldPath("", "Import World");
                if (chosenPath.empty()) {
                    statusMsg = "Import cancelled";
                } else if (Import(chosenPath)) {
                    readyaaa = false;
                    statusMsg = "World imported";
                    cState = STATE::GAME;
                } else {
                    statusMsg = "Import failed";
                }
                break;
            }
            default:
                break;
            }
        }
    }
}

#define MENU_LINE_LEN 48

// "Selected Block: <name>" from the block registry, so it follows the SELECT button
static void drawSelectedBlock() {
    char sel[48];
    std::snprintf(sel, sizeof(sel), "Selected Block: %s", blockregister[bs].name);
    DrawTextShadow(4, 260, sel);
}

void drawMenu(void) {
    DrawTextShadow(4, 4, "Minecraft: Playstation Portable Edition\nc0.13.0");
    DrawTextShadow(4, 250, "Not Licensed, by Frostier71");
    drawSelectedBlock();

    char line[MENU_LINE_LEN];
    for (int i = 0; i < MENU_COUNT; i++) {
        std::snprintf(line, sizeof(line), "%c %s", (i == choaaa) ? '>' : ' ', MENU_LABELS[i]);
        DrawTextShadow(160, MENU_Y[i], line);
    }

    if (statusMsg) {
        DrawTextShadow(160, 187, statusMsg);
    }
}

void drawHUD(void) {
    DrawTextShadow(4, 4, "Minecraft: Playstation Portable Edition\nc0.13.0");
    drawSelectedBlock();
    DrawTextShadow(238, 132, "+");
}

int main(int argc, char** argv) {
    SetupCallbacks();
    std::srand((unsigned int)std::time(NULL));
    InitGU();
    InitProportionalFont();
    RegisterSetup();
    SoundSYS::Init(argc > 0 ? argv[0] : nullptr);
    LoadSaveSettings();

    sceCtrlSetSamplingCycle(0);
    sceCtrlSetSamplingMode(PSP_CTRL_MODE_ANALOG);

    SceCtrlData pad;
    unsigned int oldButtons = 0;

    while (ingame) {
        sceCtrlPeekBufferPositive(&pad, 1);
        unsigned int keys_down = pad.Buttons & ~oldButtons;
        oldButtons = pad.Buttons;

        vel = running_p ? 0.104f : 0.08f;
        float moveX = 0.0f;
        float moveZ = 0.0f;
        input(pad, keys_down, moveX, moveZ);

        BeginFrame();

        if (cState == STATE::IM) {
            DrawSprite(earthbg_pixels, earthbg_tex_width, earthbg_tex_height, earthbg_width, earthbg_height, 0, 0);
            drawMenu();
        } else if (cState == STATE::GAME) {
            if (readyaaa) {
                GenerateWorld(worldtype);
                readyaaa = false;
            }

            float pHeight = crouch ? 1.5f : 1.8f;
            float pWidth = local_player.width;

            local_player.x += moveX;
            if (checkPlayerCollision(local_player.x, local_player.y, local_player.z, pWidth, pHeight)) {
                local_player.x -= moveX;
            }
            local_player.z += moveZ;
            if (checkPlayerCollision(local_player.x, local_player.y, local_player.z, pWidth, pHeight)) {
                local_player.z -= moveZ;
            }

            local_player.vy -= 0.008f;
            local_player.y += local_player.vy;

            if (checkPlayerCollision(local_player.x, local_player.y, local_player.z, pWidth, pHeight)) {
                if (local_player.vy < 0.0f) {
                    local_player.y = std::ceil(local_player.y);
                    local_player.is_on_ground = true;
                } else if (local_player.vy > 0.0f) {
                    local_player.y -= local_player.vy;
                }
                local_player.vy = 0.0f;
            } else {
                local_player.is_on_ground = false;
            }

            if (local_player.y <= -32.0f) {
                local_player.y = 32.0f;
                local_player.vy = 0.0f;
                local_player.x = 0.0f;
                local_player.z = 0.0f;
            }
            Renderer_RenderWorld();
            drawHUD();
        }

        EndFrame();
    }

    SoundSYS::Term();
    TermGU();
    sceKernelExitGame();
    return 0;
}