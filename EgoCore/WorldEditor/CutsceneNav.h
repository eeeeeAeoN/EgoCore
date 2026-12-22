#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <queue>
#include <string>
#include <unordered_map>
#include <vector>
#include <directxmath.h>
#include "LandscapeRenderer.h"
#include "TngDocument.h"

namespace WorldEditor {

struct NavObstacleAgent {
    int thingIdx = -1;
    DirectX::XMFLOAT3 posDX = { 0.0f, 0.0f, 0.0f };
    float radius = 0.45f;
    bool collidable = true;
};

struct NavWaypoint {
    DirectX::XMFLOAT3 posDX = { 0.0f, 0.0f, 0.0f };
    uint8_t navLayer = 0;
};

// True Fable .lev CNavQuadTree + CNavigatorAStar pathfinder (matches lib_nav_quad_tree.cpp & lib_navigator_a_star.cpp).
// Operates directly on the .lev navigation quadtree (0.5m..32m leaf nodes, explicit neighbour edges,
// exact preferability costs 0/64/128, multi-layer bridges/stairs, cross-chunk border stitching,
// portal intersection waypoints, and twin-ray quadtree LOS culling).
// Falls back to the 1m cell passability grid only for synthetic/custom maps with no .lev quadtree.
class CutsceneNavGrid {
public:
    void Clear() {
        built_ = false;
        hasQuadTree_ = false;
        nodes_.clear();
        qtChunks_.clear();
        fallbackChunks_.clear();
        doorKeyToNodes_.clear();
        doorOpenState_.clear();
    }

    bool IsBuilt() const { return built_; }
    bool HasNavData() const { return built_ && (hasQuadTree_ || !fallbackChunks_.empty()); }
    bool HasQuadTree() const { return built_ && hasQuadTree_; }

    void BuildFromRenderer(const LandscapeRenderer& renderer) {
        Clear();
        const auto& chunks = renderer.GetChunks();
        if (chunks.empty()) return;

        for (const auto& c : chunks) {
            if (!c.lev || c.lev->width <= 0 || c.lev->height <= 0) continue;
            float sx = (std::fabs(c.stepX) > 1e-4f) ? c.stepX : 1.0f;
            float sz = (std::fabs(c.stepZ) > 1e-4f) ? c.stepZ : 1.0f;

            FallbackChunkView fcv;
            fcv.lev = c.lev.get();
            fcv.baseX = c.baseX;
            fcv.baseZ = c.baseZ;
            fcv.stepX = sx;
            fcv.stepZ = sz;
            fcv.w = c.lev->width;
            fcv.h = c.lev->height;
            fallbackChunks_.push_back(fcv);

            const auto& qt = c.lev->navQuadTree;
            if (qt.empty() || qt.topW <= 0 || qt.topH <= 0 || qt.numLayers <= 0) continue;

            const int32_t nodeBase = static_cast<int32_t>(nodes_.size());
            const size_t nCount = qt.nodes.size();
            nodes_.resize(static_cast<size_t>(nodeBase) + nCount);

            for (size_t i = 0; i < nCount; ++i) {
                const auto& src = qt.nodes[i];
                WorldNavNode& dst = nodes_[static_cast<size_t>(nodeBase) + i];
                dst.isLeaf = src.isLeaf;
                dst.isSwitchable = src.isSwitchable;
                dst.switchEnabled = true;
                dst.switchUIDs = src.switchUIDs;
                dst.navLayer = src.navLayer;
                dst.preferabilityCost = src.preferabilityCost;
                dst.chunkIdx = static_cast<int>(qtChunks_.size());
                dst.region = src.region;
                const float nodeSz = egostb::LevNavQuadTree::LevelSize(src.level);
                dst.size = nodeSz * 0.5f * (std::fabs(sx) + std::fabs(sz));
                dst.halfX = nodeSz * 0.5f * std::fabs(sx);
                dst.halfZ = nodeSz * 0.5f * std::fabs(sz);
                dst.centerX = c.baseX + src.localX * sx;
                dst.centerZ = c.baseZ + src.localY * sz;
                if (src.isLeaf) {
                    dst.neighbours.reserve(src.neighbours.size());
                    for (int32_t ln : src.neighbours) {
                        if (ln >= 0 && static_cast<size_t>(ln) < nCount) {
                            dst.neighbours.push_back(nodeBase + ln);
                        }
                    }
                    if (dst.isSwitchable && !dst.switchUIDs.empty()) {
                        int32_t wIdx = static_cast<int32_t>(nodeBase + i);
                        for (uint64_t uid : dst.switchUIDs) {
                            uint64_t key = MakeDoorKey(dst.chunkIdx, uid);
                            doorKeyToNodes_[key].push_back(wIdx);
                        }
                    }
                }
                else {
                    for (int ci = 0; ci < 4; ++ci) {
                        int32_t ch = src.children[ci];
                        dst.children[ci] = (ch >= 0 && static_cast<size_t>(ch) < nCount) ? (nodeBase + ch) : -1;
                    }
                }
            }

            ChunkQuadTree cqt;
            cqt.baseX = c.baseX;
            cqt.baseZ = c.baseZ;
            cqt.stepX = sx;
            cqt.stepZ = sz;
            cqt.mapWidth = qt.mapWidth;
            cqt.mapHeight = qt.mapHeight;
            cqt.maxX = c.baseX + qt.mapWidth * sx;
            cqt.maxZ = c.baseZ + qt.mapHeight * sz;
            cqt.topW = qt.topW;
            cqt.topH = qt.topH;
            cqt.numLayers = qt.numLayers;
            cqt.nodeBegin = nodeBase;
            cqt.nodeEnd = static_cast<int32_t>(nodes_.size());
            cqt.topLevelNodes.resize(qt.topLevelNodes.size(), -1);
            for (size_t ti = 0; ti < qt.topLevelNodes.size(); ++ti) {
                int32_t tn = qt.topLevelNodes[ti];
                if (tn >= 0 && static_cast<size_t>(tn) < nCount) {
                    cqt.topLevelNodes[ti] = nodeBase + tn;
                }
            }
            qtChunks_.push_back(std::move(cqt));
        }

        hasQuadTree_ = !qtChunks_.empty() && !nodes_.empty();
        if (hasQuadTree_ && qtChunks_.size() > 1) {
            LinkAdjacentChunks();
        }
        if (hasQuadTree_) {
            InitSwitchableDoors(renderer);
        }
        built_ = true;
    }

