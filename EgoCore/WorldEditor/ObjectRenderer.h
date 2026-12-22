#pragma once
#include <d3d11.h>
#include <d3dcompiler.h>
#include <directxmath.h>
#include <vector>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <fstream>
#include <sstream>
#include <algorithm>
#include <functional>
#include <cmath>
#include <cstdint>
#include "egostb/bank_resolver.hpp"
#include "../Meshes/MeshParser.h"
#include "TerrainAssets.h"
#include "EnvironmentSystem.h"
#include "ObjectDefManager.h"
#include "DynamicLightTypes.h"
#include "FrustumCuller.h"
#include "TngDocument.h"
#include "WorldAnimPlayer.h"
#include "FableShaderCommon.h"

#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "d3dcompiler.lib")

extern ID3D11Device* g_pd3dDevice;
extern ID3D11DeviceContext* g_pd3dDeviceContext;

namespace WorldEditor {

struct ObjectMapInput {
    std::string tngPath;
    uint32_t mapUID = 0;
    float baseX = 0.0f;
    float baseZ = 0.0f;
    float stepX = 1.0f;
    float stepZ = 1.0f;
};

struct ObjectVertex {
    DirectX::XMFLOAT3 pos;
    DirectX::XMFLOAT3 norm;
    DirectX::XMFLOAT2 uv;
};

struct ObjectInstanceGPU {
    DirectX::XMFLOAT4 row0;  // (m00, m01, m02, worldPos.x)
    DirectX::XMFLOAT4 row1;  // (m10, m11, m12, worldPos.y)
    DirectX::XMFLOAT4 row2;  // (m20, m21, m22, worldPos.z)
    DirectX::XMFLOAT4 extra; // x = selfIllumBoost (0 or 1), y = stippleFade (0..1)
    DirectX::XMUINT4  lightIds0 = { 0, 0, 0, 0 }; // Retail Fable max 5 point light indices: [0..3]
    DirectX::XMUINT4  lightIds1 = { 0, 0, 0, 0 }; // x = [4], y = count (0..5), z/w = 0
};

struct ObjectCB {
    DirectX::XMMATRIX viewProj;
    DirectX::XMMATRIX lightViewProj;
    DirectX::XMFLOAT4 lightDir;        // xyz = dir to light, w = shadowTexelSize
    DirectX::XMFLOAT4 camPos;          // xyz = camPos, w = shadowsEnabled (1 or 0)
    DirectX::XMFLOAT4 camForward;      // xyz = normalized camForward (for View-Z fog), w = unused
    DirectX::XMFLOAT4 fogColor;        // rgb = fogColor, w = alphaTest (0 or 1)
    DirectX::XMFLOAT4 diffuseColor;    // rgb = env diffuse, w = fogStartZ
    DirectX::XMFLOAT4 ambientColor;    // rgb = env ambient, w = fogEndZ
    DirectX::XMFLOAT4 backlightColor;  // rgb = env backlight, w = fogAlpha
    DirectX::XMFLOAT4 matParams;       // x = matSelfIllum, y = hasTex, z = isTransparent, w = receivesLights
    DirectX::XMFLOAT4 shadowParams;    // x = shadowFactor, y = fadedShadowFactor, z = fadeStart, w = fadeEnd
    DirectX::XMFLOAT4 reflectionColor; // rgb = env.reflectionColor, w = hasReflectionMap (0/1)
    DirectX::XMFLOAT4 camRight;        // xyz = camRight, w = hasBumpMap (0/1)
    DirectX::XMFLOAT4 camUp;           // xyz = camUp, w = isTwoSided (0/1)
};

struct WeatherMaskBox {
    DirectX::XMFLOAT3 worldMin = { 0.0f, 0.0f, 0.0f };
    DirectX::XMFLOAT3 worldMax = { 0.0f, 0.0f, 0.0f };
    int sectionIndex = 0;
};

struct WorldParticleEmitterSpawn {
    int thingIndex = -1;
    int sectionIndex = 0;
    std::string particleName;
    DirectX::XMFLOAT3 posFable = { 0.0f, 0.0f, 0.0f };
    DirectX::XMFLOAT3 fwdFable = { 0.0f, 1.0f, 0.0f };
    DirectX::XMFLOAT3 upFable  = { 0.0f, 0.0f, 1.0f };
    float scale = 1.0f;
    float fadeDistance = 120.0f;
};

class ObjectRenderer {
public:
    std::string lastError;

    ~ObjectRenderer() {
        Shutdown();
    }

    void Shutdown() {
        ClearInstances();
        ClearMeshCache();
        if (vs_) { vs_->Release(); vs_ = nullptr; }
        if (ps_) { ps_->Release(); ps_ = nullptr; }
        if (outlineVS_) { outlineVS_->Release(); outlineVS_ = nullptr; }
        if (outlinePS_) { outlinePS_->Release(); outlinePS_ = nullptr; }
        if (outlineInstVB_) { outlineInstVB_->Release(); outlineInstVB_ = nullptr; }
        if (frameInstanceVB_) { frameInstanceVB_->Release(); frameInstanceVB_ = nullptr; frameInstanceCap_ = 0; }
        if (shadowInstanceVB_) { shadowInstanceVB_->Release(); shadowInstanceVB_ = nullptr; shadowInstanceCap_ = 0; }
        if (layout_) { layout_->Release(); layout_ = nullptr; }
        if (cb_) { cb_->Release(); cb_ = nullptr; }
        if (sampler_) { sampler_->Release(); sampler_ = nullptr; }
        if (rs_) { rs_->Release(); rs_ = nullptr; }
        if (rsCullBack_) { rsCullBack_->Release(); rsCullBack_ = nullptr; }
        if (ds_) { ds_->Release(); ds_ = nullptr; }
        if (dsReadOnly_) { dsReadOnly_->Release(); dsReadOnly_ = nullptr; }
        if (dsStencilWrite_) { dsStencilWrite_->Release(); dsStencilWrite_ = nullptr; }
        if (dsStencilOutline_) { dsStencilOutline_->Release(); dsStencilOutline_ = nullptr; }
        if (dsOccludedFill_) { dsOccludedFill_->Release(); dsOccludedFill_ = nullptr; }
        if (blendAlpha_) { blendAlpha_->Release(); blendAlpha_ = nullptr; }
        if (blendNoColor_) { blendNoColor_->Release(); blendNoColor_ = nullptr; }
        initialized_ = false;
    }

    struct SectionInfo {
        std::string name;
        bool enabled = true;
        uint32_t objectCount = 0;
        uint32_t creatureCount = 0;
        uint32_t markerCount = 0;
    };

    struct ThingLightInfo {
        bool hasLight = false;
        bool active = true;
        bool isSpot = false;
        bool inverted = false;
        float color[3] = { 1.0f, 1.0f, 1.0f };
        float innerRadius = 1.0f;
        float outerRadius = 4.0f;
        float flicker = 0.0f;
        float flickerSpeed = 1.0f;
        float spotAngle = 0.0f; // Turns (0 = straight down, 0.25 = horizontal)
        float spotWidth = 2.0f; // Cone diameter in meters at OuterRadius
        bool daylightAttenuator = false;
        float daylightFadeInStart = 0.0f;
        float daylightFadeInEnd = 0.0f;
        float daylightFadeOutStart = 0.0f;
        float daylightFadeOutEnd = 0.0f;
        bool sunlightAttenuator = false;
        std::vector<DirectX::XMFLOAT3> helperWorldPositions; // DX Y-up LIGHT_POINT helper locations
    };

    struct SceneThing {
        int mapIndex = 0;
        uint64_t uid = 0;
        std::string thingCategory;
        std::string defType;
        std::string primaryMesh;
        std::string sectionName;
        int sectionIndex = 0;
        bool isMarker = false;
        bool isCreature = false;
        bool hasMorphBodyParts = false;
        bool hasWeatherMask = false;
        DirectX::XMFLOAT3 worldPos = { 0.0f, 0.0f, 0.0f }; // DX Y-up: (wx, wy, wz)
        DirectX::XMFLOAT3 fwd = { 0.0f, 1.0f, 0.0f };      // Fable Z-up forward
        DirectX::XMFLOAT3 up = { 0.0f, 0.0f, 1.0f };       // Fable Z-up up
        float thingScale = 1.0f;                           // ObjectScale / Scale from .tng
        float renderSizeX = 1.0f;                          // Graphic.RenderSizeX from .def
        float fadeDistance = 2000.0f;                      // RenderFadeDistance from .def
        float selfIllumBoost = 0.0f;
        uint32_t morphSeed = 0;
        float pickRadius = 1.2f;
        float pickCenterOffsetY = 0.8f;
        std::vector<std::string> extraMeshes;
        std::vector<float> extraMeshFadeDistances;
        std::vector<std::string> bodyPartMeshes;
        std::string tngParticleName;
        std::vector<ParticleAttachDef> attachedParticles;
        std::string smokeGeneratorParticle;
        float smokeGenerationDistance = 32.0f;
        std::string highlightParticle;
        ThingLightInfo light;
    };

    struct UndoTransform {
        int thingIndex = -1;
        DirectX::XMFLOAT3 oldPos = {};
        DirectX::XMFLOAT3 oldFwd = {};
        DirectX::XMFLOAT3 oldUp = {};
        float oldScale = 1.0f;
        DirectX::XMFLOAT3 newPos = {};
        DirectX::XMFLOAT3 newFwd = {};
        DirectX::XMFLOAT3 newUp = {};
        float newScale = 1.0f;
    };

    // Rasterizes ground-level static object/building mesh geometry ([groundY+0.15m .. groundY+2.2m])
    // onto a 1m grid for one-click Navigability generation (skips markers, creatures & high overhangs).
    void CollectStaticObstacleCells(
        float baseX, float baseZ, float stepX, float stepZ,
        int width, int height,
        const std::function<float(int, int)>& terrainHeightFn,
        float padRadius,
        std::vector<uint8_t>& outBlocked) const
    {
        outBlocked.assign(static_cast<size_t>(width) * height, 0);
        if (width <= 0 || height <= 0 || pickableParts_.empty()) return;

        float mapMinX = baseX;
        float mapMinZ = baseZ;
        float mapMaxX = baseX + width * stepX;
        float mapMaxZ = baseZ + height * stepZ;
        int padCells = (std::max)(0, static_cast<int>(std::ceil(padRadius / (std::max)(0.25f, stepX))));

        auto xformPt = [](const ObjectInstanceGPU& inst, const DirectX::XMFLOAT3& p) -> DirectX::XMFLOAT3 {
            return {
                inst.row0.x * p.x + inst.row0.y * p.y + inst.row0.z * p.z + inst.row0.w,
                inst.row1.x * p.x + inst.row1.y * p.y + inst.row1.z * p.z + inst.row1.w,
                inst.row2.x * p.x + inst.row2.y * p.y + inst.row2.z * p.z + inst.row2.w
            };
        };

        auto markPoint = [&](float wx, float wy, float wz) {
            int cx = static_cast<int>(std::floor((wx - baseX) / stepX));
            int cz = static_cast<int>(std::floor((wz - baseZ) / stepZ));
            if (cx < 0 || cx >= width || cz < 0 || cz >= height) return;
            float gh = terrainHeightFn(cx, cz);
            if (wy < gh + 0.15f || wy > gh + 2.25f) return;
            for (int dz = -padCells; dz <= padCells; ++dz) {
                int nz = cz + dz;
                if (nz < 0 || nz >= height) continue;
                for (int dx = -padCells; dx <= padCells; ++dx) {
                    int nx = cx + dx;
                    if (nx < 0 || nx >= width) continue;
                    if (padRadius > 0.01f) {
                        float distSq = (dx * stepX) * (dx * stepX) + (dz * stepZ) * (dz * stepZ);
                        if (distSq > padRadius * padRadius) continue;
                    }
                    outBlocked[static_cast<size_t>(nz) * width + nx] = 1;
                }
            }
        };

        for (const auto& part : pickableParts_) {
            if (part.kind != EGroupKind::Object || !part.mesh) continue;
            if (part.sectionIndex >= 0 && part.sectionIndex < static_cast<int>(sections_.size()) &&
                !sections_[part.sectionIndex].enabled) continue;
            if (part.worldMax.x < mapMinX - padRadius || part.worldMin.x > mapMaxX + padRadius ||
                part.worldMax.z < mapMinZ - padRadius || part.worldMin.z > mapMaxZ + padRadius) continue;

            const auto& pv = part.mesh->pickPos;
            const auto& pi = part.mesh->pickInds;
            if (pv.empty() || pi.size() < 3) continue;

            for (size_t i = 0; i + 2 < pi.size(); i += 3) {
                uint32_t i0 = pi[i], i1 = pi[i + 1], i2 = pi[i + 2];
                if (i0 >= pv.size() || i1 >= pv.size() || i2 >= pv.size()) continue;
                DirectX::XMFLOAT3 v0 = xformPt(part.inst, pv[i0]);
                DirectX::XMFLOAT3 v1 = xformPt(part.inst, pv[i1]);
                DirectX::XMFLOAT3 v2 = xformPt(part.inst, pv[i2]);

                // Sample triangle vertices, edge midpoints & centroid (subdividing large wall/building triangles)
                float maxEdge = (std::max)({
                    std::hypot(v1.x - v0.x, v1.z - v0.z),
                    std::hypot(v2.x - v1.x, v2.z - v1.z),
                    std::hypot(v0.x - v2.x, v0.z - v2.z)
                });
                int steps = std::clamp(static_cast<int>(std::ceil(maxEdge / 0.75f)), 1, 16);
                for (int a = 0; a <= steps; ++a) {
                    float u = static_cast<float>(a) / static_cast<float>(steps);
                    for (int b = 0; b <= steps - a; ++b) {
                        float v = static_cast<float>(b) / static_cast<float>(steps);
                        float w = 1.0f - u - v;
                        markPoint(v0.x * w + v1.x * u + v2.x * v,
                                  v0.y * w + v1.y * u + v2.y * v,
                                  v0.z * w + v1.z * u + v2.z * v);
                    }
                }
            }
        }
    }

    // Collects 2D XZ bounding rectangles of static buildings/structures for Minimap Generator
    void CollectStaticStructureBounds(std::vector<DirectX::XMFLOAT4>& outMinMaxXZ) const {
        outMinMaxXZ.clear();
        for (const auto& part : pickableParts_) {
            if (part.kind != EGroupKind::Object) continue;
            if (part.sectionIndex >= 0 && part.sectionIndex < static_cast<int>(sections_.size()) &&
                !sections_[part.sectionIndex].enabled) continue;
            float sx = part.worldMax.x - part.worldMin.x;
            float sz = part.worldMax.z - part.worldMin.z;
            if (sx < 1.2f && sz < 1.2f) continue; // skip tiny clutter on minimap
            outMinMaxXZ.push_back({ part.worldMin.x, part.worldMin.z, part.worldMax.x, part.worldMax.z });
        }
    }

    void ClearInstances() {
        ReleaseDrawGroupsOnly();
        things_.clear();
        tngRecords_.clear();
        tngFiles_.clear();
        undoStack_.clear();
        redoStack_.clear();
        sections_.clear();
        sectionIndexMap_.clear();
        parsedThingCount_ = 0;
        missingDefCount_ = 0;
        activeLightCount_ = 0;
        lastAssets_ = nullptr;
        lastObjDefs_ = nullptr;
    }

    // --- Full .tng Document CRUD, Linking & Animation Support ---
    std::vector<LoadedTngFile>& GetTngFiles() { return tngFiles_; }
    const std::vector<LoadedTngFile>& GetTngFiles() const { return tngFiles_; }
    std::vector<TngThingRecord>& GetTngRecords() { return tngRecords_; }
    const std::vector<TngThingRecord>& GetTngRecords() const { return tngRecords_; }

    bool HasDirtyTng() const {
        for (const auto& f : tngFiles_) if (f.dirty) return true;
        return false;
    }

    bool IsMapDirty(float baseX, float baseZ) const {
        for (const auto& f : tngFiles_) {
            if (f.dirty && std::fabs(f.baseX - baseX) < 0.5f && std::fabs(f.baseZ - baseZ) < 0.5f) return true;
        }
        return false;
    }

    struct PreservedTngData {
        LoadedTngFile meta;
        std::vector<TngThingRecord> records;
    };

    std::vector<PreservedTngData> ExtractDirtyTngSnapshots() const {
        std::vector<PreservedTngData> out;
        for (int mi = 0; mi < static_cast<int>(tngFiles_.size()); ++mi) {
            if (!tngFiles_[mi].dirty) continue;
            PreservedTngData pd;
            pd.meta = tngFiles_[mi];
            for (const auto& rec : tngRecords_) {
                if (rec.mapIndex == mi) {
                    pd.records.push_back(rec);
                }
            }
            out.push_back(std::move(pd));
        }
        return out;
    }

    void MarkThingMapDirty(int thingIdx) {
        if (thingIdx >= 0 && thingIdx < static_cast<int>(tngRecords_.size())) {
            int mi = tngRecords_[thingIdx].mapIndex;
            if (mi >= 0 && mi < static_cast<int>(tngFiles_.size())) tngFiles_[mi].dirty = true;
        }
    }

    int FindThingIndexByUID(uint64_t uid) const {
        if (uid == 0) return -1;
        for (int i = 0; i < static_cast<int>(tngRecords_.size()); ++i) {
            if (tngRecords_[i].uid == uid) return i;
            int mi = tngRecords_[i].mapIndex;
            if (mi >= 0 && mi < static_cast<int>(tngFiles_.size())) {
                if (CalcGlobalThingUID(tngFiles_[mi].mapUID, tngRecords_[i].uid) == uid) return i;
            }
        }
        return -1;
    }

    uint64_t GenerateUniqueThingUID() const {
        uint64_t maxUid = 18446741874686296000ULL;
        for (const auto& r : tngRecords_) {
            if (r.uid >= maxUid) maxUid = r.uid + 1;
        }
        return maxUid;
    }

    int FindMapIndexForWorldPos(float wx, float wz) const {
        if (tngFiles_.empty()) return -1;
        int best = 0;
        float bestDistSq = 1e30f;
        for (int i = 0; i < static_cast<int>(tngFiles_.size()); ++i) {
            float dx = wx - (tngFiles_[i].baseX + 64.0f);
            float dz = wz - (tngFiles_[i].baseZ + 64.0f);
            float d2 = dx * dx + dz * dz;
            if (d2 < bestDistSq) { bestDistSq = d2; best = i; }
        }
        return best;
    }

    // Populates SceneThing from a lossless TngThingRecord
    void BuildSceneThingFromRecord(
        const TngThingRecord& rec,
        const LoadedTngFile& fileMeta,
        const ObjectDefManager& objDefs,
        SceneThing& th)
    {
        th = SceneThing{};
        th.mapIndex = rec.mapIndex;
        th.uid = rec.uid;
        th.thingCategory = rec.category;
        th.defType = rec.defType;
        th.sectionName = rec.sectionName.empty() ? "NULL" : rec.sectionName;
        th.sectionIndex = GetOrCreateSectionIndex(th.sectionName);

        const ObjectGraphicDef* def = objDefs.Find(rec.defType);
        std::string overrideMesh;
        for (const auto& c : rec.ctcs) {
            if (c.name.find("Graphic") != std::string::npos) {
                std::string m = tng_detail::Unquote(c.GetProp("MeshName"));
                if (!m.empty()) overrideMesh = m;
            }
        }
        std::string primaryMesh = !overrideMesh.empty() ? overrideMesh : (def ? def->meshName : std::string());

        bool isMarker = (def && def->isEditorMarker) ||
            (rec.category == "Marker" || rec.category == "Holy Site" || rec.category == "Switch" ||
             rec.category == "Village" || rec.category == "CameraPoint" || rec.category == "Thing");
        bool isCreature = !isMarker &&
            ((def && def->isCreature) || rec.category == "AICreature" || rec.category == "Creature");

        bool hasMorphBodyParts = def &&
            (!def->bodyPartHeads.empty() || !def->bodyPartTorsos.empty() || !def->bodyPartLegs.empty());

        // Ensure every Thing (even invisible Village/Entrance/Track/Trigger markers) has a selectable marker mesh
        if (primaryMesh.empty() && (!def || def->extraMeshes.empty()) && !hasMorphBodyParts) {
            isMarker = true;
            primaryMesh = "MESH_MARKER_BASIC";
        }

        float renderSize = def ? def->renderSizeX : 1.0f;
        th.primaryMesh = primaryMesh;
        th.isMarker = isMarker;
        th.isCreature = isCreature;
        th.hasMorphBodyParts = (isCreature && hasMorphBodyParts);
        th.worldPos = {
            fileMeta.baseX + rec.posFable.x * fileMeta.stepX,
            rec.posFable.z,
            fileMeta.baseZ + rec.posFable.y * fileMeta.stepZ
        };
        th.fwd = rec.fwdFable;
        th.up = rec.upFable;
        th.thingScale = rec.hasObjectScale ? rec.objectScale : 1.0f;
        th.renderSizeX = renderSize;
        th.fadeDistance = def ? def->fadeDistance : 2000.0f;
        th.selfIllumBoost = isMarker ? 0.55f : ((def && def->isSelfIlluminating) ? 1.0f : 0.0f);
        th.hasWeatherMask = (def && def->hasWeatherMask);

        // Initialize default light properties from Def FIRST so non-overridden CTCLight inherits Def colour/radii (#7, #8)
        if (def && def->hasLight) {
            th.light.hasLight = true;
            th.light.active = def->lightStartActive;
            th.light.isSpot = def->isSpotLight;
            th.light.inverted = def->lightInverted;
            th.light.color[0] = def->lightColor[0];
            th.light.color[1] = def->lightColor[1];
            th.light.color[2] = def->lightColor[2];
            th.light.innerRadius = def->lightInnerRadius;
            th.light.outerRadius = def->lightOuterRadius;
            th.light.flicker = def->lightFlicker;
            th.light.flickerSpeed = def->lightFlickerSpeed;
            th.light.spotAngle = def->lightSpotAngle;
            th.light.spotWidth = def->lightSpotWidth;
            th.light.daylightAttenuator = def->lightDaylightAttenuator;
            th.light.daylightFadeInStart = def->lightDaylightFadeInStart;
            th.light.daylightFadeInEnd = def->lightDaylightFadeInEnd;
            th.light.daylightFadeOutStart = def->lightDaylightFadeOutStart;
            th.light.daylightFadeOutEnd = def->lightDaylightFadeOutEnd;
            th.light.sunlightAttenuator = def->lightSunlightAttenuator;
        }

        // Extract morph seed, particle emitter & light overrides from CTC blocks
        for (const auto& c : rec.ctcs) {
            if (c.name == "CTCRandomAppearanceMorph") {
                th.morphSeed = static_cast<uint32_t>(tng_detail::ParseIntVal(c.GetProp("Seed"), 0));
            }
            else if (c.name == "CTCDParticleEmitter" || c.name == "CTCParticleEmitter") {
                std::string pName = c.GetProp("ParticleTypeName");
                if (pName.empty()) pName = c.GetProp("ParticleType");
                if (pName.empty()) pName = c.GetProp("ParticleName");
                if (pName.empty()) pName = c.GetProp("EffectName");
                th.tngParticleName = tng_detail::Unquote(pName);
            }
            else if (c.name == "CTCLight" || c.name == "CTCSpotLight") {
                th.light.hasLight = true;
                if (c.name == "CTCSpotLight") th.light.isSpot = true;
                std::string act = c.GetProp("Active");
                if (!act.empty()) th.light.active = tng_detail::ParseBoolVal(act);
                std::string ovr = c.GetProp("Overridden");
                bool isOverridden = ovr.empty() ? true : tng_detail::ParseBoolVal(ovr);
                if (isOverridden) {
                    std::string inv = c.GetProp("Inverted");
                    if (!inv.empty()) th.light.inverted = tng_detail::ParseBoolVal(inv);
                    std::string colStr = c.GetProp("Colour");
                    if (!colStr.empty()) {
                        ParseFableRGBColour(colStr, th.light.color);
                    }
                    std::string colR = c.GetProp("Colour.R");
                    std::string colG = c.GetProp("Colour.G");
                    std::string colB = c.GetProp("Colour.B");
                    if (!colR.empty()) th.light.color[0] = std::clamp(tng_detail::ParseFloatVal(colR, 255.0f) / 255.0f, 0.0f, 1.0f);
                    if (!colG.empty()) th.light.color[1] = std::clamp(tng_detail::ParseFloatVal(colG, 255.0f) / 255.0f, 0.0f, 1.0f);
                    if (!colB.empty()) th.light.color[2] = std::clamp(tng_detail::ParseFloatVal(colB, 255.0f) / 255.0f, 0.0f, 1.0f);
                    std::string ir = c.GetProp("InnerRadius");
                    if (!ir.empty()) th.light.innerRadius = tng_detail::ParseFloatVal(ir, th.light.innerRadius);
                    std::string orad = c.GetProp("OuterRadius");
                    if (!orad.empty()) th.light.outerRadius = tng_detail::ParseFloatVal(orad, th.light.outerRadius);
                    std::string flk = c.GetProp("Flicker");
                    if (!flk.empty()) th.light.flicker = tng_detail::ParseFloatVal(flk, th.light.flicker);
                    // Retail Fable CTCSpotLight serializes "Angle" and "Width" (fallback to legacy "SpotAngle"/"SpotWidth")
                    std::string sa = c.GetProp("Angle");
                    if (sa.empty()) sa = c.GetProp("SpotAngle");
                    if (!sa.empty()) th.light.spotAngle = tng_detail::ParseFloatVal(sa, th.light.spotAngle);
                    std::string sw = c.GetProp("Width");
                    if (sw.empty()) sw = c.GetProp("SpotWidth");
                    if (!sw.empty()) th.light.spotWidth = tng_detail::ParseFloatVal(sw, th.light.spotWidth);
                }
            }
        }

        // Exact retail Fable CTCLight::SetActive (tc_light.cpp:203-210):
        // Swap CTCGraphicAppearanceReplaceableMesh to index 1 (_ON mesh) when active, else index 0 (_OFF mesh).
        if (overrideMesh.empty() && th.light.hasLight && def && !def->replaceableMeshes.empty()) {
            size_t wantIdx = (th.light.active && def->replaceableMeshes.size() >= 2) ? 1 : 0;
            const std::string& repMesh = def->replaceableMeshes[wantIdx];
            if (!repMesh.empty()) {
                th.primaryMesh = repMesh;
            }
        }

        if (def) {
            th.attachedParticles = def->attachedParticles;
            th.smokeGeneratorParticle = def->smokeGeneratorParticle;
            th.smokeGenerationDistance = def->smokeGenerationDistance;
            th.highlightParticle = def->highlightParticle;
        }
        if (th.hasMorphBodyParts && def) {
            auto pickSlot = [&](const std::vector<std::string>& slot, uint32_t salt) {
                if (slot.empty()) return;
                uint32_t idx = (th.morphSeed ^ salt) % static_cast<uint32_t>(slot.size());
                if (!slot[idx].empty()) th.bodyPartMeshes.push_back(slot[idx]);
            };
            pickSlot(def->bodyPartHeads,  0x9E3779B9u);
            pickSlot(def->bodyPartTorsos, 0x85EBCA6Bu);
            pickSlot(def->bodyPartLegs,   0xC2B2AE35u);
        }
        else if (def) {
            th.extraMeshes = def->extraMeshes;
            th.extraMeshFadeDistances = def->extraMeshFadeDistances;
        }

        std::string boundMesh = (th.hasMorphBodyParts && !th.bodyPartMeshes.empty()) ? th.bodyPartMeshes[0] : th.primaryMesh;
        if (!boundMesh.empty()) {
            if (const auto* mb = egostb::BankResolver::instance().getMeshBounds(boundMesh)) {
                float sBase = renderSize * 0.01f;
                th.pickRadius = std::clamp(mb->sphereRadius * sBase, 0.45f, 12.0f);
                th.pickCenterOffsetY = mb->sphereCenter[2] * sBase;
            }
        }
    }

