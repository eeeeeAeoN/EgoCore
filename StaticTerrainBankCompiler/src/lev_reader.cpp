#include "egostb/lev_reader.hpp"
#include <fstream>
#include <stdexcept>
#include <cstring>
#include <cmath>
#include <iostream>
#include <unordered_map>

namespace egostb {

namespace {
template <class T> bool rd(const std::vector<uint8_t>& b, size_t& pos, T& v) {
    if (pos + sizeof(T) > b.size()) return false;
    std::memcpy(&v, b.data() + pos, sizeof(T));
    pos += sizeof(T);
    return true;
}

// Mirrors CNavQuadTree::LoadFromFile (version 5..8)
void parseNavigation(const std::vector<uint8_t>& b, LevData& data) {
    data.navGrid.assign(static_cast<size_t>(data.width) * data.height, 4);
    if (b.size() < 25) return;
    int32_t navData = 0, navSections = 0;
    uint32_t byteLen = 0;
    std::memcpy(&byteLen, b.data(), 4);
    if (byteLen >= 25) {
        std::memcpy(&navData, b.data() + 17, 4);
        std::memcpy(&navSections, b.data() + 21, 4);
    } else if (byteLen >= 21) {
        std::memcpy(&navData, b.data() + 17, 4);
    }
    int64_t start = 0;
    if (navSections > 0 && static_cast<size_t>(navSections) + 8 < b.size()) {
        size_t p = static_cast<size_t>(navSections);
        int32_t endSec = 0, count = 0;
        if (!rd(b, p, endSec) || !rd(b, p, count) || count < 0 || count > 1000) return;
        int64_t nullOff = -1, firstOff = -1;
        for (int i = 0; i < count; ++i) {
            int32_t nl = 0, off = 0;
            if (!rd(b, p, nl) || nl < 0 || p + nl > b.size()) return;
            std::string name(reinterpret_cast<const char*>(b.data() + p), nl);
            p += nl;
            if (!rd(b, p, off)) return;
            if (firstOff < 0) firstOff = off;
            if (name == "NULL" || name.empty()) nullOff = off;
        }
        start = nullOff > 0 ? nullOff : firstOff;
    } else if (navData > 0) {
        start = navData;
    }
    if (start <= 0 || static_cast<size_t>(start) >= b.size()) return;

    size_t p = static_cast<size_t>(start);
    int32_t endData = 0, ver = 0;
    float mw = 0, mh = 0;
    uint32_t regions = 0, aps = 0, layers = 0;
    if (!rd(b, p, endData) || !rd(b, p, ver) || ver < 5) return;
    if (!rd(b, p, mw) || !rd(b, p, mh) || !rd(b, p, regions) || !rd(b, p, aps)) return;
    if (aps > 10000000) return;
    p += static_cast<size_t>(aps) * 12;
    if (!rd(b, p, layers) || layers == 0 || layers > 64) return;
    data.navLayerCount = std::clamp(static_cast<int>(layers), 1, LevData::kMaxNavLayers);
    for (int l = 1; l < LevData::kMaxNavLayers; ++l) {
        data.navLayers[l].clear();
    }
    const int topW = std::max(1, static_cast<int>(mw / 32.0f));
    const int topH = std::max(1, static_cast<int>(mh / 32.0f));
    const int perLayer = topW * topH;
    int32_t numNodes = 0;
    if (!rd(b, p, numNodes) || numNodes < 0) return;

    // Populate full CNavQuadTree graph directly from .lev navigation data (0.5m+ nodes + explicit neighbors)
    data.navQuadTree = LevNavQuadTree{};
    data.navQuadTree.mapWidth = mw;
    data.navQuadTree.mapHeight = mh;
    data.navQuadTree.topW = topW;
    data.navQuadTree.topH = topH;
    data.navQuadTree.numLayers = static_cast<int>(layers);
    data.navQuadTree.topLevelNodes.assign(static_cast<size_t>(layers) * static_cast<size_t>(perLayer), -1);
    data.navQuadTree.nodes.reserve(static_cast<size_t>(std::min<int32_t>(numNodes, 200000)));
    std::unordered_map<int32_t, int32_t> rawIndexToCompact;
    rawIndexToCompact.reserve(static_cast<size_t>(std::min<int32_t>(numNodes, 200000)));

    const size_t gridSz = static_cast<size_t>(data.width) * data.height;
    std::vector<uint8_t> partial[LevData::kMaxNavLayers];
    std::vector<uint8_t> hasHalf[LevData::kMaxNavLayers];
    std::vector<uint8_t> halfHasNonPref[LevData::kMaxNavLayers];
    partial[0].assign(gridSz, 0);
    hasHalf[0].assign(gridSz, 0);
    halfHasNonPref[0].assign(gridSz, 0);

    static const float LEVEL_SIZE[7] = {32.f, 16.f, 8.f, 4.f, 2.f, 1.f, 0.5f};
    int layer = 0, topIdx = 0;
    for (int32_t n = 0; n < numNodes; ++n) {
        uint8_t sw = 0, top = 0, blocked = 0;
        if (ver >= 6 && !rd(b, p, sw)) break;
        if (!rd(b, p, top) || !rd(b, p, blocked)) break;
        int32_t createdCompactIdx = -1;
        if (sw || !blocked) {
            uint8_t leaf = 0, level = 0, nlayer = 0;
            float lx = 0, ly = 0;
            int32_t index = 0;
            if (!rd(b, p, leaf) || !rd(b, p, level) || !rd(b, p, nlayer) || !rd(b, p, lx) ||
                !rd(b, p, ly) || !rd(b, p, index)) break;
            if (level > 6) break;

            LevNavNode node;
            node.isLeaf = (leaf != 0);
            node.isSwitchable = (sw != 0);
            node.level = level;
            node.navLayer = nlayer;
            node.localX = lx;
            node.localY = ly;

            if (leaf) {
                int32_t region = 0;
                uint8_t cost = 64;
                uint32_t nn = 0;
                if (!rd(b, p, region)) break;
                if (ver >= 7 && !rd(b, p, cost)) break;
                if (!rd(b, p, nn) || nn > 100000) break;
                node.region = region;
                node.preferabilityCost = cost;
                node.neighbours.resize(nn);
                bool okN = true;
                for (uint32_t ni = 0; ni < nn; ++ni) {
                    int32_t rawN = 0;
                    if (!rd(b, p, rawN)) { okN = false; break; }
                    node.neighbours[ni] = rawN;
                }
                if (!okN) break;
                if (sw) {
                    uint32_t nu = 0;
                    if (!rd(b, p, nu) || nu > 100000) break;
                    node.switchUIDs.reserve(nu);
                    bool okU = true;
                    for (uint32_t ui = 0; ui < nu; ++ui) {
                        uint64_t uid = 0;
                        if (!rd(b, p, uid)) { okU = false; break; }
                        node.switchUIDs.push_back(uid);
                    }
                    if (!okU) break;
                }
                if (nlayer < LevData::kMaxNavLayers) {
                    auto& dstGrid = data.getNavLayer(nlayer);
                    if (dstGrid.size() != gridSz) {
                        dstGrid.assign(gridSz, 4);
                        partial[nlayer].assign(gridSz, 0);
                        hasHalf[nlayer].assign(gridSz, 0);
                        halfHasNonPref[nlayer].assign(gridSz, 0);
                    }
                    float sz = LEVEL_SIZE[level];
                    int x0 = static_cast<int>(std::floor(lx - sz * 0.5f + 0.001f));
                    int y0 = static_cast<int>(std::floor(ly - sz * 0.5f + 0.001f));
                    uint8_t st = cost > 100 ? 2 : 1;
                    if (level == 6) {
                        if (x0 >= 0 && y0 >= 0 && x0 < data.width && y0 < data.height) {
                            size_t gi = static_cast<size_t>(y0) * data.width + x0;
                            hasHalf[nlayer][gi] = 1;
                            partial[nlayer][gi]++;
                            if (st == 2) halfHasNonPref[nlayer][gi] = 1;
                        }
                    } else {
                        int cnt = std::max(1, static_cast<int>(sz));
                        for (int yy = y0; yy < y0 + cnt; ++yy)
                            for (int xx = x0; xx < x0 + cnt; ++xx)
                                if (xx >= 0 && yy >= 0 && xx < data.width && yy < data.height)
                                    dstGrid[static_cast<size_t>(yy) * data.width + xx] = st;
                    }
                }
            } else {
                // Internal quadtree node: 4 child raw indices (TL, TR, BL, BR)
                if (!rd(b, p, node.children[0]) || !rd(b, p, node.children[1]) ||
                    !rd(b, p, node.children[2]) || !rd(b, p, node.children[3])) break;
            }
            createdCompactIdx = static_cast<int32_t>(data.navQuadTree.nodes.size());
            rawIndexToCompact[index] = createdCompactIdx;
            data.navQuadTree.nodes.push_back(std::move(node));
        } else if (!top) {
            break;
        }
        if (top) {
            if (layer >= 0 && layer < static_cast<int>(layers) && topIdx >= 0 && topIdx < perLayer) {
                data.navQuadTree.topLevelNodes[static_cast<size_t>(layer) * static_cast<size_t>(perLayer) + static_cast<size_t>(topIdx)] = createdCompactIdx;
            }
            if (++topIdx >= perLayer) { layer++; topIdx = 0; }
        }
    }
    // Remap all raw file node indices (children & leaf neighbours) to compact 0-based indices
    for (auto& nd : data.navQuadTree.nodes) {
        if (nd.isLeaf) {
            std::vector<int32_t> remapped;
            remapped.reserve(nd.neighbours.size());
            for (int32_t rawN : nd.neighbours) {
                auto it = rawIndexToCompact.find(rawN);
                if (it != rawIndexToCompact.end()) remapped.push_back(it->second);
            }
            nd.neighbours.swap(remapped);
        } else {
            for (int ci = 0; ci < 4; ++ci) {
                auto it = rawIndexToCompact.find(nd.children[ci]);
                nd.children[ci] = (it != rawIndexToCompact.end()) ? it->second : -1;
            }
        }
    }
    // Resolve sub-1m cells (1-3 of 4 quarters navigable => partial; 4 quarters preserves preferred vs standard navigable)
    for (int l = 0; l < LevData::kMaxNavLayers; ++l) {
        if (hasHalf[l].empty()) continue;
        auto& dstGrid = data.getNavLayer(l);
        for (size_t i = 0; i < hasHalf[l].size(); ++i) {
            if (!hasHalf[l][i]) continue;
            dstGrid[i] = (partial[l][i] >= 4) ? (halfHasNonPref[l][i] ? 2 : 1) : 3;
        }
    }
}
} // namespace

LevData LevReader::loadFromFile(const std::string& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file.is_open()) {
        throw std::runtime_error("Failed to open .lev file: " + path);
    }