    // Initializes CNavSwitchableLeafNode passability from loaded .tng CTCDoor states.
    // Retail .lev stores local low-32-bit Thing UIDs (e.g. 777), while .tng stores full 64-bit UIDs (e.g. 0xFFFFF80000000309),
    // so we key by (chunkIdx, uid & 0xFFFFFFFF) to match accurately without cross-chunk collisions.
    void InitSwitchableDoors(const LandscapeRenderer& renderer) {
        doorOpenState_.clear();
        if (doorKeyToNodes_.empty()) return;
        const auto& recs = renderer.GetObjects().GetTngRecords();
        const auto& things = renderer.GetObjects().GetThings();
        for (size_t i = 0; i < recs.size() && i < things.size(); ++i) {
            const auto& rec = recs[i];
            if (rec.uid == 0) continue;
            int cIdx = FindChunkIdxAt(things[i].worldPos.x, things[i].worldPos.z);
            if (cIdx < 0) continue;
            uint64_t key = MakeDoorKey(cIdx, rec.uid);
            if (!doorKeyToNodes_.count(key)) continue;
            if (const auto* door = rec.FindCtc("CTCDoor")) {
                std::string openStr = door->GetProp("Open");
                if (openStr.empty()) openStr = door->GetProp("InitiallyOpen");
                bool isOpen = !openStr.empty() && tng_detail::ParseBoolVal(openStr);
                doorOpenState_[key] = isOpen;
            }
        }
        for (const auto& kv : doorOpenState_) {
            RefreshSwitchableNodesForDoorKey(kv.first);
        }
    }

    // Dynamically opens/closes CNavSwitchableLeafNode leaves linked to a door Thing (matches CTCDoor + SetDoorOpen)
    void SetDoorNavOpen(uint64_t doorUid, const DirectX::XMFLOAT3& doorWorldPosDX, bool open) {
        if (doorUid == 0 || doorKeyToNodes_.empty()) return;
        int cIdx = FindChunkIdxAt(doorWorldPosDX.x, doorWorldPosDX.z);
        if (cIdx >= 0) {
            uint64_t key = MakeDoorKey(cIdx, doorUid);
            if (doorKeyToNodes_.count(key)) {
                doorOpenState_[key] = open;
                RefreshSwitchableNodesForDoorKey(key);
                return;
            }
        }
        // Fallback: search all loaded chunks if door sits right on a chunk border
        for (int ci = 0; ci < static_cast<int>(qtChunks_.size()); ++ci) {
            uint64_t key = MakeDoorKey(ci, doorUid);
            if (doorKeyToNodes_.count(key)) {
                doorOpenState_[key] = open;
                RefreshSwitchableNodesForDoorKey(key);
            }
        }
    }

    bool IsLeafPassable(int32_t leafIdx) const {
        if (leafIdx < 0 || leafIdx >= static_cast<int32_t>(nodes_.size())) return false;
        const auto& nd = nodes_[static_cast<size_t>(leafIdx)];
        if (!nd.isLeaf) return false;
        if (nd.isSwitchable && !nd.switchEnabled) return false;
        return true;
    }

    // Finds the navigable quadtree leaf node containing (wx, wz) on navLayer (or -1 if blocked/out-of-bounds).
    int32_t FindLeafAt(float wx, float wz, int navLayer, bool ignoreSwitchBlock = false) const {
        if (!hasQuadTree_ || navLayer < 0) return -1;
        for (const auto& cqt : qtChunks_) {
            if (wx < cqt.baseX || wx >= cqt.maxX || wz < cqt.baseZ || wz >= cqt.maxZ) continue;
            if (navLayer >= cqt.numLayers) continue;
            float lx = (wx - cqt.baseX) / cqt.stepX;
            float lz = (wz - cqt.baseZ) / cqt.stepZ;
            int tx = static_cast<int>(std::floor(lx / 32.0f));
            int ty = static_cast<int>(std::floor(lz / 32.0f));
            if (tx < 0 || ty < 0 || tx >= cqt.topW || ty >= cqt.topH) continue;
            size_t topIdx = (static_cast<size_t>(navLayer) * static_cast<size_t>(cqt.topH) + static_cast<size_t>(ty)) * static_cast<size_t>(cqt.topW) + static_cast<size_t>(tx);
            if (topIdx >= cqt.topLevelNodes.size()) continue;
            int32_t cur = cqt.topLevelNodes[topIdx];
            int guard = 0;
            while (cur >= 0 && cur < static_cast<int32_t>(nodes_.size()) && guard++ < 16) {
                const auto& nd = nodes_[static_cast<size_t>(cur)];
                if (nd.isLeaf) {
                    if (!ignoreSwitchBlock && nd.isSwitchable && !nd.switchEnabled) return -1;
                    return cur;
                }
                // Fable CNavQuadTreeNode child order: 0=TL(-x,-y), 1=TR(+x,-y), 2=BL(-x,+y), 3=BR(+x,+y)
                int childIdx = ((wx >= nd.centerX) ? 1 : 0) + ((wz >= nd.centerZ) ? 2 : 0);
                cur = nd.children[childIdx];
            }
            return -1;
        }
        return -1;
    }

    // Finds the best navigable leaf at (wx, wz), preferring layer 0 unless actor is clearly elevated above terrain
    int32_t FindBestLeafAt(float wx, float wz, float wy, const LandscapeRenderer& renderer) const {
        if (!hasQuadTree_) return -1;
        float terrainY = wy;
        bool hasTerrain = renderer.SampleTerrainHeight(wx, wz, terrainY);
        bool elevated = (hasTerrain && (wy - terrainY) > 1.25f);

        int32_t groundLeaf = FindLeafAt(wx, wz, 0);
        if (!elevated && groundLeaf >= 0) return groundLeaf;

        for (int l = 1; l < egostb::LevData::kMaxNavLayers; ++l) {
            int32_t upLeaf = FindLeafAt(wx, wz, l);
            if (upLeaf >= 0) return upLeaf;
        }
        return groundLeaf;
    }

    // Searches for the closest navigable leaf node within maxRadius meters of (wx, wz)
    int32_t FindNearestNavigableLeaf(float wx, float wz, float wy, float maxRadius, const LandscapeRenderer& renderer, int preferredLayer = -1) const {
        if (!hasQuadTree_) return -1;
        if (preferredLayer >= 0) {
            int32_t direct = FindLeafAt(wx, wz, preferredLayer);
            if (direct >= 0) return direct;
        }
        else {
            int32_t direct = FindBestLeafAt(wx, wz, wy, renderer);
            if (direct >= 0) return direct;
        }

        // Fast expanding ring probe at 0.5m intervals (matches CNavQuadTree smallest node size = 0.5m)
        int32_t bestLeaf = -1;
        float bestDistSq = maxRadius * maxRadius;
        const int maxSteps = (std::max)(1, static_cast<int>(std::ceil(maxRadius / 0.5f)));
        for (int r = 1; r <= maxSteps; ++r) {
            float rad = static_cast<float>(r) * 0.5f;
            if (bestLeaf >= 0 && (rad - 0.5f) * (rad - 0.5f) > bestDistSq) break;
            for (int dz = -r; dz <= r; ++dz) {
                for (int dx = -r; dx <= r; ++dx) {
                    if (std::abs(dx) != r && std::abs(dz) != r) continue;
                    float px = wx + static_cast<float>(dx) * 0.5f;
                    float pz = wz + static_cast<float>(dz) * 0.5f;
                    int32_t leaf = (preferredLayer >= 0) ? FindLeafAt(px, pz, preferredLayer) : FindBestLeafAt(px, pz, wy, renderer);
                    if (leaf >= 0) {
                        const auto& nd = nodes_[static_cast<size_t>(leaf)];
                        float cx = std::clamp(wx, nd.centerX - nd.halfX, nd.centerX + nd.halfX);
                        float cz = std::clamp(wz, nd.centerZ - nd.halfZ, nd.centerZ + nd.halfZ);
                        float d2 = (cx - wx) * (cx - wx) + (cz - wz) * (cz - wz);
                        if (d2 < bestDistSq) {
                            bestDistSq = d2;
                            bestLeaf = leaf;
                        }
                    }
                }
            }
        }
        return bestLeaf;
    }