    int AddThingRecord(TngThingRecord rec) {
        if (tngFiles_.empty() || !lastObjDefs_) return -1;
        if (rec.mapIndex < 0 || rec.mapIndex >= static_cast<int>(tngFiles_.size())) rec.mapIndex = 0;
        if (rec.uid == 0) rec.uid = GenerateUniqueThingUID();
        SceneThing th;
        BuildSceneThingFromRecord(rec, tngFiles_[rec.mapIndex], *lastObjDefs_, th);
        int newIdx = static_cast<int>(things_.size());
        tngRecords_.push_back(std::move(rec));
        things_.push_back(std::move(th));
        tngFiles_[tngRecords_.back().mapIndex].dirty = true;
        EmitThingIntoParts(newIdx);
        particleSpawnsVersion_++;
        return newIdx;
    }

    int DuplicateThing(int idx) {
        if (idx < 0 || idx >= static_cast<int>(tngRecords_.size())) return -1;
        TngThingRecord copy = tngRecords_[idx];
        copy.uid = GenerateUniqueThingUID();
        copy.posFable.x += 1.5f;
        copy.posFable.y += 1.5f;
        return AddThingRecord(std::move(copy));
    }

    int DuplicateThingAt(int idx, const DirectX::XMFLOAT3& worldPosDX) {
        if (idx < 0 || idx >= static_cast<int>(tngRecords_.size())) return -1;
        TngThingRecord copy = tngRecords_[idx];
        copy.uid = GenerateUniqueThingUID();
        int mi = copy.mapIndex;
        if (mi < 0 || mi >= static_cast<int>(tngFiles_.size())) mi = tngFiles_.empty() ? -1 : 0;
        copy.mapIndex = mi;
        if (mi >= 0 && mi < static_cast<int>(tngFiles_.size())) {
            const auto& fm = tngFiles_[mi];
            copy.posFable = {
                (worldPosDX.x - fm.baseX) / (fm.stepX > 1e-5f ? fm.stepX : 1.0f),
                (worldPosDX.z - fm.baseZ) / (fm.stepZ > 1e-5f ? fm.stepZ : 1.0f),
                worldPosDX.y
            };
        }
        return AddThingRecord(std::move(copy));
    }

