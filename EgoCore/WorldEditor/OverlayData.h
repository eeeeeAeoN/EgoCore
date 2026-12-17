#pragma once
// Vanilla FableWin editor viewing modes (edit_map.cpp / edit_world_map.cpp):
// Navigability, Passability, Camera Passability, Preferred Nav, Sound Themes,
// Atmos (Environment) Themes, Minimap Zones, Reflections (shore points).
#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <map>
#include <regex>
#include <string>
#include <vector>
#include "egostb/lev_reader.hpp"

namespace WorldEditor {

enum class EOverlayMode : int {
    None = 0,
    Navigability,
    Passability,
    CameraPassability,
    VillagerPreferability,
    SoundThemes,
    EnvironmentThemes,
    MinimapZones,
    ShoreReflections,
    Count
};

inline const char* OverlayModeName(EOverlayMode m) {
    switch (m) {
    case EOverlayMode::None: return "None";
    case EOverlayMode::Navigability: return "Navigability";
    case EOverlayMode::Passability: return "Passability";
    case EOverlayMode::CameraPassability: return "Camera Passability";
    case EOverlayMode::VillagerPreferability: return "Villager Preferability";
    case EOverlayMode::SoundThemes: return "Sound Themes";
    case EOverlayMode::EnvironmentThemes: return "Environment Themes";
    case EOverlayMode::MinimapZones: return "Minimap Zones";
    case EOverlayMode::ShoreReflections: return "Shore / Reflections";
    default: return "?";
    }
}

struct OverlayLegendEntry {
    std::string label;
    uint8_t r = 0, g = 0, b = 0, a = 0;
};

using RGBA8 = std::array<uint8_t, 4>;

// EditColour (sound_theme.def) and EditorColour (environment.def) tables + full definition lists.
struct OverlayDefs {
    std::map<std::string, RGBA8> soundColours;
    std::map<std::string, RGBA8> atmosColours;
    std::vector<std::string> allSoundThemes;
    std::vector<std::string> allAtmosThemes;
    std::string loadedRoot;