    bool IsNavigableWorldPos(float wx, float wz) const {
        if (!built_) return true;
        if (hasQuadTree_) {
            for (int l = 0; l < egostb::LevData::kMaxNavLayers; ++l) {
                if (FindLeafAt(wx, wz, l) >= 0) return true;
            }
            return false;
        }
        return SampleFallbackState(static_cast<int>(std::floor(wx)), static_cast<int>(std::floor(wz))) != 0;
    }

    bool FindNearestNavigableWorldPos(
        const DirectX::XMFLOAT3& posDX,
        const LandscapeRenderer& renderer,
        DirectX::XMFLOAT3& outPosDX,
        int maxRadius = 6) const
    {
        outPosDX = posDX;
        if (!HasNavData()) return false;
        if (hasQuadTree_) {
            int32_t direct = FindBestLeafAt(posDX.x, posDX.z, posDX.y, renderer);
            if (direct >= 0) {
                float gh = posDX.y;
                if (nodes_[static_cast<size_t>(direct)].navLayer == 0 && renderer.SampleTerrainHeight(posDX.x, posDX.z, gh)) {
                    outPosDX.y = gh;
                }
                return true;
            }
            int32_t nearest = FindNearestNavigableLeaf(posDX.x, posDX.z, posDX.y, static_cast<float>(maxRadius), renderer);
            if (nearest >= 0) {
                const auto& nd = nodes_[static_cast<size_t>(nearest)];
                outPosDX.x = std::clamp(posDX.x, nd.centerX - nd.halfX + 0.1f, nd.centerX + nd.halfX - 0.1f);
                outPosDX.z = std::clamp(posDX.z, nd.centerZ - nd.halfZ + 0.1f, nd.centerZ + nd.halfZ - 0.1f);
                float gh = posDX.y;
                if (nd.navLayer == 0 && renderer.SampleTerrainHeight(outPosDX.x, outPosDX.z, gh)) {
                    outPosDX.y = gh;
                }
                return true;
            }
            return false;
        }
        // Fallback 1m grid
        int gx = static_cast<int>(std::floor(posDX.x));
        int gz = static_cast<int>(std::floor(posDX.z));
        if (SampleFallbackState(gx, gz) != 0) {
            float gh = posDX.y;
            if (renderer.SampleTerrainHeight(posDX.x, posDX.z, gh)) outPosDX.y = gh;
            return true;
        }
        for (int r = 1; r <= maxRadius; ++r) {
            for (int dz = -r; dz <= r; ++dz) {
                for (int dx = -r; dx <= r; ++dx) {
                    if (std::abs(dx) != r && std::abs(dz) != r) continue;
                    if (SampleFallbackState(gx + dx, gz + dz) != 0) {
                        outPosDX.x = static_cast<float>(gx + dx) + 0.5f;
                        outPosDX.z = static_cast<float>(gz + dz) + 0.5f;
                        float gh = posDX.y;
                        if (renderer.SampleTerrainHeight(outPosDX.x, outPosDX.z, gh)) outPosDX.y = gh;
                        return true;
                    }
                }
            }
        }
        return false;
    }