    // Changes a Thing's UID and rewrites every reference to oldUid across all loaded .tng records and <world>.gtg (#5)
    int ReplaceThingUIDEverywhere(int idx, uint64_t newUid, const std::string& wldFilePath) {
        if (idx < 0 || idx >= static_cast<int>(tngRecords_.size()) || newUid == 0) return 0;
        uint64_t oldUid = tngRecords_[idx].uid;
        if (oldUid == newUid) return 0;

        tngRecords_[idx].uid = newUid;
        if (idx < static_cast<int>(things_.size())) things_[idx].uid = newUid;
        MarkThingMapDirty(idx);

        if (oldUid == 0) return 0;
        std::string oldStr = std::to_string(oldUid);
        std::string newStr = std::to_string(newUid);
        int updatedRefs = 0;

        for (int i = 0; i < static_cast<int>(tngRecords_.size()); ++i) {
            auto& r = tngRecords_[i];
            bool touched = false;
            for (auto& c : r.ctcs) {
                for (auto& p : c.props) {
                    if (p.value == oldStr) {
                        p.value = newStr;
                        touched = true;
                        ++updatedRefs;
                    }
                }
            }
            for (auto& ep : r.extraProps) {
                if (ep.value == oldStr) {
                    ep.value = newStr;
                    touched = true;
                    ++updatedRefs;
                }
            }
            if (touched) MarkThingMapDirty(i);
        }

        // Also update any matching UID references in <world>.gtg on disk
        if (!wldFilePath.empty()) {
            std::filesystem::path gtgPath(wldFilePath);
            gtgPath.replace_extension(".gtg");
            std::ifstream in(gtgPath);
            if (in.is_open()) {
                std::string content((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
                in.close();
                bool gtgChanged = false;
                size_t pos = 0;
                while ((pos = content.find(oldStr, pos)) != std::string::npos) {
                    bool leftOk = (pos == 0 || !std::isdigit(static_cast<unsigned char>(content[pos - 1])));
                    bool rightOk = (pos + oldStr.size() >= content.size() || !std::isdigit(static_cast<unsigned char>(content[pos + oldStr.size()])));
                    if (leftOk && rightOk) {
                        content.replace(pos, oldStr.size(), newStr);
                        pos += newStr.size();
                        gtgChanged = true;
                    }
                    else {
                        pos += oldStr.size();
                    }
                }
                if (gtgChanged) {
                    std::ofstream out(gtgPath, std::ios::trunc);
                    if (out.is_open()) out << content;
                }
            }
        }
        return updatedRefs;
    }

    bool DeleteThing(int idx) {
        if (idx < 0 || idx >= static_cast<int>(tngRecords_.size())) return false;
        int mi = tngRecords_[idx].mapIndex;
        if (mi >= 0 && mi < static_cast<int>(tngFiles_.size())) tngFiles_[mi].dirty = true;
        tngRecords_.erase(tngRecords_.begin() + idx);
        things_.erase(things_.begin() + idx);
        RebuildDrawGroupsFromThings();
        return true;
    }

    void SyncThingFromRecord(int idx, bool notifyParticles = true) {
        if (idx < 0 || idx >= static_cast<int>(tngRecords_.size()) || !lastObjDefs_) return;
        const auto& rec = tngRecords_[idx];
        if (rec.mapIndex < 0 || rec.mapIndex >= static_cast<int>(tngFiles_.size())) return;
        BuildSceneThingFromRecord(rec, tngFiles_[rec.mapIndex], *lastObjDefs_, things_[idx]);
        tngFiles_[rec.mapIndex].dirty = true;
        UpdateSingleThingTransform(idx, notifyParticles);
    }

    bool SaveDirtyTngFiles(int& outSavedCount, std::string& outError) {
        outSavedCount = 0;
        outError.clear();
        for (int mi = 0; mi < static_cast<int>(tngFiles_.size()); ++mi) {
            if (!tngFiles_[mi].dirty) continue;
            if (!SaveTngFileFull(tngFiles_[mi], mi, tngRecords_, outError)) return false;
            tngFiles_[mi].dirty = false;
            ++outSavedCount;
        }
        return true;
    }

    // Collects all mesh names used by a Thing (for live skeletal animation playback)
    std::vector<std::string> GetThingMeshNames(int thingIdx) const {
        std::vector<std::string> out;
        if (thingIdx < 0 || thingIdx >= static_cast<int>(things_.size())) return out;
        const auto& th = things_[thingIdx];
        auto addUnique = [&](const std::string& m) {
            if (m.empty()) return;
            if (std::find(out.begin(), out.end(), m) == out.end()) out.push_back(m);
        };
        if (th.hasMorphBodyParts) {
            for (const auto& m : th.bodyPartMeshes) addUnique(m);
        }
        else {
            addUnique(th.primaryMesh);
            for (const auto& em : th.extraMeshes) addUnique(em);
        }
        return out;
    }

    bool HasSkinnedMesh(int thingIdx) const {
        auto names = GetThingMeshNames(thingIdx);
        for (const auto& n : names) {
            auto it = meshCache_.find(n);
            if (it != meshCache_.end() && it->second.hasSkinData) return true;
        }
        return false;
    }

    // Applies live skeletal animation frame ONLY to selected thingIdx via per-instance override VBs (#6),
    // with smooth keyframe slerp, non-looping end-frame clamp, and optional cross-fade from a previous animation.
    bool ApplyAnimationToThing(
        int thingIdx,
        const C3DAnimationInfo& anim,
        int animType,
        float timeSec,
        bool looping = true,
        const C3DAnimationInfo* prevAnim = nullptr,
        int prevAnimType = 6,
        float prevTimeSec = 0.0f,
        bool prevLooping = true,
        float blendAlpha = 1.0f)
    {
        if (!g_pd3dDevice || !g_pd3dDeviceContext || !anim.IsParsed) return false;
        auto names = GetThingMeshNames(thingIdx);
        bool anyApplied = false;
        std::vector<DirectX::XMMATRIX> skinMats;
        std::vector<ObjectVertex> outVerts;

        for (const auto& mn : names) {
            auto it = meshCache_.find(mn);
            if (it == meshCache_.end() || !it->second.hasSkinData || !it->second.lods[0].vb) continue;
            auto& res = it->second;
            WorldAnimPlayer::EvaluateBoneMatrices(
                anim, animType, timeSec,
                res.skinBoneCount, res.skinParentIndices, res.skinBoneNames,
                res.skinIBM, res.skinBindLocal, skinMats,
                looping, prevAnim, prevAnimType, prevTimeSec, prevLooping, blendAlpha);

            size_t vc = res.skinBindVerts.size();
            outVerts.resize(vc);
            for (size_t vi = 0; vi < vc; ++vi) {
                const auto& bv = res.skinBindVerts[vi];
                DirectX::XMVECTOR pIn = DirectX::XMVectorSet(bv.posFable.x, bv.posFable.y, bv.posFable.z, 1.0f);
                DirectX::XMVECTOR nIn = DirectX::XMVectorSet(bv.normFable.x, bv.normFable.y, bv.normFable.z, 0.0f);
                DirectX::XMVECTOR pOut = DirectX::XMVectorZero();
                DirectX::XMVECTOR nOut = DirectX::XMVectorZero();
                for (int k = 0; k < 4; ++k) {
                    float w = bv.boneWeights[k];
                    if (w <= 1e-5f) continue;
                    uint16_t bi = bv.boneIndices[k];
                    if (bi >= static_cast<uint16_t>(skinMats.size())) bi = 0;
                    pOut = DirectX::XMVectorAdd(pOut, DirectX::XMVectorScale(DirectX::XMVector3TransformCoord(pIn, skinMats[bi]), w));
                    nOut = DirectX::XMVectorAdd(nOut, DirectX::XMVectorScale(DirectX::XMVector3TransformNormal(nIn, skinMats[bi]), w));
                }
                nOut = DirectX::XMVector3Normalize(nOut);
                DirectX::XMFLOAT3 pf, nf;
                DirectX::XMStoreFloat3(&pf, pOut);
                DirectX::XMStoreFloat3(&nf, nOut);
                outVerts[vi] = { { pf.x, pf.z, pf.y }, { nf.x, nf.z, nf.y }, bv.uv };
            }

            // Create or reuse a dedicated dynamic VB for this (thingIdx, mesh) pair so multiple actors animate concurrently!
            AnimVBKey key{ thingIdx, &res };
            ID3D11Buffer*& ovVB = animOverrideVBs_[key];
            UINT reqBytes = static_cast<UINT>(outVerts.size() * sizeof(ObjectVertex));
            if (ovVB) {
                D3D11_BUFFER_DESC curDesc = {};
                ovVB->GetDesc(&curDesc);
                if (curDesc.ByteWidth < reqBytes) { ovVB->Release(); ovVB = nullptr; }
            }
            if (!ovVB && reqBytes > 0) {
                D3D11_BUFFER_DESC vbd = {};
                vbd.ByteWidth = reqBytes;
                vbd.Usage = D3D11_USAGE_DYNAMIC;
                vbd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
                vbd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
                g_pd3dDevice->CreateBuffer(&vbd, nullptr, &ovVB);
            }
            if (ovVB) {
                D3D11_MAPPED_SUBRESOURCE mapped = {};
                if (SUCCEEDED(g_pd3dDeviceContext->Map(ovVB, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
                    std::memcpy(mapped.pData, outVerts.data(), reqBytes);
                    g_pd3dDeviceContext->Unmap(ovVB, 0);
                    anyApplied = true;
                }
            }
        }
        if (anyApplied) activeAnimThings_.insert(thingIdx);
        return anyApplied;
    }

    void ClearThingAnimation(int thingIdx) {
        activeAnimThings_.erase(thingIdx);
    }

    void ResetAnimationOnMeshes(const std::vector<std::string>& /*meshNames*/) {
        activeAnimThings_.clear();
    }

    void SetThingHidden(int thingIdx, bool hidden) {
        if (hidden) hiddenThingIndices_.insert(thingIdx);
        else hiddenThingIndices_.erase(thingIdx);
    }

    void ClearHiddenThings() {
        hiddenThingIndices_.clear();
    }

    // Per-thing Fable screen-door stipple alpha override (EntitySetAlpha / .FadeIn / .FadeOut / .FadeCross)
    void SetThingAlpha(int thingIdx, float alpha) {
        float a = std::clamp(alpha, 0.0f, 1.0f);
        if (a >= 0.999f) thingAlphaOverrides_.erase(thingIdx);
        else thingAlphaOverrides_[thingIdx] = a;
    }

    float GetThingAlpha(int thingIdx) const {
        auto it = thingAlphaOverrides_.find(thingIdx);
        return (it != thingAlphaOverrides_.end()) ? it->second : 1.0f;
    }

    void ClearThingAlphas() {
        thingAlphaOverrides_.clear();
    }

    // Per-thing runtime light color override (SetLightScene / SetLightColour)
    void SetThingLightColour(int thingIdx, float r, float g, float b) {
        thingLightColorOverrides_[thingIdx] = {
            std::clamp(r, 0.0f, 1.0f),
            std::clamp(g, 0.0f, 1.0f),
            std::clamp(b, 0.0f, 1.0f)
        };
    }

    void ClearThingLightOverrides() {
        thingLightColorOverrides_.clear();
    }

    // Looks up a named dummy or helper point on a Thing's meshes in DX Y-up world space (DummyEffect / HoldInHand)
    bool GetThingDummyWorldPos(
        int thingIdx,
        const std::string& dummyName,
        DirectX::XMFLOAT3& outPosDX,
        DirectX::XMFLOAT3* outFwdDX = nullptr) const
    {
        if (thingIdx < 0 || thingIdx >= static_cast<int>(things_.size())) return false;
        const auto& th = things_[thingIdx];
        std::string want = ToUpper(dummyName);
        if (want.empty()) return false;

        float s = std::clamp(th.thingScale * th.renderSizeX * 0.01f, 0.0001f, 5.0f);
        FableMat3x4 parentWorld = BuildFableObjectMatrix(
            { th.worldPos.x, th.worldPos.z, th.worldPos.y },
            { th.fwd.x, th.fwd.y, th.fwd.z },
            { th.up.x, th.up.y, th.up.z },
            s);

        auto names = GetThingMeshNames(thingIdx);
        auto tryMatch = [&](bool exact) -> bool {
            for (const auto& mn : names) {
                auto mit = meshCache_.find(mn);
                if (mit == meshCache_.end()) continue;
                const auto& mres = mit->second;
                for (const auto& nd : mres.namedDummies) {
                    bool ok = exact ? (nd.nameUpper == want) : (nd.nameUpper.find(want) != std::string::npos || want.find(nd.nameUpper) != std::string::npos);
                    if (ok) {
                        FableMat3x4 w = FableMat3x4::Multiply(nd.transform, parentWorld);
                        outPosDX = { w.d[3][0], w.d[3][2], w.d[3][1] };
                        if (outFwdDX) {
                            Vec3 fwdF = Normalize({ w.d[1][0], w.d[1][1], w.d[1][2] }, { th.fwd.x, th.fwd.y, th.fwd.z });
                            *outFwdDX = { fwdF.x, fwdF.z, fwdF.y };
                        }
                        return true;
                    }
                }
                for (const auto& nh : mres.namedHelpers) {
                    bool ok = exact ? (nh.nameUpper == want) : (nh.nameUpper.find(want) != std::string::npos || want.find(nh.nameUpper) != std::string::npos);
                    if (ok) {
                        float hx = nh.pos[0], hy = nh.pos[1], hz = nh.pos[2];
                        Vec3 wp = {
                            hx * parentWorld.d[0][0] + hy * parentWorld.d[1][0] + hz * parentWorld.d[2][0] + parentWorld.d[3][0],
                            hx * parentWorld.d[0][1] + hy * parentWorld.d[1][1] + hz * parentWorld.d[2][1] + parentWorld.d[3][1],
                            hx * parentWorld.d[0][2] + hy * parentWorld.d[1][2] + hz * parentWorld.d[2][2] + parentWorld.d[3][2]
                        };
                        outPosDX = { wp.x, wp.z, wp.y };
                        if (outFwdDX) {
                            Vec3 fwdF = Normalize({ th.fwd.x, th.fwd.y, th.fwd.z }, { 0.0f, 1.0f, 0.0f });
                            *outFwdDX = { fwdF.x, fwdF.z, fwdF.y };
                        }
                        return true;
                    }
                }
            }
            return false;
        };

        return tryMatch(true) || tryMatch(false);
    }

    void ReleaseAnimOverrideVBs() {
        for (auto& kv : animOverrideVBs_) {
            if (kv.second) kv.second->Release();
        }
        animOverrideVBs_.clear();
        activeAnimThings_.clear();
        hiddenThingIndices_.clear();
        thingAlphaOverrides_.clear();
        thingLightColorOverrides_.clear();
    }

    void ReleaseDrawGroupsOnly() {
        frameDraws_.clear();
        pickableParts_.clear();
        particleSpawns_.clear();
        particleSpawnsVersion_++;
        weatherMasks_.clear();
        totalObjectInstances_ = 0;
        totalCreatureInstances_ = 0;
        totalMarkerInstances_ = 0;
        generatedInstanceCount_ = 0;
        visibleInstances_ = 0;
        culledInstances_ = 0;
        lod0Instances_ = 0;
        lodReducedInstances_ = 0;
        activeObjectMeshes_.clear();
        activeCreatureMeshes_.clear();
        activeMarkerMeshes_.clear();
    }

    void ClearMeshCache() {
        ReleaseAnimOverrideVBs();
        for (auto& kv : meshCache_) {
            for (int l = 0; l < kMaxMeshLODs; ++l) {
                if (kv.second.lods[l].vb) kv.second.lods[l].vb->Release();
                if (kv.second.lods[l].ib) kv.second.lods[l].ib->Release();
            }
        }
        meshCache_.clear();
    }

    uint32_t GetTotalInstanceCount() const { return totalObjectInstances_ + totalCreatureInstances_ + totalMarkerInstances_; }
    uint32_t GetObjectInstanceCount() const { return totalObjectInstances_; }
    uint32_t GetObjectMeshCount() const { return static_cast<uint32_t>(activeObjectMeshes_.size()); }
    uint32_t GetCreatureInstanceCount() const { return totalCreatureInstances_; }
    uint32_t GetCreatureMeshCount() const { return static_cast<uint32_t>(activeCreatureMeshes_.size()); }
    uint32_t GetMarkerInstanceCount() const { return totalMarkerInstances_; }
    uint32_t GetMarkerMeshCount() const { return static_cast<uint32_t>(activeMarkerMeshes_.size()); }
    uint32_t GetGeneratedInstanceCount() const { return generatedInstanceCount_; }
    uint32_t GetUniqueMeshCount() const { return static_cast<uint32_t>(activeObjectMeshes_.size() + activeCreatureMeshes_.size() + activeMarkerMeshes_.size()); }
    uint32_t GetParsedThingCount() const { return parsedThingCount_; }
    uint32_t GetMissingDefCount() const { return missingDefCount_; }
    uint32_t GetActiveLightCount() const { return activeLightCount_; }
    uint32_t GetVisibleInstanceCount() const { return visibleInstances_; }
    uint32_t GetCulledInstanceCount() const { return culledInstances_; }
    uint32_t GetLOD0InstanceCount() const { return lod0Instances_; }
    uint32_t GetLODReducedInstanceCount() const { return lodReducedInstances_; }
    uint32_t GetLoadedMultiLODMeshCount() const {
        uint32_t c = 0;
        for (const auto& kv : meshCache_) if (kv.second.lodCount > 1) c++;
        return c;
    }
    std::vector<SectionInfo>& GetSections() { return sections_; }
    const std::vector<SectionInfo>& GetSections() const { return sections_; }
    int EnsureQuestSectionExists(const std::string& name) {
        if (name.empty()) return -1;
        int idx = GetOrCreateSectionIndex(name);
        for (auto& tf : tngFiles_) {
            if (std::find(tf.sectionOrder.begin(), tf.sectionOrder.end(), name) == tf.sectionOrder.end()) {
                tf.sectionOrder.push_back(name);
                tf.dirty = true;
            }
        }
        return idx;
    }
    std::vector<SceneThing>& GetThings() { return things_; }
    const std::vector<SceneThing>& GetThings() const { return things_; }

    // Computes the combined world-space AABB for a Thing across all of its mesh parts.
    bool GetThingWorldAABB(int thingIdx, DirectX::XMFLOAT3& outMin, DirectX::XMFLOAT3& outMax) const {
        if (thingIdx < 0 || thingIdx >= static_cast<int>(things_.size())) return false;
        bool any = false;
        DirectX::XMFLOAT3 mn = {  1e9f,  1e9f,  1e9f };
        DirectX::XMFLOAT3 mx = { -1e9f, -1e9f, -1e9f };
        for (const auto& p : pickableParts_) {
            if (p.thingIndex != thingIdx) continue;
            mn.x = (std::min)(mn.x, p.worldMin.x);
            mn.y = (std::min)(mn.y, p.worldMin.y);
            mn.z = (std::min)(mn.z, p.worldMin.z);
            mx.x = (std::max)(mx.x, p.worldMax.x);
            mx.y = (std::max)(mx.y, p.worldMax.y);
            mx.z = (std::max)(mx.z, p.worldMax.z);
            any = true;
        }
        if (!any) {
            const auto& p = things_[thingIdx].worldPos;
            float r = 0.5f * (std::max)(0.25f, things_[thingIdx].thingScale);
            outMin = { p.x - r, p.y, p.z - r };
            outMax = { p.x + r, p.y + r * 2.0f, p.z + r };
            return true;
        }
        outMin = mn;
        outMax = mx;
        return true;
    }

    // Computes an Oriented Bounding Box (OBB) in DX11 Y-up world space for face-to-face Magnet Snapping (#19)
    struct ThingOBB {
        DirectX::XMFLOAT3 center = { 0, 0, 0 };
        DirectX::XMFLOAT3 axes[3] = { {1,0,0}, {0,1,0}, {0,0,1} }; // Unit right, up, forward in DX Y-up
        float halfExtents[3] = { 0.5f, 0.5f, 0.5f };
    };

    bool GetThingOBB(int thingIdx, ThingOBB& out) const {
        if (thingIdx < 0 || thingIdx >= static_cast<int>(things_.size())) return false;
        const auto& th = things_[thingIdx];
        // Convert Fable Z-up (fwd, up) -> DX Y-up basis (X=fx, Y=fz, Z=fy)
        auto norm3 = [](DirectX::XMFLOAT3 v, DirectX::XMFLOAT3 fb) -> DirectX::XMFLOAT3 {
            float l = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
            return (l > 1e-5f) ? DirectX::XMFLOAT3{ v.x / l, v.y / l, v.z / l } : fb;
        };
        auto cross3 = [](const DirectX::XMFLOAT3& a, const DirectX::XMFLOAT3& b) -> DirectX::XMFLOAT3 {
            return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x };
        };
        DirectX::XMFLOAT3 fwdDX = norm3({ th.fwd.x, th.fwd.z, th.fwd.y }, { 0, 0, 1 });
        DirectX::XMFLOAT3 upDX  = norm3({ th.up.x,  th.up.z,  th.up.y  }, { 0, 1, 0 });
        DirectX::XMFLOAT3 rightDX = norm3(cross3(upDX, fwdDX), { 1, 0, 0 });
        fwdDX = norm3(cross3(rightDX, upDX), fwdDX);

        out.axes[0] = rightDX;
        out.axes[1] = upDX;
        out.axes[2] = fwdDX;

        // Project all pickable part world corners onto the Thing's local OBB axes
        bool any = false;
        float mn[3] = {  1e9f,  1e9f,  1e9f };
        float mx[3] = { -1e9f, -1e9f, -1e9f };
        for (const auto& p : pickableParts_) {
            if (p.thingIndex != thingIdx || !p.mesh) continue;
            float xs[2] = { p.mesh->localMin.x, p.mesh->localMax.x };
            float ys[2] = { p.mesh->localMin.y, p.mesh->localMax.y };
            float zs[2] = { p.mesh->localMin.z, p.mesh->localMax.z };
            for (int ix = 0; ix < 2; ++ix)
            for (int iy = 0; iy < 2; ++iy)
            for (int iz = 0; iz < 2; ++iz) {
                float wx = p.inst.row0.x * xs[ix] + p.inst.row0.y * ys[iy] + p.inst.row0.z * zs[iz] + p.inst.row0.w;
                float wy = p.inst.row1.x * xs[ix] + p.inst.row1.y * ys[iy] + p.inst.row1.z * zs[iz] + p.inst.row1.w;
                float wz = p.inst.row2.x * xs[ix] + p.inst.row2.y * ys[iy] + p.inst.row2.z * zs[iz] + p.inst.row2.w;
                float rx = wx - th.worldPos.x, ry = wy - th.worldPos.y, rz = wz - th.worldPos.z;
                for (int a = 0; a < 3; ++a) {
                    float proj = rx * out.axes[a].x + ry * out.axes[a].y + rz * out.axes[a].z;
                    mn[a] = (std::min)(mn[a], proj);
                    mx[a] = (std::max)(mx[a], proj);
                }
                any = true;
            }
        }
        if (!any) {
            float r = 0.5f * (std::max)(0.25f, th.thingScale);
            out.center = { th.worldPos.x, th.worldPos.y + r, th.worldPos.z };
            out.halfExtents[0] = r; out.halfExtents[1] = r; out.halfExtents[2] = r;
            return true;
        }
        float cOff[3] = { (mn[0] + mx[0]) * 0.5f, (mn[1] + mx[1]) * 0.5f, (mn[2] + mx[2]) * 0.5f };
        out.center = {
            th.worldPos.x + out.axes[0].x * cOff[0] + out.axes[1].x * cOff[1] + out.axes[2].x * cOff[2],
            th.worldPos.y + out.axes[0].y * cOff[0] + out.axes[1].y * cOff[1] + out.axes[2].y * cOff[2],
            th.worldPos.z + out.axes[0].z * cOff[0] + out.axes[1].z * cOff[1] + out.axes[2].z * cOff[2]
        };
        for (int a = 0; a < 3; ++a) {
            out.halfExtents[a] = (std::max)(0.05f, (mx[a] - mn[a]) * 0.5f);
        }
        return true;
    }
    const std::vector<WorldParticleEmitterSpawn>& GetParticleSpawns() const { return particleSpawns_; }
    uint64_t GetParticleSpawnsVersion() const { return particleSpawnsVersion_; }
    const std::vector<WeatherMaskBox>& GetWeatherMasks() const { return weatherMasks_; }

    bool CanUndo() const { return !undoStack_.empty(); }
    bool CanRedo() const { return !redoStack_.empty(); }

    void PushUndo(const UndoTransform& u) {
        if (u.thingIndex < 0 || u.thingIndex >= static_cast<int>(things_.size())) return;
        undoStack_.push_back(u);
        if (undoStack_.size() > 128) undoStack_.erase(undoStack_.begin());
        redoStack_.clear();
    }

    int Undo() {
        if (undoStack_.empty()) return -1;
        UndoTransform u = undoStack_.back();
        undoStack_.pop_back();
        if (u.thingIndex >= 0 && u.thingIndex < static_cast<int>(things_.size())) {
            auto& t = things_[u.thingIndex];
            t.worldPos = u.oldPos;
            t.fwd = u.oldFwd;
            t.up = u.oldUp;
            t.thingScale = u.oldScale;
            redoStack_.push_back(u);
            UpdateSingleThingTransform(u.thingIndex);
            return u.thingIndex;
        }
        return -1;
    }

    int Redo() {
        if (redoStack_.empty()) return -1;
        UndoTransform u = redoStack_.back();
        redoStack_.pop_back();
        if (u.thingIndex >= 0 && u.thingIndex < static_cast<int>(things_.size())) {
            auto& t = things_[u.thingIndex];
            t.worldPos = u.newPos;
            t.fwd = u.newFwd;
            t.up = u.newUp;
            t.thingScale = u.newScale;
            undoStack_.push_back(u);
            UpdateSingleThingTransform(u.thingIndex);
            return u.thingIndex;
        }
        return -1;
    }

    int PickThing(
        const DirectX::XMFLOAT3& rayOrigin,
        const DirectX::XMFLOAT3& rayDir,
        bool allowObjects,
        bool allowCreatures,
        bool allowMarkers,
        float maxPickDist = 1e9f) const
    {
        auto rayAABB = [](const DirectX::XMFLOAT3& ro, const DirectX::XMFLOAT3& rd,
                          const DirectX::XMFLOAT3& bmin, const DirectX::XMFLOAT3& bmax, float& outTMin) -> bool {
            float tmin = 0.0f;
            float tmax = 1e9f;
            const float o[3] = { ro.x, ro.y, ro.z };
            const float d[3] = { rd.x, rd.y, rd.z };
            const float mn[3] = { bmin.x, bmin.y, bmin.z };
            const float mx[3] = { bmax.x, bmax.y, bmax.z };
            for (int a = 0; a < 3; ++a) {
                if (std::fabs(d[a]) < 1e-7f) {
                    if (o[a] < mn[a] || o[a] > mx[a]) return false;
                }
                else {
                    float invD = 1.0f / d[a];
                    float t0 = (mn[a] - o[a]) * invD;
                    float t1 = (mx[a] - o[a]) * invD;
                    if (t0 > t1) std::swap(t0, t1);
                    tmin = (std::max)(tmin, t0);
                    tmax = (std::min)(tmax, t1);
                    if (tmax < tmin) return false;
                }
            }
            outTMin = tmin;
            return true;
        };

        int bestIdx = -1;
        float bestT = maxPickDist;

        // 1. Exact Ray-Triangle picking against all visible mesh instances (including generated windows/doors/sections & body parts)
        for (const auto& part : pickableParts_) {
            if (!part.mesh || part.mesh->pickPos.empty() || part.mesh->pickInds.size() < 3) continue;
            if (part.sectionIndex >= 0 && part.sectionIndex < static_cast<int>(sections_.size()) &&
                !sections_[part.sectionIndex].enabled) continue;
            if (part.kind == EGroupKind::Marker && !allowMarkers) continue;
            if (part.kind == EGroupKind::Creature && !allowCreatures) continue;
            if (part.kind == EGroupKind::Object && !allowObjects) continue;

            float boxT = 0.0f;
            if (!rayAABB(rayOrigin, rayDir, part.worldMin, part.worldMax, boxT) || boxT >= bestT) continue;

            // Build row-vector 4x4 matrix where v_world = v_local * M (M columns = row0, row1, row2)
            DirectX::XMMATRIX m = DirectX::XMMatrixSet(
                part.inst.row0.x, part.inst.row1.x, part.inst.row2.x, 0.0f,
                part.inst.row0.y, part.inst.row1.y, part.inst.row2.y, 0.0f,
                part.inst.row0.z, part.inst.row1.z, part.inst.row2.z, 0.0f,
                part.inst.row0.w, part.inst.row1.w, part.inst.row2.w, 1.0f);
            DirectX::XMVECTOR det;
            DirectX::XMMATRIX invM = DirectX::XMMatrixInverse(&det, m);
            if (std::fabs(DirectX::XMVectorGetX(det)) < 1e-12f) continue;

            DirectX::XMFLOAT3 lOrig, lDir;
            DirectX::XMStoreFloat3(&lOrig, DirectX::XMVector3TransformCoord(DirectX::XMLoadFloat3(&rayOrigin), invM));
            DirectX::XMStoreFloat3(&lDir,  DirectX::XMVector3TransformNormal(DirectX::XMLoadFloat3(&rayDir), invM));

            const auto& pos = part.mesh->pickPos;
            const auto& inds = part.mesh->pickInds;
            size_t triCount = inds.size() / 3;
            for (size_t ti = 0; ti < triCount; ++ti) {
                const auto& v0 = pos[inds[ti * 3 + 0]];
                const auto& v1 = pos[inds[ti * 3 + 1]];
                const auto& v2 = pos[inds[ti * 3 + 2]];

                float e1x = v1.x - v0.x, e1y = v1.y - v0.y, e1z = v1.z - v0.z;
                float e2x = v2.x - v0.x, e2y = v2.y - v0.y, e2z = v2.z - v0.z;
                float px = lDir.y * e2z - lDir.z * e2y;
                float py = lDir.z * e2x - lDir.x * e2z;
                float pz = lDir.x * e2y - lDir.y * e2x;
                float d = e1x * px + e1y * py + e1z * pz;
                if (std::fabs(d) < 1e-8f) continue;

                float invD = 1.0f / d;
                float tx = lOrig.x - v0.x, ty = lOrig.y - v0.y, tz = lOrig.z - v0.z;
                float u = (tx * px + ty * py + tz * pz) * invD;
                if (u < 0.0f || u > 1.0f) continue;

                float qx = ty * e1z - tz * e1y;
                float qy = tz * e1x - tx * e1z;
                float qz = tx * e1y - ty * e1x;
                float v = (lDir.x * qx + lDir.y * qy + lDir.z * qz) * invD;
                if (v < 0.0f || u + v > 1.0f) continue;

                float t = (e2x * qx + e2y * qy + e2z * qz) * invD;
                if (t > 0.001f && t < bestT) {
                    bestT = t;
                    bestIdx = part.thingIndex;
                }
            }
        }

        // 2. Fallback sphere pick for meshless light/helper markers
        if (bestIdx < 0) {
            for (int i = 0; i < static_cast<int>(things_.size()); ++i) {
                const auto& th = things_[i];
                if (!th.primaryMesh.empty() || !th.extraMeshes.empty() || !th.bodyPartMeshes.empty()) continue;
                if (th.sectionIndex >= 0 && th.sectionIndex < static_cast<int>(sections_.size()) &&
                    !sections_[th.sectionIndex].enabled) continue;
                if (th.isMarker && !allowMarkers) continue;
                if (th.isCreature && !allowCreatures) continue;
                if (!th.isMarker && !th.isCreature && !allowObjects) continue;

                float ocx = rayOrigin.x - th.worldPos.x;
                float ocy = rayOrigin.y - th.worldPos.y;
                float ocz = rayOrigin.z - th.worldPos.z;
                float r = 0.65f;
                float b = ocx * rayDir.x + ocy * rayDir.y + ocz * rayDir.z;
                float c = ocx * ocx + ocy * ocy + ocz * ocz - r * r;
                float disc = b * b - c;
                if (disc < 0.0f) continue;
                float t = -b - std::sqrt(disc);
                if (t < 0.0f) t = -b + std::sqrt(disc);
                if (t > 0.0f && t < bestT) {
                    bestT = t;
                    bestIdx = i;
                }
            }
        }
        return bestIdx;
    }

    // Draws a crisp screen-space gold outline around every mesh part of the selected SceneThing using hardware stencil
    void RenderSelectedOutline(
        const DirectX::XMMATRIX& vpMatTransposed,
        int selectedThingIdx,
        int vpWidth,
        int vpHeight)
    {
        if (selectedThingIdx < 0 || selectedThingIdx >= static_cast<int>(things_.size())) return;
        if (!g_pd3dDeviceContext || !EnsureInitialized() || !outlineVS_ || !outlinePS_ || !outlineInstVB_) return;
        if (vpWidth <= 0 || vpHeight <= 0) return;

        std::vector<const PickablePart*> selParts;
        for (const auto& p : pickableParts_) {
            if (p.thingIndex == selectedThingIdx && p.mesh && p.mesh->lods[0].vb && p.mesh->lods[0].ib && !p.mesh->lods[0].submeshes.empty()) {
                selParts.push_back(&p);
            }
        }
        if (selParts.empty()) return;

        g_pd3dDeviceContext->IASetInputLayout(layout_);
        g_pd3dDeviceContext->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        g_pd3dDeviceContext->VSSetConstantBuffers(0, 1, &cb_);
        g_pd3dDeviceContext->PSSetConstantBuffers(0, 1, &cb_);
        g_pd3dDeviceContext->PSSetSamplers(0, 1, &sampler_);
        g_pd3dDeviceContext->RSSetState(rs_);

        float bf[4] = { 0, 0, 0, 0 };
        // passMode: 1 = visible silhouette stencil=2 (depth LESS_EQUAL), 0 = occluded 30% yellow fill where depth GREATER & stencil==0 -> stencil=1, 2 = outline ring where stencil==0 (#4)
        auto drawPartsPass = [&](int passMode) {
            if (passMode == 1) {
                g_pd3dDeviceContext->VSSetShader(vs_, nullptr, 0);
                g_pd3dDeviceContext->PSSetShader(outlinePS_, nullptr, 0);
                g_pd3dDeviceContext->OMSetDepthStencilState(dsStencilWrite_, 2);
                g_pd3dDeviceContext->OMSetBlendState(blendNoColor_, bf, 0xFFFFFFFF);
            }
            else if (passMode == 0) {
                g_pd3dDeviceContext->VSSetShader(vs_, nullptr, 0);
                g_pd3dDeviceContext->PSSetShader(outlinePS_, nullptr, 0);
                g_pd3dDeviceContext->OMSetDepthStencilState(dsOccludedFill_, 1);
                g_pd3dDeviceContext->OMSetBlendState(blendAlpha_, bf, 0xFFFFFFFF);
            }
            else {
                g_pd3dDeviceContext->VSSetShader(outlineVS_, nullptr, 0);
                g_pd3dDeviceContext->PSSetShader(outlinePS_, nullptr, 0);
                g_pd3dDeviceContext->OMSetDepthStencilState(dsStencilOutline_, 0);
                g_pd3dDeviceContext->OMSetBlendState(nullptr, bf, 0xFFFFFFFF);
            }

            for (const auto* part : selParts) {
                D3D11_MAPPED_SUBRESOURCE im = {};
                if (SUCCEEDED(g_pd3dDeviceContext->Map(outlineInstVB_, 0, D3D11_MAP_WRITE_DISCARD, 0, &im))) {
                    std::memcpy(im.pData, &part->inst, sizeof(ObjectInstanceGPU));
                    g_pd3dDeviceContext->Unmap(outlineInstVB_, 0);
                }
                ID3D11Buffer* meshVB = part->mesh->lods[0].vb;
                if (activeAnimThings_.count(selectedThingIdx)) {
                    auto oit = animOverrideVBs_.find(AnimVBKey{ selectedThingIdx, part->mesh });
                    if (oit != animOverrideVBs_.end() && oit->second) meshVB = oit->second;
                }
                ID3D11Buffer* vbs[2] = { meshVB, outlineInstVB_ };
                UINT strides[2] = { sizeof(ObjectVertex), sizeof(ObjectInstanceGPU) };
                UINT offsets[2] = { 0, 0 };
                g_pd3dDeviceContext->IASetVertexBuffers(0, 2, vbs, strides, offsets);
                g_pd3dDeviceContext->IASetIndexBuffer(part->mesh->lods[0].ib, DXGI_FORMAT_R32_UINT, 0);

                for (const auto& sub : part->mesh->lods[0].submeshes) {
                    if (sub.indexCount == 0) continue;
                    D3D11_MAPPED_SUBRESOURCE cm = {};
                    if (SUCCEEDED(g_pd3dDeviceContext->Map(cb_, 0, D3D11_MAP_WRITE_DISCARD, 0, &cm))) {
                        auto* cb = reinterpret_cast<ObjectCB*>(cm.pData);
                        cb->viewProj = vpMatTransposed;
                        // Pass screen-space outline thickness in LightDir.xy (~2.5 px in NDC)
                        cb->lightDir = { 5.0f / static_cast<float>(vpWidth), 5.0f / static_cast<float>(vpHeight), 0.0f, 0.0f };
                        cb->fogColor = { 1.0f, 0.85f, 0.22f, sub.alphaTest ? 1.0f : 0.0f };
                        cb->matParams = { 0.0f, sub.diffuseSRV ? 1.0f : 0.0f, (passMode == 2) ? 1.0f : 0.0f, (passMode == 0) ? 0.30f : 1.0f };
                        g_pd3dDeviceContext->Unmap(cb_, 0);
                    }
                    g_pd3dDeviceContext->PSSetShaderResources(0, 1, &sub.diffuseSRV);
                    g_pd3dDeviceContext->DrawIndexedInstanced(sub.indexCount, 1, sub.indexStart, 0, 0);
                }
            }
        };

        drawPartsPass(1);                      // 1. Mark ONLY visible pixels (depth <= Z) into stencil = 2
        if (dsOccludedFill_) drawPartsPass(0); // 2. Fill ONLY obstructed pixels (depth > Z && stencil == 0) with 30% yellow -> stencil = 1
        drawPartsPass(2);                      // 3. Draw crisp gold outline strictly where stencil == 0

        g_pd3dDeviceContext->OMSetBlendState(nullptr, bf, 0xFFFFFFFF);
        g_pd3dDeviceContext->OMSetDepthStencilState(ds_, 0);
        ID3D11ShaderResourceView* nullSRV = nullptr;
        g_pd3dDeviceContext->PSSetShaderResources(0, 1, &nullSRV);
    }

    // Draws a translucent ground-attached 3D placement ghost using the EXACT BuildFableObjectMatrix convention
    void RenderPlacementGhost(
        const DirectX::XMMATRIX& vpMatTransposed,
        const std::string& defName,
        const DirectX::XMFLOAT3& worldPosDX,
        float yawRad,
        const DirectX::XMFLOAT3& upFable = { 0.0f, 0.0f, 1.0f })
    {
        if (defName.empty() || !lastAssets_ || !lastObjDefs_ || !g_pd3dDeviceContext) return;
        if (!EnsureInitialized() || !vs_ || !outlinePS_ || !outlineInstVB_) return;

        const ObjectGraphicDef* def = lastObjDefs_->Find(defName);
        std::vector<std::string> meshNames;
        if (def) {
            if (!def->bodyPartHeads.empty()) meshNames.push_back(def->bodyPartHeads.front());
            if (!def->bodyPartTorsos.empty()) meshNames.push_back(def->bodyPartTorsos.front());
            if (!def->bodyPartLegs.empty()) meshNames.push_back(def->bodyPartLegs.front());
            if (meshNames.empty() && !def->meshName.empty()) meshNames.push_back(def->meshName);
            for (const auto& em : def->extraMeshes) {
                if (!em.empty()) meshNames.push_back(em);
            }
        }
        if (meshNames.empty()) meshNames.push_back("MESH_MARKER_BASIC");

        float scale = ((def && def->renderSizeX > 0.01f) ? def->renderSizeX : 1.0f) * 0.01f;
        DirectX::XMFLOAT3 fwdFable = { std::sin(yawRad), std::cos(yawRad), 0.0f };
        // Orthogonalize fwd against upFable if tilted
        float dotFU = fwdFable.x * upFable.x + fwdFable.y * upFable.y + fwdFable.z * upFable.z;
        fwdFable.x -= upFable.x * dotFU;
        fwdFable.y -= upFable.y * dotFU;
        fwdFable.z -= upFable.z * dotFU;
        FableMat3x4 mFable = BuildFableObjectMatrix(
            { worldPosDX.x, worldPosDX.z, worldPosDX.y },
            { fwdFable.x, fwdFable.y, fwdFable.z },
            { upFable.x, upFable.y, upFable.z },
            scale);
        ObjectInstanceGPU inst = mFable.ToInstanceGPU(0.0f);

        g_pd3dDeviceContext->IASetInputLayout(layout_);
        g_pd3dDeviceContext->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        g_pd3dDeviceContext->VSSetShader(vs_, nullptr, 0);
        g_pd3dDeviceContext->PSSetShader(outlinePS_, nullptr, 0);
        g_pd3dDeviceContext->VSSetConstantBuffers(0, 1, &cb_);
        g_pd3dDeviceContext->PSSetConstantBuffers(0, 1, &cb_);
        g_pd3dDeviceContext->PSSetSamplers(0, 1, &sampler_);
        g_pd3dDeviceContext->RSSetState(rs_);
        g_pd3dDeviceContext->OMSetDepthStencilState(ds_, 0);
        float bf[4] = { 0, 0, 0, 0 };
        g_pd3dDeviceContext->OMSetBlendState(blendAlpha_, bf, 0xFFFFFFFF);

        D3D11_MAPPED_SUBRESOURCE im = {};
        if (SUCCEEDED(g_pd3dDeviceContext->Map(outlineInstVB_, 0, D3D11_MAP_WRITE_DISCARD, 0, &im))) {
            std::memcpy(im.pData, &inst, sizeof(ObjectInstanceGPU));
            g_pd3dDeviceContext->Unmap(outlineInstVB_, 0);
        }

        for (const auto& mn : meshNames) {
            const GPUMeshResource* cm = GetOrCreateMesh(mn, lastAssets_);
            if (!cm || !cm->lods[0].vb || !cm->lods[0].ib || cm->lods[0].submeshes.empty()) continue;

            ID3D11Buffer* vbs[2] = { cm->lods[0].vb, outlineInstVB_ };
            UINT strides[2] = { sizeof(ObjectVertex), sizeof(ObjectInstanceGPU) };
            UINT offsets[2] = { 0, 0 };
            g_pd3dDeviceContext->IASetVertexBuffers(0, 2, vbs, strides, offsets);
            g_pd3dDeviceContext->IASetIndexBuffer(cm->lods[0].ib, DXGI_FORMAT_R32_UINT, 0);

            for (const auto& sub : cm->lods[0].submeshes) {
                if (sub.indexCount == 0) continue;
                D3D11_MAPPED_SUBRESOURCE cbm = {};
                if (SUCCEEDED(g_pd3dDeviceContext->Map(cb_, 0, D3D11_MAP_WRITE_DISCARD, 0, &cbm))) {
                    auto* cb = reinterpret_cast<ObjectCB*>(cbm.pData);
                    cb->viewProj = vpMatTransposed;
                    cb->lightDir = { 0.0f, 0.0f, 0.0f, 0.0f };
                    cb->fogColor = { 0.45f, 0.92f, 0.65f, sub.alphaTest ? 1.0f : 0.0f };
                    cb->matParams = { 0.0f, sub.diffuseSRV ? 1.0f : 0.0f, 0.0f, 0.45f };
                    g_pd3dDeviceContext->Unmap(cb_, 0);
                }
                g_pd3dDeviceContext->PSSetShaderResources(0, 1, &sub.diffuseSRV);
                g_pd3dDeviceContext->DrawIndexedInstanced(sub.indexCount, 1, sub.indexStart, 0, 0);
            }
        }

        g_pd3dDeviceContext->OMSetBlendState(nullptr, bf, 0xFFFFFFFF);
        g_pd3dDeviceContext->OMSetDepthStencilState(ds_, 0);
        ID3D11ShaderResourceView* nullSRV = nullptr;
        g_pd3dDeviceContext->PSSetShaderResources(0, 1, &nullSRV);
    }

    void BuildLightCB(
        const DirectX::XMFLOAT3& camPos,
        const EvaluatedEnvironment& env,
        float animTime,
        LightCBData& outCB,
        FableLightSpatialGrid& outGrid,
        ActiveSpotShadowInfo* outSpotShadow = nullptr,
        const FrustumCuller* frustum = nullptr,
        float maxLightDist = 180.0f,
        float maxSpotShadowDist = 16.0f)
    {
        std::memset(&outCB, 0, sizeof(outCB));
        outGrid.Clear();
        if (outSpotShadow) *outSpotShadow = ActiveSpotShadowInfo{};

        struct LightCand {
            int idx;
            DirectX::XMFLOAT3 posDX;
            float distSq;
            float col[3];
            float innerR;
            float outerR;
            float boundR;
            bool isSpot;
            DirectX::XMFLOAT3 spotDirDX;
            float coneWidth;
        };
        std::vector<LightCand> pointCands;
        std::vector<LightCand> spotCands;
        pointCands.reserve(things_.size() / 8 + 16);
        spotCands.reserve(16);

        for (int i = 0; i < static_cast<int>(things_.size()); ++i) {
            const auto& th = things_[i];
            const auto& L = th.light;
            auto lOvrIt = thingLightColorOverrides_.find(i);
            const bool hasLightOverride = (lOvrIt != thingLightColorOverrides_.end());
            if (!L.hasLight || (!L.active && !hasLightOverride) || L.outerRadius < 0.1f) continue;
            if (th.sectionIndex >= 0 && th.sectionIndex < static_cast<int>(sections_.size()) &&
                !sections_[th.sectionIndex].enabled) continue;

            // Retail Fable: CTCSpotLight only operates in regions with EnableSpotlightShadowMode == TRUE
            if (L.isSpot && !env.spotlightShadowMode) continue;

            // Exact Fable CTCLight::DrawLight attenuators (tc_light.cpp:407-473)
            float col[3] = { L.color[0], L.color[1], L.color[2] };
            if (hasLightOverride) {
                col[0] = lOvrIt->second[0];
                col[1] = lOvrIt->second[1];
                col[2] = lOvrIt->second[2];
                if (col[0] < 0.003921569f && col[1] < 0.003921569f && col[2] < 0.003921569f) continue;
            }
            float atten = 1.0f;
            if (!L.isSpot) {
                if (L.daylightAttenuator) {
                    atten = ComputeFableDaylightAttenuation(
                        env.timeOfDay,
                        L.daylightFadeInStart, L.daylightFadeInEnd,
                        L.daylightFadeOutStart, L.daylightFadeOutEnd);
                }
                else if (L.sunlightAttenuator) {
                    atten = ComputeFableSunlightAttenuation(
                        th.fwd, env.sunDir,
                        env.sunlightAttenuatorAngleFadeStart, env.sunlightAttenuatorAngleFadeEnd);
                    col[0] = env.diffuseColor.x;
                    col[1] = env.diffuseColor.y;
                    col[2] = env.diffuseColor.z;
                }
                // Retail Fable: Inverted inverts the attenuator (1.0 - atten), NOT a negative dark light!
                if (L.inverted) {
                    atten = 1.0f - atten;
                }
            }

            // Subtle retail Fable flicker: flicker_range = Flicker * 0.1f in [1 - range, 1]
            float flick = 1.0f;
            if (L.flicker > 0.001f) {
                float range = std::clamp(L.flicker, 0.0f, 1.0f) * 0.1f;
                float spd = (std::max)(0.25f, L.flickerSpeed);
                float phase = animTime * (6.0f * spd) + static_cast<float>(i) * 2.37f;
                float wave = 0.5f + 0.5f * std::sin(phase) * std::cos(phase * 0.43f);
                flick = 1.0f - range * wave;
            }

            float rescale = flick * atten;
            float colR = col[0] * rescale;
            float colG = col[1] * rescale;
            float colB = col[2] * rescale;
            // Exact tc_light.cpp:472-473 & tc_spot_light.cpp:75 radius scaling
            float innerR = L.innerRadius * rescale;
            float outerR = L.isSpot ? L.outerRadius : (L.outerRadius * rescale);

            // Exact engine_lighting.cpp:1221-1224 skip thresholds (LIGHTING_MANAGER_LOCAL_LIGHT_MIN_RADIUS = 0.1)
            if (outerR < 0.1f) continue;
            if (colR < 0.003921569f && colG < 0.003921569f && colB < 0.003921569f) continue;

            float coneW = L.isSpot ? (std::max)(0.2f, L.spotWidth) : 0.0f;
            float coneR = coneW * 0.5f;
            float boundR = L.isSpot ? std::sqrt(outerR * outerR + coneR * coneR) : outerR;
            DirectX::XMFLOAT3 spotDir = L.isSpot ? ComputeFableSpotDirectionDX(th.fwd, L.spotAngle) : DirectX::XMFLOAT3{ 0.0f, -1.0f, 0.0f };

            auto tryPushPos = [&](const DirectX::XMFLOAT3& posDX) {
                float dx = posDX.x - camPos.x;
                float dy = posDX.y - camPos.y;
                float dz = posDX.z - camPos.z;
                float distSq = dx * dx + dy * dy + dz * dz;
                float cullR = maxLightDist + boundR;
                if (distSq > cullR * cullR) return;
                if (frustum) {
                    DirectX::XMFLOAT3 bmin = { posDX.x - boundR, posDX.y - boundR, posDX.z - boundR };
                    DirectX::XMFLOAT3 bmax = { posDX.x + boundR, posDX.y + boundR, posDX.z + boundR };
                    if (!frustum->TestAABB(bmin, bmax)) return;
                }
                LightCand lc;
                lc.idx = i;
                lc.posDX = posDX;
                lc.distSq = distSq;
                lc.col[0] = colR; lc.col[1] = colG; lc.col[2] = colB;
                lc.innerR = innerR;
                lc.outerR = outerR;
                lc.boundR = boundR;
                lc.isSpot = L.isSpot;
                lc.spotDirDX = spotDir;
                lc.coneWidth = coneW;
                if (L.isSpot) spotCands.push_back(lc);
                else pointCands.push_back(lc);
            };

            if (!L.isSpot && !L.helperWorldPositions.empty()) {
                for (const auto& hp : L.helperWorldPositions) {
                    tryPushPos(hp);
                }
            }
            else {
                tryPushPos(th.worldPos);
            }
        }

        // Exact retail CEngineLightingManager::UpdateShadowedSpotLights (engine_lighting.cpp:671-746):
        //  - Nearest spotlight within maxSpotShadowDist becomes the single dedicated shadowed spotlight
        //  - Smoothly crossfades with 2nd-nearest spotlight (SHADOWED_SPOT_LIGHT_FADE_RANGE = 0.5f)
        //  - All other spotlights (plus nearest scaled by inv_fade_alpha) become regular point lights in the scene grid!
        bool primarySpotActive = false;
        if (env.spotlightShadowMode && !spotCands.empty()) {
            int nearestIdx = -1;
            float nearestDistSq = 1e30f;
            int secondIdx = -1;
            float secondDistSq = 1e30f;
            for (int si = 0; si < static_cast<int>(spotCands.size()); ++si) {
                float maxR = maxSpotShadowDist + spotCands[si].boundR;
                if (spotCands[si].distSq <= maxR * maxR && spotCands[si].distSq < nearestDistSq) {
                    nearestDistSq = spotCands[si].distSq;
                    nearestIdx = si;
                }
            }
            if (nearestIdx >= 0) {
                for (int si = 0; si < static_cast<int>(spotCands.size()); ++si) {
                    if (si != nearestIdx && spotCands[si].distSq < secondDistSq) {
                        secondDistSq = spotCands[si].distSq;
                        secondIdx = si;
                    }
                }
                const auto& sc = spotCands[nearestIdx];
                float invFadeAlpha = 0.0f;
                if (secondIdx >= 0) {
                    float d0 = std::sqrt(nearestDistSq);
                    float d1 = std::sqrt(secondDistSq);
                    float tot = (std::max)(1e-4f, d0 + d1);
                    float normD0 = d0 / tot;
                    constexpr float kFadedRange = 0.25f; // SHADOWED_SPOT_LIGHT_FADE_RANGE / 2.0f
                    invFadeAlpha = std::clamp((normD0 - (0.5f - kFadedRange)) / kFadedRange, 0.0f, 1.0f);
                }
                float fadeAlpha = 1.0f - invFadeAlpha;
                if (fadeAlpha > 0.004f) {
                    primarySpotActive = true;
                    float spotAttenSq = ComputeFableSpotAtten(sc.innerR, sc.outerR);
                    float invConeR = 1.0f / (std::max)(0.1f, sc.coneWidth * 0.5f);
                    float invOuterR = 1.0f / (std::max)(0.05f, sc.outerR);
                    outCB.spotPos = { sc.posDX.x, sc.posDX.y, sc.posDX.z, invOuterR };
                    outCB.spotCol = { sc.col[0] * fadeAlpha, sc.col[1] * fadeAlpha, sc.col[2] * fadeAlpha, sc.boundR * sc.boundR };
                    outCB.spotDir = { sc.spotDirDX.x, sc.spotDirDX.y, sc.spotDirDX.z, invConeR };
                    outCB.lightHeader.w = spotAttenSq;
                    outGrid.SetPrimarySpot(true, sc.posDX, sc.boundR);
                    if (outSpotShadow) {
                        outSpotShadow->active = true;
                        outSpotShadow->posDX = sc.posDX;
                        outSpotShadow->dirDX = sc.spotDirDX;
                        outSpotShadow->outerRadius = sc.outerR;
                        outSpotShadow->coneWidth = sc.coneWidth;
                    }
                }
                for (int si = 0; si < static_cast<int>(spotCands.size()); ++si) {
                    float scale = (si == nearestIdx) ? invFadeAlpha : 1.0f;
                    if (scale <= 0.004f) continue;
                    LightCand pt = spotCands[si];
                    pt.isSpot = false;
                    pt.col[0] *= scale; pt.col[1] *= scale; pt.col[2] *= scale;
                    pointCands.push_back(pt);
                }
            }
            else {
                // Beyond spotlight shadow range: still illuminate as regular point lights
                for (auto pt : spotCands) {
                    pt.isSpot = false;
                    pointCands.push_back(pt);
                }
            }
        }

        // Keep up to kMaxSceneLights (256) active point lights — NO 24-light truncation!
        if (pointCands.size() > static_cast<size_t>(kMaxSceneLights)) {
            std::partial_sort(pointCands.begin(), pointCands.begin() + kMaxSceneLights, pointCands.end(),
                [](const LightCand& a, const LightCand& b) { return a.distSq < b.distSq; });
            pointCands.resize(kMaxSceneLights);
        }

        outGrid.lights.reserve(pointCands.size() + 32);
        for (const auto& c : pointCands) {
            float invAttenDistSq = 0.0f;
            float attenConst = 0.0f;
            ComputeFablePointLightAtten(c.innerR, c.outerR, invAttenDistSq, attenConst);
            ScenePointLightCPU cpu;
            cpu.posDX = c.posDX;
            cpu.outerR = c.outerR;
            cpu.outerRSq = c.outerR * c.outerR;
            cpu.gpu.posInvAtten = { c.posDX.x, c.posDX.y, c.posDX.z, invAttenDistSq };
            cpu.gpu.colAttenC   = { c.col[0], c.col[1], c.col[2], attenConst };
            outGrid.lights.push_back(cpu);
        }
        outCB.lightHeader.x = static_cast<float>(outGrid.lights.size());
        outCB.lightHeader.y = env.spotlightShadowMode ? 1.0f : 0.0f;
        outCB.lightHeader.z = primarySpotActive ? 1.0f : 0.0f;
        activeLightCount_ = static_cast<uint32_t>(outGrid.lights.size() + (primarySpotActive ? 1 : 0));
    }

    void SetAllSectionsEnabled(bool enabled) {
        for (auto& s : sections_) s.enabled = enabled;
    }

    void SetBaseSectionOnly() {
        for (auto& s : sections_) {
            s.enabled = (s.name == "NULL");
        }
    }

    bool BuildForMaps(
        const std::vector<ObjectMapInput>& maps,
        TerrainAssets* assets,
        const ObjectDefManager* objDefs,
        const std::vector<PreservedTngData>* preservedDirtyTngs = nullptr)
    {
        ClearInstances();
        if (!assets || !assets->meshesLoaded || !objDefs || !objDefs->loaded) return false;
        if (maps.empty() || !g_pd3dDevice) return false;
        if (!EnsureInitialized()) return false;

        lastAssets_ = assets;
        lastObjDefs_ = objDefs;

        auto toLowerPath = [](std::string s) {
            for (char& ch : s) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
            return s;
        };

        for (const auto& m : maps) {
            if (m.tngPath.empty()) continue;
            int mapIdx = static_cast<int>(tngFiles_.size());

            const PreservedTngData* preservedMatch = nullptr;
            if (preservedDirtyTngs && !preservedDirtyTngs->empty()) {
                std::string mLow = toLowerPath(m.tngPath);
                for (const auto& pd : *preservedDirtyTngs) {
                    if (toLowerPath(pd.meta.tngPath) == mLow) {
                        preservedMatch = &pd;
                        break;
                    }
                }
            }

            if (preservedMatch) {
                LoadedTngFile meta = preservedMatch->meta;
                meta.tngPath = m.tngPath;
                meta.mapUID = m.mapUID;
                meta.baseX = m.baseX;
                meta.baseZ = m.baseZ;
                meta.stepX = m.stepX;
                meta.stepZ = m.stepZ;
                meta.dirty = true;
                size_t before = tngRecords_.size();
                tngFiles_.push_back(std::move(meta));
                const auto& fm = tngFiles_.back();
                for (auto rec : preservedMatch->records) {
                    rec.mapIndex = mapIdx;
                    tngRecords_.push_back(std::move(rec));
                }
                for (size_t ri = before; ri < tngRecords_.size(); ++ri) {
                    parsedThingCount_++;
                    SceneThing th;
                    BuildSceneThingFromRecord(tngRecords_[ri], fm, *objDefs, th);
                    if (th.sectionIndex >= 0 && th.sectionIndex < static_cast<int>(sections_.size())) {
                        if (th.isMarker) sections_[th.sectionIndex].markerCount++;
                        else if (th.isCreature) sections_[th.sectionIndex].creatureCount++;
                        else sections_[th.sectionIndex].objectCount++;
                    }
                    things_.push_back(std::move(th));
                }
                continue;
            }

            LoadedTngFile meta;
            meta.mapUID = m.mapUID;
            meta.baseX = m.baseX;
            meta.baseZ = m.baseZ;
            meta.stepX = m.stepX;
            meta.stepZ = m.stepZ;
            size_t before = tngRecords_.size();
            if (ParseTngFileFull(m.tngPath, mapIdx, meta, tngRecords_)) {
                tngFiles_.push_back(std::move(meta));
                const auto& fm = tngFiles_.back();
                for (size_t ri = before; ri < tngRecords_.size(); ++ri) {
                    parsedThingCount_++;
                    SceneThing th;
                    BuildSceneThingFromRecord(tngRecords_[ri], fm, *objDefs, th);
                    if (th.sectionIndex >= 0 && th.sectionIndex < static_cast<int>(sections_.size())) {
                        if (th.isMarker) sections_[th.sectionIndex].markerCount++;
                        else if (th.isCreature) sections_[th.sectionIndex].creatureCount++;
                        else sections_[th.sectionIndex].objectCount++;
                    }
                    things_.push_back(std::move(th));
                }
            }
        }

        // Sort sections: "NULL" (Base Map) first, then quest sections alphabetically, remapping indices
        std::vector<int> order(sections_.size());
        for (size_t i = 0; i < sections_.size(); ++i) order[i] = static_cast<int>(i);
        std::sort(order.begin(), order.end(), [&](int a, int b) {
            if (sections_[a].name == "NULL") return true;
            if (sections_[b].name == "NULL") return false;
            return sections_[a].name < sections_[b].name;
        });
        std::vector<SectionInfo> sortedSections;
        sortedSections.reserve(sections_.size());
        std::vector<int> oldToNew(sections_.size(), 0);
        for (size_t newIdx = 0; newIdx < order.size(); ++newIdx) {
            oldToNew[order[newIdx]] = static_cast<int>(newIdx);
            sortedSections.push_back(std::move(sections_[order[newIdx]]));
        }
        sections_ = std::move(sortedSections);
        sectionIndexMap_.clear();
        for (size_t i = 0; i < sections_.size(); ++i) {
            sectionIndexMap_[sections_[i].name] = static_cast<int>(i);
        }
        for (auto& th : things_) {
            if (th.sectionIndex >= 0 && th.sectionIndex < static_cast<int>(oldToNew.size())) {
                th.sectionIndex = oldToNew[th.sectionIndex];
            }
        }

        return RebuildDrawGroupsFromThings();
    }

    bool RebuildDrawGroupsFromThings() {
        ReleaseDrawGroupsOnly();
        if (!lastAssets_ || !lastObjDefs_ || !g_pd3dDevice) return false;

        for (int thingIdx = 0; thingIdx < static_cast<int>(things_.size()); ++thingIdx) {
            EmitThingIntoParts(thingIdx);
        }
        return true;
    }

    // Ultra-fast single-thing update for zero-stutter gizmo dragging (<0.02ms vs full region rebuild!)
    void UpdateSingleThingTransform(int thingIdx, bool notifyParticles = true) {
        if (thingIdx < 0 || thingIdx >= static_cast<int>(things_.size())) return;
        if (!lastAssets_ || !lastObjDefs_) return;

        // Keep lossless TngThingRecord synced with gizmo transform changes
        if (thingIdx < static_cast<int>(tngRecords_.size())) {
            auto& rec = tngRecords_[thingIdx];
            const auto& th = things_[thingIdx];
            if (rec.mapIndex >= 0 && rec.mapIndex < static_cast<int>(tngFiles_.size())) {
                const auto& fm = tngFiles_[rec.mapIndex];
                float sx = (std::fabs(fm.stepX) > 1e-5f) ? fm.stepX : 1.0f;
                float sz = (std::fabs(fm.stepZ) > 1e-5f) ? fm.stepZ : 1.0f;
                rec.posFable = { (th.worldPos.x - fm.baseX) / sx, (th.worldPos.z - fm.baseZ) / sz, th.worldPos.y };
                rec.fwdFable = th.fwd;
                rec.upFable = th.up;
                if (std::fabs(th.thingScale - 1.0f) > 1e-4f || rec.hasObjectScale) {
                    rec.hasObjectScale = true;
                    rec.objectScale = th.thingScale;
                }
                tngFiles_[rec.mapIndex].dirty = true;
            }
        }

        // Erase only parts belonging to thingIdx
        pickableParts_.erase(
            std::remove_if(pickableParts_.begin(), pickableParts_.end(),
                [&](const PickablePart& p) { return p.thingIndex == thingIdx; }),
            pickableParts_.end());
        size_t oldPartSpawns = particleSpawns_.size();
        particleSpawns_.erase(
            std::remove_if(particleSpawns_.begin(), particleSpawns_.end(),
                [&](const WorldParticleEmitterSpawn& s) { return s.thingIndex == thingIdx; }),
            particleSpawns_.end());
        bool hadThingParticles = (particleSpawns_.size() != oldPartSpawns);
        size_t beforeEmitSpawns = particleSpawns_.size();

        EmitThingIntoParts(thingIdx);
        bool emittedThingParticles = (particleSpawns_.size() != beforeEmitSpawns);
        if (notifyParticles && (hadThingParticles || emittedThingParticles)) {
            particleSpawnsVersion_++;
        }
    }

    // Zero-allocation runtime transform update for cutscene playback: updates things_, tngRecords_,
    // and existing pickableParts_ matrices/AABBs in-place WITHOUT marking .tng files dirty!
    void UpdateThingTransformFast(
        int thingIdx,
        const DirectX::XMFLOAT3* optWorldPosDX,
        const DirectX::XMFLOAT3* optFwdFable,
        const DirectX::XMFLOAT3* optUpFable)
    {
        if (thingIdx < 0 || thingIdx >= static_cast<int>(things_.size())) return;
        auto& th = things_[thingIdx];
        if (optWorldPosDX) th.worldPos = *optWorldPosDX;
        if (optFwdFable)   th.fwd = *optFwdFable;
        if (optUpFable)    th.up = *optUpFable;

        if (thingIdx < static_cast<int>(tngRecords_.size())) {
            auto& rec = tngRecords_[thingIdx];
            if (rec.mapIndex >= 0 && rec.mapIndex < static_cast<int>(tngFiles_.size())) {
                const auto& fm = tngFiles_[rec.mapIndex];
                float sx = (std::fabs(fm.stepX) > 1e-5f) ? fm.stepX : 1.0f;
                float sz = (std::fabs(fm.stepZ) > 1e-5f) ? fm.stepZ : 1.0f;
                rec.posFable = { (th.worldPos.x - fm.baseX) / sx, (th.worldPos.z - fm.baseZ) / sz, th.worldPos.y };
            }
            rec.fwdFable = th.fwd;
            rec.upFable = th.up;
        }

        // Check if any part uses child generators/autoEntities; if so fall back cleanly preserving dirty flag
        bool hasChildGen = false;
        for (const auto& p : pickableParts_) {
            if (p.thingIndex == thingIdx && p.mesh && (!p.mesh->generators.empty() || !p.mesh->autoEntities.empty())) {
                hasChildGen = true;
                break;
            }
        }
        if (hasChildGen) {
            bool wasDirty = false;
            int mi = (thingIdx < static_cast<int>(tngRecords_.size())) ? tngRecords_[thingIdx].mapIndex : -1;
            if (mi >= 0 && mi < static_cast<int>(tngFiles_.size())) wasDirty = tngFiles_[mi].dirty;
            UpdateSingleThingTransform(thingIdx, false);
            if (mi >= 0 && mi < static_cast<int>(tngFiles_.size())) tngFiles_[mi].dirty = wasDirty;
            return;
        }

        float s = std::clamp(th.thingScale * th.renderSizeX * 0.01f, 0.0001f, 5.0f);
        FableMat3x4 parentWorld = BuildFableObjectMatrix(
            { th.worldPos.x, th.worldPos.z, th.worldPos.y },
            { th.fwd.x, th.fwd.y, th.fwd.z },
            { th.up.x, th.up.y, th.up.z },
            s);
        ObjectInstanceGPU inst = parentWorld.ToInstanceGPU(th.selfIllumBoost);

        for (auto& pp : pickableParts_) {
            if (pp.thingIndex != thingIdx || !pp.mesh) continue;
            pp.inst = inst;
            float xs[2] = { pp.mesh->localMin.x, pp.mesh->localMax.x };
            float ys[2] = { pp.mesh->localMin.y, pp.mesh->localMax.y };
            float zs[2] = { pp.mesh->localMin.z, pp.mesh->localMax.z };
            pp.worldMin = {  1e9f,  1e9f,  1e9f };
            pp.worldMax = { -1e9f, -1e9f, -1e9f };
            for (int ix = 0; ix < 2; ++ix) {
                for (int iy = 0; iy < 2; ++iy) {
                    for (int iz = 0; iz < 2; ++iz) {
                        float wx = inst.row0.x * xs[ix] + inst.row0.y * ys[iy] + inst.row0.z * zs[iz] + inst.row0.w;
                        float wy = inst.row1.x * xs[ix] + inst.row1.y * ys[iy] + inst.row1.z * zs[iz] + inst.row1.w;
                        float wz = inst.row2.x * xs[ix] + inst.row2.y * ys[iy] + inst.row2.z * zs[iz] + inst.row2.w;
                        pp.worldMin.x = (std::min)(pp.worldMin.x, wx);
                        pp.worldMin.y = (std::min)(pp.worldMin.y, wy);
                        pp.worldMin.z = (std::min)(pp.worldMin.z, wz);
                        pp.worldMax.x = (std::max)(pp.worldMax.x, wx);
                        pp.worldMax.y = (std::max)(pp.worldMax.y, wy);
                        pp.worldMax.z = (std::max)(pp.worldMax.z, wz);
                    }
                }
            }
            float ex = (pp.worldMax.x - pp.worldMin.x) * 0.5f;
            float ey = (pp.worldMax.y - pp.worldMin.y) * 0.5f;
            float ez = (pp.worldMax.z - pp.worldMin.z) * 0.5f;
            pp.boundingRadius = std::sqrt(ex * ex + ey * ey + ez * ez);
        }
    }

    // Per-frame Frustum Culling + RenderFadeDistance Culling + Native Fable Mesh LOD Bucketing + Dynamic Instance VB Upload
    void PrepareFrame(
        const FrustumCuller& frustum,
        const DirectX::XMFLOAT3& camPos,
        bool drawObjects,
        bool drawCreatures,
        bool drawMarkers,
        int selectedThingIdx,
        float lodDistanceScale,
        bool enableMeshLOD,
        bool enableFrustumCull,
        const FableLightSpatialGrid* lightGrid)
    {
        frameDraws_.clear();
        transparentDraws_.clear();
        visibleInstances_ = 0;
        culledInstances_ = 0;
        lod0Instances_ = 0;
        lodReducedInstances_ = 0;

        if (pickableParts_.empty() || (!drawObjects && !drawCreatures && !drawMarkers) || !g_pd3dDeviceContext || !EnsureInitialized()) {
            return;
        }

        struct PendingTrans {
            const GPUMeshLOD* lodMesh;
            ID3D11Buffer* vbOverride;
            size_t submeshIdx;
            EGroupKind kind;
            bool nearLight;
            float distSq;
            ObjectInstanceGPU inst;
        };
        std::vector<PendingTrans> pendingTrans;

        struct BucketKey {
            const GPUMeshResource* mesh;
            int lodIdx;
            EGroupKind kind;
            bool nearLight;
            ID3D11Buffer* vbOverride;
            bool operator==(const BucketKey& o) const {
                return mesh == o.mesh && lodIdx == o.lodIdx && kind == o.kind && nearLight == o.nearLight && vbOverride == o.vbOverride;
            }
        };
        struct BucketKeyHash {
            size_t operator()(const BucketKey& k) const {
                size_t h = reinterpret_cast<uintptr_t>(k.mesh);
                h ^= static_cast<size_t>(k.lodIdx) * 0x9E3779B9u + (h << 6) + (h >> 2);
                h ^= static_cast<size_t>(k.kind) * 0x85EBCA6Bu + (h << 6) + (h >> 2);
                h ^= static_cast<size_t>(k.nearLight ? 1 : 0) * 0xC2B2AE35u;
                h ^= reinterpret_cast<uintptr_t>(k.vbOverride);
                return h;
            }
        };
        struct BucketData {
            std::vector<ObjectInstanceGPU> instances;
        };

        std::unordered_map<BucketKey, BucketData, BucketKeyHash> buckets;
        buckets.reserve(256);

        float lodScale = (std::max)(0.25f, lodDistanceScale);
        const bool hasAnySceneLights = lightGrid && (!lightGrid->lights.empty() || lightGrid->HasPrimarySpot());

        for (const auto& part : pickableParts_) {
            if (!part.mesh || part.mesh->lodCount <= 0) continue;
            if (part.sectionIndex >= 0 && part.sectionIndex < static_cast<int>(sections_.size()) &&
                !sections_[part.sectionIndex].enabled) continue;
            if (part.kind == EGroupKind::Marker && !drawMarkers) continue;
            if (part.kind == EGroupKind::Creature && !drawCreatures) continue;
            if (part.kind == EGroupKind::Object && !drawObjects) continue;

            // Distance from camera to tight world AABB
            float cx = std::clamp(camPos.x, part.worldMin.x, part.worldMax.x);
            float cy = std::clamp(camPos.y, part.worldMin.y, part.worldMax.y);
            float cz = std::clamp(camPos.z, part.worldMin.z, part.worldMax.z);
            float dx = camPos.x - cx, dy = camPos.y - cy, dz = camPos.z - cz;
            float distSq = dx * dx + dy * dy + dz * dz;

            if (!hiddenThingIndices_.empty() && hiddenThingIndices_.count(part.thingIndex)) {
                culledInstances_++;
                continue;
            }
            bool isSelected = (part.thingIndex == selectedThingIdx);

            // 1. Frustum & RenderFadeDistance culling (never cull selected object!)
            float stippleFade = 1.0f;
            if (!thingAlphaOverrides_.empty()) {
                auto ait = thingAlphaOverrides_.find(part.thingIndex);
                if (ait != thingAlphaOverrides_.end()) {
                    stippleFade *= ait->second;
                    if (stippleFade <= 0.002f) {
                        culledInstances_++;
                        continue;
                    }
                }
            }
            if (enableFrustumCull && !isSelected) {
                float maxFade = part.fadeDistance * lodScale;
                if (distSq > maxFade * maxFade || !frustum.TestAABB(part.worldMin, part.worldMax)) {
                    culledInstances_++;
                    continue;
                }
                float fadeBegin = maxFade * 0.85f;
                if (distSq > fadeBegin * fadeBegin) {
                    float d = std::sqrt(distSq);
                    stippleFade *= std::clamp((maxFade - d) / (std::max)(0.5f, maxFade - fadeBegin), 0.0f, 1.0f);
                }
            }

            // 2. Native Fable Mesh LOD selection (LOD 0..3 from graphics.big)
            int lodIdx = 0;
            ID3D11Buffer* vbOv = nullptr;
            if (activeAnimThings_.count(part.thingIndex)) {
                auto oit = animOverrideVBs_.find(AnimVBKey{ part.thingIndex, part.mesh });
                if (oit != animOverrideVBs_.end() && oit->second) vbOv = oit->second;
            }
            if (enableMeshLOD && !isSelected && !vbOv && part.mesh->lodCount > 1) {
                float dist = std::sqrt(distSq);
                float r = (std::max)(1.5f, part.boundingRadius);
                if (part.mesh->lodCount >= 4 && dist > (std::max)(190.0f, r * 18.0f) * lodScale) lodIdx = 3;
                else if (part.mesh->lodCount >= 3 && dist > (std::max)(100.0f, r * 10.0f) * lodScale) lodIdx = 2;
                else if (dist > (std::max)(45.0f, r * 5.0f) * lodScale) lodIdx = 1;
                if (lodIdx >= part.mesh->lodCount) lodIdx = part.mesh->lodCount - 1;
            }

            // 3. Exact retail Fable per-object 5-light selection (CEngineLightingManager::GetLightsInSphere + ClippingScore)
            ObjectInstanceGPU instWithFade = part.inst;
            instWithFade.extra.y = stippleFade;
            bool instNearLight = false;
            if (hasAnySceneLights) {
                DirectX::XMFLOAT3 sc = {
                    (part.worldMin.x + part.worldMax.x) * 0.5f,
                    (part.worldMin.y + part.worldMax.y) * 0.5f,
                    (part.worldMin.z + part.worldMax.z) * 0.5f
                };
                float hx = (part.worldMax.x - part.worldMin.x) * 0.5f;
                float hy = (part.worldMax.y - part.worldMin.y) * 0.5f;
                float hz = (part.worldMax.z - part.worldMin.z) * 0.5f;
                float sr = std::sqrt(hx * hx + hy * hy + hz * hz);
                uint32_t topIds[kMaxLightsPerSurface] = {};
                uint32_t lCount = lightGrid->QueryTop5ForSphere(sc, sr, topIds);
                instWithFade.lightIds0 = { topIds[0], topIds[1], topIds[2], topIds[3] };
                instWithFade.lightIds1 = { topIds[4], lCount, 0u, 0u };
                instNearLight = (lCount > 0u) || lightGrid->TouchesPrimarySpotSphere(sc, sr);
            }
            else {
                instWithFade.lightIds0 = { 0u, 0u, 0u, 0u };
                instWithFade.lightIds1 = { 0u, 0u, 0u, 0u };
            }

            if (lodIdx == 0) lod0Instances_++;
            else lodReducedInstances_++;
            visibleInstances_++;

            auto& b = buckets[{ part.mesh, lodIdx, part.kind, instNearLight, vbOv }];
            b.instances.push_back(instWithFade);

            // Collect semi-transparent submeshes individually for back-to-front sorting
            const GPUMeshLOD& lodRef = part.mesh->lods[lodIdx];
            if (lodRef.vb && lodRef.ib) {
                float px = (part.worldMin.x + part.worldMax.x) * 0.5f;
                float py = (part.worldMin.y + part.worldMax.y) * 0.5f;
                float pz = (part.worldMin.z + part.worldMax.z) * 0.5f;
                float tdx = px - camPos.x, tdy = py - camPos.y, tdz = pz - camPos.z;
                float centerDistSq = tdx * tdx + tdy * tdy + tdz * tdz;
                for (size_t si = 0; si < lodRef.submeshes.size(); ++si) {
                    const auto& sub = lodRef.submeshes[si];
                    if (sub.indexCount > 0 && sub.isTransparent) {
                        pendingTrans.push_back({ &lodRef, vbOv, si, part.kind, instNearLight, centerDistSq, instWithFade });
                    }
                }
            }
        }

        if (visibleInstances_ == 0) return;

        // Sort transparent draws back-to-front so closer alpha textures always blend over farther ones
        if (pendingTrans.size() > 1) {
            std::sort(pendingTrans.begin(), pendingTrans.end(), [](const PendingTrans& a, const PendingTrans& b) {
                return a.distSq > b.distSq;
            });
        }

        // Ensure persistent dynamic instance VB has enough capacity (opaque + sorted transparent)
        const uint32_t totalSlots = visibleInstances_ + static_cast<uint32_t>(pendingTrans.size());
        if (!frameInstanceVB_ || frameInstanceCap_ < totalSlots) {
            if (frameInstanceVB_) { frameInstanceVB_->Release(); frameInstanceVB_ = nullptr; }
            frameInstanceCap_ = (std::max)(totalSlots + totalSlots / 4 + 256u, 1024u);
            D3D11_BUFFER_DESC ibd = {};
            ibd.ByteWidth = static_cast<UINT>(frameInstanceCap_ * sizeof(ObjectInstanceGPU));
            ibd.Usage = D3D11_USAGE_DYNAMIC;
            ibd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
            ibd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
            if (FAILED(g_pd3dDevice->CreateBuffer(&ibd, nullptr, &frameInstanceVB_))) {
                frameInstanceCap_ = 0;
                return;
            }
        }

        // Single MAP_WRITE_DISCARD upload for the entire frame
        D3D11_MAPPED_SUBRESOURCE mapped = {};
        if (FAILED(g_pd3dDeviceContext->Map(frameInstanceVB_, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) return;
        auto* dst = reinterpret_cast<ObjectInstanceGPU*>(mapped.pData);

        UINT cursor = 0;
        frameDraws_.reserve(buckets.size());
        for (const auto& kv : buckets) {
            const auto& b = kv.second;
            if (b.instances.empty()) continue;
            const GPUMeshLOD* lodMesh = &kv.first.mesh->lods[kv.first.lodIdx];
            if (!lodMesh->vb || !lodMesh->ib || lodMesh->submeshes.empty()) continue;

            std::memcpy(dst + cursor, b.instances.data(), b.instances.size() * sizeof(ObjectInstanceGPU));

            FrameDrawCall dc;
            dc.lodMesh = lodMesh;
            dc.vbOverride = kv.first.vbOverride;
            dc.startInstance = cursor;
            dc.instanceCount = static_cast<UINT>(b.instances.size());
            dc.kind = kv.first.kind;
            dc.receivesLights = kv.first.nearLight;
            frameDraws_.push_back(dc);

            cursor += dc.instanceCount;
        }

        transparentDraws_.reserve(pendingTrans.size());
        for (const auto& pt : pendingTrans) {
            dst[cursor] = pt.inst;
            TransparentDrawItem td;
            td.lodMesh = pt.lodMesh;
            td.vbOverride = pt.vbOverride;
            td.submeshIdx = pt.submeshIdx;
            td.startInstance = cursor;
            td.kind = pt.kind;
            td.receivesLights = pt.nearLight;
            transparentDraws_.push_back(td);
            ++cursor;
        }
        g_pd3dDeviceContext->Unmap(frameInstanceVB_, 0);
    }

    void SetShadowContext(bool enabled, const DirectX::XMMATRIX& lightVP, float texelSize, float fadeStart, float fadeEnd) {
        shadowsEnabled_ = enabled;
        shadowLightVP_ = lightVP;
        shadowTexelSize_ = texelSize;
        shadowFadeStart_ = fadeStart;
        shadowFadeEnd_ = fadeEnd;
    }

    // Depth-only shadow caster pass — NO camera frustum culling, driven strictly by shadow render distance!
    void RenderShadowDepth(
        const DirectX::XMMATRIX& lightVPTransposed,
        const DirectX::XMFLOAT3& camPos,
        float maxShadowDist,
        bool drawObjects,
        bool drawCreatures)
    {
        if (!g_pd3dDeviceContext || !vs_ || !cb_ || pickableParts_.empty() || (!drawObjects && !drawCreatures)) return;

        struct ShadowBucketKey {
            const GPUMeshResource* mesh;
            ID3D11Buffer* vbOverride;
            bool operator==(const ShadowBucketKey& o) const { return mesh == o.mesh && vbOverride == o.vbOverride; }
        };
        struct ShadowBucketHash {
            size_t operator()(const ShadowBucketKey& k) const {
                return reinterpret_cast<uintptr_t>(k.mesh) ^ (reinterpret_cast<uintptr_t>(k.vbOverride) << 1);
            }
        };
        std::unordered_map<ShadowBucketKey, std::vector<ObjectInstanceGPU>, ShadowBucketHash> sBuckets;
        sBuckets.reserve(128);
        float maxDistSq = maxShadowDist * maxShadowDist;
        uint32_t totalShadowInst = 0;

        for (const auto& part : pickableParts_) {
            if (!part.mesh || part.mesh->lodCount <= 0) continue;
            if (part.kind == EGroupKind::Marker) continue;
            if (part.kind == EGroupKind::Creature && !drawCreatures) continue;
            if (part.kind == EGroupKind::Object && !drawObjects) continue;
            if (part.sectionIndex >= 0 && part.sectionIndex < static_cast<int>(sections_.size()) &&
                !sections_[part.sectionIndex].enabled) continue;
            if (!hiddenThingIndices_.empty() && hiddenThingIndices_.count(part.thingIndex)) continue;
            if (!thingAlphaOverrides_.empty()) {
                auto ait = thingAlphaOverrides_.find(part.thingIndex);
                if (ait != thingAlphaOverrides_.end() && ait->second <= 0.05f) continue;
            }

            // Distance-only check against the Shadow Distance slider (no frustum culling!)
            float cx = std::clamp(camPos.x, part.worldMin.x, part.worldMax.x);
            float cy = std::clamp(camPos.y, part.worldMin.y, part.worldMax.y);
            float cz = std::clamp(camPos.z, part.worldMin.z, part.worldMax.z);
            float dx = camPos.x - cx, dy = camPos.y - cy, dz = camPos.z - cz;
            if (dx * dx + dy * dy + dz * dz > maxDistSq) continue;

            ID3D11Buffer* vbOv = nullptr;
            if (activeAnimThings_.count(part.thingIndex)) {
                auto oit = animOverrideVBs_.find(AnimVBKey{ part.thingIndex, part.mesh });
                if (oit != animOverrideVBs_.end() && oit->second) vbOv = oit->second;
            }
            sBuckets[{ part.mesh, vbOv }].push_back(part.inst);
            totalShadowInst++;
        }
        if (totalShadowInst == 0) return;

        if (!shadowInstanceVB_ || shadowInstanceCap_ < totalShadowInst) {
            if (shadowInstanceVB_) { shadowInstanceVB_->Release(); shadowInstanceVB_ = nullptr; }
            shadowInstanceCap_ = (std::max)(totalShadowInst + totalShadowInst / 4 + 256u, 1024u);
            D3D11_BUFFER_DESC ibd = {};
            ibd.ByteWidth = static_cast<UINT>(shadowInstanceCap_ * sizeof(ObjectInstanceGPU));
            ibd.Usage = D3D11_USAGE_DYNAMIC;
            ibd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
            ibd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
            if (FAILED(g_pd3dDevice->CreateBuffer(&ibd, nullptr, &shadowInstanceVB_))) {
                shadowInstanceCap_ = 0;
                return;
            }
        }

        D3D11_MAPPED_SUBRESOURCE mapped = {};
        if (FAILED(g_pd3dDeviceContext->Map(shadowInstanceVB_, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) return;
        auto* dst = reinterpret_cast<ObjectInstanceGPU*>(mapped.pData);
        struct SDraw { const GPUMeshLOD* lod; ID3D11Buffer* vbOv; UINT start; UINT count; };
        std::vector<SDraw> sDraws;
        sDraws.reserve(sBuckets.size());
        UINT cursor = 0;
        for (const auto& kv : sBuckets) {
            const GPUMeshLOD* lod0 = &kv.first.mesh->lods[0];
            if (!lod0->vb || !lod0->ib || lod0->submeshes.empty() || kv.second.empty()) continue;
            std::memcpy(dst + cursor, kv.second.data(), kv.second.size() * sizeof(ObjectInstanceGPU));
            sDraws.push_back({ lod0, kv.first.vbOverride, cursor, static_cast<UINT>(kv.second.size()) });
            cursor += static_cast<UINT>(kv.second.size());
        }
        g_pd3dDeviceContext->Unmap(shadowInstanceVB_, 0);

        g_pd3dDeviceContext->IASetInputLayout(layout_);
        g_pd3dDeviceContext->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        g_pd3dDeviceContext->VSSetShader(vs_, nullptr, 0);
        g_pd3dDeviceContext->VSSetConstantBuffers(0, 1, &cb_);
        g_pd3dDeviceContext->PSSetConstantBuffers(0, 1, &cb_);
        g_pd3dDeviceContext->PSSetSamplers(0, 1, &sampler_);
        bool lastAlpha = false;
        g_pd3dDeviceContext->PSSetShader(nullptr, nullptr, 0);

        auto writeShadowCB = [&](bool alphaTest, bool hasTex) {
            D3D11_MAPPED_SUBRESOURCE m = {};
            if (SUCCEEDED(g_pd3dDeviceContext->Map(cb_, 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) {
                auto* cb = reinterpret_cast<ObjectCB*>(m.pData);
                std::memset(cb, 0, sizeof(ObjectCB));
                cb->viewProj = lightVPTransposed;
                cb->fogColor = { 0.0f, 0.0f, 0.0f, alphaTest ? 1.0f : 0.0f };
                cb->matParams = { 0.0f, hasTex ? 1.0f : 0.0f, 0.0f, 1.0f };
                g_pd3dDeviceContext->Unmap(cb_, 0);
            }
        };
        writeShadowCB(false, false);

        for (const auto& dc : sDraws) {
            ID3D11Buffer* vbs[2] = { dc.vbOv ? dc.vbOv : dc.lod->vb, shadowInstanceVB_ };
            UINT strides[2] = { sizeof(ObjectVertex), sizeof(ObjectInstanceGPU) };
            UINT offsets[2] = { 0, 0 };
            g_pd3dDeviceContext->IASetVertexBuffers(0, 2, vbs, strides, offsets);
            g_pd3dDeviceContext->IASetIndexBuffer(dc.lod->ib, DXGI_FORMAT_R32_UINT, 0);
            for (const auto& sub : dc.lod->submeshes) {
                if (sub.indexCount == 0 || sub.isTransparent) continue;
                bool needAlpha = sub.alphaTest && sub.diffuseSRV != nullptr;
                if (needAlpha != lastAlpha) {
                    g_pd3dDeviceContext->PSSetShader(needAlpha ? outlinePS_ : nullptr, nullptr, 0);
                    writeShadowCB(needAlpha, needAlpha);
                    lastAlpha = needAlpha;
                }
                if (needAlpha) {
                    g_pd3dDeviceContext->PSSetShaderResources(0, 1, &sub.diffuseSRV);
                }
                g_pd3dDeviceContext->DrawIndexedInstanced(sub.indexCount, dc.count, sub.indexStart, 0, dc.start);
            }
        }
        ID3D11ShaderResourceView* nullSRV = nullptr;
        g_pd3dDeviceContext->PSSetShaderResources(0, 1, &nullSRV);
        g_pd3dDeviceContext->PSSetShader(nullptr, nullptr, 0);
    }

    void Render(
        const DirectX::XMMATRIX& vpMatTransposed,
        const DirectX::XMFLOAT3& camPos,
        const DirectX::XMFLOAT3& camForward,
        const EvaluatedEnvironment& env,
        bool drawObjects = true,
        bool drawCreatures = true,
        bool drawMarkers = true,
        bool transparentPass = false,
        ID3D11Buffer* lightCB = nullptr,
        ID3D11ShaderResourceView* sceneLightsSRV = nullptr)
    {
        if (frameDraws_.empty() || !frameInstanceVB_ || (!drawObjects && !drawCreatures && !drawMarkers) || !g_pd3dDeviceContext || !EnsureInitialized()) return;

        g_pd3dDeviceContext->IASetInputLayout(layout_);
        g_pd3dDeviceContext->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        g_pd3dDeviceContext->VSSetShader(vs_, nullptr, 0);
        g_pd3dDeviceContext->PSSetShader(ps_, nullptr, 0);
        g_pd3dDeviceContext->VSSetConstantBuffers(0, 1, &cb_);
        g_pd3dDeviceContext->PSSetConstantBuffers(0, 1, &cb_);
        if (lightCB) {
            g_pd3dDeviceContext->PSSetConstantBuffers(2, 1, &lightCB);
        }
        g_pd3dDeviceContext->PSSetShaderResources(9, 1, &sceneLightsSRV);
        ID3D11ShaderResourceView* stippleSRV = FableStippleTexture::Instance().GetSRV();
        ID3D11SamplerState* stippleSamp = FableStippleTexture::Instance().GetSampler();
        g_pd3dDeviceContext->PSSetSamplers(0, 1, &sampler_);
        g_pd3dDeviceContext->PSSetSamplers(1, 1, &stippleSamp);
        g_pd3dDeviceContext->PSSetShaderResources(1, 1, &stippleSRV);

        // Orthonormal camera right/up for exact Fable sphere-map reflection UVs (26_VSHADER_STATIC_ENV)
        Vec3 cFwd = Normalize({ camForward.x, camForward.y, camForward.z }, { 0.0f, 0.0f, 1.0f });
        Vec3 worldUp = (std::fabs(cFwd.y) > 0.98f) ? Vec3{ 0.0f, 0.0f, 1.0f } : Vec3{ 0.0f, 1.0f, 0.0f };
        Vec3 cRight = Normalize(Cross(worldUp, cFwd), { 1.0f, 0.0f, 0.0f });
        Vec3 cUp = Normalize(Cross(cFwd, cRight), { 0.0f, 1.0f, 0.0f });

        ID3D11RasterizerState* boundRS = nullptr;
        auto bindCullForSub = [&](bool twoSided) {
            ID3D11RasterizerState* wantRS = (twoSided || !rsCullBack_) ? rs_ : rsCullBack_;
            if (wantRS != boundRS) {
                g_pd3dDeviceContext->RSSetState(wantRS);
                boundRS = wantRS;
            }
        };
        bindCullForSub(true);
        if (transparentPass) {
            g_pd3dDeviceContext->OMSetDepthStencilState(dsReadOnly_, 0);
            float blendFactor[4] = { 0, 0, 0, 0 };
            g_pd3dDeviceContext->OMSetBlendState(blendAlpha_, blendFactor, 0xFFFFFFFF);

            // Draw back-to-front sorted transparent submeshes individually (fixes window-behind-window sorting!)
            const GPUMeshLOD* lastLod = nullptr;
            ID3D11Buffer* lastVB = nullptr;
            for (const auto& td : transparentDraws_) {
                if (!td.lodMesh || td.submeshIdx >= td.lodMesh->submeshes.size()) continue;
                if (td.kind == EGroupKind::Marker && !drawMarkers) continue;
                if (td.kind == EGroupKind::Creature && !drawCreatures) continue;
                if (td.kind == EGroupKind::Object && !drawObjects) continue;

                ID3D11Buffer* curVB = td.vbOverride ? td.vbOverride : td.lodMesh->vb;
                if (td.lodMesh != lastLod || curVB != lastVB) {
                    ID3D11Buffer* vbs[2] = { curVB, frameInstanceVB_ };
                    UINT strides[2] = { sizeof(ObjectVertex), sizeof(ObjectInstanceGPU) };
                    UINT offsets[2] = { 0, 0 };
                    g_pd3dDeviceContext->IASetVertexBuffers(0, 2, vbs, strides, offsets);
                    g_pd3dDeviceContext->IASetIndexBuffer(td.lodMesh->ib, DXGI_FORMAT_R32_UINT, 0);
                    lastLod = td.lodMesh;
                    lastVB = curVB;
                }

                const auto& sub = td.lodMesh->submeshes[td.submeshIdx];
                bindCullForSub(true); // Transparent windows/glass stay two-sided for interior visibility
                D3D11_MAPPED_SUBRESOURCE mapped = {};
                if (SUCCEEDED(g_pd3dDeviceContext->Map(cb_, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
                    auto* cb = reinterpret_cast<ObjectCB*>(mapped.pData);
                    cb->viewProj = vpMatTransposed;
                    cb->lightViewProj = shadowLightVP_;
                    cb->lightDir = { env.activeLightDir.x, env.activeLightDir.y, env.activeLightDir.z, shadowTexelSize_ };
                    cb->camPos = { camPos.x, camPos.y, camPos.z, shadowsEnabled_ ? 1.0f : 0.0f };
                    cb->camForward = { camForward.x, camForward.y, camForward.z, 0.0f };
                    cb->fogColor = { env.fogColor.x, env.fogColor.y, env.fogColor.z, sub.alphaTest ? 1.0f : 0.0f };
                    cb->diffuseColor = { env.diffuseColor.x, env.diffuseColor.y, env.diffuseColor.z, env.fogStartZ };
                    cb->ambientColor = { env.ambientColor.x, env.ambientColor.y, env.ambientColor.z, env.fogEndZ };
                    cb->backlightColor = { env.backlightColor.x, env.backlightColor.y, env.backlightColor.z, env.fogAlpha };
                    cb->matParams = { sub.selfIllum, sub.diffuseSRV ? 1.0f : 0.0f, 1.0f, td.receivesLights ? 1.0f : 0.0f };
                    cb->shadowParams = { env.shadowFactor, env.fadedShadowFactor, shadowFadeStart_, shadowFadeEnd_ };
                    cb->reflectionColor = { env.reflectionColor.x, env.reflectionColor.y, env.reflectionColor.z, sub.reflectionSRV ? 1.0f : 0.0f };
                    cb->camRight = { cRight.x, cRight.y, cRight.z, sub.bumpSRV ? 1.0f : 0.0f };
                    cb->camUp = { cUp.x, cUp.y, cUp.z, sub.isTwoSided ? 1.0f : 0.0f };
                    g_pd3dDeviceContext->Unmap(cb_, 0);
                }

                ID3D11ShaderResourceView* matSRVs[4] = { sub.diffuseSRV, stippleSRV, sub.reflectionSRV, sub.bumpSRV };
                g_pd3dDeviceContext->PSSetShaderResources(0, 4, matSRVs);
                g_pd3dDeviceContext->DrawIndexedInstanced(sub.indexCount, 1, sub.indexStart, 0, td.startInstance);
            }

            g_pd3dDeviceContext->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFF);
            g_pd3dDeviceContext->OMSetDepthStencilState(ds_, 0);
            ID3D11ShaderResourceView* nullSRVs[4] = { nullptr, nullptr, nullptr, nullptr };
            g_pd3dDeviceContext->PSSetShaderResources(0, 4, nullSRVs);
            return;
        }
        else {
            g_pd3dDeviceContext->OMSetDepthStencilState(ds_, 0);
            g_pd3dDeviceContext->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFF);
        }

        for (const auto& dc : frameDraws_) {
            if (!dc.lodMesh || dc.instanceCount == 0) continue;
            if (dc.kind == EGroupKind::Marker && !drawMarkers) continue;
            if (dc.kind == EGroupKind::Creature && !drawCreatures) continue;
            if (dc.kind == EGroupKind::Object && !drawObjects) continue;

            bool hasMatchingSub = false;
            for (const auto& sub : dc.lodMesh->submeshes) {
                if (sub.indexCount > 0 && sub.isTransparent == transparentPass) {
                    hasMatchingSub = true;
                    break;
                }
            }
            if (!hasMatchingSub) continue;

            ID3D11Buffer* vbs[2] = { dc.vbOverride ? dc.vbOverride : dc.lodMesh->vb, frameInstanceVB_ };
            UINT strides[2] = { sizeof(ObjectVertex), sizeof(ObjectInstanceGPU) };
            UINT offsets[2] = { 0, 0 };
            g_pd3dDeviceContext->IASetVertexBuffers(0, 2, vbs, strides, offsets);
            g_pd3dDeviceContext->IASetIndexBuffer(dc.lodMesh->ib, DXGI_FORMAT_R32_UINT, 0);

            for (const auto& sub : dc.lodMesh->submeshes) {
                if (sub.indexCount == 0 || sub.isTransparent != transparentPass) continue;

                bindCullForSub(sub.isTwoSided || dc.kind == EGroupKind::Marker);
                D3D11_MAPPED_SUBRESOURCE mapped = {};
                if (SUCCEEDED(g_pd3dDeviceContext->Map(cb_, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
                    auto* cb = reinterpret_cast<ObjectCB*>(mapped.pData);
                    cb->viewProj = vpMatTransposed;
                    cb->lightViewProj = shadowLightVP_;
                    cb->lightDir = { env.activeLightDir.x, env.activeLightDir.y, env.activeLightDir.z, shadowTexelSize_ };
                    cb->camPos = { camPos.x, camPos.y, camPos.z, shadowsEnabled_ ? 1.0f : 0.0f };
                    cb->camForward = { camForward.x, camForward.y, camForward.z, 0.0f };
                    cb->fogColor = { env.fogColor.x, env.fogColor.y, env.fogColor.z, sub.alphaTest ? 1.0f : 0.0f };
                    cb->diffuseColor = { env.diffuseColor.x, env.diffuseColor.y, env.diffuseColor.z, env.fogStartZ };
                    cb->ambientColor = { env.ambientColor.x, env.ambientColor.y, env.ambientColor.z, env.fogEndZ };
                    cb->backlightColor = { env.backlightColor.x, env.backlightColor.y, env.backlightColor.z, env.fogAlpha };
                    cb->matParams = { sub.selfIllum, sub.diffuseSRV ? 1.0f : 0.0f, sub.isTransparent ? 1.0f : 0.0f, dc.receivesLights ? 1.0f : 0.0f };
                    cb->shadowParams = { env.shadowFactor, env.fadedShadowFactor, shadowFadeStart_, shadowFadeEnd_ };
                    cb->reflectionColor = { env.reflectionColor.x, env.reflectionColor.y, env.reflectionColor.z, sub.reflectionSRV ? 1.0f : 0.0f };
                    cb->camRight = { cRight.x, cRight.y, cRight.z, sub.bumpSRV ? 1.0f : 0.0f };
                    cb->camUp = { cUp.x, cUp.y, cUp.z, sub.isTwoSided ? 1.0f : 0.0f };
                    g_pd3dDeviceContext->Unmap(cb_, 0);
                }

                ID3D11ShaderResourceView* matSRVs[4] = { sub.diffuseSRV, stippleSRV, sub.reflectionSRV, sub.bumpSRV };
                g_pd3dDeviceContext->PSSetShaderResources(0, 4, matSRVs);
                g_pd3dDeviceContext->DrawIndexedInstanced(sub.indexCount, dc.instanceCount, sub.indexStart, 0, dc.startInstance);
            }
        }

        if (transparentPass) {
            g_pd3dDeviceContext->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFF);
            g_pd3dDeviceContext->OMSetDepthStencilState(ds_, 0);
        }
        ID3D11ShaderResourceView* nullSRVs[4] = { nullptr, nullptr, nullptr, nullptr };
        g_pd3dDeviceContext->PSSetShaderResources(0, 4, nullSRVs);
    }

private:
    enum class EGroupKind { Object, Creature, Marker };

    // Row-vector 4x3 affine matrix in Fable Z-up space (exact match to FableWin CMatrix3x4)
    struct FableMat3x4 {
        float d[4][3] = {
            { 1.0f, 0.0f, 0.0f },
            { 0.0f, 1.0f, 0.0f },
            { 0.0f, 0.0f, 1.0f },
            { 0.0f, 0.0f, 0.0f }
        };

        static FableMat3x4 FromFlat12(const float m[12]) {
            FableMat3x4 out;
            for (int r = 0; r < 4; ++r) {
                for (int c = 0; c < 3; ++c) out.d[r][c] = m[r * 3 + c];
            }
            return out;
        }

        // Exact CMatrix3x4::SetMultiply(a, b) (row-vector: v' = (v * a) * b)
        static FableMat3x4 Multiply(const FableMat3x4& a, const FableMat3x4& b) {
            FableMat3x4 out;
            for (int i = 0; i < 3; ++i) {
                for (int j = 0; j < 3; ++j) {
                    out.d[i][j] = a.d[i][0] * b.d[0][j] + a.d[i][1] * b.d[1][j] + a.d[i][2] * b.d[2][j];
                }
            }
            for (int j = 0; j < 3; ++j) {
                out.d[3][j] = a.d[3][0] * b.d[0][j] + a.d[3][1] * b.d[1][j] + a.d[3][2] * b.d[2][j] + b.d[3][j];
            }
            return out;
        }

        // Swizzles Fable Z-up (X, Y, Z) -> DX11 Y-up (X, Z, Y) for swizzled local verts (fx, fz, fy)
        ObjectInstanceGPU ToInstanceGPU(float selfIllumBoost) const {
            ObjectInstanceGPU inst;
            inst.row0 = { d[0][0], d[2][0], d[1][0], d[3][0] };
            inst.row1 = { d[0][2], d[2][2], d[1][2], d[3][2] };
            inst.row2 = { d[0][1], d[2][1], d[1][1], d[3][1] };
            inst.extra = { selfIllumBoost, 1.0f, 0.0f, 0.0f };
            return inst;
        }
    };

    struct MeshGeneratorEntry {
        FableMat3x4 transform;
        std::string objectName;
        uint32_t bankIndex = 0;
        bool useLocalOrigin = false;
    };

    // Dummy object with "CREATEOBJECT <def>" or "CREATEBUILDING <def>" (CTCMeshAutomaticEntityCreator)
    struct AutoEntityDummyEntry {
        FableMat3x4 transform;
        std::string defName;
    };

    // Dummy object with "CREATEPARTICLE <name>" (CTCMeshAutomaticEntityCreator)
    struct ParticleDummyEntry {
        FableMat3x4 transform;
        std::string particleName;
    };

    struct NamedDummyEntry {
        std::string nameUpper;
        FableMat3x4 transform;
    };

    struct NamedHelperEntry {
        std::string nameUpper;
        float pos[3] = { 0.0f, 0.0f, 0.0f };
    };

    struct SubmeshDraw {
        uint32_t indexStart = 0;
        uint32_t indexCount = 0;
        ID3D11ShaderResourceView* diffuseSRV = nullptr;
        ID3D11ShaderResourceView* reflectionSRV = nullptr;
        ID3D11ShaderResourceView* bumpSRV = nullptr;
        float selfIllum = 0.0f;
        bool alphaTest = false;
        bool isTransparent = false;
        bool isTwoSided = false;
    };

    static constexpr int kMaxMeshLODs = 4;

    struct GPUMeshLOD {
        ID3D11Buffer* vb = nullptr;
        ID3D11Buffer* ib = nullptr;
        std::vector<SubmeshDraw> submeshes;
    };

    struct SkinBindVertex {
        DirectX::XMFLOAT3 posFable;
        DirectX::XMFLOAT3 normFable;
        DirectX::XMFLOAT2 uv;
        uint16_t boneIndices[4] = { 0, 0, 0, 0 };
        float boneWeights[4] = { 1.0f, 0.0f, 0.0f, 0.0f };
    };

    struct GPUMeshResource {
        GPUMeshLOD lods[kMaxMeshLODs];
        int lodCount = 0;
        FableMat3x4 rootMatrix; // C3DMesh2::InverseTransform
        std::vector<MeshGeneratorEntry> generators;
        std::vector<AutoEntityDummyEntry> autoEntities;
        std::vector<ParticleDummyEntry> particleDummies;
        std::vector<NamedDummyEntry> namedDummies;
        std::vector<NamedHelperEntry> namedHelpers;
        DirectX::XMFLOAT3 localMin = { 0, 0, 0 };
        DirectX::XMFLOAT3 localMax = { 0, 0, 0 };
        std::vector<DirectX::XMFLOAT3> pickPos;
        std::vector<uint32_t> pickInds;
        bool hasSkinData = false;
        int skinBoneCount = 0;
        std::vector<int32_t> skinParentIndices;
        std::vector<std::string> skinBoneNames;
        std::vector<DirectX::XMMATRIX> skinIBM;
        std::vector<DirectX::XMMATRIX> skinBindLocal;
        std::vector<SkinBindVertex> skinBindVerts;
        bool attempted = false;
    };

    struct PickablePart {
        int thingIndex = -1;
        int sectionIndex = 0;
        EGroupKind kind = EGroupKind::Object;
        const GPUMeshResource* mesh = nullptr;
        ObjectInstanceGPU inst;
        DirectX::XMFLOAT3 worldMin = { 0, 0, 0 };
        DirectX::XMFLOAT3 worldMax = { 0, 0, 0 };
        float boundingRadius = 1.0f;
        float fadeDistance = 2000.0f;
    };

    struct FrameDrawCall {
        const GPUMeshLOD* lodMesh = nullptr;
        ID3D11Buffer* vbOverride = nullptr;
        UINT startInstance = 0;
        UINT instanceCount = 0;
        EGroupKind kind = EGroupKind::Object;
        bool receivesLights = false;
    };

    struct Vec3 { float x = 0, y = 0, z = 0; };

    static Vec3 Normalize(Vec3 v, Vec3 fallback) {
        float lSq = v.x * v.x + v.y * v.y + v.z * v.z;
        if (lSq > 1e-8f) {
            float inv = 1.0f / std::sqrt(lSq);
            return { v.x * inv, v.y * inv, v.z * inv };
        }
        return fallback;
    }

    static Vec3 Cross(Vec3 a, Vec3 b) {
        return {
            a.y * b.z - a.z * b.y,
            a.z * b.x - a.x * b.z,
            a.x * b.y - a.y * b.x
        };
    }

    static std::string Trim(const std::string& s) {
        size_t a = s.find_first_not_of(" \t\r\n");
        if (a == std::string::npos) return "";
        size_t b = s.find_last_not_of(" \t\r\n;");
        return s.substr(a, b - a + 1);
    }

    static std::string StripQuotes(std::string s) {
        s = Trim(s);
        if (s.size() >= 2 && s.front() == '"' && s.back() == '"') {
            return s.substr(1, s.size() - 2);
        }
        return s;
    }

    static std::string ToUpper(std::string s) {
        std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
        return s;
    }

    static FableMat3x4 BuildFableObjectMatrix(const Vec3& posFable, const Vec3& fwdIn, const Vec3& upIn, float scale) {
        Vec3 u = Normalize(upIn, { 0.0f, 0.0f, 1.0f });
        Vec3 r = Cross(fwdIn, u);
        if (r.x * r.x + r.y * r.y + r.z * r.z < 1e-6f) {
            Vec3 altFwd = (std::fabs(u.z) < 0.9f) ? Vec3{ 0.0f, 0.0f, 1.0f } : Vec3{ 0.0f, 1.0f, 0.0f };
            r = Cross(altFwd, u);
        }
        r = Normalize(r, { 1.0f, 0.0f, 0.0f });
        Vec3 fVec = Normalize(Cross(u, r), { 0.0f, 1.0f, 0.0f });

        FableMat3x4 m;
        m.d[0][0] = -r.x * scale;    m.d[0][1] = -r.y * scale;    m.d[0][2] = -r.z * scale;
        m.d[1][0] = -fVec.x * scale; m.d[1][1] = -fVec.y * scale; m.d[1][2] = -fVec.z * scale;
        m.d[2][0] =  u.x * scale;    m.d[2][1] =  u.y * scale;    m.d[2][2] =  u.z * scale;
        m.d[3][0] =  posFable.x;     m.d[3][1] =  posFable.y;     m.d[3][2] =  posFable.z;
        return m;
    }

    int GetOrCreateSectionIndex(const std::string& name) {
        std::string key = name.empty() ? "NULL" : name;
        auto it = sectionIndexMap_.find(key);
        if (it != sectionIndexMap_.end()) return it->second;
        int idx = static_cast<int>(sections_.size());
        SectionInfo info;
        info.name = key;
        info.enabled = true;
        sections_.push_back(std::move(info));
        sectionIndexMap_[key] = idx;
        return idx;
    }

    struct ParticleAttachContext {
        const std::vector<ParticleAttachDef>* attachedParticles = nullptr;
        const std::string* smokeGeneratorParticle = nullptr;
        float smokeGenerationDistance = 32.0f;
    };

    void EmitAttachedParticlesForMesh(
        const GPUMeshResource* meshRes,
        const FableMat3x4& worldMat,
        float scale,
        float defaultFade,
        int thingIndex,
        int sectionIndex,
        const ParticleAttachContext* ctx)
    {
        if (!meshRes) return;

        // 1. Mesh CREATEPARTICLE dummies (CTCMeshAutomaticEntityCreator)
        for (const auto& pd : meshRes->particleDummies) {
            if (pd.particleName.empty()) continue;
            FableMat3x4 mat = FableMat3x4::Multiply(pd.transform, worldMat);
            Vec3 dummyLook = Normalize({ mat.d[1][0], mat.d[1][1], mat.d[1][2] }, { 0.0f, 1.0f, 0.0f });
            Vec3 dummyUp   = Normalize({ mat.d[2][0], mat.d[2][1], mat.d[2][2] }, { 0.0f, 0.0f, 1.0f });
            WorldParticleEmitterSpawn sp;
            sp.thingIndex = thingIndex;
            sp.sectionIndex = sectionIndex;
            sp.particleName = ToUpper(pd.particleName);
            sp.posFable = { mat.d[3][0], mat.d[3][1], mat.d[3][2] };
            sp.fwdFable = { dummyLook.x, dummyLook.y, dummyLook.z };
            sp.upFable  = { dummyUp.x, dummyUp.y, dummyUp.z };
            sp.scale = scale;
            sp.fadeDistance = defaultFade;
            particleSpawns_.push_back(std::move(sp));
        }

        if (!ctx) return;

        // 2. <CParticleAttacherDef> named dummy/helper attachments
        if (ctx->attachedParticles) {
            for (const auto& ap : *ctx->attachedParticles) {
                if (ap.particleName.empty() || ap.attachPointName.empty()) continue;
                std::string want = ToUpper(ap.attachPointName);
                if (ap.isDummy) {
                    for (const auto& nd : meshRes->namedDummies) {
                        if (nd.nameUpper == want) {
                            FableMat3x4 mat = FableMat3x4::Multiply(nd.transform, worldMat);
                            Vec3 dummyLook = Normalize({ mat.d[1][0], mat.d[1][1], mat.d[1][2] }, { 0.0f, 1.0f, 0.0f });
                            Vec3 dummyUp   = Normalize({ mat.d[2][0], mat.d[2][1], mat.d[2][2] }, { 0.0f, 0.0f, 1.0f });
                            WorldParticleEmitterSpawn sp;
                            sp.thingIndex = thingIndex;
                            sp.sectionIndex = sectionIndex;
                            sp.particleName = ToUpper(ap.particleName);
                            sp.posFable = { mat.d[3][0], mat.d[3][1], mat.d[3][2] };
                            sp.fwdFable = { dummyLook.x, dummyLook.y, dummyLook.z };
                            sp.upFable  = { dummyUp.x, dummyUp.y, dummyUp.z };
                            sp.scale = scale;
                            sp.fadeDistance = (ap.radius > 0.1f) ? (std::max)(defaultFade, ap.radius * 4.0f) : defaultFade;
                            particleSpawns_.push_back(std::move(sp));
                        }
                    }
                }
                else {
                    for (const auto& nh : meshRes->namedHelpers) {
                        if (nh.nameUpper == want) {
                            float hx = nh.pos[0], hy = nh.pos[1], hz = nh.pos[2];
                            float px = hx * worldMat.d[0][0] + hy * worldMat.d[1][0] + hz * worldMat.d[2][0] + worldMat.d[3][0];
                            float py = hx * worldMat.d[0][1] + hy * worldMat.d[1][1] + hz * worldMat.d[2][1] + worldMat.d[3][1];
                            float pz = hx * worldMat.d[0][2] + hy * worldMat.d[1][2] + hz * worldMat.d[2][2] + worldMat.d[3][2];
                            WorldParticleEmitterSpawn sp;
                            sp.thingIndex = thingIndex;
                            sp.sectionIndex = sectionIndex;
                            sp.particleName = ToUpper(ap.particleName);
                            sp.posFable = { px, py, pz };
                            sp.fwdFable = { 0.0f, 1.0f, 0.0f };
                            sp.upFable  = { 0.0f, 0.0f, 1.0f };
                            sp.scale = scale;
                            sp.fadeDistance = (ap.radius > 0.1f) ? (std::max)(defaultFade, ap.radius * 4.0f) : defaultFade;
                            particleSpawns_.push_back(std::move(sp));
                        }
                    }
                }
            }
        }

        // 3. <CSmokeGeneratorDef> focus_chimney_01..09 helper points
        if (ctx->smokeGeneratorParticle && !ctx->smokeGeneratorParticle->empty()) {
            for (const auto& nh : meshRes->namedHelpers) {
                if (nh.nameUpper.rfind("FOCUS_CHIMNEY_0", 0) == 0) {
                    float hx = nh.pos[0], hy = nh.pos[1], hz = nh.pos[2];
                    float px = hx * worldMat.d[0][0] + hy * worldMat.d[1][0] + hz * worldMat.d[2][0] + worldMat.d[3][0];
                    float py = hx * worldMat.d[0][1] + hy * worldMat.d[1][1] + hz * worldMat.d[2][1] + worldMat.d[3][1];
                    float pz = hx * worldMat.d[0][2] + hy * worldMat.d[1][2] + hz * worldMat.d[2][2] + worldMat.d[3][2];
                    WorldParticleEmitterSpawn sp;
                    sp.thingIndex = thingIndex;
                    sp.sectionIndex = sectionIndex;
                    sp.particleName = ToUpper(*ctx->smokeGeneratorParticle);
                    sp.posFable = { px, py, pz };
                    sp.fwdFable = { 0.0f, 1.0f, 0.0f };
                    sp.upFable  = { 0.0f, 0.0f, 1.0f };
                    sp.scale = scale;
                    sp.fadeDistance = (std::max)(ctx->smokeGenerationDistance * 2.5f, 96.0f);
                    particleSpawns_.push_back(std::move(sp));
                }
            }
        }
    }

    void EmitThingIntoParts(int thingIdx) {
        if (thingIdx < 0 || thingIdx >= static_cast<int>(things_.size())) return;
        auto& th = things_[thingIdx];
        th.light.helperWorldPositions.clear();
        float s = std::clamp(th.thingScale * th.renderSizeX * 0.01f, 0.0001f, 5.0f);
        FableMat3x4 parentWorld = BuildFableObjectMatrix(
            { th.worldPos.x, th.worldPos.z, th.worldPos.y },
            { th.fwd.x, th.fwd.y, th.fwd.z },
            { th.up.x, th.up.y, th.up.z },
            s);
        EGroupKind kind = th.isMarker ? EGroupKind::Marker : (th.isCreature ? EGroupKind::Creature : EGroupKind::Object);

        // Emit origin-attached particle emitters (.tng CTCDParticleEmitter, <CHighlightItemDef>, empty-attach-name <CParticleAttacherDef>)
        auto emitAtOrigin = [&](const std::string& pName, float fadeDist) {
            if (pName.empty()) return;
            WorldParticleEmitterSpawn sp;
            sp.thingIndex = thingIdx;
            sp.sectionIndex = th.sectionIndex;
            sp.particleName = ToUpper(pName);
            sp.posFable = { th.worldPos.x, th.worldPos.z, th.worldPos.y };
            sp.fwdFable = th.fwd;
            sp.upFable  = th.up;
            sp.scale = th.thingScale;
            sp.fadeDistance = fadeDist;
            particleSpawns_.push_back(std::move(sp));
        };
        if (!th.tngParticleName.empty()) {
            emitAtOrigin(th.tngParticleName, th.fadeDistance);
        }
        if (!th.highlightParticle.empty()) {
            emitAtOrigin(th.highlightParticle, th.fadeDistance);
        }
        for (const auto& ap : th.attachedParticles) {
            if (ap.attachPointName.empty() && !ap.particleName.empty()) {
                float fd = (ap.radius > 0.1f) ? (std::max)(th.fadeDistance, ap.radius * 4.0f) : th.fadeDistance;
                emitAtOrigin(ap.particleName, fd);
            }
        }

        ParticleAttachContext attachCtx;
        const bool suppressLightParticles = (th.light.hasLight && !th.light.active);
        attachCtx.attachedParticles = (suppressLightParticles || th.attachedParticles.empty()) ? nullptr : &th.attachedParticles;
        attachCtx.smokeGeneratorParticle = th.smokeGeneratorParticle.empty() ? nullptr : &th.smokeGeneratorParticle;
        attachCtx.smokeGenerationDistance = th.smokeGenerationDistance;
        const ParticleAttachContext* pCtx = (attachCtx.attachedParticles || attachCtx.smokeGeneratorParticle) ? &attachCtx : nullptr;

        if (th.isCreature && th.hasMorphBodyParts) {
            for (const auto& pm : th.bodyPartMeshes) {
                if (!pm.empty()) {
                    EmitWithGenerators(pm, parentWorld, th.thingScale, th.selfIllumBoost, th.fadeDistance, *lastObjDefs_, lastAssets_, thingIdx, th.sectionIndex, kind, 0, pCtx);
                }
            }
        }
        else {
            if (!th.primaryMesh.empty()) {
                EmitWithGenerators(th.primaryMesh, parentWorld, th.thingScale, th.selfIllumBoost, th.fadeDistance, *lastObjDefs_, lastAssets_, thingIdx, th.sectionIndex, kind, 0, pCtx);
            }
            for (size_t ei = 0; ei < th.extraMeshes.size(); ++ei) {
                const auto& em = th.extraMeshes[ei];
                if (!em.empty() && em != th.primaryMesh) {
                    float ef = (ei < th.extraMeshFadeDistances.size()) ? th.extraMeshFadeDistances[ei] : th.fadeDistance;
                    EmitWithGenerators(em, parentWorld, th.thingScale, th.selfIllumBoost, ef, *lastObjDefs_, lastAssets_, thingIdx, th.sectionIndex, kind, 0, pCtx);
                }
            }
        }
    }

    // Emits mesh + recursively expands Fable C3DMeshStats::MeshGenerators AND CREATEOBJECT/CREATEBUILDING/CREATEPARTICLE dummies
    void EmitWithGenerators(
        const std::string& meshKey,
        const FableMat3x4& worldMat,
        float parentThingScale,
        float selfIllumBoost,
        float fadeDistance,
        const ObjectDefManager& objDefs,
        TerrainAssets* assets,
        int thingIndex,
        int sectionIndex,
        EGroupKind kind,
        int depth = 0,
        const ParticleAttachContext* attachCtx = nullptr)
    {
        if (meshKey.empty() || depth > 4) return;
        const GPUMeshResource* meshRes = GetOrCreateMesh(meshKey, assets);
        if (!meshRes) return;

        // Emit CREATEPARTICLE dummies and any def-attached particles on this mesh
        EmitAttachedParticlesForMesh(meshRes, worldMat, parentThingScale, fadeDistance, thingIndex, sectionIndex, attachCtx);

        // Collect retail Fable LIGHT_POINT helper points for CTCLight placement (tc_light.cpp:364-372)
        if (depth == 0 && thingIndex >= 0 && thingIndex < static_cast<int>(things_.size()) &&
            things_[thingIndex].light.hasLight && !things_[thingIndex].light.isSpot) {
            for (const auto& nh : meshRes->namedHelpers) {
                if (nh.nameUpper == "LIGHT_POINT") {
                    float hx = nh.pos[0], hy = nh.pos[1], hz = nh.pos[2];
                    float px = hx * worldMat.d[0][0] + hy * worldMat.d[1][0] + hz * worldMat.d[2][0] + worldMat.d[3][0];
                    float py = hx * worldMat.d[0][1] + hy * worldMat.d[1][1] + hz * worldMat.d[2][1] + worldMat.d[3][1];
                    float pz = hx * worldMat.d[0][2] + hy * worldMat.d[1][2] + hz * worldMat.d[2][2] + worldMat.d[3][2];
                    // Fable Z-up (px, py, pz) -> DX Y-up (px, pz, py)
                    things_[thingIndex].light.helperWorldPositions.push_back({ px, pz, py });
                }
            }
        }

        if (meshRes->lodCount > 0 && meshRes->lods[0].vb && meshRes->lods[0].ib && !meshRes->lods[0].submeshes.empty()) {
            ObjectInstanceGPU inst = worldMat.ToInstanceGPU(selfIllumBoost);
            if (depth > 0) generatedInstanceCount_++;
            if (kind == EGroupKind::Marker) { totalMarkerInstances_++; activeMarkerMeshes_.insert(meshKey); }
            else if (kind == EGroupKind::Creature) { totalCreatureInstances_++; activeCreatureMeshes_.insert(meshKey); }
            else { totalObjectInstances_++; activeObjectMeshes_.insert(meshKey); }

            PickablePart pp;
            pp.thingIndex = thingIndex;
            pp.sectionIndex = sectionIndex;
            pp.kind = kind;
            pp.mesh = meshRes;
            pp.inst = inst;
            pp.fadeDistance = fadeDistance;
            float xs[2] = { meshRes->localMin.x, meshRes->localMax.x };
            float ys[2] = { meshRes->localMin.y, meshRes->localMax.y };
            float zs[2] = { meshRes->localMin.z, meshRes->localMax.z };
            pp.worldMin = {  1e9f,  1e9f,  1e9f };
            pp.worldMax = { -1e9f, -1e9f, -1e9f };
            for (int ix = 0; ix < 2; ++ix) {
                for (int iy = 0; iy < 2; ++iy) {
                    for (int iz = 0; iz < 2; ++iz) {
                        float wx = inst.row0.x * xs[ix] + inst.row0.y * ys[iy] + inst.row0.z * zs[iz] + inst.row0.w;
                        float wy = inst.row1.x * xs[ix] + inst.row1.y * ys[iy] + inst.row1.z * zs[iz] + inst.row1.w;
                        float wz = inst.row2.x * xs[ix] + inst.row2.y * ys[iy] + inst.row2.z * zs[iz] + inst.row2.w;
                        pp.worldMin.x = (std::min)(pp.worldMin.x, wx);
                        pp.worldMin.y = (std::min)(pp.worldMin.y, wy);
                        pp.worldMin.z = (std::min)(pp.worldMin.z, wz);
                        pp.worldMax.x = (std::max)(pp.worldMax.x, wx);
                        pp.worldMax.y = (std::max)(pp.worldMax.y, wy);
                        pp.worldMax.z = (std::max)(pp.worldMax.z, wz);
                    }
                }
            }
            float ex = (pp.worldMax.x - pp.worldMin.x) * 0.5f;
            float ey = (pp.worldMax.y - pp.worldMin.y) * 0.5f;
            float ez = (pp.worldMax.z - pp.worldMin.z) * 0.5f;
            pp.boundingRadius = std::sqrt(ex * ex + ey * ey + ez * ez);
            pickableParts_.push_back(pp);

            // Phase 4: Collect retail HasWeatherMask building/roof bounds for rain & snow clipping
            if (depth == 0 && thingIndex >= 0 && thingIndex < static_cast<int>(things_.size()) &&
                things_[thingIndex].hasWeatherMask) {
                WeatherMaskBox wb;
                wb.worldMin = pp.worldMin;
                wb.worldMax = pp.worldMax;
                wb.sectionIndex = sectionIndex;
                weatherMasks_.push_back(wb);
            }
        }

        if (depth >= 4) return;

        // 1. Binary C3DMeshStats::MeshGenerators ("createmesh <SYMBOL>")
        if (!meshRes->generators.empty()) {
            std::vector<MeshGeneratorEntry> gens = meshRes->generators;
            for (const auto& gen : gens) {
                std::string childKey;
                if (!gen.objectName.empty()) {
                    if (GetOrCreateMesh(gen.objectName, assets)) {
                        childKey = gen.objectName;
                    }
                    else {
                        std::string up = ToUpper(gen.objectName);
                        if (GetOrCreateMesh(up, assets)) childKey = up;
                    }
                }
                if (childKey.empty() && gen.bankIndex > 0) {
                    std::string idKey = "#" + std::to_string(gen.bankIndex);
                    if (GetOrCreateMesh(idKey, assets)) childKey = idKey;
                }
                if (childKey.empty()) continue;

                const GPUMeshResource* childRes = GetOrCreateMesh(childKey, assets);
                if (!childRes) continue;

                FableMat3x4 childLocal = gen.transform;
                if (gen.useLocalOrigin) {
                    childLocal = FableMat3x4::Multiply(childRes->rootMatrix, childLocal);
                }
                FableMat3x4 childWorld = FableMat3x4::Multiply(childLocal, worldMat);
                EmitWithGenerators(childKey, childWorld, parentThingScale, selfIllumBoost, fadeDistance, objDefs, assets, thingIndex, sectionIndex, kind, depth + 1);
            }
        }

        // 2. CTCMeshAutomaticEntityCreator dummies ("CREATEOBJECT <DEF>" / "CREATEBUILDING <DEF>")
        if (!meshRes->autoEntities.empty()) {
            std::vector<AutoEntityDummyEntry> autoEnts = meshRes->autoEntities;
            for (const auto& ae : autoEnts) {
                const ObjectGraphicDef* childDef = objDefs.Find(ae.defName);
                if (!childDef) continue;

                FableMat3x4 mat = FableMat3x4::Multiply(ae.transform, worldMat);
                Vec3 dummyPos = { mat.d[3][0], mat.d[3][1], mat.d[3][2] };
                Vec3 dummyLook = Normalize({ mat.d[1][0], mat.d[1][1], mat.d[1][2] }, { 0.0f, 1.0f, 0.0f });
                Vec3 dummyUp   = Normalize({ mat.d[2][0], mat.d[2][1], mat.d[2][2] }, { 0.0f, 0.0f, 1.0f });

                float childScale = std::clamp(parentThingScale * childDef->renderSizeX * 0.01f, 0.0001f, 5.0f);
                FableMat3x4 childWorld = BuildFableObjectMatrix(dummyPos, dummyLook, dummyUp, childScale);
                float childIllum = childDef->isSelfIlluminating ? 1.0f : selfIllumBoost;
                float childFade = childDef->hasFadeDistance ? childDef->fadeDistance : fadeDistance;

                if (!childDef->highlightParticle.empty()) {
                    WorldParticleEmitterSpawn sp;
                    sp.thingIndex = thingIndex;
                    sp.sectionIndex = sectionIndex;
                    sp.particleName = ToUpper(childDef->highlightParticle);
                    sp.posFable = { dummyPos.x, dummyPos.y, dummyPos.z };
                    sp.fwdFable = { dummyLook.x, dummyLook.y, dummyLook.z };
                    sp.upFable  = { dummyUp.x, dummyUp.y, dummyUp.z };
                    sp.scale = parentThingScale;
                    sp.fadeDistance = childFade;
                    particleSpawns_.push_back(std::move(sp));
                }
                for (const auto& ap : childDef->attachedParticles) {
                    if (ap.attachPointName.empty() && !ap.particleName.empty()) {
                        WorldParticleEmitterSpawn sp;
                        sp.thingIndex = thingIndex;
                        sp.sectionIndex = sectionIndex;
                        sp.particleName = ToUpper(ap.particleName);
                        sp.posFable = { dummyPos.x, dummyPos.y, dummyPos.z };
                        sp.fwdFable = { dummyLook.x, dummyLook.y, dummyLook.z };
                        sp.upFable  = { dummyUp.x, dummyUp.y, dummyUp.z };
                        sp.scale = parentThingScale;
                        sp.fadeDistance = (ap.radius > 0.1f) ? (std::max)(childFade, ap.radius * 4.0f) : childFade;
                        particleSpawns_.push_back(std::move(sp));
                    }
                }

                ParticleAttachContext childCtx;
                childCtx.attachedParticles = childDef->attachedParticles.empty() ? nullptr : &childDef->attachedParticles;
                childCtx.smokeGeneratorParticle = childDef->smokeGeneratorParticle.empty() ? nullptr : &childDef->smokeGeneratorParticle;
                childCtx.smokeGenerationDistance = childDef->smokeGenerationDistance;
                const ParticleAttachContext* pChildCtx = (childCtx.attachedParticles || childCtx.smokeGeneratorParticle) ? &childCtx : nullptr;

                if (!childDef->meshName.empty()) {
                    EmitWithGenerators(childDef->meshName, childWorld, parentThingScale, childIllum, childFade, objDefs, assets, thingIndex, sectionIndex, kind, depth + 1, pChildCtx);
                }
                for (size_t ei = 0; ei < childDef->extraMeshes.size(); ++ei) {
                    const auto& em = childDef->extraMeshes[ei];
                    if (!em.empty() && em != childDef->meshName) {
                        float ef = (ei < childDef->extraMeshFadeDistances.size()) ? childDef->extraMeshFadeDistances[ei] : childFade;
                        EmitWithGenerators(em, childWorld, parentThingScale, childIllum, ef, objDefs, assets, thingIndex, sectionIndex, kind, depth + 1, pChildCtx);
                    }
                }
            }
        }
    }

    void ParseTngFile(
        const ObjectMapInput& map,
        const ObjectDefManager& objDefs,
        TerrainAssets* assets)
    {
        std::ifstream f(map.tngPath);
        if (!f.is_open()) return;

        bool inThing = false;
        bool inPhysics = false;
        bool inGraphic = false;
        bool inMorph = false;
        bool inLight = false;
        bool inParticleEmitter = false;
        int otherCtcDepth = 0;
        std::string currentSection = "NULL";
        int currentSectionIdx = GetOrCreateSectionIndex(currentSection);

        std::string thingCategory;
        std::string defType;
        std::string overrideMesh;
        std::string tngParticleName;
        float posX = 0.0f, posY = 0.0f, posZ = 0.0f;
        bool hasPos = false;
        Vec3 fwd = { 0.0f, 1.0f, 0.0f };
        Vec3 up = { 0.0f, 0.0f, 1.0f };
        float thingScale = 1.0f;
        uint32_t morphSeed = 0;

        bool tngHasLight = false;
        bool tngLightHasActive = false;
        bool tngLightActive = true;
        bool tngLightIsSpot = false;
        bool tngLightInverted = false;
        bool tngLightHasColor = false;
        bool tngLightHasInner = false;
        bool tngLightHasOuter = false;
        bool tngLightHasFlicker = false;
        bool tngLightHasAngle = false;
        bool tngLightHasWidth = false;
        float tngLightColor[3] = { 1.0f, 1.0f, 1.0f };
        float tngLightInner = 1.0f;
        float tngLightOuter = 4.0f;
        float tngLightFlicker = 0.0f;
        float tngLightAngle = 0.0f;
        float tngLightWidth = 30.0f;

        auto resetThing = [&]() {
            inPhysics = false;
            inGraphic = false;
            inMorph = false;
            inLight = false;
            inParticleEmitter = false;
            otherCtcDepth = 0;
            thingCategory.clear();
            defType.clear();
            overrideMesh.clear();
            tngParticleName.clear();
            posX = posY = posZ = 0.0f;
            hasPos = false;
            fwd = { 0.0f, 1.0f, 0.0f };
            up = { 0.0f, 0.0f, 1.0f };
            thingScale = 1.0f;
            morphSeed = 0;
            tngHasLight = false;
            tngLightHasActive = false;
            tngLightActive = true;
            tngLightIsSpot = false;
            tngLightInverted = false;
            tngLightHasColor = false;
            tngLightHasInner = false;
            tngLightHasOuter = false;
            tngLightHasFlicker = false;
            tngLightHasAngle = false;
            tngLightHasWidth = false;
            tngLightColor[0] = tngLightColor[1] = tngLightColor[2] = 1.0f;
            tngLightInner = 1.0f;
            tngLightOuter = 4.0f;
            tngLightFlicker = 0.0f;
            tngLightAngle = 0.0f;
            tngLightWidth = 30.0f;
        };

        std::string line;
        while (std::getline(f, line)) {
            size_t cpos = line.find("//");
            if (cpos != std::string::npos) line.resize(cpos);
            std::string t = Trim(line);
            if (t.empty()) continue;

            std::istringstream iss(t);
            std::string tok;
            iss >> tok;
            if (tok.empty()) continue;

            if (tok == "XXXSectionStart") {
                std::string secName;
                std::getline(iss, secName);
                currentSection = StripQuotes(secName);
                if (currentSection.empty()) currentSection = "NULL";
                currentSectionIdx = GetOrCreateSectionIndex(currentSection);
            }
            else if (tok == "XXXSectionEnd") {
                currentSection = "NULL";
                currentSectionIdx = GetOrCreateSectionIndex(currentSection);
            }
            else if (tok == "NewThing") {
                resetThing();
                std::string rest;
                std::getline(iss, rest);
                thingCategory = StripQuotes(rest);
                inThing = true;
            }
            else if (tok == "EndThing") {
                if (inThing) {
                    parsedThingCount_++;
                    if (hasPos && !defType.empty()) {
                        const ObjectGraphicDef* def = objDefs.Find(defType);
                        std::string primaryMesh = !overrideMesh.empty()
                            ? overrideMesh
                            : (def ? def->meshName : std::string());

                        bool hasMorphBodyParts = def &&
                            (!def->bodyPartHeads.empty() || !def->bodyPartTorsos.empty() || !def->bodyPartLegs.empty());
                        bool hasAnyLight = tngHasLight || (def && def->hasLight);
                        bool hasAnyParticle = !tngParticleName.empty() ||
                            (def && (!def->attachedParticles.empty() || !def->smokeGeneratorParticle.empty() || !def->highlightParticle.empty()));

                        if (!primaryMesh.empty() || (def && !def->extraMeshes.empty()) || hasMorphBodyParts || hasAnyLight || hasAnyParticle) {
                            float renderSize = def ? def->renderSizeX : 1.0f;
                            float wx = map.baseX + posX * map.stepX;
                            float wy = posZ;
                            float wz = map.baseZ + posY * map.stepZ;

                            bool isMarker = (def && def->isEditorMarker) ||
                                (thingCategory == "Marker" || thingCategory == "Holy Site" || thingCategory == "Switch" || thingCategory == "Village");
                            bool isCreature = !isMarker &&
                                ((def && def->isCreature) || thingCategory == "AICreature" || thingCategory == "Creature");
                            float selfIllumBoost = isMarker ? 0.55f : ((def && def->isSelfIlluminating) ? 1.0f : 0.0f);

                            if (currentSectionIdx >= 0 && currentSectionIdx < static_cast<int>(sections_.size())) {
                                if (isMarker) sections_[currentSectionIdx].markerCount++;
                                else if (isCreature) sections_[currentSectionIdx].creatureCount++;
                                else sections_[currentSectionIdx].objectCount++;
                            }

                            SceneThing th;
                            th.thingCategory = thingCategory;
                            th.defType = defType;
                            th.primaryMesh = primaryMesh;
                            th.sectionName = currentSection;
                            th.sectionIndex = currentSectionIdx;
                            th.isMarker = isMarker;
                            th.isCreature = isCreature;
                            th.hasMorphBodyParts = (isCreature && hasMorphBodyParts);
                            th.worldPos = { wx, wy, wz };
                            th.fwd = { fwd.x, fwd.y, fwd.z };
                            th.up = { up.x, up.y, up.z };
                            th.thingScale = thingScale;
                            th.renderSizeX = renderSize;
                            th.fadeDistance = def ? def->fadeDistance : 2000.0f;
                            th.selfIllumBoost = selfIllumBoost;
                            th.morphSeed = morphSeed;
                            th.tngParticleName = tngParticleName;
                            if (def) {
                                th.attachedParticles = def->attachedParticles;
                                th.smokeGeneratorParticle = def->smokeGeneratorParticle;
                                th.smokeGenerationDistance = def->smokeGenerationDistance;
                                th.highlightParticle = def->highlightParticle;
                            }

                            if (th.hasMorphBodyParts && def) {
                                auto pickSlot = [&](const std::vector<std::string>& slot, uint32_t salt) {
                                    if (slot.empty()) return;
                                    uint32_t idx = (morphSeed ^ salt) % static_cast<uint32_t>(slot.size());
                                    if (!slot[idx].empty()) th.bodyPartMeshes.push_back(slot[idx]);
                                };
                                pickSlot(def->bodyPartHeads,  0x9E3779B9u);
                                pickSlot(def->bodyPartTorsos, 0x85EBCA6Bu);
                                pickSlot(def->bodyPartLegs,   0xC2B2AE35u);
                            }
                            else if (def) {
                                th.extraMeshes = def->extraMeshes;
                                th.extraMeshFadeDistances = def->extraMeshFadeDistances;
                            }

                            // Compute pick sphere from mesh bounds if available
                            std::string boundMesh = th.hasMorphBodyParts && !th.bodyPartMeshes.empty()
                                ? th.bodyPartMeshes[0]
                                : primaryMesh;
                            if (!boundMesh.empty()) {
                                if (const auto* mb = egostb::BankResolver::instance().getMeshBounds(boundMesh)) {
                                    float sBase = renderSize * 0.01f;
                                    th.pickRadius = std::clamp(mb->sphereRadius * sBase, 0.45f, 12.0f);
                                    th.pickCenterOffsetY = mb->sphereCenter[2] * sBase;
                                }
                            }

                            // Merge light data (.def defaults + .tng overrides)
                            if (hasAnyLight) {
                                th.light.hasLight = true;
                                th.light.active = (def && def->hasLight) ? def->lightStartActive : true;
                                if (def && def->hasLight) {
                                    th.light.isSpot = def->isSpotLight;
                                    th.light.inverted = def->lightInverted;
                                    th.light.color[0] = def->lightColor[0];
                                    th.light.color[1] = def->lightColor[1];
                                    th.light.color[2] = def->lightColor[2];
                                    th.light.innerRadius = def->lightInnerRadius;
                                    th.light.outerRadius = def->lightOuterRadius;
                                    th.light.flicker = def->lightFlicker;
                                    th.light.flickerSpeed = def->lightFlickerSpeed;
                                    th.light.spotAngle = def->lightSpotAngle;
                                    th.light.spotWidth = def->lightSpotWidth;
                                    th.light.daylightAttenuator = def->lightDaylightAttenuator;
                                    th.light.daylightFadeInStart = def->lightDaylightFadeInStart;
                                    th.light.daylightFadeInEnd = def->lightDaylightFadeInEnd;
                                    th.light.daylightFadeOutStart = def->lightDaylightFadeOutStart;
                                    th.light.daylightFadeOutEnd = def->lightDaylightFadeOutEnd;
                                    th.light.sunlightAttenuator = def->lightSunlightAttenuator;
                                }
                                if (tngLightHasActive) th.light.active = tngLightActive;
                                if (tngLightIsSpot) th.light.isSpot = true;
                                if (tngLightInverted) th.light.inverted = true;
                                if (tngLightHasColor) {
                                    th.light.color[0] = tngLightColor[0];
                                    th.light.color[1] = tngLightColor[1];
                                    th.light.color[2] = tngLightColor[2];
                                }
                                if (tngLightHasInner) th.light.innerRadius = tngLightInner;
                                if (tngLightHasOuter) th.light.outerRadius = tngLightOuter;
                                if (tngLightHasFlicker) th.light.flicker = tngLightFlicker;
                                if (tngLightHasAngle) th.light.spotAngle = tngLightAngle;
                                if (tngLightHasWidth) th.light.spotWidth = tngLightWidth;

                                // Exact retail Fable CTCLight::SetActive (tc_light.cpp:203-210):
                                // Swap CTCGraphicAppearanceReplaceableMesh to index 1 (_ON mesh) when active, else index 0 (_OFF mesh).
                                if (overrideMesh.empty() && def && !def->replaceableMeshes.empty()) {
                                    size_t wantIdx = (th.light.active && def->replaceableMeshes.size() >= 2) ? 1 : 0;
                                    const std::string& repMesh = def->replaceableMeshes[wantIdx];
                                    if (!repMesh.empty()) {
                                        th.primaryMesh = repMesh;
                                    }
                                }
                            }

                            things_.push_back(std::move(th));
                        }
                        else if (thingCategory == "Object" || thingCategory == "Building" || thingCategory == "AICreature") {
                            missingDefCount_++;
                        }
                    }
                }
                inThing = false;
            }
            else if (inThing) {
                if (tok.rfind("StartCTC", 0) == 0) {
                    if (tok == "StartCTCPhysicsStandard" || tok == "StartCTCPhysicsLight" ||
                        tok == "StartCTCPhysicsRigidBody" || tok == "StartCTCPhysicsNavigator") {
                        inPhysics = true;
                    }
                    else if (tok == "StartCTCGraphicAppearance") {
                        inGraphic = true;
                    }
                    else if (tok == "StartCTCRandomAppearanceMorph") {
                        inMorph = true;
                    }
                    else if (tok == "StartCTCLight" || tok == "StartCTCSpotLight") {
                        inLight = true;
                        tngHasLight = true;
                        if (tok == "StartCTCSpotLight") tngLightIsSpot = true;
                    }
                    else if (tok == "StartCTCDParticleEmitter") {
                        inParticleEmitter = true;
                    }
                    else {
                        otherCtcDepth++;
                    }
                    continue;
                }
                else if (tok.rfind("EndCTC", 0) == 0) {
                    if (tok == "EndCTCPhysicsStandard" || tok == "EndCTCPhysicsLight" ||
                        tok == "EndCTCPhysicsRigidBody" || tok == "EndCTCPhysicsNavigator") {
                        inPhysics = false;
                    }
                    else if (tok == "EndCTCGraphicAppearance") {
                        inGraphic = false;
                    }
                    else if (tok == "EndCTCRandomAppearanceMorph") {
                        inMorph = false;
                    }
                    else if (tok == "EndCTCLight" || tok == "EndCTCSpotLight") {
                        inLight = false;
                    }
                    else if (tok == "EndCTCDParticleEmitter") {
                        inParticleEmitter = false;
                    }
                    else if (otherCtcDepth > 0) {
                        otherCtcDepth--;
                    }
                    continue;
                }

                if (otherCtcDepth > 0) continue;

                std::string val;
                std::getline(iss, val);
                val = StripQuotes(val);
                if (val.empty()) continue;

                if (tok == "DefinitionType" && !inPhysics && !inGraphic && !inMorph && !inLight && !inParticleEmitter) {
                    defType = val;
                }
                else if (inParticleEmitter) {
                    if (tok == "ParticleTypeName" && val != "NULL" && val != "0") {
                        tngParticleName = val;
                    }
                }
                else if (inLight) {
                    try {
                        if (tok == "Active") {
                            std::string vl = ToUpper(val);
                            tngLightActive = (vl == "TRUE" || vl == "1");
                            tngLightHasActive = true;
                        }
                        else if (tok == "Inverted") {
                            std::string vl = ToUpper(val);
                            tngLightInverted = (vl == "TRUE" || vl == "1");
                        }
                        else if (tok == "InnerRadius") { tngLightInner = std::stof(val); tngLightHasInner = true; }
                        else if (tok == "OuterRadius") { tngLightOuter = std::stof(val); tngLightHasOuter = true; }
                        else if (tok == "Flicker") { tngLightFlicker = std::stof(val); tngLightHasFlicker = true; }
                        else if (tok == "Angle" || tok == "SpotAngle") { tngLightAngle = std::stof(val); tngLightHasAngle = true; }
                        else if (tok == "Width" || tok == "SpotWidth") { tngLightWidth = std::stof(val); tngLightHasWidth = true; }
                        else if (tok == "Colour") {
                            if (ParseFableRGBColour(val, tngLightColor)) {
                                tngLightHasColor = true;
                            }
                        }
                    }
                    catch (...) {}
                }
                else if (inMorph) {
                    if (tok == "Seed") {
                        try { morphSeed = static_cast<uint32_t>(std::stoul(val)); } catch (...) {}
                    }
                }
                else if (inPhysics) {
                    try {
                        if (tok == "PositionX") { posX = std::stof(val); hasPos = true; }
                        else if (tok == "PositionY") { posY = std::stof(val); hasPos = true; }
                        else if (tok == "PositionZ") { posZ = std::stof(val); }
                        else if (tok == "RHSetForwardX") { fwd.x = std::stof(val); }
                        else if (tok == "RHSetForwardY") { fwd.y = std::stof(val); }
                        else if (tok == "RHSetForwardZ") { fwd.z = std::stof(val); }
                        else if (tok == "RHSetUpX") { up.x = std::stof(val); }
                        else if (tok == "RHSetUpY") { up.y = std::stof(val); }
                        else if (tok == "RHSetUpZ") { up.z = std::stof(val); }
                        else if (tok == "ObjectScale" || tok == "Scale") { thingScale = std::stof(val); }
                    }
                    catch (...) {}
                }
                else if (inGraphic || tok == "Scale" || tok == "ObjectScale") {
                    if (tok == "Scale" || tok == "ObjectScale") {
                        try { thingScale = std::stof(val); } catch (...) {}
                    }
                    else if (tok == "BankIndex" && val != "NULL" && val != "0") {
                        overrideMesh = val;
                    }
                }
            }
        }
    }

    const GPUMeshResource* GetOrCreateMesh(const std::string& meshName, TerrainAssets* assets) {
        if (meshName.empty() || !g_pd3dDevice) return nullptr;
        auto it = meshCache_.find(meshName);
        if (it != meshCache_.end()) {
            return (it->second.lodCount > 0 || !it->second.generators.empty() || !it->second.autoEntities.empty() || !it->second.particleDummies.empty()) ? &it->second : nullptr;
        }

        GPUMeshResource res;
        res.attempted = true;

        auto loadRawLOD = [&](uint32_t lodIdx, std::vector<uint8_t>& outRaw, uint32_t& outType) -> bool {
            if (meshName[0] == '#') {
                try {
                    uint32_t id = static_cast<uint32_t>(std::stoul(meshName.substr(1)));
                    return egostb::BankResolver::instance().getRawMeshDataLOD(id, lodIdx, outRaw, outType);
                }
                catch (...) { return false; }
            }
            return egostb::BankResolver::instance().getRawMeshDataLOD(meshName, lodIdx, outRaw, outType);
        };

        std::vector<uint8_t> raw;
        uint32_t entryType = 0;
        if (!loadRawLOD(0, raw, entryType) || raw.empty()) {
            meshCache_[meshName] = res;
            return nullptr;
        }

        C3DMeshContent parsed;
        if (!parsed.Parse(raw, static_cast<int>(entryType))) {
            meshCache_[meshName] = res;
            return nullptr;
        }

        res.rootMatrix = FableMat3x4::FromFlat12(parsed.RootMatrix);
        res.generators.reserve(parsed.Generators.size());
        for (const auto& g : parsed.Generators) {
            if (g.ObjectName.empty() && g.BankIndex == 0) continue;
            MeshGeneratorEntry ge;
            ge.transform = FableMat3x4::FromFlat12(g.Transform);
            ge.objectName = g.ObjectName;
            ge.bankIndex = g.BankIndex;
            ge.useLocalOrigin = g.UseLocalOrigin;
            res.generators.push_back(std::move(ge));
        }

        // Extract all named dummies + CREATEOBJECT / CREATEBUILDING / CREATEPARTICLE dummies (CTCMeshAutomaticEntityCreator)
        for (const auto& d : parsed.Dummies) {
            auto nit = parsed.CRCNameMap.find(d.NameCRC);
            if (nit == parsed.CRCNameMap.end()) continue;
            std::string up = ToUpper(nit->second);
            FableMat3x4 dm = FableMat3x4::FromFlat12(d.Transform);

            NamedDummyEntry nd;
            nd.nameUpper = up;
            nd.transform = dm;
            res.namedDummies.push_back(std::move(nd));

            std::string defTok;
            if (up.rfind("CREATEOBJECT ", 0) == 0) {
                std::istringstream dss(nit->second.substr(13));
                dss >> defTok;
            }
            else if (up.rfind("CREATEBUILDING ", 0) == 0) {
                std::istringstream dss(nit->second.substr(15));
                dss >> defTok;
            }
            else if (up.rfind("CREATEPARTICLE ", 0) == 0) {
                std::string pTok;
                std::istringstream dss(nit->second.substr(15));
                dss >> pTok;
                pTok = StripQuotes(pTok);
                if (!pTok.empty()) {
                    ParticleDummyEntry pe;
                    pe.transform = dm;
                    pe.particleName = std::move(pTok);
                    res.particleDummies.push_back(std::move(pe));
                }
            }
            if (!defTok.empty()) {
                AutoEntityDummyEntry ae;
                ae.transform = dm;
                ae.defName = StripQuotes(defTok);
                res.autoEntities.push_back(std::move(ae));
            }
        }

        // Extract all named helper points (for <CParticleAttacherDef> and <CSmokeGeneratorDef> focus_chimney_01..09)
        for (const auto& h : parsed.Helpers) {
            auto nit = parsed.CRCNameMap.find(h.NameCRC);
            if (nit == parsed.CRCNameMap.end()) continue;
            NamedHelperEntry nh;
            nh.nameUpper = ToUpper(nit->second);
            nh.pos[0] = h.Pos[0];
            nh.pos[1] = h.Pos[1];
            nh.pos[2] = h.Pos[2];
            res.namedHelpers.push_back(std::move(nh));
        }

        auto buildLOD = [&](const C3DMeshContent& srcMesh, GPUMeshLOD& outLOD, bool fillPick) -> bool {
            if (srcMesh.Primitives.empty()) return false;
            std::vector<ObjectVertex> verts;
            std::vector<uint32_t> inds;
            uint32_t vertexBase = 0;

            for (const auto& prim : srcMesh.Primitives) {
                if (prim.VertexCount == 0 || prim.VertexBuffer.empty()) continue;

                int reps = (prim.RepeatingMeshReps > 1) ? prim.RepeatingMeshReps : 1;
                uint32_t singleVerts = prim.VertexCount;

                bool hasBones = (prim.AnimatedBlockCount > 0);
                bool isPosComp = (prim.InitFlags & 4) != 0 && (prim.InitFlags & 0x10) == 0;
                bool isNormComp = (prim.InitFlags & 4) != 0;
                if (srcMesh.MeshType == 4 || (prim.VertexStride == 36 && !hasBones)) {
                    isPosComp = false;
                    isNormComp = false;
                }

            size_t iOff = isPosComp ? 4 : 12;
            size_t normOff = iOff + (hasBones ? 8 : 0);
            size_t uvOff = normOff + (isNormComp ? 4 : 12);
            bool hasNormals = true;

            if (reps > 1) {
                isPosComp = false;
                isNormComp = false;
                hasNormals = true;
                normOff = 12;
                uvOff = 24;
            }
            else if (!hasBones) {
                if (prim.VertexStride == 24 && !isPosComp && !isNormComp) {
                    hasNormals = false;
                    uvOff = 16;
                }
                else if (prim.VertexStride == 20 && isPosComp && !isNormComp) {
                    hasNormals = false;
                    uvOff = 12;
                }
            }

            for (uint32_t v = 0; v < singleVerts; ++v) {
                size_t offset = static_cast<size_t>(v) * prim.VertexStride;
                if (offset + 4 > prim.VertexBuffer.size()) break;

                float fx = 0.0f, fy = 0.0f, fz = 0.0f;
                if (isPosComp) {
                    uint32_t p = *reinterpret_cast<const uint32_t*>(prim.VertexBuffer.data() + offset);
                    UnpackPOSPACKED3(p, prim.Compression.Scale, prim.Compression.Offset, fx, fy, fz);
                }
                else if (offset + 12 <= prim.VertexBuffer.size()) {
                    const float* r = reinterpret_cast<const float*>(prim.VertexBuffer.data() + offset);
                    fx = r[0]; fy = r[1]; fz = r[2];
                }

                float fnx = 0.0f, fny = 0.0f, fnz = 1.0f;
                if (hasNormals && offset + normOff + 4 <= prim.VertexBuffer.size()) {
                    if (isNormComp) {
                        uint32_t p = *reinterpret_cast<const uint32_t*>(prim.VertexBuffer.data() + offset + normOff);
                        UnpackNORMPACKED3(p, fnx, fny, fnz);
                    }
                    else if (offset + normOff + 12 <= prim.VertexBuffer.size()) {
                        const float* r = reinterpret_cast<const float*>(prim.VertexBuffer.data() + offset + normOff);
                        fnx = r[0]; fny = r[1]; fnz = r[2];
                    }
                }
                float nlen = std::sqrt(fnx * fnx + fny * fny + fnz * fnz);
                if (nlen > 1e-5f) { fnx /= nlen; fny /= nlen; fnz /= nlen; }
                else { fnx = 0.0f; fny = 0.0f; fnz = 1.0f; }

                float u = 0.0f, vv = 0.0f;
                if (offset + uvOff + 4 <= prim.VertexBuffer.size()) {
                    if (isNormComp) {
                        if (parsed.MeshType == 4) {
                            const uint16_t* up = reinterpret_cast<const uint16_t*>(prim.VertexBuffer.data() + offset + uvOff);
                            u = static_cast<float>(up[0]) / 65535.0f;
                            vv = static_cast<float>(up[1]) / 65535.0f;
                        }
                        else {
                            const int16_t* up = reinterpret_cast<const int16_t*>(prim.VertexBuffer.data() + offset + uvOff);
                            u = DecompressUV(up[0]);
                            vv = DecompressUV(up[1]);
                        }
                    }
                    else if (offset + uvOff + 8 <= prim.VertexBuffer.size()) {
                        const float* r = reinterpret_cast<const float*>(prim.VertexBuffer.data() + offset + uvOff);
                        u = r[0]; vv = r[1];
                    }
                }

                // Swizzle Fable Z-up (fx, fy, fz) -> Y-up (fx, fz, fy)
                verts.push_back({ { fx, fz, fy }, { fnx, fnz, fny }, { u, vv } });

                if (fillPick && srcMesh.BoneCount > 0) {
                    SkinBindVertex sbv;
                    sbv.posFable = { fx, fy, fz };
                    sbv.normFable = { fnx, fny, fnz };
                    sbv.uv = { u, vv };
                    size_t boneOff = isPosComp ? size_t(4) : size_t(12);
                    if (hasBones && offset + boneOff + 8 <= prim.VertexBuffer.size()) {
                        const uint8_t* ind = prim.VertexBuffer.data() + offset + boneOff;
                        const uint8_t* wgt = prim.VertexBuffer.data() + offset + boneOff + 4;
                        float w[4] = { wgt[0] / 255.0f, wgt[1] / 255.0f, wgt[2] / 255.0f, wgt[3] / 255.0f };
                        float sum = w[0] + w[1] + w[2] + w[3];
                        if (sum > 0.001f) { w[0] /= sum; w[1] /= sum; w[2] /= sum; w[3] /= sum; }
                        else { w[0] = 1.0f; w[1] = w[2] = w[3] = 0.0f; }
                        // Locate AnimatedBlock containing vertex v
                        size_t blk = 0, acc = 0;
                        while (blk + 1 < prim.AnimatedBlocks.size() && v >= acc + prim.AnimatedBlocks[blk].VertexCount) {
                            acc += prim.AnimatedBlocks[blk].VertexCount;
                            ++blk;
                        }
                        for (int k = 0; k < 4; ++k) {
                            uint16_t lID = 0;
                            uint16_t pID = ind[k] / 3;
                            if (blk < prim.AnimatedBlocks.size() && pID < prim.AnimatedBlocks[blk].Groups.size()) {
                                lID = prim.AnimatedBlocks[blk].Groups[pID];
                            }
                            if (lID >= static_cast<uint16_t>(srcMesh.BoneCount)) lID = 0;
                            sbv.boneIndices[k] = lID;
                            sbv.boneWeights[k] = w[k];
                        }
                    }
                    res.skinBindVerts.push_back(sbv);
                }
            }

            uint32_t singleIndexLimit = (reps > 1 && prim.IndexCount > 0)
                ? (std::min)(prim.IndexCount, static_cast<uint32_t>(prim.IndexBuffer.size()))
                : static_cast<uint32_t>(prim.IndexBuffer.size());

            auto processIndices = [&](uint32_t start, uint32_t primCount, bool isStrip, int32_t matIdx) {
                uint32_t blockStart = static_cast<uint32_t>(inds.size());
                if (isStrip) {
                    int parity = 0;
                    for (uint32_t k = 0; k < primCount; ++k) {
                        if (start + k + 2 >= singleIndexLimit) break;
                        uint16_t i0 = prim.IndexBuffer[start + k];
                        uint16_t i1 = prim.IndexBuffer[start + k + 1];
                        uint16_t i2 = prim.IndexBuffer[start + k + 2];
                        if (i0 == 0xFFFF || i1 == 0xFFFF || i2 == 0xFFFF) { parity = 0; continue; }
                        if (i0 == i1 || i1 == i2 || i0 == i2) { parity++; continue; }
                        if (i0 >= singleVerts || i1 >= singleVerts || i2 >= singleVerts) { parity++; continue; }
                        if (parity % 2 != 0) {
                            inds.push_back(i0 + vertexBase);
                            inds.push_back(i2 + vertexBase);
                            inds.push_back(i1 + vertexBase);
                        }
                        else {
                            inds.push_back(i0 + vertexBase);
                            inds.push_back(i1 + vertexBase);
                            inds.push_back(i2 + vertexBase);
                        }
                        parity++;
                    }
                }
                else {
                    for (uint32_t k = 0; k < primCount * 3; ++k) {
                        if (start + k >= singleIndexLimit) break;
                        uint16_t idx = prim.IndexBuffer[start + k];
                        if (idx != 0xFFFF && idx < singleVerts) {
                            inds.push_back(idx + vertexBase);
                        }
                    }
                }

                uint32_t count = static_cast<uint32_t>(inds.size()) - blockStart;
                count -= (count % 3);
                inds.resize(blockStart + count);
                if (count == 0) return;

                SubmeshDraw sm;
                sm.indexStart = blockStart;
                sm.indexCount = count;
                if (matIdx < 0 || matIdx >= static_cast<int32_t>(srcMesh.Materials.size())) {
                    matIdx = prim.MaterialIndex;
                }
                if (matIdx >= 0 && matIdx < static_cast<int32_t>(srcMesh.Materials.size()) && assets) {
                    const auto& mat = srcMesh.Materials[matIdx];
                    sm.selfIllum = std::clamp(static_cast<float>(mat.SelfIllumination) / 100.0f, 0.0f, 1.0f);
                    sm.alphaTest = mat.BooleanAlpha;
                    sm.isTransparent = (!mat.BooleanAlpha && mat.IsTransparent);
                    sm.isTwoSided = mat.IsTwoSided;
                    if (mat.DiffuseMapID > 0) {
                        sm.diffuseSRV = assets->GetOrCreateStandaloneTextureSRVById(static_cast<uint32_t>(mat.DiffuseMapID));
                    }
                    else if (mat.UseFilenames && !mat.TextureFileNames.empty()) {
                        sm.diffuseSRV = assets->GetOrCreateStandaloneTextureSRV(mat.TextureFileNames[0]);
                    }
                    if (mat.ReflectionMapID > 0) {
                        sm.reflectionSRV = assets->GetOrCreateStandaloneTextureSRVById(static_cast<uint32_t>(mat.ReflectionMapID));
                    }
                    if (mat.BumpMapID > 0) {
                        sm.bumpSRV = assets->GetOrCreateStandaloneTextureSRVById(static_cast<uint32_t>(mat.BumpMapID));
                    }
                }
                outLOD.submeshes.push_back(sm);
            };

            if (reps > 1) {
                bool processed = false;
                for (const auto& b : prim.StaticBlocks) {
                    if (b.StartIndex < singleIndexLimit) {
                        processIndices(b.StartIndex, b.PrimitiveCount, b.IsStrip, b.MaterialIndex);
                        processed = true;
                    }
                }
                if (!processed && singleIndexLimit >= 3) {
                    processIndices(0, singleIndexLimit / 3, false, prim.MaterialIndex);
                }
            }
            else {
                bool processed = false;
                for (const auto& b : prim.StaticBlocks) {
                    processIndices(b.StartIndex, b.PrimitiveCount, b.IsStrip, b.MaterialIndex);
                    processed = true;
                }
                for (const auto& b : prim.AnimatedBlocks) {
                    processIndices(b.StartIndex, b.PrimitiveCount, b.IsStrip, prim.MaterialIndex);
                    processed = true;
                }
                if (!processed && singleIndexLimit >= 3) {
                    processIndices(0, singleIndexLimit / 3, false, prim.MaterialIndex);
                }
            }

            vertexBase = static_cast<uint32_t>(verts.size());
        }

            if (verts.empty() || inds.empty() || outLOD.submeshes.empty()) return false;

            if (fillPick) {
                res.pickPos.resize(verts.size());
                res.localMin = {  1e9f,  1e9f,  1e9f };
                res.localMax = { -1e9f, -1e9f, -1e9f };
                for (size_t vi = 0; vi < verts.size(); ++vi) {
                    const auto& p = verts[vi].pos;
                    res.pickPos[vi] = p;
                    res.localMin.x = (std::min)(res.localMin.x, p.x);
                    res.localMin.y = (std::min)(res.localMin.y, p.y);
                    res.localMin.z = (std::min)(res.localMin.z, p.z);
                    res.localMax.x = (std::max)(res.localMax.x, p.x);
                    res.localMax.y = (std::max)(res.localMax.y, p.y);
                    res.localMax.z = (std::max)(res.localMax.z, p.z);
                }
                res.pickInds = inds;
            }

            bool makeDynamicVB = (fillPick && srcMesh.BoneCount > 0 && res.skinBindVerts.size() == verts.size());
            if (makeDynamicVB) {
                res.hasSkinData = true;
                res.skinBoneCount = srcMesh.BoneCount;
                res.skinBoneNames = srcMesh.BoneNames;
                res.skinParentIndices.resize(srcMesh.BoneCount, -1);
                res.skinIBM.resize(srcMesh.BoneCount, DirectX::XMMatrixIdentity());
                res.skinBindLocal.resize(srcMesh.BoneCount, DirectX::XMMatrixIdentity());
                std::vector<DirectX::XMMATRIX> bindGlobal(srcMesh.BoneCount, DirectX::XMMatrixIdentity());
                for (int bi = 0; bi < srcMesh.BoneCount; ++bi) {
                    if (bi < static_cast<int>(srcMesh.Bones.size())) res.skinParentIndices[bi] = srcMesh.Bones[bi].ParentIndex;
                    if (static_cast<size_t>(bi + 1) * 64 <= srcMesh.BoneTransformsRaw.size()) {
                        const float* raw = reinterpret_cast<const float*>(srcMesh.BoneTransformsRaw.data() + bi * 64);
                        DirectX::XMMATRIX rm(raw);
                        rm.r[3] = DirectX::XMVectorSet(0.0f, 0.0f, 0.0f, 1.0f);
                        res.skinIBM[bi] = DirectX::XMMatrixTranspose(rm);
                        bindGlobal[bi] = DirectX::XMMatrixInverse(nullptr, res.skinIBM[bi]);
                    }
                }
                for (int bi = 0; bi < srcMesh.BoneCount; ++bi) {
                    int p = res.skinParentIndices[bi];
                    if (p < 0 || p >= srcMesh.BoneCount) res.skinBindLocal[bi] = bindGlobal[bi];
                    else res.skinBindLocal[bi] = DirectX::XMMatrixMultiply(bindGlobal[bi], res.skinIBM[p]);
                }
            }

            D3D11_BUFFER_DESC vbd = {};
            vbd.ByteWidth = static_cast<UINT>(verts.size() * sizeof(ObjectVertex));
            vbd.Usage = makeDynamicVB ? D3D11_USAGE_DYNAMIC : D3D11_USAGE_IMMUTABLE;
            vbd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
            vbd.CPUAccessFlags = makeDynamicVB ? D3D11_CPU_ACCESS_WRITE : 0;
            D3D11_SUBRESOURCE_DATA vinit = { verts.data(), 0, 0 };

            D3D11_BUFFER_DESC ibd = {};
            ibd.ByteWidth = static_cast<UINT>(inds.size() * sizeof(uint32_t));
            ibd.Usage = D3D11_USAGE_IMMUTABLE;
            ibd.BindFlags = D3D11_BIND_INDEX_BUFFER;
            D3D11_SUBRESOURCE_DATA iinit = { inds.data(), 0, 0 };

            if (FAILED(g_pd3dDevice->CreateBuffer(&vbd, &vinit, &outLOD.vb)) ||
                FAILED(g_pd3dDevice->CreateBuffer(&ibd, &iinit, &outLOD.ib))) {
                if (outLOD.vb) { outLOD.vb->Release(); outLOD.vb = nullptr; }
                if (outLOD.ib) { outLOD.ib->Release(); outLOD.ib = nullptr; }
                outLOD.submeshes.clear();
                return false;
            }
            return true;
        };

        // Build LOD 0 (full detail + picking geometry)
        if (buildLOD(parsed, res.lods[0], true)) {
            res.lodCount = 1;
            // Load native Fable LOD 1..3 from graphics.big if available
            uint32_t bankLODCount = 1;
            if (meshName[0] == '#') {
                try { bankLODCount = egostb::BankResolver::instance().getMeshLODCount(static_cast<uint32_t>(std::stoul(meshName.substr(1)))); } catch (...) {}
            }
            else {
                bankLODCount = egostb::BankResolver::instance().getMeshLODCount(meshName);
            }
            uint32_t maxLods = (std::min)(bankLODCount, static_cast<uint32_t>(kMaxMeshLODs));
            for (uint32_t li = 1; li < maxLods; ++li) {
                std::vector<uint8_t> lodRaw;
                uint32_t lodType = 0;
                if (loadRawLOD(li, lodRaw, lodType) && !lodRaw.empty()) {
                    C3DMeshContent lodParsed;
                    if (lodParsed.Parse(lodRaw, static_cast<int>(lodType))) {
                        if (buildLOD(lodParsed, res.lods[res.lodCount], false)) {
                            res.lodCount++;
                        }
                    }
                }
            }
        }

        meshCache_[meshName] = std::move(res);
        return (meshCache_[meshName].lodCount > 0 || !meshCache_[meshName].generators.empty() || !meshCache_[meshName].autoEntities.empty() || !meshCache_[meshName].particleDummies.empty()) ? &meshCache_[meshName] : nullptr;
    }

    bool EnsureInitialized() {
        if (initialized_) return true;
        if (!g_pd3dDevice) return false;

        static const std::string kObjectShaderSrcStr = std::string(R"(
            cbuffer ObjectCB : register(b0) {
                matrix ViewProj;
                matrix LightViewProj;
                float4 LightDir;       // xyz = dir to light, w = shadowTexelSize
                float4 CamPos;         // xyz = camPos, w = shadowsEnabled
                float4 CamForward;     // xyz = normalized camForward (View-Z fog), w = unused
                float4 FogColor;       // rgb = fogColor, w = alphaTest (0 or 1)
                float4 DiffuseColor;   // rgb = diffuse, w = fogStartZ
                float4 AmbientColor;   // rgb = ambient, w = fogEndZ
                float4 BacklightColor; // rgb = backlight, w = fogAlpha
                float4 MatParams;       // x = matSelfIllum, y = hasTex, z = isTransparent, w = receivesLights
                float4 ShadowParams;    // x = shadowFactor, y = fadedShadowFactor, z = fadeStart, w = fadeEnd
                float4 ReflectionColor; // rgb = env.reflectionColor, w = hasReflectionMap (0/1)
                float4 CamRight;        // xyz = camRight, w = hasBumpMap (0/1)
                float4 CamUp;           // xyz = camUp, w = isTwoSided (0/1)
            };

            struct GPUPointLight {
                float4 posInvAtten; // xyz = posDX, w = invAttenDistSq
                float4 colAttenC;   // rgb = color, w = attenConst
            };

            cbuffer LightCB : register(b2) {
                float4 LightHeader; // x = sceneLightCount, y = spotShadowMode, z = primarySpotActive, w = spotAttenSq
                float4 SpotPos;     // xyz = spotPosDX, w = invOuterR
                float4 SpotCol;     // rgb = spotCol, w = boundR^2
                float4 SpotDir;     // xyz = spotDirDX, w = invConeR
                float4 GridOrigin;  // xy = originXZ, z = gridDim, w = invCellSize
            };

            Texture2D DiffuseTex : register(t0);
            Texture2D StippleTex : register(t1);
            Texture2D ReflectionTex : register(t2);
            Texture2D BumpTex : register(t3);
            StructuredBuffer<GPUPointLight> SceneLights : register(t9);
            Texture2D ShadowMapTex : register(t10);
            SamplerState LinearWrap : register(s0);
            SamplerState StippleSamp : register(s1);
            SamplerComparisonState ShadowSampler : register(s10);
        )") + GetFableShadowPCF19HLSL() + R"(

            struct VSIn {
                float3 pos       : POSITION;
                float3 norm      : NORMAL;
                float2 uv        : TEXCOORD0;
                float4 row0      : TEXCOORD1;
                float4 row1      : TEXCOORD2;
                float4 row2      : TEXCOORD3;
                float4 extra     : TEXCOORD4;
                uint4  lightIds0 : TEXCOORD5;
                uint4  lightIds1 : TEXCOORD6;
            };

            struct PSIn {
                float4 svPos     : SV_POSITION;
                float3 worldPos  : TEXCOORD0;
                float3 normal    : TEXCOORD1;
                float2 uv        : TEXCOORD2;
                float2 extra     : TEXCOORD3; // x = selfIllumBoost, y = stippleFade
                nointerpolation uint4 lightIds0 : TEXCOORD4;
                nointerpolation uint4 lightIds1 : TEXCOORD5;
            };

            PSIn ObjectVS(VSIn i) {
                PSIn o;
                float3 wp;
                wp.x = dot(i.row0.xyz, i.pos) + i.row0.w;
                wp.y = dot(i.row1.xyz, i.pos) + i.row1.w;
                wp.z = dot(i.row2.xyz, i.pos) + i.row2.w;

                float3 wn;
                wn.x = dot(i.row0.xyz, i.norm);
                wn.y = dot(i.row1.xyz, i.norm);
                wn.z = dot(i.row2.xyz, i.norm);
                float nLen = length(wn);
                wn = (nLen > 1e-5f) ? (wn / nLen) : float3(0.0f, 1.0f, 0.0f);

                o.worldPos = wp;
                o.svPos = mul(float4(wp, 1.0f), ViewProj);
                o.normal = wn;
                o.uv = i.uv;
                o.extra = i.extra.xy;
                o.lightIds0 = i.lightIds0;
                o.lightIds1 = i.lightIds1;
                return o;
            }

            float4 ObjectPS(PSIn i, bool isFrontFace : SV_IsFrontFace) : SV_TARGET {
                // Exact Fable screen-door stipple fade (6_PSHADER_TEXTURE_DIFFUSE_FOG_STIPPLE_ALPHA)
                if (i.extra.y < 0.995f) {
                    if (i.extra.y <= 0.002f) discard;
                    float stip = StippleTex.Sample(StippleSamp, i.svPos.xy * (1.0f / 32.0f)).r;
                    clip(stip + i.extra.y - 1.0f);
                }

                float4 tex = (MatParams.y > 0.5f) ? DiffuseTex.Sample(LinearWrap, i.uv) : float4(0.55f, 0.52f, 0.48f, 1.0f);
                if (FogColor.w > 0.5f) {
                    clip(tex.a - 0.5f);
                }
                else if (MatParams.z > 0.5f) {
                    clip(tex.a - 0.01f);
                }

                float3 n = normalize(i.normal);
                if (CamUp.w > 0.5f && !isFrontFace) {
                    n = -n;
                }
                float3 l = normalize(LightDir.xyz);
                float dBase = dot(n, l);
                float backNdl = max(0.0f, -dBase);

                // Phase 3: Object DP3 Tangent-Space Bump Map (13_PSHADER_TEXTURE_DIFFUSE_DP3_BUMP_FOG_SHADOW)
                float3 bumpRaw = float3(0.5f, 0.5f, 1.0f);
                float3 nDiffuse = n;
                if (CamRight.w > 0.5f) {
                    bumpRaw = BumpTex.Sample(LinearWrap, i.uv).xyz;
                    float3 bumpTS = normalize(bumpRaw * 2.0f - 1.0f);
                    float3 dp1 = ddx(i.worldPos);
                    float3 dp2 = ddy(i.worldPos);
                    float2 duv1 = ddx(i.uv);
                    float2 duv2 = ddy(i.uv);
                    float3 dp2perp = cross(dp2, n);
                    float3 dp1perp = cross(n, dp1);
                    float3 T = dp2perp * duv1.x + dp1perp * duv2.x;
                    float3 B = dp2perp * duv1.y + dp1perp * duv2.y;
                    float invMax = rsqrt(max(max(dot(T, T), dot(B, B)), 1e-8f));
                    T *= invMax;
                    B *= invMax;
                    nDiffuse = normalize(T * bumpTS.x + B * bumpTS.y + n * bumpTS.z);
                }
                float ndl = max(0.0f, dot(nDiffuse, l));
                ndl = ndl * ndl;

                // Exact Fable quadratic self-illumination ambient boost (engine_lighting.cpp:1597)
                float si = saturate(max(MatParams.x, i.extra.x * 0.65f));
                float3 effAmb = saturate(sqrt(AmbientColor.rgb * AmbientColor.rgb + si * si));

                float distCam = length(i.worldPos - CamPos.xyz);
                float shadowFade = saturate((ShadowParams.w - distCam) / max(0.001f, ShadowParams.w - ShadowParams.z));
                bool spotShadowMode = (LightHeader.y > 0.5f);
                bool dirShadowOn = (CamPos.w > 0.5f) && !spotShadowMode;
                bool spotShadowOn = (CamPos.w > 0.5f) && spotShadowMode;
                float3 lightTerm;
                if (dirShadowOn) {
                    float pcf = (shadowFade > 0.001f && ndl > 0.001f) ? SampleFableShadowPCF19(i.worldPos, LightViewProj, LightDir.w, 0.0008f) : 1.0f;
                    float sf = 1.0f - ShadowParams.x;
                    float stdFactor = 1.0f - ShadowParams.y - sf;
                    float baseDiff = shadowFade * stdFactor + ShadowParams.y;
                    float shadDiff = shadowFade * sf;
                    lightTerm = effAmb + BacklightColor.rgb * backNdl + DiffuseColor.rgb * ndl * (baseDiff + shadDiff * pcf);
                } else {
                    lightTerm = effAmb + DiffuseColor.rgb * ndl + BacklightColor.rgb * backNdl;
                }

                if (MatParams.w > 0.5f) {
                    // 1. Dedicated primary shadowed spotlight (evaluated ONCE outside the 5-point-light loop!)
                    if (LightHeader.z > 0.5f) {
                        lightTerm += EvalFablePrimarySpotLight(
                            i.worldPos, n, LightHeader, SpotPos, SpotCol, SpotDir,
                            spotShadowOn, shadowFade, LightViewProj, LightDir.w, 0.0008f);
                    }
                    // 2. Exact retail Fable max 5 point lights per object (7 pure ALU ops each, zero branches)
                    uint lCount = min(i.lightIds1.y, 5u);
                    if (lCount > 0u) {
                        uint ids[5] = { i.lightIds0.x, i.lightIds0.y, i.lightIds0.z, i.lightIds0.w, i.lightIds1.x };
                        [loop]
                        for (uint k = 0u; k < lCount; ++k) {
                            GPUPointLight L = SceneLights[ids[k]];
                            lightTerm += EvalFablePointLight(i.worldPos, n, L.posInvAtten, L.colAttenC);
                        }
                    }
                }
                // Exact Fable 9_PSHADER_TEXTURE_DIFFUSE_FOG_SHADOW add_sat before *2.0 overbright
                lightTerm = saturate(lightTerm);

                float3 lit = saturate(tex.rgb * lightTerm * 2.0f);

                // Phase 3: Object Reflection Map + env.reflectionColor (7/10/11_PSHADER_TEXTURE_DIFFUSE_ENV_*)
                if (ReflectionColor.w > 0.5f) {
                    float2 envUV = float2(dot(n, CamRight.xyz) * 0.5f + 0.5f, -dot(n, CamUp.xyz) * 0.5f + 0.5f);
                    if (CamRight.w > 0.5f) {
                        // Exact 11_PSHADER_TEXTURE_DIFFUSE_ENV_BUMP_FOG_SHADOW perturbation (c5.w = 0.04)
                        envUV += (bumpRaw.xy * 2.0f - 1.0f) * 0.04f;
                    }
                    float3 envTex = ReflectionTex.Sample(LinearWrap, envUV).rgb;
                    lit = saturate(lit + envTex * ReflectionColor.rgb);
                }

                // Exact Fable view-space Z linear fog (engine_lighting.cpp:752)
                float viewZ = dot(i.worldPos - CamPos.xyz, CamForward.xyz);
                float fogSpan = max(1.0f, AmbientColor.w - DiffuseColor.w);
                float fogFactor = saturate((viewZ - DiffuseColor.w) / fogSpan) * BacklightColor.w;
                float3 finalCol = lerp(lit, FogColor.rgb, fogFactor);
                float outA = (MatParams.z > 0.5f) ? tex.a : 1.0f;
                return float4(finalCol, outA);
            }

            PSIn OutlineVS(VSIn i) {
                PSIn o;
                float3 wp;
                wp.x = dot(i.row0.xyz, i.pos) + i.row0.w;
                wp.y = dot(i.row1.xyz, i.pos) + i.row1.w;
                wp.z = dot(i.row2.xyz, i.pos) + i.row2.w;

                float3 wn;
                wn.x = dot(i.row0.xyz, i.norm);
                wn.y = dot(i.row1.xyz, i.norm);
                wn.z = dot(i.row2.xyz, i.norm);
                float nLen = length(wn);
                wn = (nLen > 1e-5f) ? (wn / nLen) : float3(0.0f, 1.0f, 0.0f);

                float4 clip = mul(float4(wp, 1.0f), ViewProj);
                float4 clipN = mul(float4(wn, 0.0f), ViewProj);
                float2 offDir = clipN.xy;
                float len2 = length(offDir);
                if (len2 > 1e-5f) {
                    offDir /= len2;
                    // LightDir.xy holds screen-space outline thickness in NDC units
                    clip.xy += offDir * LightDir.xy * clip.w;
                }
                o.worldPos = wp;
                o.svPos = clip;
                o.normal = wn;
                o.uv = i.uv;
                o.extra = float2(0.0f, 1.0f);
                o.lightIds0 = uint4(0, 0, 0, 0);
                o.lightIds1 = uint4(0, 0, 0, 0);
                return o;
            }

            float4 OutlinePS(PSIn i) : SV_TARGET {
                if (FogColor.w > 0.5f && MatParams.y > 0.5f) {
                    float a = DiffuseTex.Sample(LinearWrap, i.uv).a;
                    clip(a - 0.5f);
                }
                float outAlpha = (MatParams.w > 0.001f) ? MatParams.w : 1.0f;
                return float4(FogColor.rgb, outAlpha);
            }
        )";
        const char* kObjectShaderSrc = kObjectShaderSrcStr.c_str();

        auto compile = [&](const char* entry, const char* target, ID3DBlob** outBlob) -> bool {
            ID3DBlob* errBlob = nullptr;
            HRESULT hr = D3DCompile(kObjectShaderSrc, strlen(kObjectShaderSrc), nullptr, nullptr, nullptr, entry, target, 0, 0, outBlob, &errBlob);
            if (FAILED(hr)) {
                if (errBlob) {
                    lastError = std::string("Object shader (") + entry + "): " +
                        std::string(static_cast<const char*>(errBlob->GetBufferPointer()), errBlob->GetBufferSize());
                    errBlob->Release();
                }
                else {
                    lastError = std::string("Object shader compile failed: ") + entry;
                }
                return false;
            }
            if (errBlob) errBlob->Release();
            return true;
        };

        ID3DBlob* vsBlob = nullptr;
        ID3DBlob* psBlob = nullptr;
        ID3DBlob* ovsBlob = nullptr;
        ID3DBlob* opsBlob = nullptr;
        if (!compile("ObjectVS", "vs_4_0", &vsBlob)) return false;
        if (!compile("ObjectPS", "ps_4_0", &psBlob)) { vsBlob->Release(); return false; }
        if (compile("OutlineVS", "vs_4_0", &ovsBlob)) {
            g_pd3dDevice->CreateVertexShader(ovsBlob->GetBufferPointer(), ovsBlob->GetBufferSize(), nullptr, &outlineVS_);
            ovsBlob->Release();
        }
        if (compile("OutlinePS", "ps_4_0", &opsBlob)) {
            g_pd3dDevice->CreatePixelShader(opsBlob->GetBufferPointer(), opsBlob->GetBufferSize(), nullptr, &outlinePS_);
            opsBlob->Release();
        }

        g_pd3dDevice->CreateVertexShader(vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), nullptr, &vs_);
        g_pd3dDevice->CreatePixelShader(psBlob->GetBufferPointer(), psBlob->GetBufferSize(), nullptr, &ps_);

        D3D11_INPUT_ELEMENT_DESC desc[] = {
            { "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT,    0,  0, D3D11_INPUT_PER_VERTEX_DATA,   0 },
            { "NORMAL",   0, DXGI_FORMAT_R32G32B32_FLOAT,    0, 12, D3D11_INPUT_PER_VERTEX_DATA,   0 },
            { "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT,       0, 24, D3D11_INPUT_PER_VERTEX_DATA,   0 },
            { "TEXCOORD", 1, DXGI_FORMAT_R32G32B32A32_FLOAT, 1,  0, D3D11_INPUT_PER_INSTANCE_DATA, 1 },
            { "TEXCOORD", 2, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 16, D3D11_INPUT_PER_INSTANCE_DATA, 1 },
            { "TEXCOORD", 3, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 32, D3D11_INPUT_PER_INSTANCE_DATA, 1 },
            { "TEXCOORD", 4, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 48, D3D11_INPUT_PER_INSTANCE_DATA, 1 },
            { "TEXCOORD", 5, DXGI_FORMAT_R32G32B32A32_UINT,  1, 64, D3D11_INPUT_PER_INSTANCE_DATA, 1 },
            { "TEXCOORD", 6, DXGI_FORMAT_R32G32B32A32_UINT,  1, 80, D3D11_INPUT_PER_INSTANCE_DATA, 1 },
        };
        g_pd3dDevice->CreateInputLayout(desc, 9, vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), &layout_);
        vsBlob->Release();
        psBlob->Release();

        D3D11_BUFFER_DESC cbd = {};
        cbd.ByteWidth = sizeof(ObjectCB);
        cbd.Usage = D3D11_USAGE_DYNAMIC;
        cbd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        cbd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        g_pd3dDevice->CreateBuffer(&cbd, nullptr, &cb_);

        D3D11_BUFFER_DESC oibd = {};
        oibd.ByteWidth = sizeof(ObjectInstanceGPU);
        oibd.Usage = D3D11_USAGE_DYNAMIC;
        oibd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
        oibd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        g_pd3dDevice->CreateBuffer(&oibd, nullptr, &outlineInstVB_);

        D3D11_SAMPLER_DESC sd = {};
        sd.Filter = D3D11_FILTER_ANISOTROPIC;
        sd.AddressU = D3D11_TEXTURE_ADDRESS_WRAP;
        sd.AddressV = D3D11_TEXTURE_ADDRESS_WRAP;
        sd.AddressW = D3D11_TEXTURE_ADDRESS_WRAP;
        sd.MaxAnisotropy = 8;
        sd.MaxLOD = D3D11_FLOAT32_MAX;
        g_pd3dDevice->CreateSamplerState(&sd, &sampler_);

        D3D11_RASTERIZER_DESC rsd = {};
        rsd.FillMode = D3D11_FILL_SOLID;
        rsd.CullMode = D3D11_CULL_NONE;
        rsd.FrontCounterClockwise = FALSE;
        rsd.DepthClipEnable = TRUE;
        g_pd3dDevice->CreateRasterizerState(&rsd, &rs_);

        D3D11_RASTERIZER_DESC rsdCull = rsd;
        rsdCull.CullMode = D3D11_CULL_BACK;
        g_pd3dDevice->CreateRasterizerState(&rsdCull, &rsCullBack_);

        D3D11_DEPTH_STENCIL_DESC dsd = {};
        dsd.DepthEnable = TRUE;
        dsd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
        dsd.DepthFunc = D3D11_COMPARISON_LESS;
        g_pd3dDevice->CreateDepthStencilState(&dsd, &ds_);

        D3D11_DEPTH_STENCIL_DESC dsdRO = dsd;
        dsdRO.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
        dsdRO.DepthFunc = D3D11_COMPARISON_LESS_EQUAL;
        g_pd3dDevice->CreateDepthStencilState(&dsdRO, &dsReadOnly_);

        // Stencil write mask (marks ENTIRE selected silhouette with stencil = 1, depth-test OFF so hidden parts stay hollow!)
        // 1. Visible silhouette stencil write (ONLY where depth <= Z writes stencil = 2) (#4)
        D3D11_DEPTH_STENCIL_DESC dsdSW = {};
        dsdSW.DepthEnable = TRUE;
        dsdSW.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
        dsdSW.DepthFunc = D3D11_COMPARISON_LESS_EQUAL;
        dsdSW.StencilEnable = TRUE;
        dsdSW.StencilReadMask = 0xFF;
        dsdSW.StencilWriteMask = 0xFF;
        dsdSW.FrontFace.StencilFailOp = D3D11_STENCIL_OP_KEEP;
        dsdSW.FrontFace.StencilDepthFailOp = D3D11_STENCIL_OP_KEEP;
        dsdSW.FrontFace.StencilPassOp = D3D11_STENCIL_OP_REPLACE;
        dsdSW.FrontFace.StencilFunc = D3D11_COMPARISON_ALWAYS;
        dsdSW.BackFace = dsdSW.FrontFace;
        g_pd3dDevice->CreateDepthStencilState(&dsdSW, &dsStencilWrite_);

        // 3. Stencil outline draw (only draws where stencil == 0, outside BOTH visible=2 and occluded=1) (#4)
        D3D11_DEPTH_STENCIL_DESC dsdSO = {};
        dsdSO.DepthEnable = FALSE;
        dsdSO.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
        dsdSO.DepthFunc = D3D11_COMPARISON_ALWAYS;
        dsdSO.StencilEnable = TRUE;
        dsdSO.StencilReadMask = 0xFF;
        dsdSO.StencilWriteMask = 0x00;
        dsdSO.FrontFace.StencilFailOp = D3D11_STENCIL_OP_KEEP;
        dsdSO.FrontFace.StencilDepthFailOp = D3D11_STENCIL_OP_KEEP;
        dsdSO.FrontFace.StencilPassOp = D3D11_STENCIL_OP_KEEP;
        dsdSO.FrontFace.StencilFunc = D3D11_COMPARISON_EQUAL;
        dsdSO.BackFace = dsdSO.FrontFace;
        g_pd3dDevice->CreateDepthStencilState(&dsdSO, &dsStencilOutline_);

        // 2. Occluded fill (draws 30% yellow ONLY where depth > Z AND stencil == 0 -> writes stencil = 1) (#4)
        // With StencilRef = 1 and D3D11_COMPARISON_GREATER: (1 > stencil) is true ONLY when stencil == 0!
        D3D11_DEPTH_STENCIL_DESC dsdOcc = {};
        dsdOcc.DepthEnable = TRUE;
        dsdOcc.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
        dsdOcc.DepthFunc = D3D11_COMPARISON_GREATER;
        dsdOcc.StencilEnable = TRUE;
        dsdOcc.StencilReadMask = 0xFF;
        dsdOcc.StencilWriteMask = 0xFF;
        dsdOcc.FrontFace.StencilFailOp = D3D11_STENCIL_OP_KEEP;
        dsdOcc.FrontFace.StencilDepthFailOp = D3D11_STENCIL_OP_KEEP;
        dsdOcc.FrontFace.StencilPassOp = D3D11_STENCIL_OP_REPLACE;
        dsdOcc.FrontFace.StencilFunc = D3D11_COMPARISON_GREATER;
        dsdOcc.BackFace = dsdOcc.FrontFace;
        g_pd3dDevice->CreateDepthStencilState(&dsdOcc, &dsOccludedFill_);

        D3D11_BLEND_DESC bd = {};
        bd.RenderTarget[0].BlendEnable = TRUE;
        bd.RenderTarget[0].SrcBlend = D3D11_BLEND_SRC_ALPHA;
        bd.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
        bd.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
        bd.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
        bd.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
        bd.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
        bd.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
        g_pd3dDevice->CreateBlendState(&bd, &blendAlpha_);

        D3D11_BLEND_DESC bdNoCol = {};
        bdNoCol.RenderTarget[0].BlendEnable = FALSE;
        bdNoCol.RenderTarget[0].RenderTargetWriteMask = 0;
        g_pd3dDevice->CreateBlendState(&bdNoCol, &blendNoColor_);

        initialized_ = true;
        return true;
    }

    bool shadowsEnabled_ = false;
    DirectX::XMMATRIX shadowLightVP_ = DirectX::XMMatrixIdentity();
    float shadowTexelSize_ = 1.0f / 1024.0f;
    float shadowFadeStart_ = 8.0f;
    float shadowFadeEnd_ = 32.0f;
    bool initialized_ = false;
    ID3D11VertexShader* vs_ = nullptr;
    ID3D11PixelShader* ps_ = nullptr;
    ID3D11VertexShader* outlineVS_ = nullptr;
    ID3D11PixelShader* outlinePS_ = nullptr;
    ID3D11Buffer* outlineInstVB_ = nullptr;
    ID3D11InputLayout* layout_ = nullptr;
    ID3D11Buffer* cb_ = nullptr;
    ID3D11SamplerState* sampler_ = nullptr;
    ID3D11RasterizerState* rs_ = nullptr;
    ID3D11RasterizerState* rsCullBack_ = nullptr;
    ID3D11DepthStencilState* ds_ = nullptr;
    ID3D11DepthStencilState* dsReadOnly_ = nullptr;
    ID3D11DepthStencilState* dsStencilWrite_ = nullptr;
    ID3D11DepthStencilState* dsStencilOutline_ = nullptr;
    ID3D11DepthStencilState* dsOccludedFill_ = nullptr;
    ID3D11BlendState* blendAlpha_ = nullptr;
    ID3D11BlendState* blendNoColor_ = nullptr;

    std::unordered_map<std::string, GPUMeshResource> meshCache_;
    struct AnimVBKey {
        int thingIdx = -1;
        const GPUMeshResource* mesh = nullptr;
        bool operator==(const AnimVBKey& o) const { return thingIdx == o.thingIdx && mesh == o.mesh; }
    };
    struct AnimVBKeyHash {
        size_t operator()(const AnimVBKey& k) const {
            return std::hash<int>{}(k.thingIdx) ^ (std::hash<const void*>{}(k.mesh) << 1);
        }
    };
    std::unordered_map<AnimVBKey, ID3D11Buffer*, AnimVBKeyHash> animOverrideVBs_;
    std::unordered_set<int> activeAnimThings_;
    std::unordered_set<int> hiddenThingIndices_;
    std::unordered_map<int, float> thingAlphaOverrides_;
    std::unordered_map<int, std::array<float, 3>> thingLightColorOverrides_;
    ID3D11Buffer* frameInstanceVB_ = nullptr;
    uint32_t frameInstanceCap_ = 0;
    ID3D11Buffer* shadowInstanceVB_ = nullptr;
    uint32_t shadowInstanceCap_ = 0;
    struct TransparentDrawItem {
        const GPUMeshLOD* lodMesh = nullptr;
        ID3D11Buffer* vbOverride = nullptr;
        size_t submeshIdx = 0;
        UINT startInstance = 0;
        EGroupKind kind = EGroupKind::Object;
        bool receivesLights = false;
    };
    std::vector<FrameDrawCall> frameDraws_;
    std::vector<TransparentDrawItem> transparentDraws_;
    std::vector<PickablePart> pickableParts_;
    std::vector<WorldParticleEmitterSpawn> particleSpawns_;
    uint64_t particleSpawnsVersion_ = 0;
    std::vector<WeatherMaskBox> weatherMasks_;
    std::vector<SceneThing> things_;
    std::vector<TngThingRecord> tngRecords_;
    std::vector<LoadedTngFile> tngFiles_;
    std::vector<UndoTransform> undoStack_;
    std::vector<UndoTransform> redoStack_;
    std::vector<SectionInfo> sections_;
    std::unordered_map<std::string, int> sectionIndexMap_;
    std::unordered_set<std::string> activeObjectMeshes_;
    std::unordered_set<std::string> activeCreatureMeshes_;
    std::unordered_set<std::string> activeMarkerMeshes_;
    uint32_t totalObjectInstances_ = 0;
    uint32_t totalCreatureInstances_ = 0;
    uint32_t totalMarkerInstances_ = 0;
    uint32_t generatedInstanceCount_ = 0;
    uint32_t parsedThingCount_ = 0;
    uint32_t missingDefCount_ = 0;
    uint32_t activeLightCount_ = 0;
    uint32_t visibleInstances_ = 0;
    uint32_t culledInstances_ = 0;
    uint32_t lod0Instances_ = 0;
    uint32_t lodReducedInstances_ = 0;
    TerrainAssets* lastAssets_ = nullptr;
    const ObjectDefManager* lastObjDefs_ = nullptr;
};

} // namespace WorldEditor
