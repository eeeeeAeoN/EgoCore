#pragma once
#include <string>
#include <vector>
#include <cstdint>
#include <algorithm>

namespace egostb {

struct LevThemeSlot {
    std::string name;
    uint32_t used = 0;
};

struct HeightMapCell {
    float height = 0.0f;
    uint8_t themes[3] = {0, 0, 0};
    uint8_t blends[2] = {0, 0};
    uint8_t flags = 0;
    uint8_t passable = 1;
    uint8_t cameraPassable = 1;
    int8_t soundLayer = 0;
    int8_t minimapZone = 0;
    uint8_t shorePoint = 0;
    uint8_t navPreferred = 0;
};

struct GameMapCell {
    uint8_t atmosThemes[3] = {0, 0, 0};
    uint8_t atmosBlends[2] = {0, 0};
    int8_t soundThemeIndex = 0; // 0 = none, k = soundThemes[k-1]
};

struct LevData {
    int width = 128;
    int height = 128;
    int gridWidth = 129;
    int gridHeight = 129;
    uint32_t checksum = 0;
    std::vector<LevThemeSlot> themePalette; // 256 entries
    std::vector<std::string> soundThemes;
    std::vector<HeightMapCell> cells; // 129 * 129 = 16641 entries
    uint32_t mapVersion = 0;
    std::vector<LevThemeSlot> atmosThemePalette; // 256 entries
    int gameMapWidth = 0, gameMapHeight = 0;
    std::vector<GameMapCell> gameCells; // (W/4)*(H/4)
    // 1m resolution (width*height, row-major, y*width+x):
    // 0 none, 1 navigable (villager preferred / cost<=100), 2 navigable (standard / cost>100), 3 partially navigable (<1m), 4 blocked
    std::vector<uint8_t> navGrid; // Layer 0 (ground)
    static constexpr int kMaxNavLayers = 9; // Vanilla Fable NAV_LAYER_01..09 (0 = ground, 1..8 = upper floors/bridges)
    int navLayerCount = 1;
    std::vector<uint8_t> navLayers[kMaxNavLayers]; // Index 0 mirrors navGrid; 1..8 are upper nav layers

    std::vector<uint8_t>& getNavLayer(int layer) {
        if (layer <= 0 || layer >= kMaxNavLayers) return navGrid;
        return navLayers[layer];
    }
    const std::vector<uint8_t>& getNavLayer(int layer) const {
        if (layer <= 0 || layer >= kMaxNavLayers) return navGrid;
        return navLayers[layer];
    }

    const HeightMapCell& getCell(int x, int y) const {
        int cx = std::clamp(x, 0, gridWidth - 1);
        int cy = std::clamp(y, 0, gridHeight - 1);
        return cells[static_cast<size_t>(cy) * gridWidth + cx];
    }
    HeightMapCell& getCell(int x, int y) {
        int cx = std::clamp(x, 0, gridWidth - 1);
        int cy = std::clamp(y, 0, gridHeight - 1);
        return cells[static_cast<size_t>(cy) * gridWidth + cx];
    }
};

class LevReader {
public:
    static LevData loadFromFile(const std::string& path);
};

} // namespace egostb