    // Computes a smoothed A* waypoint path directly on the .lev CNavQuadTree graph.
    // Retail Fable ALWAYS enforces static .lev navigation (args[4] in WalkTo/RunTo/SneakTo is avoid_dynamic_obstacles,
    // NEVER static building avoidance — see dene_scripting_tools.cpp:1020-1151 & tc_creature_navigation.cpp:771).
    bool FindPath(
        const DirectX::XMFLOAT3& startDX,
        const DirectX::XMFLOAT3& goalDX,
        bool ignorePathPreferability,
        const LandscapeRenderer& renderer,
        std::vector<NavWaypoint>& outWaypoints,
        float navigatorRadius = 0.45f,
        float minPathCost = 1.0f,
        float maxPathCost = 2.0f) const
    {
        outWaypoints.clear();
        float ddx = goalDX.x - startDX.x;
        float ddz = goalDX.z - startDX.z;
        if (ddx * ddx + ddz * ddz < 0.02f) {
            outWaypoints.push_back({ goalDX, 0 });
            return true;
        }

        if (!HasNavData()) {
            outWaypoints.push_back({ goalDX, 0 });
            return true;
        }

        if (!hasQuadTree_) {
            return FindPathFallbackGrid(startDX, goalDX, ignorePathPreferability, renderer, outWaypoints);
        }

        int32_t startLeaf = FindNearestNavigableLeaf(startDX.x, startDX.z, startDX.y, 4.0f, renderer);
        if (startLeaf < 0) {
            // Actor may be standing inside a closing doorway; try ignoring switch block once for start leaf
            startLeaf = FindLeafAt(startDX.x, startDX.z, 0, true);
            if (startLeaf < 0) startLeaf = FindNearestNavigableLeaf(startDX.x, startDX.z, startDX.y, 10.0f, renderer);
        }
        if (startLeaf < 0) {
            outWaypoints.push_back({ goalDX, 0 });
            return true;
        }

        int32_t directGoal = FindBestLeafAt(goalDX.x, goalDX.z, goalDX.y, renderer);
        bool goalWasNav = (directGoal >= 0);
        int32_t goalLeaf = goalWasNav ? directGoal : FindNearestNavigableLeaf(goalDX.x, goalDX.z, goalDX.y, 6.0f, renderer);
        if (goalLeaf < 0) {
            goalLeaf = FindNearestNavigableLeaf(goalDX.x, goalDX.z, goalDX.y, 12.0f, renderer);
        }
        if (goalLeaf < 0) {
            outWaypoints.push_back({ goalDX, nodes_[static_cast<size_t>(startLeaf)].navLayer });
            return true;
        }

        const auto& sNode = nodes_[static_cast<size_t>(startLeaf)];
        const auto& gNode = nodes_[static_cast<size_t>(goalLeaf)];

        DirectX::XMFLOAT3 clampedGoal = goalDX;
        if (!goalWasNav) {
            clampedGoal.x = std::clamp(goalDX.x, gNode.centerX - gNode.halfX + 0.1f, gNode.centerX + gNode.halfX - 0.1f);
            clampedGoal.z = std::clamp(goalDX.z, gNode.centerZ - gNode.halfZ + 0.1f, gNode.centerZ + gNode.halfZ - 0.1f);
            if (gNode.navLayer == 0) {
                float gh = clampedGoal.y;
                if (renderer.SampleTerrainHeight(clampedGoal.x, clampedGoal.z, gh)) clampedGoal.y = gh;
            }
        }

        if (startLeaf == goalLeaf) {
            outWaypoints.push_back({ clampedGoal, gNode.navLayer });
            return true;
        }

        // Fast direct twin-ray LOS check on the quadtree (matches CNavigatorAStar::IsRouteClear)
        if (sNode.navLayer == gNode.navLayer &&
            IsRouteClearQT(startDX.x, startDX.z, clampedGoal.x, clampedGoal.z, sNode.navLayer, ignorePathPreferability, navigatorRadius))
        {
            outWaypoints.push_back({ clampedGoal, gNode.navLayer });
            return true;
        }

        // Exact Fable CNavigatorAStar cost function (lib_navigator_a_star.cpp:177-200)
        const float minC = (std::max)(0.25f, minPathCost);
        const float maxC = (std::max)(minC, maxPathCost);
        const float midC = (minC + maxC) * 0.5f;
        auto edgeCost = [&](const WorldNavNode& fromN, const WorldNavNode& toN) -> float {
            float dx = toN.centerX - fromN.centerX;
            float dz = toN.centerZ - fromN.centerZ;
            float dist = std::sqrt(dx * dx + dz * dz);
            if (dist < 0.01f) dist = 0.01f;
            float mult = 1.0f;
            if (!ignorePathPreferability) {
                if (toN.preferabilityCost == 0) mult = minC;
                else if (toN.preferabilityCost <= 64) mult = midC;
                else mult = maxC;
            }
            return dist * mult;
        };
        auto heuristic = [&](const WorldNavNode& n) -> float {
            float dx = gNode.centerX - n.centerX;
            float dz = gNode.centerZ - n.centerZ;
            // Fable uses dist * minC (admissible, fast with small tie-breaker)
            return std::sqrt(dx * dx + dz * dz) * minC * 1.005f;
        };

        struct OpenEntry {
            float f = 0.0f;
            float g = 0.0f;
            int32_t nodeIdx = -1;
            bool operator>(const OpenEntry& o) const { return f > o.f; }
        };

        std::priority_queue<OpenEntry, std::vector<OpenEntry>, std::greater<OpenEntry>> open;
        std::unordered_map<int32_t, float> bestG;
        std::unordered_map<int32_t, int32_t> parentMap;
        bestG.reserve(1024);
        parentMap.reserve(1024);

        bestG[startLeaf] = 0.0f;
        open.push({ heuristic(sNode), 0.0f, startLeaf });

        int32_t bestReached = startLeaf;
        float bestReachedH = heuristic(sNode);
        bool reachedGoal = false;

        int expansions = 0;
        constexpr int kMaxExpansions = 35000;

        while (!open.empty() && expansions < kMaxExpansions) {
            OpenEntry cur = open.top();
            open.pop();

            auto git = bestG.find(cur.nodeIdx);
            if (git != bestG.end() && cur.g > git->second + 1e-4f) continue;

            if (cur.nodeIdx == goalLeaf) {
                reachedGoal = true;
                bestReached = goalLeaf;
                break;
            }

            const auto& curNode = nodes_[static_cast<size_t>(cur.nodeIdx)];
            float curH = heuristic(curNode);
            if (curH < bestReachedH) {
                bestReachedH = curH;
                bestReached = cur.nodeIdx;
            }

            ++expansions;
            for (int32_t nbIdx : curNode.neighbours) {
                if (nbIdx < 0 || nbIdx >= static_cast<int32_t>(nodes_.size())) continue;
                const auto& nbNode = nodes_[static_cast<size_t>(nbIdx)];
                if (!nbNode.isLeaf) continue;
                if (nbNode.isSwitchable && !nbNode.switchEnabled) continue;

                float ng = cur.g + edgeCost(curNode, nbNode);
                auto nit = bestG.find(nbIdx);
                if (nit == bestG.end() || ng < nit->second - 1e-4f) {
                    bestG[nbIdx] = ng;
                    parentMap[nbIdx] = cur.nodeIdx;
                    open.push({ ng + heuristic(nbNode), ng, nbIdx });
                }
            }
        }

        // Reconstruct leaf node sequence start -> bestReached
        std::vector<int32_t> nodePath;
        int32_t walk = bestReached;
        while (walk != startLeaf) {
            nodePath.push_back(walk);
            auto pit = parentMap.find(walk);
            if (pit == parentMap.end()) break;
            walk = pit->second;
        }
        nodePath.push_back(startLeaf);
        std::reverse(nodePath.begin(), nodePath.end());

        // Construct raw waypoints with portal intersection points between adjacent quadtree nodes
        // (matches CNavigatorAStar::ConstructFinalRoute & GetIntersectionPointsBetweenNodes)
        struct RawWP {
            float x = 0.0f;
            float z = 0.0f;
            uint8_t layer = 0;
        };
        std::vector<RawWP> raw;
        raw.reserve(nodePath.size() * 2 + 2);
        raw.push_back({ startDX.x, startDX.z, sNode.navLayer });

        const float portalInset = std::clamp(navigatorRadius, 0.2f, 0.45f);
        for (size_t i = 0; i + 1 < nodePath.size(); ++i) {
            const auto& nA = nodes_[static_cast<size_t>(nodePath[i])];
            const auto& nB = nodes_[static_cast<size_t>(nodePath[i + 1])];
            if (nA.navLayer == nB.navLayer) {
                float pAx = 0.0f, pAz = 0.0f, pBx = 0.0f, pBz = 0.0f;
                if (ComputeSharedPortalPoint(nA, nB, portalInset, pAx, pAz, pBx, pBz)) {
                    if (nA.size > portalInset * 2.0f) raw.push_back({ pAx, pAz, nA.navLayer });
                    if (nB.size > portalInset * 2.0f) raw.push_back({ pBx, pBz, nB.navLayer });
                }
            }
            if (i + 1 < nodePath.size() - 1) {
                raw.push_back({ nB.centerX, nB.centerZ, nB.navLayer });
            }
        }

        if (reachedGoal) {
            raw.push_back({ clampedGoal.x, clampedGoal.z, gNode.navLayer });
        }
        else {
            const auto& endN = nodes_[static_cast<size_t>(bestReached)];
            raw.push_back({ endN.centerX, endN.centerZ, endN.navLayer });
        }

        // Remove near-duplicate consecutive raw waypoints
        std::vector<RawWP> dedup;
        dedup.reserve(raw.size());
        for (const auto& rp : raw) {
            if (dedup.empty()) {
                dedup.push_back(rp);
            }
            else {
                float dx = rp.x - dedup.back().x;
                float dz = rp.z - dedup.back().z;
                if (rp.layer != dedup.back().layer || dx * dx + dz * dz > 0.04f) {
                    dedup.push_back(rp);
                }
            }
        }

        // String-pull / quadtree twin-ray LOS culling (matches CNavigatorAStar::CullWayPoints)
        std::vector<RawWP> culled;
        if (dedup.size() <= 2) {
            culled = dedup;
        }
        else {
            size_t anchor = 0;
            culled.push_back(dedup[0]);
            while (anchor + 1 < dedup.size()) {
                size_t furthest = anchor + 1;
                for (size_t probe = dedup.size() - 1; probe > anchor + 1; --probe) {
                    if (dedup[anchor].layer != dedup[probe].layer) continue;
                    if (IsRouteClearQT(dedup[anchor].x, dedup[anchor].z,
                                       dedup[probe].x, dedup[probe].z,
                                       dedup[anchor].layer, ignorePathPreferability, navigatorRadius)) {
                        furthest = probe;
                        break;
                    }
                }
                culled.push_back(dedup[furthest]);
                anchor = furthest;
            }
        }

        // Emit world-space NavWaypoints (skip index 0 which is the actor's current start pos)
        for (size_t i = 1; i < culled.size(); ++i) {
            DirectX::XMFLOAT3 wp = { culled[i].x, startDX.y, culled[i].z };
            if (culled[i].layer == 0) {
                float gh = wp.y;
                if (renderer.SampleTerrainHeight(wp.x, wp.z, gh)) wp.y = gh;
            }
            else {
                // Upper nav layer (bridge/walkway/interior): interpolate smoothly between start and goal Y
                float t = static_cast<float>(i) / static_cast<float>((std::max)(size_t(1), culled.size() - 1));
                wp.y = startDX.y + (goalDX.y - startDX.y) * t;
            }
            outWaypoints.push_back({ wp, culled[i].layer });
        }

        if (outWaypoints.empty()) {
            outWaypoints.push_back({ clampedGoal, gNode.navLayer });
        }
        return true;
    }

