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

// Direct representation of Fable's CNavQuadTree node from the .lev navigation section
// (lib_nav_quad_tree.cpp: CNavQuadTree::LoadFromFile, versions 5..8).
struct LevNavNode {
    bool isLeaf = false;
    bool isSwitchable = false;
    uint8_t level = 0;            // 0..6 => size 32, 16, 8, 4, 2, 1, 0.5 meters
    uint8_t navLayer = 0;         // 0 = ground, 1..8 = upper floors/bridges/stairs
    uint8_t preferabilityCost = 64; // 0 = preferred road, 64 = normal, 128 = grass/off-path
    float localX = 0.0f;          // center X in local map meters [0..mapWidth]
    float localY = 0.0f;          // center Y in local map meters [0..mapHeight]
    int32_t region = 0;
    int32_t children[4] = { -1, -1, -1, -1 }; // TL, TR, BL, BR indices into LevNavQuadTree::nodes (-1 = blocked)
    std::vector<int32_t> neighbours;          // explicit navigable leaf neighbor indices into LevNavQuadTree::nodes
    std::vector<uint64_t> switchUIDs;         // door/gate Thing UIDs controlling CNavSwitchableLeafNode passability
};

struct LevNavQuadTree {
    float mapWidth = 0.0f;
    float mapHeight = 0.0f;
    int topW = 0;
    int topH = 0;
    int numLayers = 0;
    // size = numLayers * topW * topH; each entry is an index into nodes (-1 = blocked 32x32 block)
    std::vector<int32_t> topLevelNodes;
    std::vector<LevNavNode> nodes;

    bool empty() const { return nodes.empty() || topLevelNodes.empty(); }
    static float LevelSize(uint8_t level) {
        static constexpr float kSizes[7] = { 32.0f, 16.0f, 8.0f, 4.0f, 2.0f, 1.0f, 0.5f };
        return (level < 7) ? kSizes[level] : 0.5f;
    }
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
    LevNavQuadTree navQuadTree; // Full 0.5m+ quadtree & explicit neighbor graph directly from .lev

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