    file.seekg(0, std::ios::end);
    std::streamoff fileSize = file.tellg();
    if (fileSize < 0) {
        throw std::runtime_error("Failed to determine .lev file size: " + path);
    }
    file.seekg(0, std::ios::beg);
    std::vector<uint8_t> buffer(static_cast<size_t>(fileSize));
    if (fileSize > 0 && !file.read(reinterpret_cast<char*>(buffer.data()), fileSize)) {
        throw std::runtime_error("Failed to read .lev file: " + path);
    }
    file.close();

    if (buffer.size() < 67639) {
        throw std::runtime_error("Invalid .lev file (too small): " + path);
    }

    LevData data;
    uint32_t mapW = 128, mapH = 128;
    if (buffer.size() >= 46) {
        std::memcpy(&mapW, buffer.data() + 38, 4);
        std::memcpy(&mapH, buffer.data() + 42, 4);
    }
    data.width = (mapW > 0 && mapW <= 1024) ? static_cast<int>(mapW) : 128;
    data.height = (mapH > 0 && mapH <= 1024) ? static_cast<int>(mapH) : 128;
    data.gridWidth = data.width + 1;
    data.gridHeight = data.height + 1;

    // Theme table starts at offset 47 (25 bytes level header + 22 bytes map header)
    size_t curr = 47;
    data.themePalette.resize(256);
    for (int i = 0; i < 256; ++i) {
        char nameBuf[129] = {0};
        std::memcpy(nameBuf, buffer.data() + curr, 128);
        data.themePalette[i].name = nameBuf;
        std::memcpy(&data.themePalette[i].used, buffer.data() + curr + 128, 4);
        curr += 132;
    }