    // Reads CTCPreCalculatedNavigationRoute waypoints from a marker Thing (used by .FollowNavRoute)
    static bool ExtractPreCalculatedRoute(
        int routeThingIdx,
        const LandscapeRenderer& renderer,
        std::vector<NavWaypoint>& outWaypoints,
        DirectX::XMFLOAT3& outDestPosDX,
        bool& outHasDestPos)
    {
        outWaypoints.clear();
        outHasDestPos = false;
        const auto& recs = renderer.GetObjects().GetTngRecords();
        const auto& files = renderer.GetObjects().GetTngFiles();
        const auto& things = renderer.GetObjects().GetThings();
        if (routeThingIdx < 0 || routeThingIdx >= static_cast<int>(recs.size())) return false;

        const auto& rec = recs[routeThingIdx];
        const auto* ctc = rec.FindCtc("CTCPreCalculatedNavigationRoute");
        if (!ctc) return false;

        int version = tng_detail::ParseIntVal(ctc->GetProp("PrecCalculatedNavigationRouteVersion"), 2);
        int numSteps = tng_detail::ParseIntVal(ctc->GetProp("NumberOfStepsOnRoute"), 0);
        uint64_t destUid = tng_detail::ParseUidVal(ctc->GetProp("ThingToCalculateRouteToUID"));

        float baseX = 0.0f, baseZ = 0.0f, stepX = 1.0f, stepZ = 1.0f;
        if (rec.mapIndex >= 0 && rec.mapIndex < static_cast<int>(files.size())) {
            const auto& fm = files[rec.mapIndex];
            baseX = fm.baseX;
            baseZ = fm.baseZ;
            stepX = (std::fabs(fm.stepX) > 1e-5f) ? fm.stepX : 1.0f;
            stepZ = (std::fabs(fm.stepZ) > 1e-5f) ? fm.stepZ : 1.0f;
        }

        auto parseC2D = [](const std::string& val, float& ox, float& oy) -> bool {
            size_t lp = val.find('(');
            size_t rp = val.find(')', lp == std::string::npos ? 0 : lp);
            std::string inner = (lp != std::string::npos && rp != std::string::npos && rp > lp + 1)
                ? val.substr(lp + 1, rp - lp - 1)
                : val;
            return sscanf_s(inner.c_str(), " %f , %f", &ox, &oy) == 2;
        };

        for (int i = 0; i < numSteps && i < 2048; ++i) {
            std::string pVal = ctc->GetProp("NavPosition" + std::to_string(i));
            float fx = 0.0f, fy = 0.0f;
            if (parseC2D(pVal, fx, fy)) {
                DirectX::XMFLOAT3 wp;
                if (version >= 2) {
                    wp = { baseX + fx * stepX, 0.0f, baseZ + fy * stepZ };
                }
                else {
                    wp = { fx, 0.0f, fy };
                }
                float gh = (routeThingIdx < static_cast<int>(things.size())) ? things[routeThingIdx].worldPos.y : 0.0f;
                if (renderer.SampleTerrainHeight(wp.x, wp.z, gh)) wp.y = gh;
                outWaypoints.push_back({ wp, 0 });
            }
        }

        if (destUid != 0) {
            for (int i = 0; i < static_cast<int>(recs.size()) && i < static_cast<int>(things.size()); ++i) {
                if (recs[i].uid == destUid) {
                    outDestPosDX = things[i].worldPos;
                    outHasDestPos = true;
                    break;
                }
            }
        }

        return !outWaypoints.empty() || outHasDestPos;
    }

