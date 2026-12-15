#ifndef SAVE_HPP
#define SAVE_HPP

#include "Minecraft.hpp"
#include <cstdio>
#include <cstring>
#include <cstdint>
#include <climits>
#include <string>
#include <sys/stat.h>
#include <pspiofilemgr.h>

#define MAX_WORLDS 100
#define HEADER_LEN 5
#define PATH_BUF_LEN 64

extern int noworlds;
extern int noshot;

static const uint8_t mcdsHeader[HEADER_LEN] = {
    'M', 'C', 'D', 'S',
    0x04
};

static inline const char* saveDir() {
    return "ms0:/minecraft";
}

struct SaveSettingsData {
    char magic[4];
    uint32_t version;
    uint32_t noworlds;
    uint32_t noshots;
};

static inline const char* settingsPath() {
    return "ms0:/minecraft/minecraft_psp_e.sav";
}

inline bool SaveSettings() {
    sceIoMkdir(saveDir(), 0777);

    FILE* file = std::fopen(settingsPath(), "wb");
    if (file == nullptr) return false;

    const SaveSettingsData data = {
        {'M', 'C', 'P', 'S'},
        1,
        (uint32_t)((noworlds < 0) ? 0 : noworlds),
        (uint32_t)((noshot < 0) ? 0 : noshot)
    };

    const bool ok = std::fwrite(&data, 1, sizeof(data), file) == sizeof(data);
    std::fclose(file);
    return ok;
}

inline bool LoadSaveSettings() {
    SaveSettingsData data = {};

    FILE* file = std::fopen(settingsPath(), "rb");
    if (file == nullptr) {
        noworlds = 0;
        noshot = 0;
        return SaveSettings();
    }

    const bool ok = std::fread(&data, 1, sizeof(data), file) == sizeof(data);
    std::fclose(file);

    if (!ok ||
        std::memcmp(data.magic, "MCPS", 4) != 0 ||
        data.version != 1 ||
        data.noworlds > INT_MAX ||
        data.noshots > INT_MAX) {
        noworlds = 0;
        noshot = 0;
        return SaveSettings();
    }

    noworlds = (int)data.noworlds;
    noshot = (int)data.noshots;
    return true;
}

static inline std::string worldPath(int n) {
    char name[PATH_BUF_LEN];
    std::snprintf(name, sizeof(name), "%s/world-%02d.mcw", saveDir(), n);
    return std::string(name);
}

static inline bool worldExists(int n) {
    struct stat st;
    return stat(worldPath(n).c_str(), &st) == 0;
}

inline bool Export() {
    sceIoMkdir(saveDir(), 0777);

    int slot = 0;
    while (slot < MAX_WORLDS && worldExists(slot)) slot++;
    if (slot >= MAX_WORLDS) return false;

    const std::string path = worldPath(slot);
    FILE* world = std::fopen(path.c_str(), "wb");
    if (world == nullptr) return false;

    const bool ok =
        std::fwrite(mcdsHeader,   1, sizeof(mcdsHeader),   world) == sizeof(mcdsHeader) &&
        std::fwrite(loadedChunks, 1, sizeof(loadedChunks), world) == sizeof(loadedChunks);
    std::fclose(world);

    if (!ok) {
        std::remove(path.c_str());
        return false;
    }

    noworlds++;
    SaveSettings();
    return true;
}

inline bool Export(const std::string& customName) {
    if (customName.empty() || customName == "." || customName == "..") return false;
    if (customName.find('/') != std::string::npos ||
        customName.find('\\') != std::string::npos ||
        customName.find(':') != std::string::npos) return false;

    std::string filename = customName;
    if (filename.size() < 4 || filename.substr(filename.size() - 4) != ".mcw")
        filename += ".mcw";

    sceIoMkdir(saveDir(), 0777);
    const std::string path = std::string(saveDir()) + "/" + filename;
    struct stat st;
    if (stat(path.c_str(), &st) == 0) return false;

    FILE* world = std::fopen(path.c_str(), "wb");
    if (world == nullptr) return false;
    const bool ok =
        std::fwrite(mcdsHeader,   1, sizeof(mcdsHeader),   world) == sizeof(mcdsHeader) &&
        std::fwrite(loadedChunks, 1, sizeof(loadedChunks), world) == sizeof(loadedChunks);
    std::fclose(world);
    if (!ok) { std::remove(path.c_str()); return false; }
    noworlds++;
    SaveSettings();
    return true;
}

inline bool Import(const std::string& inputPath) {
    if (inputPath.empty()) return false;

    std::string fullPath = inputPath;
    if (fullPath.find(":/") == std::string::npos) {
        if (fullPath.front() == '/') fullPath.erase(0, 1);
        fullPath = std::string("ms0:/") + fullPath;
    }

    FILE* world = std::fopen(fullPath.c_str(), "rb");
    if (world == nullptr) return false;

    std::fseek(world, 0, SEEK_END);
    const long fileSize = std::ftell(world);
    std::fseek(world, 0, SEEK_SET);
    if (fileSize != (long)(sizeof(mcdsHeader) + sizeof(loadedChunks))) {
        std::fclose(world);
        return false;
    }

    uint8_t header[HEADER_LEN];
    if (std::fread(header, 1, sizeof(header), world) != sizeof(header) ||
        std::memcmp(header, mcdsHeader, sizeof(mcdsHeader)) != 0) {
        std::fclose(world);
        return false;
    }

    const bool ok = std::fread(loadedChunks, 1, sizeof(loadedChunks), world) == sizeof(loadedChunks);
    std::fclose(world);
    if (!ok) return false;

    for (int gx = 0; gx < LOADED_X; gx++) {
        for (int gz = 0; gz < LOADED_Z; gz++) {
            Chunk& c = loadedChunks[gx][gz];
            c.displayListId = -1;
            c.dirty = true;
            c.loaded = true;
            c.active = true;
        }
    }

    float spawnY = 18.0f;
    for (int y = CHUNK_HEIGHT - 1; y >= 0; y--) {
        if (isSolidAt(8.0f, y + 0.5f, 8.0f)) { spawnY = y + 1.0f; break; }
    }
    local_player.x = 8.0f;
    local_player.y = spawnY;
    local_player.z = 8.0f;
    local_player.vx = local_player.vy = local_player.vz = 0.0f;
    local_player.is_on_ground = false;
    return true;
}

#endif