    // Now look for Level Checksum
    // In dean_2003, it's at offset 67639
    // But let's find the sound themes start safely:
    // After themePalette (curr = 47 + 256*132 = 33839)
    // At offset 67639 is the 4-byte checksum, followed by sound themes
    size_t chkPos = 67639;
    if (chkPos + 4 <= buffer.size()) {
        std::memcpy(&data.checksum, buffer.data() + chkPos, 4);
    }

    curr = chkPos + 4;
    // Read sound themes
    // Each sound theme: 4-byte length + ASCII chars
    while (curr + 4 < buffer.size()) {
        uint32_t strLen = 0;
        std::memcpy(&strLen, buffer.data() + curr, 4);
        if (strLen == 0 || strLen > 256 || curr + 4 + strLen > buffer.size()) {
            break; // hit cell data
        }
        // check if ascii string
        bool isAscii = true;
        for (uint32_t c = 0; c < strLen; ++c) {
            uint8_t ch = buffer[curr + 4 + c];
            if (ch < 32 || ch >= 127) {
                isAscii = false;
                break;
            }
        }
        if (!isAscii) {
            break;
        }
        std::string s(reinterpret_cast<const char*>(buffer.data() + curr + 4), strLen);
        data.soundThemes.push_back(s);
        curr += 4 + strLen;
    }