    // Dynamic creature avoidance steering (matches CGroundNavigatorExternalInterface::IsMovementBlockedAt)
    static DirectX::XMFLOAT3 ApplyDynamicAvoidance(
        int selfThingIdx,
        const DirectX::XMFLOAT3& curPosDX,
        const DirectX::XMFLOAT3& desiredDirDX,
        float selfRadius,
        float stepDist,
        const std::vector<NavObstacleAgent>& agents)
    {
        float dLen = std::sqrt(desiredDirDX.x * desiredDirDX.x + desiredDirDX.z * desiredDirDX.z);
        if (dLen < 1e-4f || agents.empty()) return desiredDirDX;
        float dx = desiredDirDX.x / dLen;
        float dz = desiredDirDX.z / dLen;

        // Right-hand perpendicular in XZ plane
        float rx = dz;
        float rz = -dx;

        float steerX = dx;
        float steerZ = dz;
        bool anySteer = false;

        for (const auto& ag : agents) {
            if (ag.thingIdx == selfThingIdx || !ag.collidable) continue;
            if (std::fabs(ag.posDX.y - curPosDX.y) >= 1.5f) continue;

            float toX = ag.posDX.x - curPosDX.x;
            float toZ = ag.posDX.z - curPosDX.z;
            float distSq = toX * toX + toZ * toZ;
            float minSep = selfRadius + ag.radius + 0.2f;
            float lookAhead = (std::max)(minSep * 2.2f, stepDist + minSep * 1.4f);
            if (distSq > lookAhead * lookAhead || distSq < 1e-6f) continue;

            float dist = std::sqrt(distSq);
            float forwardProj = toX * dx + toZ * dz;
            if (forwardProj < -0.15f) continue;

            float lateralProj = toX * rx + toZ * rz;
            if (std::fabs(lateralProj) < minSep * 1.15f) {
                float urgency = std::clamp(1.0f - (dist / lookAhead), 0.15f, 1.0f);
                float side = (lateralProj > 0.02f) ? -1.0f : ((lateralProj < -0.02f) ? 1.0f : ((selfThingIdx & 1) ? 1.0f : -1.0f));
                steerX += rx * (side * urgency * 1.1f);
                steerZ += rz * (side * urgency * 1.1f);
                anySteer = true;
            }
            if (dist < minSep) {
                float push = (minSep - dist) / (std::max)(0.1f, minSep);
                steerX -= (toX / dist) * push * 0.85f;
                steerZ -= (toZ / dist) * push * 0.85f;
                anySteer = true;
            }
        }

        if (!anySteer) return { dx, 0.0f, dz };
        float sLen = std::sqrt(steerX * steerX + steerZ * steerZ);
        if (sLen < 1e-4f) return { dx, 0.0f, dz };
        return { steerX / sLen, 0.0f, steerZ / sLen };
    }

private:
    struct WorldNavNode {
        bool isLeaf = false;
        bool isSwitchable = false;
        bool switchEnabled = true;
        uint8_t navLayer = 0;
        uint8_t preferabilityCost = 64;
        int chunkIdx = -1;
        int32_t region = 0;
        float centerX = 0.0f;
        float centerZ = 0.0f;
        float halfX = 0.25f;
        float halfZ = 0.25f;
        float size = 0.5f;
        int32_t children[4] = { -1, -1, -1, -1 };
        std::vector<int32_t> neighbours;
        std::vector<uint64_t> switchUIDs;
    };

    static uint64_t MakeDoorKey(int chunkIdx, uint64_t uid) {
        return (static_cast<uint64_t>(static_cast<uint32_t>(chunkIdx)) << 32) | (uid & 0xFFFFFFFFull);
    }

    int FindChunkIdxAt(float wx, float wz) const {
        for (size_t i = 0; i < qtChunks_.size(); ++i) {
            const auto& cqt = qtChunks_[i];
            if (wx >= cqt.baseX && wx < cqt.maxX && wz >= cqt.baseZ && wz < cqt.maxZ) {
                return static_cast<int>(i);
            }
        }
        return -1;
    }

    void RefreshSwitchableNodesForDoorKey(uint64_t doorKey) {
        auto it = doorKeyToNodes_.find(doorKey);
        if (it == doorKeyToNodes_.end()) return;
        for (int32_t nodeIdx : it->second) {
            if (nodeIdx < 0 || nodeIdx >= static_cast<int32_t>(nodes_.size())) continue;
            auto& nd = nodes_[static_cast<size_t>(nodeIdx)];
            bool enabled = true;
            for (uint64_t uid : nd.switchUIDs) {
                uint64_t k = MakeDoorKey(nd.chunkIdx, uid);
                auto dit = doorOpenState_.find(k);
                if (dit != doorOpenState_.end() && !dit->second) {
                    enabled = false;
                    break;
                }
            }
            nd.switchEnabled = enabled;
        }
    }

    struct ChunkQuadTree {
        float baseX = 0.0f, baseZ = 0.0f;
        float maxX = 0.0f, maxZ = 0.0f;
        float stepX = 1.0f, stepZ = 1.0f;
        float mapWidth = 0.0f, mapHeight = 0.0f;
        int topW = 0, topH = 0, numLayers = 0;
        int32_t nodeBegin = 0, nodeEnd = 0;
        std::vector<int32_t> topLevelNodes;
    };

    struct FallbackChunkView {
        const egostb::LevData* lev = nullptr;
        float baseX = 0.0f, baseZ = 0.0f;
        float stepX = 1.0f, stepZ = 1.0f;
        int w = 0, h = 0;
    };

    // Stitches boundary leaf nodes across adjacent loaded .lev maps (matches CNavQuadTree::LinkToNeighbouringMaps)
    void LinkAdjacentChunks() {
        auto addEdge = [&](int32_t a, int32_t b) {
            if (a == b || a < 0 || b < 0) return;
            auto& na = nodes_[static_cast<size_t>(a)].neighbours;
            if (std::find(na.begin(), na.end(), b) == na.end()) na.push_back(b);
            auto& nb = nodes_[static_cast<size_t>(b)].neighbours;
            if (std::find(nb.begin(), nb.end(), a) == nb.end()) nb.push_back(a);
        };

        for (size_t ci = 0; ci < qtChunks_.size(); ++ci) {
            const auto& cqt = qtChunks_[ci];
            for (int32_t ni = cqt.nodeBegin; ni < cqt.nodeEnd; ++ni) {
                const auto& nd = nodes_[static_cast<size_t>(ni)];
                if (!nd.isLeaf) continue;

                const float minX = nd.centerX - nd.halfX;
                const float maxX = nd.centerX + nd.halfX;
                const float minZ = nd.centerZ - nd.halfZ;
                const float maxZ = nd.centerZ + nd.halfZ;

                // Check West / East borders
                if (std::fabs(minX - cqt.baseX) < 0.08f) {
                    for (float z = minZ + 0.25f; z < maxZ; z += 0.5f) {
                        int32_t other = FindLeafAt(cqt.baseX - 0.25f, z, nd.navLayer);
                        if (other >= 0 && nodes_[static_cast<size_t>(other)].chunkIdx != static_cast<int>(ci)) addEdge(ni, other);
                    }
                }
                if (std::fabs(maxX - cqt.maxX) < 0.08f) {
                    for (float z = minZ + 0.25f; z < maxZ; z += 0.5f) {
                        int32_t other = FindLeafAt(cqt.maxX + 0.25f, z, nd.navLayer);
                        if (other >= 0 && nodes_[static_cast<size_t>(other)].chunkIdx != static_cast<int>(ci)) addEdge(ni, other);
                    }
                }
                // Check North / South borders
                if (std::fabs(minZ - cqt.baseZ) < 0.08f) {
                    for (float x = minX + 0.25f; x < maxX; x += 0.5f) {
                        int32_t other = FindLeafAt(x, cqt.baseZ - 0.25f, nd.navLayer);
                        if (other >= 0 && nodes_[static_cast<size_t>(other)].chunkIdx != static_cast<int>(ci)) addEdge(ni, other);
                    }
                }
                if (std::fabs(maxZ - cqt.maxZ) < 0.08f) {
                    for (float x = minX + 0.25f; x < maxX; x += 0.5f) {
                        int32_t other = FindLeafAt(x, cqt.maxZ + 0.25f, nd.navLayer);
                        if (other >= 0 && nodes_[static_cast<size_t>(other)].chunkIdx != static_cast<int>(ci)) addEdge(ni, other);
                    }
                }
            }
        }
    }