    void Load(const std::string& gameRoot) {
        if (gameRoot.empty() || gameRoot == loadedRoot) return;
        loadedRoot = gameRoot;
        soundColours.clear();
        atmosColours.clear();
        allSoundThemes.clear();
        allAtmosThemes.clear();
        namespace fs = std::filesystem;
        for (const char* sub : { "Data/Defs", "Resources/Data/Defs" }) {
            fs::path dir = fs::path(gameRoot) / sub;
            ParseFile((dir / "sound_theme.def").string(), "EditColour", soundColours, allSoundThemes);
            ParseFile((dir / "environment.def").string(), "EditorColour", atmosColours, allAtmosThemes);
        }
        std::sort(allSoundThemes.begin(), allSoundThemes.end());
        allSoundThemes.erase(std::unique(allSoundThemes.begin(), allSoundThemes.end()), allSoundThemes.end());
        std::sort(allAtmosThemes.begin(), allAtmosThemes.end());
        allAtmosThemes.erase(std::unique(allAtmosThemes.begin(), allAtmosThemes.end()), allAtmosThemes.end());
    }

private:
    static void ParseFile(const std::string& path, const char* key, std::map<std::string, RGBA8>& out, std::vector<std::string>& namesOut) {
        std::ifstream f(path);
        if (!f.is_open()) return;
        static const std::regex colRe(R"(CRGBColour\(\s*(\d+)\s*,\s*(\d+)\s*,\s*(\d+)\s*,\s*(\d+)\s*\))");
        std::string line, cur;
        while (std::getline(f, line)) {
            size_t c = line.find("//");
            if (c != std::string::npos) line.resize(c);
            size_t p = line.find("#definition");
            if (p != std::string::npos) {
                // "#definition <TYPE> <NAME>"
                std::string rest = line.substr(p + 11);
                size_t a = rest.find_first_not_of(" \t");
                size_t b = rest.find_first_of(" \t", a == std::string::npos ? 0 : a);
                std::string dtype = (a == std::string::npos || b == std::string::npos) ? "" : rest.substr(a, b - a);
                size_t d = rest.find_first_not_of(" \t\r", b == std::string::npos ? 0 : b);
                size_t e = rest.find_first_of(" \t\r\n;", d == std::string::npos ? 0 : d);
                cur = (d == std::string::npos) ? "" : rest.substr(d, e == std::string::npos ? std::string::npos : e - d);
                if (!cur.empty() && (dtype == "SOUND_THEME" || dtype == "ENVIRONMENT_THEME_DAY" || dtype == "ENVIRONMENT_THEME")) {
                    namesOut.push_back(cur);
                }
                continue;
            }
            if (!cur.empty() && line.find(key) != std::string::npos) {
                std::smatch m;
                if (std::regex_search(line, m, colRe)) {
                    out[cur] = { (uint8_t)std::stoi(m[1]), (uint8_t)std::stoi(m[2]),
                                 (uint8_t)std::stoi(m[3]), (uint8_t)std::stoi(m[4]) };
                }
            }
        }
    }
};

inline RGBA8 HashColour(const std::string& name, uint8_t alpha) {
    uint32_t h = 2166136261u;
    for (char c : name) { h ^= (uint8_t)c; h *= 16777619u; }
    return { (uint8_t)(64 + (h & 0x7F)), (uint8_t)(64 + ((h >> 8) & 0x7F)), (uint8_t)(64 + ((h >> 16) & 0x7F)), alpha };
}

// Fills gridWidth*gridHeight RGBA8 pixels (one per height-map cell) exactly like the vanilla editor overlays.
inline void BuildOverlayPixels(const egostb::LevData& lev, EOverlayMode mode, const OverlayDefs& defs,
                               std::vector<uint8_t>& px, std::vector<OverlayLegendEntry>* legend, int navLayer = 0) {
    const int W = lev.gridWidth, H = lev.gridHeight;
    px.assign(static_cast<size_t>(W) * H * 4, 0);
    if (mode == EOverlayMode::None) return;

    const RGBA8 PASSABLE = { 53, 120, 24, 64 };
    const RGBA8 IMPASSABLE = { 255, 0, 0, 64 };
    const RGBA8 NONDESIRABLE = { 180, 120, 30, 64 };
    const RGBA8 PARTIAL = { 255, 255, 255, 64 };

    auto put = [&](int x, int y, const RGBA8& c) {
        uint8_t* d = &px[(static_cast<size_t>(y) * W + x) * 4];
        d[0] = c[0]; d[1] = c[1]; d[2] = c[2]; d[3] = c[3];
    };
    auto addLegend = [&](const std::string& l, const RGBA8& c) {
        if (!legend) return;
        for (auto& e : *legend) if (e.label == l) return;
        legend->push_back({ l, c[0], c[1], c[2], c[3] });
    };

    if (mode == EOverlayMode::Passability || mode == EOverlayMode::CameraPassability ||
        mode == EOverlayMode::VillagerPreferability) {
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x) {
                const auto& c = lev.getCell(x, y);
                uint8_t v = mode == EOverlayMode::Passability ? c.passable
                          : mode == EOverlayMode::CameraPassability ? c.cameraPassable : c.navPreferred;
                put(x, y, v ? PASSABLE : IMPASSABLE);
            }
        if (mode == EOverlayMode::VillagerPreferability) {
            addLegend("Preferred", PASSABLE); addLegend("Not preferred", IMPASSABLE);
        } else if (mode == EOverlayMode::CameraPassability) {
            addLegend("Camera passable", PASSABLE); addLegend("Camera blocked", IMPASSABLE);
        } else {
            addLegend("Passable", PASSABLE); addLegend("Impassable", IMPASSABLE);
        }
    }
    else if (mode == EOverlayMode::Navigability) {
        int layer = std::clamp(navLayer, 0, egostb::LevData::kMaxNavLayers - 1);
        const auto& grid = lev.getNavLayer(layer);
        if (grid.empty()) {
            // Empty upper layer => all blocked (red) so user sees it has no nav geometry yet
            for (int y = 0; y < H; ++y)
                for (int x = 0; x < W; ++x)
                    put(x, y, IMPASSABLE);
        }
        else {
            for (int y = 0; y < H; ++y)
                for (int x = 0; x < W; ++x) {
                    int nx = (std::min)(x, lev.width - 1), ny = (std::min)(y, lev.height - 1);
                    uint8_t s = grid[static_cast<size_t>(ny) * lev.width + nx];
                    put(x, y, s == 1 ? PASSABLE : s == 2 ? NONDESIRABLE : s == 3 ? PARTIAL : IMPASSABLE);
                }
        }
        addLegend("Navigable", NONDESIRABLE);
        addLegend("Navigable (Villager Preferred)", PASSABLE);
        addLegend("Partially navigable (<1m)", PARTIAL);
        addLegend("Not navigable", IMPASSABLE);
    }
    else if (mode == EOverlayMode::ShoreReflections) {
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x)
                if (lev.getCell(x, y).shorePoint) put(x, y, { 255, 0, 0, 128 });
        addLegend("Reflection / shore point", { 255, 0, 0, 128 });
    }
    else if (mode == EOverlayMode::MinimapZones) {
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x) {
                int z = lev.getCell(x, y).minimapZone;
                if (z < 1 || z > 12) continue;
                RGBA8 c = { 100, 5, (uint8_t)(220 - (z - 1) * 20), 128 };
                put(x, y, c);
                addLegend("Zone " + std::to_string(z), c);
            }
    }
    else if (mode == EOverlayMode::SoundThemes) {
        if (lev.gameCells.empty()) return;
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x) {
                int gx = (std::min)(x / 4, lev.gameMapWidth - 1), gy = (std::min)(y / 4, lev.gameMapHeight - 1);
                int idx = lev.gameCells[static_cast<size_t>(gy) * lev.gameMapWidth + gx].soundThemeIndex;
                if (idx <= 0 || idx > (int)lev.soundThemes.size()) continue;
                const std::string& name = lev.soundThemes[idx - 1];
                auto it = defs.soundColours.find(name);
                RGBA8 c = it != defs.soundColours.end() ? it->second : HashColour(name, 128);
                put(x, y, c);
                addLegend(name, c);
            }
    }
    else if (mode == EOverlayMode::EnvironmentThemes) {
        if (lev.gameCells.empty() || lev.atmosThemePalette.empty()) return;
        auto colourOf = [&](uint8_t pal, std::string& nameOut) -> RGBA8 {
            const std::string& name = lev.atmosThemePalette[pal].name;
            nameOut = name;
            if (name.empty()) return { 0, 0, 0, 0 };
            auto it = defs.atmosColours.find(name);
            return it != defs.atmosColours.end() ? it->second : HashColour(name, 255);
        };
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x) {
                int gx = (std::min)(x / 4, lev.gameMapWidth - 1), gy = (std::min)(y / 4, lev.gameMapHeight - 1);
                const auto& g = lev.gameCells[static_cast<size_t>(gy) * lev.gameMapWidth + gx];
                float w[3] = { g.atmosBlends[0] / 255.0f, g.atmosBlends[1] / 255.0f,
                               (255 - g.atmosBlends[0] - g.atmosBlends[1]) / 255.0f };
                float r = 0, gg = 0, b = 0, ws = 0;
                for (int k = 0; k < 3; ++k) {
                    if (w[k] <= 0) continue;
                    std::string nm;
                    RGBA8 c = colourOf(g.atmosThemes[k], nm);
                    if (nm.empty()) continue;
                    r += c[0] * w[k]; gg += c[1] * w[k]; b += c[2] * w[k]; ws += w[k];
                    if (w[k] > 0.5f) addLegend(nm, { c[0], c[1], c[2], 128 });
                }
                if (ws <= 0.001f) continue;
                uint8_t outA = static_cast<uint8_t>(std::clamp(128.0f * ws, 0.0f, 128.0f));
                put(x, y, { (uint8_t)(r / ws), (uint8_t)(gg / ws), (uint8_t)(b / ws), outA });
            }
    }
}

} // namespace WorldEditor