    // Now HeightMap cells start at curr!
    // Total cells = 129 * 129 = 16,641
    size_t totalCells = data.gridWidth * data.gridHeight;
    data.cells.resize(totalCells);

    for (size_t idx = 0; idx < totalCells; ++idx) {
        if (curr + 4 > buffer.size()) {
            break;
        }
        uint32_t cellLen = 0;
        std::memcpy(&cellLen, buffer.data() + curr, 4);
        if (cellLen < 11 || curr + cellLen > buffer.size()) {
            break;
        }

        const uint8_t* p = buffer.data() + curr + 4;
        // p[0]: version (usually 7)
        // p[1..4]: float normalized height (multiply by 2048.0f to get world meters)
        float normHeight = 0.0f;
        std::memcpy(&normHeight, p + 1, 4);
        // CEngineMap::PeekLandscapeHeight quantizes to 1/128 (int(z * 128) * 0.0078125).
        // Round-to-nearest reproduces every vertex z in the retail STBs.
        data.cells[idx].height =
            std::floor(normHeight * 2048.0f * 128.0f + 0.5f) * 0.0078125f;

        // p[5]: flags / unused
        // p[6..8]: themes 0, 1, 2
        data.cells[idx].themes[0] = p[6];
        data.cells[idx].themes[1] = p[7];
        data.cells[idx].themes[2] = p[8];

        // p[9..10]: blends 0, 1
        data.cells[idx].blends[0] = p[9];
        data.cells[idx].blends[1] = p[10];

        if (cellLen >= 21) {
            data.cells[idx].passable = p[11];
            data.cells[idx].cameraPassable = p[12];
            data.cells[idx].soundLayer = static_cast<int8_t>(p[13]);
            data.cells[idx].minimapZone = static_cast<int8_t>(p[14]);
            data.cells[idx].shorePoint = p[15];
            data.cells[idx].navPreferred = p[16];
        }

        curr += cellLen;
    }

    // Map version + atmos palette
    std::memcpy(&data.mapVersion, buffer.data() + 33839, 4);
    data.atmosThemePalette.resize(256);
    for (int i = 0; i < 256; ++i) {
        size_t o = 33847 + static_cast<size_t>(i) * 132;
        char nameBuf[129] = {0};
        std::memcpy(nameBuf, buffer.data() + o, 128);
        data.atmosThemePalette[i].name = nameBuf;
        std::memcpy(&data.atmosThemePalette[i].used, buffer.data() + o + 128, 4);
    }

    // Game map cells (atmos / sound themes), 4x4m each
    data.gameMapWidth = data.width / 4;
    data.gameMapHeight = data.height / 4;
    if (data.mapVersion >= 2) {
        size_t n = static_cast<size_t>(data.gameMapWidth) * data.gameMapHeight;
        data.gameCells.resize(n);
        for (size_t i = 0; i < n; ++i) {
            if (curr + 4 > buffer.size()) break;
            uint32_t cl = 0;
            std::memcpy(&cl, buffer.data() + curr, 4);
            if (cl < 10 || curr + cl > buffer.size()) break;
            const uint8_t* g = buffer.data() + curr + 4;
            GameMapCell& gc = data.gameCells[i];
            gc.atmosThemes[0] = g[1]; gc.atmosThemes[1] = g[2]; gc.atmosThemes[2] = g[3];
            gc.atmosBlends[0] = g[4]; gc.atmosBlends[1] = g[5];
            if (data.mapVersion >= 3 && cl >= 11) gc.soundThemeIndex = static_cast<int8_t>(g[6]);
            curr += cl;
        }
    }

    parseNavigation(buffer, data);
    return data;
}

} // namespace egostb