    // Computes shared portal entry/exit points clamped to the touching edge between two adjacent quadtree leaves
    // (matches CNavigatorAStar::GetIntersectionPointsBetweenNodes, lib_navigator_a_star.cpp:211-287)
    static bool ComputeSharedPortalPoint(
        const WorldNavNode& a, const WorldNavNode& b, float inset,
        float& outAx, float& outAz, float& outBx, float& outBz)
    {
        const float aMinX = a.centerX - a.halfX, aMaxX = a.centerX + a.halfX;
        const float aMinZ = a.centerZ - a.halfZ, aMaxZ = a.centerZ + a.halfZ;
        const float bMinX = b.centerX - b.halfX, bMaxX = b.centerX + b.halfX;
        const float bMinZ = b.centerZ - b.halfZ, bMaxZ = b.centerZ + b.halfZ;

        // Touching along vertical edge (X = const)
        if (std::fabs(aMaxX - bMinX) < 0.05f || std::fabs(aMinX - bMaxX) < 0.05f) {
            float edgeX = (std::fabs(aMaxX - bMinX) < 0.05f) ? aMaxX : aMinX;
            float sign = (edgeX == aMaxX) ? 1.0f : -1.0f;
            float ovMinZ = (std::max)(aMinZ, bMinZ);
            float ovMaxZ = (std::min)(aMaxZ, bMaxZ);
            if (ovMaxZ < ovMinZ) return false;
            float midZ = 0.5f * (ovMinZ + ovMaxZ);
            float insA = (std::min)(inset, a.halfX * 0.85f);
            float insB = (std::min)(inset, b.halfX * 0.85f);
            outAx = edgeX - sign * insA; outAz = midZ;
            outBx = edgeX + sign * insB; outBz = midZ;
            return true;
        }
        // Touching along horizontal edge (Z = const)
        if (std::fabs(aMaxZ - bMinZ) < 0.05f || std::fabs(aMinZ - bMaxZ) < 0.05f) {
            float edgeZ = (std::fabs(aMaxZ - bMinZ) < 0.05f) ? aMaxZ : aMinZ;
            float sign = (edgeZ == aMaxZ) ? 1.0f : -1.0f;
            float ovMinX = (std::max)(aMinX, bMinX);
            float ovMaxX = (std::min)(aMaxX, bMaxX);
            if (ovMaxX < ovMinX) return false;
            float midX = 0.5f * (ovMinX + ovMaxX);
            float insA = (std::min)(inset, a.halfZ * 0.85f);
            float insB = (std::min)(inset, b.halfZ * 0.85f);
            outAx = midX; outAz = edgeZ - sign * insA;
            outBx = midX; outBz = edgeZ + sign * insB;
            return true;
        }
        return false;
    }

    // Twin-ray quadtree LOS test matching CNavigatorAStar::IsRouteClear (lib_navigator_a_star.cpp:1185-1281).
    // Marches two parallel rays offset by +-halfW through the quadtree leaves,
    // verifying every leaf is navigable, unblocked, on the same layer, and respects preferability cost.
    bool IsRouteClearQT(float x0, float z0, float x1, float z1, uint8_t navLayer, bool ignorePathPreferability, float navigatorRadius = 0.45f) const {
        int32_t fromLeaf = FindLeafAt(x0, z0, navLayer);
        int32_t toLeaf = FindLeafAt(x1, z1, navLayer);
        if (fromLeaf < 0 || toLeaf < 0) return false;
        if (fromLeaf == toLeaf) return true;

        // Exact Fable CNavigatorAStar::IsRouteClear (lib_navigator_a_star.cpp:1199): min(from, to)!
        const uint8_t maxAllowedCost = ignorePathPreferability
            ? 255u
            : (std::min)(nodes_[static_cast<size_t>(fromLeaf)].preferabilityCost,
                         nodes_[static_cast<size_t>(toLeaf)].preferabilityCost);

        float dx = x1 - x0;
        float dz = z1 - z0;
        float dist = std::sqrt(dx * dx + dz * dz);
        if (dist < 1e-4f) return true;
        float dirX = dx / dist;
        float dirZ = dz / dist;

        // Perpendicular half-width: at least Fable's 0.225m (0.45 * 0.5m), scaling gently with creature radius
        const float halfW = (std::max)(0.225f, std::clamp(navigatorRadius * 0.5f, 0.225f, 0.45f));
        const float nx = dirZ * halfW;
        const float nz = -dirX * halfW;

        auto castSingleRay = [&](float sx, float sz, float ex, float ez) -> bool {
            int32_t cur = FindLeafAt(sx, sz, navLayer);
            int32_t dst = FindLeafAt(ex, ez, navLayer);
            if (cur < 0 || dst < 0) return false;
            if (nodes_[static_cast<size_t>(cur)].preferabilityCost > maxAllowedCost ||
                nodes_[static_cast<size_t>(dst)].preferabilityCost > maxAllowedCost) return false;

            const bool vert = (std::fabs(dirX) < 1e-5f);
            const bool hori = (std::fabs(dirZ) < 1e-5f);
            const float xSign = (dirX >= 0.0f) ? 1.0f : -1.0f;
            const float zSign = (dirZ >= 0.0f) ? 1.0f : -1.0f;

            float px = sx, pz = sz;
            int guard = 0;
            while (cur != dst && guard++ < 512) {
                const auto& nd = nodes_[static_cast<size_t>(cur)];
                if (nd.preferabilityCost > maxAllowedCost) return false;

                float bestT = 1e30f;
                if (!vert) {
                    float vEdge = nd.centerX + xSign * nd.halfX;
                    float t = (vEdge - px) / dirX;
                    if (t >= -1e-4f && t < bestT) bestT = t;
                }
                if (!hori) {
                    float hEdge = nd.centerZ + zSign * nd.halfZ;
                    float t = (hEdge - pz) / dirZ;
                    if (t >= -1e-4f && t < bestT) bestT = t;
                }
                if (bestT > 1e20f) return false;

                // Advance slightly across the node edge into the adjacent leaf (0.5 * 0.125 = 0.0625m)
                const float advance = (std::max)(0.0f, bestT) + 0.0625f;
                px += dirX * advance;
                pz += dirZ * advance;

                // Check if we passed the endpoint
                float rem = (ex - px) * dirX + (ez - pz) * dirZ;
                if (rem <= 0.0f) return true;

                int32_t nextLeaf = FindLeafAt(px, pz, navLayer);
                if (nextLeaf < 0 || nextLeaf == cur) return false;
                cur = nextLeaf;
            }
            return (cur == dst);
        };

        return castSingleRay(x0 + nx, z0 + nz, x1 + nx, z1 + nz) &&
               castSingleRay(x0 - nx, z0 - nz, x1 - nx, z1 - nz);
    }

    uint8_t SampleFallbackState(int gx, int gz) const {
        float wx = static_cast<float>(gx) + 0.5f;
        float wz = static_cast<float>(gz) + 0.5f;
        for (const auto& cv : fallbackChunks_) {
            int lx = static_cast<int>(std::floor((wx - cv.baseX) / cv.stepX));
            int lz = static_cast<int>(std::floor((wz - cv.baseZ) / cv.stepZ));
            if (lx >= 0 && lz >= 0 && lx < cv.w && lz < cv.h) {
                const auto& lev = *cv.lev;
                if (lev.navGrid.size() >= static_cast<size_t>(lev.width) * static_cast<size_t>(lev.height)) {
                    uint8_t s = lev.navGrid[static_cast<size_t>(lz) * static_cast<size_t>(lev.width) + static_cast<size_t>(lx)];
                    return (s >= 1 && s <= 3) ? s : 0u;
                }
                const auto& cell = lev.getCell(lx, lz);
                if (!cell.passable) return 0;
                return cell.navPreferred ? 1u : 2u;
            }
        }
        return 0;
    }

    bool FindPathFallbackGrid(
        const DirectX::XMFLOAT3& startDX,
        const DirectX::XMFLOAT3& goalDX,
        bool ignorePathPreferability,
        const LandscapeRenderer& renderer,
        std::vector<NavWaypoint>& outWaypoints) const
    {
        int sx = static_cast<int>(std::floor(startDX.x));
        int sz = static_cast<int>(std::floor(startDX.z));
        int gx = static_cast<int>(std::floor(goalDX.x));
        int gz = static_cast<int>(std::floor(goalDX.z));
        if (sx == gx && sz == gz) {
            outWaypoints.push_back({ goalDX, 0 });
            return true;
        }
        auto packKey = [](int x, int z) -> int64_t {
            return (static_cast<int64_t>(x) << 32) | static_cast<uint64_t>(static_cast<uint32_t>(z));
        };
        auto heuristic = [&](int x, int z) -> float {
            float adx = static_cast<float>(std::abs(x - gx));
            float adz = static_cast<float>(std::abs(z - gz));
            float mn = (std::min)(adx, adz);
            float mx = (std::max)(adx, adz);
            return ((mx - mn) + mn * 1.41421356f) * 1.001f;
        };
        struct OpenN { float f, g; int x, z; bool operator>(const OpenN& o) const { return f > o.f; } };
        std::priority_queue<OpenN, std::vector<OpenN>, std::greater<OpenN>> open;
        std::unordered_map<int64_t, float> bestG;
        std::unordered_map<int64_t, int64_t> parent;
        int64_t sKey = packKey(sx, sz), gKey = packKey(gx, gz);
        bestG[sKey] = 0.0f;
        open.push({ heuristic(sx, sz), 0.0f, sx, sz });
        int64_t bestKey = sKey;
        float bestH = heuristic(sx, sz);
        static constexpr int kD[8][2] = { {1,0},{-1,0},{0,1},{0,-1},{1,1},{1,-1},{-1,1},{-1,-1} };
        static constexpr float kL[8] = { 1,1,1,1,1.41421356f,1.41421356f,1.41421356f,1.41421356f };
        int exp = 0;
        while (!open.empty() && exp++ < 25000) {
            OpenN cur = open.top(); open.pop();
            int64_t ck = packKey(cur.x, cur.z);
            if (ck == gKey) { bestKey = gKey; break; }
            float ch = heuristic(cur.x, cur.z);
            if (ch < bestH) { bestH = ch; bestKey = ck; }
            for (int d = 0; d < 8; ++d) {
                int nx = cur.x + kD[d][0], nz = cur.z + kD[d][1];
                uint8_t st = SampleFallbackState(nx, nz);
                if (st == 0) continue;
                if (d >= 4 && (SampleFallbackState(cur.x + kD[d][0], cur.z) == 0 || SampleFallbackState(cur.x, cur.z + kD[d][1]) == 0)) continue;
                float mult = ignorePathPreferability ? 1.0f : ((st == 1) ? 1.0f : 2.0f);
                float ng = cur.g + kL[d] * mult;
                int64_t nk = packKey(nx, nz);
                auto it = bestG.find(nk);
                if (it == bestG.end() || ng < it->second - 1e-4f) {
                    bestG[nk] = ng;
                    parent[nk] = ck;
                    open.push({ ng + heuristic(nx, nz), ng, nx, nz });
                }
            }
        }
        std::vector<std::pair<int, int>> cells;
        int64_t wk = bestKey;
        while (wk != sKey) {
            cells.emplace_back(static_cast<int>(wk >> 32), static_cast<int>(static_cast<uint32_t>(wk & 0xFFFFFFFFull)));
            auto pit = parent.find(wk);
            if (pit == parent.end()) break;
            wk = pit->second;
        }
        std::reverse(cells.begin(), cells.end());
        for (const auto& c : cells) {
            DirectX::XMFLOAT3 wp = { c.first + 0.5f, startDX.y, c.second + 0.5f };
            float gh = wp.y;
            if (renderer.SampleTerrainHeight(wp.x, wp.z, gh)) wp.y = gh;
            outWaypoints.push_back({ wp, 0 });
        }
        if (bestKey == gKey && !outWaypoints.empty()) outWaypoints.back().posDX = goalDX;
        if (outWaypoints.empty()) outWaypoints.push_back({ goalDX, 0 });
        return true;
    }

    bool built_ = false;
    bool hasQuadTree_ = false;
    std::vector<WorldNavNode> nodes_;
    std::vector<ChunkQuadTree> qtChunks_;
    std::vector<FallbackChunkView> fallbackChunks_;
    std::unordered_map<uint64_t, std::vector<int32_t>> doorKeyToNodes_;
    std::unordered_map<uint64_t, bool> doorOpenState_;
};

} // namespace WorldEditor
