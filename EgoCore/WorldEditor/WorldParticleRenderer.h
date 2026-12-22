#pragma once
#include <d3d11.h>
#include <d3dcompiler.h>
#include <directxmath.h>
#include <vector>
#include <string>
#include <unordered_map>
#include <filesystem>
#include <fstream>
#include <memory>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>

#include "egostb/bank_resolver.hpp"
#include "../Particles/ParticleParser.h"
#include "../Meshes/MeshParser.h"
#include "TerrainAssets.h"
#include "EnvironmentSystem.h"
#include "DynamicLightTypes.h"
#include "FrustumCuller.h"
#include "ObjectRenderer.h"

#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "d3dcompiler.lib")

extern ID3D11Device* g_pd3dDevice;
extern ID3D11DeviceContext* g_pd3dDeviceContext;

namespace WorldEditor {

class WorldParticleRenderer {
public:
    float maxRadius = 250.0f; // global particle render radius (m), set from Options
    std::string lastError;
    bool effectsBankLoaded = false;

    ~WorldParticleRenderer() {
        Shutdown();
    }

    void Shutdown() {
        ClearInstances();
        ClearResourceCaches();
        if (effectsFile_.is_open()) effectsFile_.close();
        effectIndex_.clear();
        emitterCache_.clear();
        effectsBankLoaded = false;
        loadedGameRoot_.clear();

        if (vsSprite_) { vsSprite_->Release(); vsSprite_ = nullptr; }
        if (psSprite_) { psSprite_->Release(); psSprite_ = nullptr; }
        if (layoutSprite_) { layoutSprite_->Release(); layoutSprite_ = nullptr; }
        if (cbSprite_) { cbSprite_->Release(); cbSprite_ = nullptr; }
        if (dynamicVB_) { dynamicVB_->Release(); dynamicVB_ = nullptr; dynamicVBCap_ = 0; }

        if (vsMesh_) { vsMesh_->Release(); vsMesh_ = nullptr; }
        if (psMesh_) { psMesh_->Release(); psMesh_ = nullptr; }
        if (layoutMesh_) { layoutMesh_->Release(); layoutMesh_ = nullptr; }
        if (cbMesh_) { cbMesh_->Release(); cbMesh_ = nullptr; }

        if (samplerWrap_) { samplerWrap_->Release(); samplerWrap_ = nullptr; }
        if (rsNoCull_) { rsNoCull_->Release(); rsNoCull_ = nullptr; }
        if (dsReadOnly_) { dsReadOnly_->Release(); dsReadOnly_ = nullptr; }
        if (dsReadWrite_) { dsReadWrite_->Release(); dsReadWrite_ = nullptr; }
        if (dsNoDepth_) { dsNoDepth_->Release(); dsNoDepth_ = nullptr; }
        if (blendOpaque_) { blendOpaque_->Release(); blendOpaque_ = nullptr; }
        for (int m = 0; m < 6; ++m) {
            for (int op = 0; op < 3; ++op) {
                if (blendStates_[m][op]) { blendStates_[m][op]->Release(); blendStates_[m][op] = nullptr; }
            }
        }
        if (defaultGlowSRV_) { defaultGlowSRV_->Release(); defaultGlowSRV_ = nullptr; }
        initialized_ = false;
    }

    void ClearInstances() {
        emitters_.clear();
        activeParticleLights_.clear();
        meshDrawList_.clear();
        preWaterBatches_.clear();
        postWaterBatches_.clear();
        dispBatches_.clear();
        preWaterVerts_.clear();
        postWaterVerts_.clear();
        dispVerts_.clear();
        totalEmitters_ = 0;
        visibleEmitters_ = 0;
        activeParticleCount_ = 0;
        drawnQuadCount_ = 0;
        missingEffectCount_ = 0;
    }

    void ClearResourceCaches() {
        for (auto& kv : texCache_) {
            if (kv.second.srv && kv.second.srv != defaultGlowSRV_) {
                kv.second.srv->Release();
            }
        }
        texCache_.clear();
        for (auto& kv : meshCache_) {
            if (kv.second.vb) kv.second.vb->Release();
            if (kv.second.ib) kv.second.ib->Release();
        }
        meshCache_.clear();
    }

    // Loads Data/Misc/pc/effects.big (PARTICLE_MAIN_PC) entry index
    bool LoadEffectsBank(const std::string& gameRoot) {
        if (gameRoot.empty()) return false;
        if (effectsBankLoaded && loadedGameRoot_ == gameRoot) return true;

        if (effectsFile_.is_open()) effectsFile_.close();
        effectIndex_.clear();
        emitterCache_.clear();
        effectsBankLoaded = false;
        loadedGameRoot_ = gameRoot;

        namespace fs = std::filesystem;
        fs::path root(gameRoot);
        std::vector<fs::path> candidates = {
            root / "Data" / "Misc" / "pc" / "effects.big",
            root / "Data" / "Misc" / "effects.big",
            root / "Resources" / "Data" / "Misc" / "pc" / "effects.big",
            root / "Resources" / "Data" / "Misc" / "effects.big"
        };

        std::string foundPath;
        for (const auto& c : candidates) {
            if (fs::exists(c)) {
                foundPath = c.string();
                break;
            }
        }
        if (foundPath.empty()) return false;

        effectsFile_.open(foundPath, std::ios::binary);
        if (!effectsFile_.is_open()) return false;

        char magic[4] = {};
        effectsFile_.read(magic, 4);
        if (std::memcmp(magic, "BIGB", 4) != 0) {
            effectsFile_.close();
            return false;
        }

        uint32_t version = 0, footOff = 0, footSz = 0;
        effectsFile_.read(reinterpret_cast<char*>(&version), 4);
        effectsFile_.read(reinterpret_cast<char*>(&footOff), 4);
        effectsFile_.read(reinterpret_cast<char*>(&footSz), 4);

        effectsFile_.seekg(footOff, std::ios::beg);
        uint32_t bankCount = 0;
        effectsFile_.read(reinterpret_cast<char*>(&bankCount), 4);

        struct SubBank {
            std::string name;
            uint32_t version = 0, entryCount = 0, offset = 0, size = 0, align = 0;
        };
        std::vector<SubBank> subBanks;
        subBanks.reserve(bankCount);
        for (uint32_t i = 0; i < bankCount; ++i) {
            SubBank sb;
            std::getline(effectsFile_, sb.name, '\0');
            effectsFile_.read(reinterpret_cast<char*>(&sb.version), 4);
            effectsFile_.read(reinterpret_cast<char*>(&sb.entryCount), 4);
            effectsFile_.read(reinterpret_cast<char*>(&sb.offset), 4);
            effectsFile_.read(reinterpret_cast<char*>(&sb.size), 4);
            effectsFile_.read(reinterpret_cast<char*>(&sb.align), 4);
            subBanks.push_back(std::move(sb));
        }

        int targetIdx = -1;
        for (int i = 0; i < static_cast<int>(subBanks.size()); ++i) {
            if (subBanks[i].name == "PARTICLE_MAIN_PC" || subBanks[i].name == "PARTICLE_MAIN") {
                targetIdx = i;
                break;
            }
        }
        if (targetIdx < 0 && !subBanks.empty()) targetIdx = 0;
        if (targetIdx < 0) {
            effectsFile_.close();
            return false;
        }

        const auto& sb = subBanks[targetIdx];
        effectsFile_.seekg(sb.offset, std::ios::beg);
        uint32_t statsCount = 0;
        effectsFile_.read(reinterpret_cast<char*>(&statsCount), 4);
        if (statsCount < 1000) {
            effectsFile_.seekg(static_cast<std::streamoff>(statsCount) * 8, std::ios::cur);
        }
        else {
            effectsFile_.seekg(-4, std::ios::cur);
        }

        auto readStr = [&]() -> std::string {
            uint32_t len = 0;
            effectsFile_.read(reinterpret_cast<char*>(&len), 4);
            if (!effectsFile_ || len == 0 || len > 4096) return "";
            std::string s(len, '\0');
            effectsFile_.read(&s[0], len);
            auto nul = s.find('\0');
            if (nul != std::string::npos) s.erase(nul);
            return s;
        };

        effectIndex_.reserve(sb.entryCount);
        for (uint32_t i = 0; i < sb.entryCount; ++i) {
            uint32_t eMagic = 0, id = 0, type = 0, size = 0, offset = 0, crc = 0;
            effectsFile_.read(reinterpret_cast<char*>(&eMagic), 4);
            effectsFile_.read(reinterpret_cast<char*>(&id), 4);
            effectsFile_.read(reinterpret_cast<char*>(&type), 4);
            effectsFile_.read(reinterpret_cast<char*>(&size), 4);
            effectsFile_.read(reinterpret_cast<char*>(&offset), 4);
            effectsFile_.read(reinterpret_cast<char*>(&crc), 4);
            std::string name = readStr();
            uint32_t ts = 0, depCount = 0;
            effectsFile_.read(reinterpret_cast<char*>(&ts), 4);
            effectsFile_.read(reinterpret_cast<char*>(&depCount), 4);
            for (uint32_t d = 0; d < depCount; ++d) readStr();
            uint32_t infoSize = 0;
            effectsFile_.read(reinterpret_cast<char*>(&infoSize), 4);
            if (infoSize > 0) effectsFile_.seekg(infoSize, std::ios::cur);

            if (!name.empty() && size > 0) {
                effectIndex_[ToUpper(name)] = { id, offset, size };
            }
        }

        effectsBankLoaded = !effectIndex_.empty();
        sortedEffectNames_.clear();
        sortedEffectNames_.reserve(effectIndex_.size());
        for (const auto& kv : effectIndex_) sortedEffectNames_.push_back(kv.first);
        std::sort(sortedEffectNames_.begin(), sortedEffectNames_.end());
        return effectsBankLoaded;
    }

    const std::vector<std::string>& GetAllEffectNames() const { return sortedEffectNames_; }

    // Builds live emitter instances from all ObjectRenderer particle spawns (.tng, CREATEPARTICLE, .def attachers/chimneys)
    // Preserves any active runtime Cutscene effects (CreateEffect / DummyEffect) across scene rebuilds.
    void BuildForSpawns(const std::vector<WorldParticleEmitterSpawn>& spawns, TerrainAssets* assets) {
        std::vector<RuntimeEmitter> preservedRuntime;
        for (auto& e : emitters_) {
            if (e.isCutsceneRuntime) preservedRuntime.push_back(std::move(e));
        }
        ClearInstances();
        lastAssets_ = assets;
        if (!effectsBankLoaded || !g_pd3dDevice || !EnsureInitialized()) {
            for (auto& pe : preservedRuntime) emitters_.push_back(std::move(pe));
            totalEmitters_ = static_cast<uint32_t>(emitters_.size());
            return;
        }
        if (spawns.empty()) {
            for (auto& pe : preservedRuntime) emitters_.push_back(std::move(pe));
            totalEmitters_ = static_cast<uint32_t>(emitters_.size());
            return;
        }

        emitters_.reserve(spawns.size() + preservedRuntime.size());
        uint32_t seedCounter = 0x13579BDFu;
        for (const auto& sp : spawns) {
            const CParticleEmitter* def = GetOrLoadEmitterDef(sp.particleName);
            if (!def) {
                missingEffectCount_++;
                continue;
            }
            // Skip 2D HUD effects; keep 3D screen-space displacement emitters for Phase 5 heat-haze refraction pass
            if (def->Emitter2D) continue;

            RuntimeEmitter em;
            em.spawn = sp;
            em.def = def;
            em.rngState = seedCounter;
            seedCounter = seedCounter * 1664525u + 1013904223u;
            BuildEmitterBasis(sp, em);

            // Compute initial conservative world AABB (DX Y-up) from emitter size & speeds
            float initExtent = 3.0f;
            em.systems.reserve(def->Systems.size());
            for (const auto& sDef : def->Systems) {
                if (!sDef.Enabled) continue;
                RuntimeSystem rs;
                rs.def = &sDef;
                for (const auto& c : sDef.Components) {
                    if (!c || !c->Enabled) continue;
                    if (c->ClassName == "CPSCEmitterGeneric") rs.emitterComp = static_cast<const CPSCEmitterGeneric*>(c.get());
                    else if (c->ClassName == "CPSCUpdateNormal") rs.updateComp = static_cast<const CPSCUpdateNormal*>(c.get());
                    else if (c->ClassName == "CPSCRenderSprite") rs.spriteComp = static_cast<const CPSCRenderSprite*>(c.get());
                    else if (c->ClassName == "CPSCSingleSprite") rs.singleSpriteComp = static_cast<const CPSCSingleSprite*>(c.get());
                    else if (c->ClassName == "CPSCRenderMesh") rs.meshComp = static_cast<const CPSCRenderMesh*>(c.get());
                    else if (c->ClassName == "CPSCLight") rs.lightComp = static_cast<const CPSCLight*>(c.get());
                    else if (c->ClassName == "CPSCOrbit") rs.orbitComp = static_cast<const CPSCOrbit*>(c.get());
                    else if (c->ClassName == "CPSCSpline") rs.splineComp = static_cast<const CPSCSpline*>(c.get());
                    else if (c->ClassName == "CPSCAttractor") rs.attractorComp = static_cast<const CPSCAttractor*>(c.get());
                }
                if (rs.emitterComp) {
                    float sz = rs.emitterComp->EmitterSize * (std::max)({ std::fabs(rs.emitterComp->NonUniformScaling.X), std::fabs(rs.emitterComp->NonUniformScaling.Y), std::fabs(rs.emitterComp->NonUniformScaling.Z), 1.0f });
                    initExtent = (std::max)(initExtent, sz + rs.emitterComp->MaxSpeed * 8.0f + 2.0f);
                }
                if (rs.singleSpriteComp) {
                    float ssz = (std::max)(rs.singleSpriteComp->StartRenderSize, rs.singleSpriteComp->EndRenderSize);
                    initExtent = (std::max)(initExtent, ssz * 1.5f + 1.5f);
                }
                if (rs.spriteComp) {
                    float ssz = (std::max)(rs.spriteComp->StartRenderSize, rs.spriteComp->EndRenderSize);
                    initExtent = (std::max)(initExtent, ssz * 1.5f + 1.5f);
                }
                if (rs.lightComp) {
                    float lr = (std::max)(rs.lightComp->LightStartRenderWorldRadius, rs.lightComp->LightEndRenderWorldRadius);
                    initExtent = (std::max)(initExtent, lr + 1.0f);
                }
                if (rs.emitterComp || rs.singleSpriteComp || rs.lightComp) {
                    InitSystemState(rs, em);
                    em.systems.push_back(std::move(rs));
                }
            }
            if (em.systems.empty()) continue;

            em.baseExtent = std::clamp(initExtent * (std::max)(0.5f, sp.scale), 2.5f, 40.0f);
            ResetEmitterBounds(em);

            // Pre-warm continuous emitters by ~1.5s (22 ticks at 15 Hz) so fire/smoke/sunbeams start alive
            if (def->ContinuousEmitter) {
                for (int w = 0; w < 22; ++w) {
                    TickEmitter(em, nullptr);
                }
                RecomputeEmitterBounds(em);
            }

            emitters_.push_back(std::move(em));
        }

        for (auto& pe : preservedRuntime) {
            emitters_.push_back(std::move(pe));
        }

        totalEmitters_ = static_cast<uint32_t>(emitters_.size());
    }

    // Spawns a live runtime particle effect during Cutscene playback (CreateEffect / DummyEffect #8)
    bool AddRuntimeEffect(const std::string& effectName, const DirectX::XMFLOAT3& worldPosDX, const std::string& tag, TerrainAssets* assets) {
        if (assets) lastAssets_ = assets;
        if (!effectsBankLoaded && assets) LoadEffectsBank(assets->GetGameRoot());
        if (!effectsBankLoaded || !g_pd3dDevice || !EnsureInitialized()) return false;
        const CParticleEmitter* def = GetOrLoadEmitterDef(effectName);
        if (!def || def->Emitter2D) return false;

        WorldParticleEmitterSpawn sp;
        sp.thingIndex = -1;
        sp.sectionIndex = 0;
        sp.particleName = effectName;
        // DX (X, Y_up, Z) -> Fable (X, Y, Z_up)
        sp.posFable = { worldPosDX.x, worldPosDX.z, worldPosDX.y };
        sp.fwdFable = { 0.0f, 1.0f, 0.0f };
        sp.upFable = { 0.0f, 0.0f, 1.0f };
        sp.scale = 1.0f;
        sp.fadeDistance = 160.0f;

        RuntimeEmitter em;
        em.spawn = sp;
        em.runtimeTag = tag.empty() ? "__CUTSCENE_UNTAGGED__" : tag;
        em.isCutsceneRuntime = true;
        em.def = def;
        em.rngState = static_cast<uint32_t>(emitters_.size() * 2654435761u + 0x13579BDFu);
        BuildEmitterBasis(sp, em);
        em.systems.reserve(def->Systems.size());
        float initExtent = 3.0f;
        for (const auto& sDef : def->Systems) {
            if (!sDef.Enabled) continue;
            RuntimeSystem rs;
            rs.def = &sDef;
            for (const auto& c : sDef.Components) {
                if (!c || !c->Enabled) continue;
                if (c->ClassName == "CPSCEmitterGeneric") rs.emitterComp = static_cast<const CPSCEmitterGeneric*>(c.get());
                else if (c->ClassName == "CPSCUpdateNormal") rs.updateComp = static_cast<const CPSCUpdateNormal*>(c.get());
                else if (c->ClassName == "CPSCRenderSprite") rs.spriteComp = static_cast<const CPSCRenderSprite*>(c.get());
                else if (c->ClassName == "CPSCSingleSprite") rs.singleSpriteComp = static_cast<const CPSCSingleSprite*>(c.get());
                else if (c->ClassName == "CPSCRenderMesh") rs.meshComp = static_cast<const CPSCRenderMesh*>(c.get());
                else if (c->ClassName == "CPSCLight") rs.lightComp = static_cast<const CPSCLight*>(c.get());
                else if (c->ClassName == "CPSCOrbit") rs.orbitComp = static_cast<const CPSCOrbit*>(c.get());
                else if (c->ClassName == "CPSCSpline") rs.splineComp = static_cast<const CPSCSpline*>(c.get());
                else if (c->ClassName == "CPSCAttractor") rs.attractorComp = static_cast<const CPSCAttractor*>(c.get());
            }
            if (rs.spriteComp) {
                float ssz = (std::max)(rs.spriteComp->StartRenderSize, rs.spriteComp->EndRenderSize);
                initExtent = (std::max)(initExtent, ssz * 1.5f + 1.5f);
            }
            if (rs.lightComp) {
                float lr = (std::max)(rs.lightComp->LightStartRenderWorldRadius, rs.lightComp->LightEndRenderWorldRadius);
                initExtent = (std::max)(initExtent, lr + 1.0f);
            }
            if (rs.emitterComp || rs.singleSpriteComp || rs.lightComp) {
                InitSystemState(rs, em);
                em.systems.push_back(std::move(rs));
            }
        }
        if (em.systems.empty()) return false;
        em.baseExtent = std::clamp(initExtent, 3.0f, 40.0f);
        ResetEmitterBounds(em);
        if (def->ContinuousEmitter) {
            for (int w = 0; w < 10; ++w) TickEmitter(em, nullptr);
            RecomputeEmitterBounds(em);
        }
        emitters_.push_back(std::move(em));
        totalEmitters_ = static_cast<uint32_t>(emitters_.size());
        return true;
    }

    bool UpdateRuntimeEffectPosition(const std::string& tag, const DirectX::XMFLOAT3& worldPosDX) {
        bool updated = false;
        for (auto& em : emitters_) {
            if (em.isCutsceneRuntime && em.runtimeTag == tag) {
                em.spawn.posFable = { worldPosDX.x, worldPosDX.z, worldPosDX.y };
                BuildEmitterBasis(em.spawn, em);
                ResetEmitterBounds(em);
                updated = true;
            }
        }
        return updated;
    }

    void RemoveRuntimeEffect(const std::string& tag) {
        emitters_.erase(
            std::remove_if(emitters_.begin(), emitters_.end(), [&](const RuntimeEmitter& e) {
                return e.isCutsceneRuntime && e.runtimeTag == tag;
            }),
            emitters_.end());
        totalEmitters_ = static_cast<uint32_t>(emitters_.size());
    }

    void ClearRuntimeEffects() {
        emitters_.erase(
            std::remove_if(emitters_.begin(), emitters_.end(), [](const RuntimeEmitter& e) {
                return e.isCutsceneRuntime;
            }),
            emitters_.end());
        totalEmitters_ = static_cast<uint32_t>(emitters_.size());
    }

    // Steps 15 Hz FableWin simulation for visible emitters & builds GPU vertex batches
    void Update(
        float dt,
        const FrustumCuller& frustum,
        const DirectX::XMFLOAT3& camPosDX,
        const DirectX::XMMATRIX& viewMat,
        const std::vector<ObjectRenderer::SectionInfo>& sections,
        const std::function<float(float, float)>& terrainHeightFn,
        bool enableFrustumCull,
        float lodDistanceScale)
    {
        activeParticleLights_.clear();
        meshDrawList_.clear();
        preWaterBatches_.clear();
        postWaterBatches_.clear();
        dispBatches_.clear();
        preWaterVerts_.clear();
        postWaterVerts_.clear();
        dispVerts_.clear();
        visibleEmitters_ = 0;
        activeParticleCount_ = 0;
        drawnQuadCount_ = 0;

        if (emitters_.empty() || !g_pd3dDeviceContext || !EnsureInitialized()) return;

        float clampedDt = std::clamp(dt, 0.0f, 0.1f);
        float distScale = (std::max)(0.25f, lodDistanceScale);

        // Extract DX camera basis vectors (right, up, forward) from view matrix
        DirectX::XMFLOAT4X4 vm;
        DirectX::XMStoreFloat4x4(&vm, viewMat);
        DirectX::XMFLOAT3 camRight = { vm._11, vm._21, vm._31 };
        DirectX::XMFLOAT3 camUp    = { vm._12, vm._22, vm._32 };
        DirectX::XMFLOAT3 camFwd   = { vm._13, vm._23, vm._33 };

        struct PendingQuad {
            ID3D11ShaderResourceView* srv;
            uint8_t blendMode;
            uint8_t blendOp;
            bool zWrite;
            bool readZ;
            bool isLit;
            bool preWater;
            SpriteVertex v[6];
        };
        std::vector<PendingQuad> pendingPre;
        std::vector<PendingQuad> pendingPost;
        std::vector<PendingQuad> pendingDisp;
        pendingPre.reserve(512);
        pendingPost.reserve(4096);
        pendingDisp.reserve(256);

        for (auto& em : emitters_) {
            // Section visibility check
            if (em.spawn.sectionIndex >= 0 && em.spawn.sectionIndex < static_cast<int>(sections.size()) &&
                !sections[em.spawn.sectionIndex].enabled) {
                continue;
            }

            // Distance & exact bounding-box frustum culling
            DirectX::XMFLOAT3 emDX = { em.spawn.posFable.x, em.spawn.posFable.z, em.spawn.posFable.y };
            float dx = emDX.x - camPosDX.x;
            float dy = emDX.y - camPosDX.y;
            float dz = emDX.z - camPosDX.z;
            float distSq = dx * dx + dy * dy + dz * dz;
            float rawMaxDraw = (em.def->MaxDrawDistance > 1.0f) ? em.def->MaxDrawDistance : em.spawn.fadeDistance;
            // Editor free-fly camera sits farther than the hero; boost short MaxDrawDistance (e.g. SUNBEAMS 25m -> 120m)
            float maxDraw = (std::max)(rawMaxDraw * 3.0f, 120.0f) * distScale;

            // User-configured global particle radius (Options -> Particle Render Radius) always applies
            if (distSq > maxRadius * maxRadius) continue;
            if (maxDraw > maxRadius) maxDraw = maxRadius;

            if (enableFrustumCull) {
                if (distSq > maxDraw * maxDraw) continue;
                if (!frustum.TestAABB(em.worldMinDX, em.worldMaxDX)) continue;
            }

            visibleEmitters_++;

            // Distance fade factor (FableWin near FadeInStart..FadeInEnd and far FadeOutStart..MaxDrawDistance)
            float dist = std::sqrt(distSq);
            float distFade = 1.0f;
            if (em.def->FadeInEnd > em.def->FadeInStart + 0.01f && dist < em.def->FadeInEnd) {
                float nearF = std::clamp((dist - em.def->FadeInStart) / (em.def->FadeInEnd - em.def->FadeInStart), 0.35f, 1.0f);
                distFade *= nearF;
            }
            float fadeStart = (em.def->FadeOutStart > 0.0f && em.def->FadeOutStart < maxDraw)
                ? (std::max)(em.def->FadeOutStart * 3.0f, maxDraw * 0.72f)
                : maxDraw * 0.75f;
            if (dist > fadeStart && maxDraw > fadeStart + 0.01f) {
                distFade *= std::clamp(1.0f - (dist - fadeStart) / (maxDraw - fadeStart), 0.0f, 1.0f);
            }
            if (distFade <= 0.002f) continue;

            // Advance 15 Hz simulation
            em.tickAccum += clampedDt;
            int ticksRun = 0;
            while (em.tickAccum >= kOneOverTickRate && ticksRun < 3) {
                em.tickAccum -= kOneOverTickRate;
                TickEmitter(em, terrainHeightFn);
                ticksRun++;
            }
            if (ticksRun > 0) {
                RecomputeEmitterBounds(em);
            }
            float interp = std::clamp(em.tickAccum * kTickRate, 0.0f, 1.0f);

            // Emit render geometry & dynamic lights for each system
            bool isDisp = em.def->IsScreenDisplacement;
            bool preWater = em.def->PreWaterEffect;
            bool zWrite = isDisp ? false : em.def->ZBufferWriteable;
            bool readZ = em.def->ReadZBuffer;
            auto& targetPending = isDisp ? pendingDisp : (preWater ? pendingPre : pendingPost);

            for (auto& sys : em.systems) {
                activeParticleCount_ += static_cast<uint32_t>(sys.particles.size());

                // 1. CPSCLight -> export real dynamic scene light
                if (sys.lightComp && sys.lightComp->LightEnabled) {
                    EvaluateParticleLight(em, sys, distFade);
                }

                // 2. CPSCSingleSprite (LAMPGLOW, SUNBEAMS, halos, etc.)
                if (sys.singleSpriteComp && sys.singleSpriteComp->Visible) {
                    EmitSingleSprite(em, sys, *sys.singleSpriteComp, interp, distFade, zWrite, readZ, preWater, camPosDX, camRight, camUp, camFwd, targetPending);
                }

                // 3. CPSCRenderSprite (multi-particle billboards, 3D faceme, crossed sprites, trails)
                if (sys.spriteComp && sys.spriteComp->Visible && !sys.particles.empty()) {
                    EmitRenderSprites(em, sys, *sys.spriteComp, interp, distFade, zWrite, readZ, preWater, camPosDX, camRight, camUp, camFwd, targetPending);
                }

                // 4. CPSCRenderMesh (3D mesh particles + optional mesh ribbon trails)
                if (sys.meshComp && sys.meshComp->Visible && !sys.particles.empty()) {
                    EmitRenderMeshes(em, sys, *sys.meshComp, interp, distFade, zWrite, readZ, preWater, camPosDX, camRight, targetPending);
                }
            }
        }

        // Sort & pack batches by render state for minimal draw calls
        auto buildBatches = [&](std::vector<PendingQuad>& src, std::vector<SpriteVertex>& outVerts, std::vector<DrawBatch>& outBatches) {
            if (src.empty()) return;
            std::sort(src.begin(), src.end(), [](const PendingQuad& a, const PendingQuad& b) {
                if (a.zWrite != b.zWrite) return a.zWrite > b.zWrite; // opaque z-writing first
                if (a.readZ != b.readZ) return a.readZ > b.readZ;
                if (a.blendMode != b.blendMode) return a.blendMode < b.blendMode;
                if (a.blendOp != b.blendOp) return a.blendOp < b.blendOp;
                if (a.isLit != b.isLit) return a.isLit < b.isLit;
                return a.srv < b.srv;
            });

            outVerts.reserve(src.size() * 6);
            drawnQuadCount_ += static_cast<uint32_t>(src.size());

            for (const auto& q : src) {
                if (outBatches.empty() ||
                    outBatches.back().srv != q.srv ||
                    outBatches.back().blendMode != q.blendMode ||
                    outBatches.back().blendOp != q.blendOp ||
                    outBatches.back().zWrite != q.zWrite ||
                    outBatches.back().readZ != q.readZ ||
                    outBatches.back().isLit != q.isLit) {
                    DrawBatch b;
                    b.srv = q.srv;
                    b.blendMode = q.blendMode;
                    b.blendOp = q.blendOp;
                    b.zWrite = q.zWrite;
                    b.readZ = q.readZ;
                    b.isLit = q.isLit;
                    b.startVertex = static_cast<UINT>(outVerts.size());
                    b.vertexCount = 0;
                    outBatches.push_back(b);
                }
                for (int k = 0; k < 6; ++k) outVerts.push_back(q.v[k]);
                outBatches.back().vertexCount += 6;
            }
        };

        buildBatches(pendingPre, preWaterVerts_, preWaterBatches_);
        buildBatches(pendingPost, postWaterVerts_, postWaterBatches_);
        buildBatches(pendingDisp, dispVerts_, dispBatches_);
    }

    bool HasDisplacementParticles() const {
        return !dispVerts_.empty() && !dispBatches_.empty();
    }

    // Phase 5: Renders IsScreenDisplacement normal-map particle quads into the displacement RT
    void RenderDisplacement(
        const DirectX::XMMATRIX& vpMatTransposed,
        const DirectX::XMFLOAT3& camPosDX,
        const DirectX::XMFLOAT3& camForwardDX,
        const EvaluatedEnvironment& env)
    {
        if (!g_pd3dDeviceContext || !EnsureInitialized() || dispVerts_.empty() || dispBatches_.empty()) return;

        if (!dynamicVB_ || dynamicVBCap_ < dispVerts_.size()) {
            if (dynamicVB_) { dynamicVB_->Release(); dynamicVB_ = nullptr; }
            dynamicVBCap_ = (std::max)(dispVerts_.size() + dispVerts_.size() / 4 + 1024, static_cast<size_t>(4096));
            D3D11_BUFFER_DESC vbd = {};
            vbd.ByteWidth = static_cast<UINT>(dynamicVBCap_ * sizeof(SpriteVertex));
            vbd.Usage = D3D11_USAGE_DYNAMIC;
            vbd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
            vbd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
            if (FAILED(g_pd3dDevice->CreateBuffer(&vbd, nullptr, &dynamicVB_))) {
                dynamicVBCap_ = 0;
                return;
            }
        }
        D3D11_MAPPED_SUBRESOURCE mapped = {};
        if (FAILED(g_pd3dDeviceContext->Map(dynamicVB_, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) return;
        std::memcpy(mapped.pData, dispVerts_.data(), dispVerts_.size() * sizeof(SpriteVertex));
        g_pd3dDeviceContext->Unmap(dynamicVB_, 0);

        UINT stride = sizeof(SpriteVertex);
        UINT offset = 0;
        g_pd3dDeviceContext->IASetInputLayout(layoutSprite_);
        g_pd3dDeviceContext->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        g_pd3dDeviceContext->IASetVertexBuffers(0, 1, &dynamicVB_, &stride, &offset);
        g_pd3dDeviceContext->VSSetShader(vsSprite_, nullptr, 0);
        g_pd3dDeviceContext->PSSetShader(psSprite_, nullptr, 0);
        g_pd3dDeviceContext->VSSetConstantBuffers(0, 1, &cbSprite_);
        g_pd3dDeviceContext->PSSetConstantBuffers(0, 1, &cbSprite_);
        g_pd3dDeviceContext->PSSetSamplers(0, 1, &samplerWrap_);
        g_pd3dDeviceContext->RSSetState(rsNoCull_);
        g_pd3dDeviceContext->OMSetDepthStencilState(dsReadOnly_, 0);

        float bf[4] = { 0, 0, 0, 0 };
        // Blend normal-map displacement quads with alpha blend so neutral (0.5,0.5) background stays undisturbed outside mask
        g_pd3dDeviceContext->OMSetBlendState(blendStates_[2][0], bf, 0xFFFFFFFF);
        for (const auto& b : dispBatches_) {
            if (b.vertexCount == 0 || !b.srv) continue;
            D3D11_MAPPED_SUBRESOURCE cm = {};
            if (SUCCEEDED(g_pd3dDeviceContext->Map(cbSprite_, 0, D3D11_MAP_WRITE_DISCARD, 0, &cm))) {
                auto* cb = reinterpret_cast<SpriteCB*>(cm.pData);
                cb->viewProj = vpMatTransposed;
                cb->camPos = { camPosDX.x, camPosDX.y, camPosDX.z, 0.0f };
                cb->camForward = { camForwardDX.x, camForwardDX.y, camForwardDX.z, 0.0f };
                cb->fogColor = { 0.5f, 0.5f, 0.0f, 0.0f }; // No fog on normal-map displacement values!
                cb->fogParams = { 10000.0f, 20000.0f, 2.0f, 0.0f };
                cb->envTint = { 1.0f, 1.0f, 1.0f, 0.0f };
                g_pd3dDeviceContext->Unmap(cbSprite_, 0);
            }
            g_pd3dDeviceContext->PSSetShaderResources(0, 1, &b.srv);
            g_pd3dDeviceContext->Draw(b.vertexCount, b.startVertex);
        }
        g_pd3dDeviceContext->OMSetBlendState(nullptr, bf, 0xFFFFFFFF);
        g_pd3dDeviceContext->OMSetDepthStencilState(dsReadWrite_, 0);
        ID3D11ShaderResourceView* nullSRV = nullptr;
        g_pd3dDeviceContext->PSSetShaderResources(0, 1, &nullSRV);
    }

    // Merges active CPSCLight particle lights into LandscapeRenderer's FableLightSpatialGrid before grid build & GPU upload
    void AppendDynamicLights(const DirectX::XMFLOAT3& camPosDX, LightCBData& ioCB, FableLightSpatialGrid& ioGrid, float maxLightDist = 180.0f) const {
        if (activeParticleLights_.empty()) return;
        size_t cur = ioGrid.lights.size();
        if (cur >= static_cast<size_t>(kMaxSceneLights)) return;

        std::vector<std::pair<float, size_t>> order;
        order.reserve(activeParticleLights_.size());
        for (size_t i = 0; i < activeParticleLights_.size(); ++i) {
            const auto& L = activeParticleLights_[i];
            float dx = L.posDX.x - camPosDX.x;
            float dy = L.posDX.y - camPosDX.y;
            float dz = L.posDX.z - camPosDX.z;
            float distSq = dx * dx + dy * dy + dz * dz;
            float cullR = maxLightDist + L.outerR;
            if (distSq > cullR * cullR) continue;
            order.push_back({ distSq, i });
        }
        size_t slots = static_cast<size_t>(kMaxSceneLights) - cur;
        if (order.size() > slots) {
            std::partial_sort(order.begin(), order.begin() + slots, order.end());
            order.resize(slots);
        }
        for (const auto& o : order) {
            const auto& src = activeParticleLights_[o.second];
            float innerR = (std::max)(0.0f, src.innerR);
            float outerR = (std::max)(0.15f, src.outerR);
            float invAttenDistSq = 0.0f;
            float attenConst = 0.0f;
            ComputeFablePointLightAtten(innerR, outerR, invAttenDistSq, attenConst);
            ScenePointLightCPU cpu;
            cpu.posDX = src.posDX;
            cpu.outerR = outerR;
            cpu.outerRSq = outerR * outerR;
            cpu.gpu.posInvAtten = { src.posDX.x, src.posDX.y, src.posDX.z, invAttenDistSq };
            cpu.gpu.colAttenC   = { src.col[0], src.col[1], src.col[2], attenConst };
            ioGrid.lights.push_back(cpu);
        }
        ioCB.lightHeader.x = static_cast<float>(ioGrid.lights.size());
    }

    void Render(
        const DirectX::XMMATRIX& vpMatTransposed,
        const DirectX::XMFLOAT3& camPosDX,
        const DirectX::XMFLOAT3& camForwardDX,
        const EvaluatedEnvironment& env,
        bool preWaterPass)
    {
        if (!g_pd3dDeviceContext || !EnsureInitialized()) return;

        // 1. Render 3D mesh particles belonging to this pass
        RenderMeshParticles(vpMatTransposed, camPosDX, camForwardDX, env, preWaterPass);

        // 2. Render sprite & trail batches belonging to this pass
        const auto& verts = preWaterPass ? preWaterVerts_ : postWaterVerts_;
        const auto& batches = preWaterPass ? preWaterBatches_ : postWaterBatches_;
        if (verts.empty() || batches.empty()) return;

        // Grow dynamic VB if needed
        if (!dynamicVB_ || dynamicVBCap_ < verts.size()) {
            if (dynamicVB_) { dynamicVB_->Release(); dynamicVB_ = nullptr; }
            dynamicVBCap_ = (std::max)(verts.size() + verts.size() / 4 + 1024, static_cast<size_t>(4096));
            D3D11_BUFFER_DESC vbd = {};
            vbd.ByteWidth = static_cast<UINT>(dynamicVBCap_ * sizeof(SpriteVertex));
            vbd.Usage = D3D11_USAGE_DYNAMIC;
            vbd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
            vbd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
            if (FAILED(g_pd3dDevice->CreateBuffer(&vbd, nullptr, &dynamicVB_))) {
                dynamicVBCap_ = 0;
                return;
            }
        }

        D3D11_MAPPED_SUBRESOURCE mapped = {};
        if (FAILED(g_pd3dDeviceContext->Map(dynamicVB_, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) return;
        std::memcpy(mapped.pData, verts.data(), verts.size() * sizeof(SpriteVertex));
        g_pd3dDeviceContext->Unmap(dynamicVB_, 0);

        UINT stride = sizeof(SpriteVertex);
        UINT offset = 0;
        g_pd3dDeviceContext->IASetInputLayout(layoutSprite_);
        g_pd3dDeviceContext->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        g_pd3dDeviceContext->IASetVertexBuffers(0, 1, &dynamicVB_, &stride, &offset);
        g_pd3dDeviceContext->VSSetShader(vsSprite_, nullptr, 0);
        g_pd3dDeviceContext->PSSetShader(psSprite_, nullptr, 0);
        g_pd3dDeviceContext->VSSetConstantBuffers(0, 1, &cbSprite_);
        g_pd3dDeviceContext->PSSetConstantBuffers(0, 1, &cbSprite_);
        g_pd3dDeviceContext->PSSetSamplers(0, 1, &samplerWrap_);
        g_pd3dDeviceContext->RSSetState(rsNoCull_);

        float bf[4] = { 0, 0, 0, 0 };
        for (const auto& b : batches) {
            if (b.vertexCount == 0 || !b.srv) continue;

            if (!b.readZ) {
                g_pd3dDeviceContext->OMSetDepthStencilState(dsNoDepth_, 0);
            }
            else if (b.zWrite) {
                g_pd3dDeviceContext->OMSetDepthStencilState(dsReadWrite_, 0);
            }
            else {
                g_pd3dDeviceContext->OMSetDepthStencilState(dsReadOnly_, 0);
            }

            if (b.zWrite) {
                g_pd3dDeviceContext->OMSetBlendState(blendOpaque_, bf, 0xFFFFFFFF);
            }
            else {
                uint8_t bm = (b.blendMode < 6) ? b.blendMode : 2;
                uint8_t bo = (b.blendOp < 3) ? b.blendOp : 0;
                g_pd3dDeviceContext->OMSetBlendState(blendStates_[bm][bo], bf, 0xFFFFFFFF);
            }

            D3D11_MAPPED_SUBRESOURCE cm = {};
            if (SUCCEEDED(g_pd3dDeviceContext->Map(cbSprite_, 0, D3D11_MAP_WRITE_DISCARD, 0, &cm))) {
                auto* cb = reinterpret_cast<SpriteCB*>(cm.pData);
                cb->viewProj = vpMatTransposed;
                cb->camPos = { camPosDX.x, camPosDX.y, camPosDX.z, 0.0f };
                cb->camForward = { camForwardDX.x, camForwardDX.y, camForwardDX.z, 0.0f };
                cb->fogColor = { env.fogColor.x, env.fogColor.y, env.fogColor.z, env.fogAlpha };
                cb->fogParams = { env.fogStartZ, env.fogEndZ, static_cast<float>(b.blendMode), b.zWrite ? 1.0f : 0.0f };
                float litR = b.isLit ? std::clamp(env.ambientColor.x + env.diffuseColor.x * 0.65f, 0.25f, 1.5f) : 1.0f;
                float litG = b.isLit ? std::clamp(env.ambientColor.y + env.diffuseColor.y * 0.65f, 0.25f, 1.5f) : 1.0f;
                float litB = b.isLit ? std::clamp(env.ambientColor.z + env.diffuseColor.z * 0.65f, 0.25f, 1.5f) : 1.0f;
                cb->envTint = { litR, litG, litB, b.isLit ? 1.0f : 0.0f };
                g_pd3dDeviceContext->Unmap(cbSprite_, 0);
            }

            g_pd3dDeviceContext->PSSetShaderResources(0, 1, &b.srv);
            g_pd3dDeviceContext->Draw(b.vertexCount, b.startVertex);
        }

        g_pd3dDeviceContext->OMSetBlendState(nullptr, bf, 0xFFFFFFFF);
        g_pd3dDeviceContext->OMSetDepthStencilState(dsReadWrite_, 0);
        ID3D11ShaderResourceView* nullSRV = nullptr;
        g_pd3dDeviceContext->PSSetShaderResources(0, 1, &nullSRV);
    }

    uint32_t GetTotalEmitterCount() const { return totalEmitters_; }
    uint32_t GetVisibleEmitterCount() const { return visibleEmitters_; }
    uint32_t GetActiveParticleCount() const { return activeParticleCount_; }
    uint32_t GetDrawnQuadCount() const { return drawnQuadCount_; }
    uint32_t GetMissingEffectCount() const { return missingEffectCount_; }
    size_t GetEffectsBankEntryCount() const { return effectIndex_.size(); }

private:
    static constexpr float kTickRate = 15.0f;
    static constexpr float kOneOverTickRate = 1.0f / 15.0f;
    static constexpr float kTwoPi = 6.28318530718f;
    static constexpr float kPi = 3.14159265359f;
    static constexpr size_t kMaxParticlesPerSystem = 256;

    struct Vec3 {
        float x = 0.0f, y = 0.0f, z = 0.0f;
        Vec3 operator+(const Vec3& o) const { return { x + o.x, y + o.y, z + o.z }; }
        Vec3 operator-(const Vec3& o) const { return { x - o.x, y - o.y, z - o.z }; }
        Vec3 operator*(float s) const { return { x * s, y * s, z * s }; }
        Vec3& operator+=(const Vec3& o) { x += o.x; y += o.y; z += o.z; return *this; }
        Vec3& operator*=(float s) { x *= s; y *= s; z *= s; return *this; }
    };

    static float Dot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
    static Vec3 Cross(const Vec3& a, const Vec3& b) {
        return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x };
    }
    static float LenSq(const Vec3& v) { return v.x * v.x + v.y * v.y + v.z * v.z; }
    static float Len(const Vec3& v) { return std::sqrt(LenSq(v)); }
    static Vec3 Norm(const Vec3& v, const Vec3& fb) {
        float l2 = LenSq(v);
        if (l2 > 1e-8f) { float inv = 1.0f / std::sqrt(l2); return { v.x * inv, v.y * inv, v.z * inv }; }
        return fb;
    }

    static std::string ToUpper(std::string s) {
        std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
        return s;
    }

    static float Rand01(uint32_t& s) {
        s = s * 1664525u + 1013904223u;
        return static_cast<float>((s >> 8) & 0x00FFFFFFu) / 16777216.0f;
    }
    static float RandRange(uint32_t& s, float lo, float hi) {
        if (hi <= lo) return lo;
        return lo + Rand01(s) * (hi - lo);
    }
    static Vec3 RandUnit3D(uint32_t& s) {
        float z = RandRange(s, -1.0f, 1.0f);
        float a = Rand01(s) * kTwoPi;
        float r = std::sqrt((std::max)(0.0f, 1.0f - z * z));
        return { r * std::cos(a), r * std::sin(a), z };
    }
    static Vec3 RandUnitSphere(uint32_t& s) {
        Vec3 u = RandUnit3D(s);
        float r = std::cbrt(Rand01(s));
        return u * r;
    }

    struct EffectIndexEntry {
        uint32_t id = 0;
        uint32_t offset = 0;
        uint32_t size = 0;
    };

    struct ParticleTexRes {
        ID3D11ShaderResourceView* srv = nullptr;
        uint32_t width = 64, height = 64;
        uint32_t frameWidth = 64, frameHeight = 64;
        uint32_t frameCount = 1;
        bool isSpriteSheet = false;
    };

    struct ParticleMeshSub {
        uint32_t indexStart = 0;
        uint32_t indexCount = 0;
        ID3D11ShaderResourceView* srv = nullptr;
    };

    struct ParticleMeshRes {
        ID3D11Buffer* vb = nullptr;
        ID3D11Buffer* ib = nullptr;
        std::vector<ParticleMeshSub> subs;
        float bsRadius = 100.0f;
        DirectX::XMFLOAT3 bsCenterDX = { 0.0f, 0.0f, 0.0f };
        bool attempted = false;
    };

    struct SpriteVertex {
        DirectX::XMFLOAT3 pos;
        DirectX::XMFLOAT3 uvSlice; // u, v, slice
        DirectX::XMFLOAT4 color;
    };

    struct SpriteCB {
        DirectX::XMMATRIX viewProj;
        DirectX::XMFLOAT4 camPos;
        DirectX::XMFLOAT4 camForward; // xyz = normalized camForward (View-Z fog)
        DirectX::XMFLOAT4 fogColor;  // rgb = fogColor, w = fogAlpha
        DirectX::XMFLOAT4 fogParams; // x = fogStartZ, y = fogEndZ, z = blendMode, w = zWrite
        DirectX::XMFLOAT4 envTint;   // rgb = tint, w = isLit
    };

    struct MeshParticleCB {
        DirectX::XMMATRIX world;
        DirectX::XMMATRIX viewProj;
        DirectX::XMFLOAT4 tint;
        DirectX::XMFLOAT4 fogColor;  // rgb = fogColor, w = fogAlpha
        DirectX::XMFLOAT4 camFog;    // xyz = camPos, w = hasTex
        DirectX::XMFLOAT4 camForward; // xyz = normalized camForward (View-Z fog)
        DirectX::XMFLOAT4 fogParams; // x = fogStartZ, y = fogEndZ, z = blendMode, w = zWrite
    };

    struct DrawBatch {
        ID3D11ShaderResourceView* srv = nullptr;
        uint8_t blendMode = 2;
        uint8_t blendOp = 0;
        bool zWrite = false;
        bool readZ = true;
        bool isLit = false;
        UINT startVertex = 0;
        UINT vertexCount = 0;
    };

    struct MeshDrawItem {
        const ParticleMeshRes* mesh = nullptr;
        DirectX::XMMATRIX world;
        DirectX::XMFLOAT4 color;
        uint8_t blendMode = 2;
        uint8_t blendOp = 0;
        bool zWrite = false;
        bool readZ = true;
        bool preWater = false;
    };

    static constexpr int kMaxTrailPts = 32; // >2.0s at 15 Hz (matches FableWin trail_max_delay = 2.0s)

    struct SimParticle {
        Vec3 pos;
        Vec3 prevPos;
        Vec3 vel;
        Vec3 trail[kMaxTrailPts];
        int trailCount = 0;
        float ageTicks = 0.0f;
        float lifeTicks = 15.0f;
        float creationSubTick = 0.0f;
        float angleRad = 0.0f;
        float prevAngleRad = 0.0f;
        float angleSpeedRadPerTick = 0.0f;
        Vec3 rotAxis = { 0.0f, 0.0f, 1.0f };
        DirectX::XMFLOAT4 orientFable = { 0.0f, 0.0f, 0.0f, 1.0f };     // Fable Z-up quaternion
        DirectX::XMFLOAT4 prevOrientFable = { 0.0f, 0.0f, 0.0f, 1.0f };
        DirectX::XMFLOAT4 orientChangeFable = { 0.0f, 0.0f, 0.0f, 1.0f };
        float randSeed = 0.0f;
        bool firstTick = true;
    };

    struct RuntimeSystem {
        const CParticleSystem* def = nullptr;
        const CPSCEmitterGeneric* emitterComp = nullptr;
        const CPSCUpdateNormal* updateComp = nullptr;
        const CPSCRenderSprite* spriteComp = nullptr;
        const CPSCSingleSprite* singleSpriteComp = nullptr;
        const CPSCRenderMesh* meshComp = nullptr;
        const CPSCLight* lightComp = nullptr;
        const CPSCOrbit* orbitComp = nullptr;
        const CPSCSpline* splineComp = nullptr;
        const CPSCAttractor* attractorComp = nullptr;

        int lifeTimer = 0;
        float nextGenerateTime = 0.0f;
        bool finishedGenerating = false;
        float restartWaitTicks = 0.0f;
        float systemAgeTicks = 0.0f;
        float orbitPhase[3] = { 0.0f, 0.0f, 0.0f };
        float orbitSpeed[3] = { 0.0f, 0.0f, 0.0f };
        Vec3 lastOrbitTangent = { 0.0f, 1.0f, 0.0f };
        std::vector<Vec3> singleSpriteTrail;
        std::vector<SimParticle> particles;
    };

    struct RuntimeEmitter {
        WorldParticleEmitterSpawn spawn;
        bool isCutsceneRuntime = false;
        std::string runtimeTag;
        const CParticleEmitter* def = nullptr;
        Vec3 origin = {};
        Vec3 axisX = { 1, 0, 0 };
        Vec3 axisY = { 0, 1, 0 };
        Vec3 axisZ = { 0, 0, 1 };
        float scale = 1.0f;
        float baseExtent = 4.0f;
        DirectX::XMFLOAT3 worldMinDX = {};
        DirectX::XMFLOAT3 worldMaxDX = {};
        float tickAccum = 0.0f;
        uint32_t rngState = 1;
        std::vector<RuntimeSystem> systems;
    };

    static void BuildEmitterBasis(const WorldParticleEmitterSpawn& sp, RuntimeEmitter& em) {
        em.origin = { sp.posFable.x, sp.posFable.y, sp.posFable.z };
        em.scale = std::clamp(sp.scale, 0.05f, 20.0f);
        Vec3 u = Norm({ sp.upFable.x, sp.upFable.y, sp.upFable.z }, { 0.0f, 0.0f, 1.0f });
        Vec3 f = { sp.fwdFable.x, sp.fwdFable.y, sp.fwdFable.z };
        Vec3 r = Cross(f, u);
        if (LenSq(r) < 1e-6f) {
            Vec3 alt = (std::fabs(u.z) < 0.9f) ? Vec3{ 0, 0, 1 } : Vec3{ 0, 1, 0 };
            r = Cross(alt, u);
        }
        r = Norm(r, { 1.0f, 0.0f, 0.0f });
        f = Norm(Cross(u, r), { 0.0f, 1.0f, 0.0f });
        em.axisX = r;
        em.axisY = f;
        em.axisZ = u;
    }

    static Vec3 LocalToWorldVec(const RuntimeEmitter& em, const Vec3& v) {
        return em.axisX * v.x + em.axisY * v.y + em.axisZ * v.z;
    }
    static Vec3 LocalToWorldPos(const RuntimeEmitter& em, const Vec3& p) {
        return em.origin + LocalToWorldVec(em, p) * em.scale;
    }
    static DirectX::XMFLOAT3 FableToDX(const Vec3& p) {
        return { p.x, p.z, p.y };
    }

    static void ResetEmitterBounds(RuntimeEmitter& em) {
        DirectX::XMFLOAT3 c = FableToDX(em.origin);
        float r = em.baseExtent;
        em.worldMinDX = { c.x - r, c.y - r, c.z - r };
        em.worldMaxDX = { c.x + r, c.y + r, c.z + r };
    }

    static void RecomputeEmitterBounds(RuntimeEmitter& em) {
        DirectX::XMFLOAT3 c = FableToDX(em.origin);
        float pad = 1.5f;
        DirectX::XMFLOAT3 bmin = { c.x - em.baseExtent * 0.5f, c.y - em.baseExtent * 0.5f, c.z - em.baseExtent * 0.5f };
        DirectX::XMFLOAT3 bmax = { c.x + em.baseExtent * 0.5f, c.y + em.baseExtent * 0.5f, c.z + em.baseExtent * 0.5f };
        for (const auto& sys : em.systems) {
            bool stay = sys.updateComp && sys.updateComp->StayWithEmitter;
            float sprPad = pad;
            if (sys.spriteComp) {
                sprPad = (std::max)(sprPad, (std::max)(sys.spriteComp->StartRenderSize, sys.spriteComp->EndRenderSize));
            }
            if (sys.meshComp) {
                float mSz = (std::max)({ sys.meshComp->StartRenderSize.X, sys.meshComp->StartRenderSize.Y, sys.meshComp->StartRenderSize.Z,
                                         sys.meshComp->EndRenderSize.X,   sys.meshComp->EndRenderSize.Y,   sys.meshComp->EndRenderSize.Z });
                sprPad = (std::max)(sprPad, mSz * em.scale);
            }
            for (const auto& p : sys.particles) {
                Vec3 wp = stay ? LocalToWorldPos(em, p.pos) : p.pos;
                DirectX::XMFLOAT3 d = FableToDX(wp);
                bmin.x = (std::min)(bmin.x, d.x - sprPad);
                bmin.y = (std::min)(bmin.y, d.y - sprPad);
                bmin.z = (std::min)(bmin.z, d.z - sprPad);
                bmax.x = (std::max)(bmax.x, d.x + sprPad);
                bmax.y = (std::max)(bmax.y, d.y + sprPad);
                bmax.z = (std::max)(bmax.z, d.z + sprPad);
            }
        }
        em.worldMinDX = bmin;
        em.worldMaxDX = bmax;
    }

    static void InitSystemState(RuntimeSystem& sys, RuntimeEmitter& em) {
        sys.particles.clear();
        sys.singleSpriteTrail.clear();
        sys.nextGenerateTime = 0.0f;
        sys.finishedGenerating = false;
        sys.restartWaitTicks = 0.0f;
        sys.systemAgeTicks = 0.0f;
        if (sys.emitterComp) {
            sys.lifeTimer = -static_cast<int>(std::lround(kTickRate * sys.emitterComp->EmitterStartTime));
        }
        else {
            sys.lifeTimer = 0;
        }
        if (sys.orbitComp) {
            for (int i = 0; i < 3 && i < static_cast<int>(sys.orbitComp->OrbitsData.size()); ++i) {
                const auto& o = sys.orbitComp->OrbitsData[i];
                sys.orbitPhase[i] = (o.RotateStart + RandRange(em.rngState, -o.RotateStartRandom, o.RotateStartRandom)) * kTwoPi;
                sys.orbitSpeed[i] = (o.RotateSpeed + RandRange(em.rngState, -o.RotateSpeedRandom, o.RotateSpeedRandom)) * kTwoPi;
            }
        }
    }

    static Vec3 EvalSpline(const std::vector<C3DVector>& pts, float t) {
        if (pts.empty()) return {};
        if (pts.size() == 1) return { pts[0].X, pts[0].Y, pts[0].Z };
        float u = std::clamp(t, 0.0f, 1.0f) * static_cast<float>(pts.size() - 1);
        int i1 = static_cast<int>(std::floor(u));
        int last = static_cast<int>(pts.size()) - 1;
        if (i1 >= last) return { pts[last].X, pts[last].Y, pts[last].Z };
        float f = u - static_cast<float>(i1);
        int i0 = (std::max)(0, i1 - 1);
        int i2 = (std::min)(last, i1 + 1);
        int i3 = (std::min)(last, i1 + 2);
        auto get = [&](int idx) -> Vec3 { return { pts[idx].X, pts[idx].Y, pts[idx].Z }; };
        Vec3 p0 = get(i0), p1 = get(i1), p2 = get(i2), p3 = get(i3);
        float f2 = f * f, f3 = f2 * f;
        // Catmull-Rom
        Vec3 out;
        out.x = 0.5f * ((2.0f * p1.x) + (-p0.x + p2.x) * f + (2.0f * p0.x - 5.0f * p1.x + 4.0f * p2.x - p3.x) * f2 + (-p0.x + 3.0f * p1.x - 3.0f * p2.x + p3.x) * f3);
        out.y = 0.5f * ((2.0f * p1.y) + (-p0.y + p2.y) * f + (2.0f * p0.y - 5.0f * p1.y + 4.0f * p2.y - p3.y) * f2 + (-p0.y + 3.0f * p1.y - 3.0f * p2.y + p3.y) * f3);
        out.z = 0.5f * ((2.0f * p1.z) + (-p0.z + p2.z) * f + (2.0f * p0.z - 5.0f * p1.z + 4.0f * p2.z - p3.z) * f2 + (-p0.z + 3.0f * p1.z - 3.0f * p2.z + p3.z) * f3);
        return out;
    }

    static Vec3 ComputeSystemExtraOffset(const RuntimeSystem& sys, float ageSecs) {
        Vec3 off = {};
        if (sys.updateComp) {
            off.x += sys.updateComp->ParticleSystemOffset.X;
            off.y += sys.updateComp->ParticleSystemOffset.Y;
            off.z += sys.updateComp->ParticleSystemOffset.Z;
        }
        if (sys.splineComp && sys.splineComp->ControlPoints.size() >= 2) {
            float t = ageSecs * sys.splineComp->SplineAnimSpeed;
            if (sys.splineComp->SplineBounce) {
                float cycle = std::fmod(std::fabs(t), 2.0f);
                t = (cycle <= 1.0f) ? cycle : (2.0f - cycle);
            }
            else {
                t = std::fmod(std::fabs(t), 1.0f);
            }
            off += EvalSpline(sys.splineComp->ControlPoints, t);
        }
        if (sys.orbitComp) {
            // Exact FableWin hierarchical CPSCOrbit evaluation (psc_orbit.cpp:53-128)
            DirectX::XMMATRIX parentMat = DirectX::XMMatrixTranslation(off.x, off.y, off.z);
            Vec3 orbitPos = off;
            for (int i = 0; i < 3 && i < static_cast<int>(sys.orbitComp->OrbitsData.size()); ++i) {
                const auto& o = sys.orbitComp->OrbitsData[i];
                float ang = sys.orbitPhase[i] + sys.orbitSpeed[i] * ageSecs;
                float lx = 0.0f, ly = 0.0f;
                if (o.Enabled) {
                    float r = o.Radius;
                    if (std::fabs(o.Expand) > 1e-5f && std::fabs(o.CycleTime) > 1e-5f) {
                        if (o.CycleFlag) {
                            r += o.Expand * 0.5f * (1.0f - std::cos((ageSecs / o.CycleTime) * kTwoPi));
                        }
                        else {
                            float clampedT = (std::min)(ageSecs, o.CycleTime);
                            r += std::sin((clampedT * 0.25f / o.CycleTime) * kTwoPi) * o.Expand;
                        }
                    }
                    float sq = o.SqueezeAngle * kTwoPi;
                    if (std::fabs(sq) > 1e-5f) {
                        float tx = std::cos(ang + sq);
                        float ty = std::sin(ang + sq) * o.SqueezeScale;
                        float ca = std::cos(-sq), sa = std::sin(-sq);
                        lx = (tx * ca + ty * sa) * r;
                        ly = (ty * ca - tx * sa) * r;
                    }
                    else {
                        lx = std::cos(ang) * r;
                        ly = std::sin(ang) * o.SqueezeScale * r;
                    }
                }
                int orient = o.Type & 3;
                Vec3 nextP = {};
                if (orient == 0)      nextP = { lx, ly, 0.0f };
                else if (orient == 1) nextP = { lx, 0.0f, ly };
                else                  nextP = { 0.0f, lx, ly };

                if ((o.Type & 4) != 0) {
                    DirectX::XMVECTOR vp = DirectX::XMVector3TransformCoord(DirectX::XMVectorSet(nextP.x, nextP.y, nextP.z, 1.0f), parentMat);
                    nextP = { DirectX::XMVectorGetX(vp), DirectX::XMVectorGetY(vp), DirectX::XMVectorGetZ(vp) };
                }
                else {
                    nextP = { nextP.x + orbitPos.x, nextP.y + orbitPos.y, nextP.z + orbitPos.z };
                }
                orbitPos = nextP;

                DirectX::XMMATRIX rotM = DirectX::XMMatrixIdentity();
                if (orient == 0)      rotM = DirectX::XMMatrixRotationZ(-ang);
                else if (orient == 1) rotM = DirectX::XMMatrixRotationY(-ang);
                else                  rotM = DirectX::XMMatrixRotationX(-ang);
                parentMat = rotM * parentMat;
                parentMat.r[3] = DirectX::XMVectorSet(nextP.x, nextP.y, nextP.z, 1.0f);
            }
            off = orbitPos;
        }
        return off;
    }

    // Exact FableWin CPSCUpdateNormal::SetOrientationFromDirection (psc_update_normal.cpp:355-374)
    static DirectX::XMFLOAT4 OrientFromDirectionFable(const Vec3& dirIn) {
        Vec3 fwd = Norm(dirIn, { 0.0f, 1.0f, 0.0f });
        Vec3 crossV = { 0.0f, 0.0f, 1.0f };
        if (std::fabs(fwd.z) > 0.99f) {
            crossV = (std::fabs(fwd.x) > std::fabs(fwd.y)) ? Vec3{ 0.0f, 1.0f, 0.0f } : Vec3{ 1.0f, 0.0f, 0.0f };
        }
        Vec3 right = Norm(Cross(fwd, crossV), { 1.0f, 0.0f, 0.0f });
        Vec3 up = Norm(Cross(right, fwd), { 0.0f, 0.0f, 1.0f });
        DirectX::XMMATRIX m = DirectX::XMMatrixSet(
            right.x, right.y, right.z, 0.0f,
            fwd.x,   fwd.y,   fwd.z,   0.0f,
            up.x,    up.y,    up.z,    0.0f,
            0.0f,    0.0f,    0.0f,    1.0f);
        DirectX::XMFLOAT4 q;
        DirectX::XMStoreFloat4(&q, DirectX::XMQuaternionRotationMatrix(m));
        return q;
    }

    // Converts a Fable Z-up quaternion into a DX11 Y-up rotation matrix (matching swizzle X,Z,Y)
    static DirectX::XMMATRIX FableQuatToDXMatrix(const DirectX::XMFLOAT4& qFable) {
        DirectX::XMMATRIX mf = DirectX::XMMatrixRotationQuaternion(DirectX::XMLoadFloat4(&qFable));
        DirectX::XMFLOAT4X4 f;
        DirectX::XMStoreFloat4x4(&f, mf);
        // Swizzle rows & cols (0->0, 1->2, 2->1) so v_dx * M_dx == swizzle(v_fable * M_fable)
        return DirectX::XMMatrixSet(
            f._11, f._13, f._12, 0.0f,
            f._31, f._33, f._32, 0.0f,
            f._21, f._23, f._22, 0.0f,
            0.0f,  0.0f,  0.0f,  1.0f);
    }

    static Vec3 ChangeOrientation(const CPSCEmitterGeneric& ec, const Vec3& v) {
        if (ec.OrientationXZ) return { v.x, -v.z, v.y };
        if (ec.OrientationYZ) return { -v.z, v.x, v.y };
        return v;
    }

    static void SpawnParticle(RuntimeEmitter& em, RuntimeSystem& sys, float subTick) {
        if (!sys.emitterComp || sys.particles.size() >= kMaxParticlesPerSystem) return;
        const auto& ec = *sys.emitterComp;
        const auto* uc = sys.updateComp;
        const auto& sDef = *sys.def;

        Vec3 pos = {};
        Vec3 outward = {};
        Vec3 thirdAxis = { 0.0f, 0.0f, 1.0f };
        float radius = ec.EmitterSize * 0.5f;

        auto randRadius = [&]() -> float {
            float r = Rand01(em.rngState);
            return std::pow((std::max)(r, 1e-6f), std::pow(2.0f, -ec.RadialBias));
        };

        switch (ec.EmitterType) {
        case 0:
            break;
        case 1: {
            float a = Rand01(em.rngState) * kTwoPi;
            pos = { std::cos(a), std::sin(a), 0.0f };
            outward = pos;
            if (ec.Solid) radius *= randRadius();
            pos *= radius;
            outward = ChangeOrientation(ec, outward);
            thirdAxis = ChangeOrientation(ec, thirdAxis);
            pos = ChangeOrientation(ec, pos);
            break;
        }
        case 2: {
            pos = RandUnit3D(em.rngState);
            outward = pos;
            thirdAxis = pos;
            if (ec.Solid) radius *= randRadius();
            pos *= radius;
            outward = ChangeOrientation(ec, outward);
            thirdAxis = ChangeOrientation(ec, thirdAxis);
            pos = ChangeOrientation(ec, pos);
            break;
        }
        case 3: {
            if (!ec.SplineControlPoints.empty()) {
                pos = EvalSpline(ec.SplineControlPoints, Rand01(em.rngState));
                outward = pos;
                thirdAxis = pos;
                outward = ChangeOrientation(ec, outward);
                thirdAxis = ChangeOrientation(ec, thirdAxis);
                pos = ChangeOrientation(ec, pos);
            }
            break;
        }
        }

        // NonUniformScaling & System Scale
        Vec3 nus = { ec.NonUniformScaling.X, ec.NonUniformScaling.Y, ec.NonUniformScaling.Z };
        pos = { pos.x * nus.x, pos.y * nus.y, pos.z * nus.z };
        outward = Norm({ outward.x * nus.x, outward.y * nus.y, outward.z * nus.z }, { 0.0f, 0.0f, 1.0f });
        thirdAxis = { thirdAxis.x * nus.x, thirdAxis.y * nus.y, thirdAxis.z * nus.z };

        Vec3 vel = {};
        if (ec.UseRandom2DDirection) {
            Vec3 rv = RandUnit3D(em.rngState);
            float d = Dot(rv, thirdAxis);
            vel = Norm({ rv.x - thirdAxis.x * d, rv.y - thirdAxis.y * d, rv.z - thirdAxis.z * d }, { 1.0f, 0.0f, 0.0f });
        }
        else if (ec.UseRandom3DDirection) {
            vel = RandUnit3D(em.rngState);
        }
        else if (ec.UseOutwardDirection) {
            vel = outward;
        }
        else if (ec.UseForwardDirection) {
            vel = sys.lastOrbitTangent;
        }
        else {
            vel = { ec.CustomDirection.X, ec.CustomDirection.Y, ec.CustomDirection.Z };
        }
        if (ec.OppositeDirection) vel = vel * -1.0f;

        if (ec.AngularPerturbationInteger > 0) {
            float vlen = Len(vel);
            float perturb = static_cast<float>(ec.AngularPerturbationInteger) * 0.001f;
            Vec3 rv = RandUnitSphere(em.rngState);
            float d = Dot(rv, vel);
            rv = rv - vel * d;
            vel = Norm(vel + rv * perturb, vel) * vlen;
        }

        float speed = RandRange(em.rngState, ec.MinSpeed, ec.MaxSpeed);
        vel *= speed;

        // Add system offset / orbit / spline
        float ageSecs = sys.systemAgeTicks * kOneOverTickRate;
        pos += ComputeSystemExtraOffset(sys, ageSecs);

        // Apply CParticleSystem::Scale
        pos.x *= sDef.Scale.X; pos.y *= sDef.Scale.Y; pos.z *= sDef.Scale.Z;
        vel.x *= sDef.Scale.X; vel.y *= sDef.Scale.Y; vel.z *= sDef.Scale.Z;

        bool stay = uc && uc->StayWithEmitter;
        if (!stay) {
            pos = LocalToWorldPos(em, pos);
            vel = LocalToWorldVec(em, vel) * em.scale;
        }

        SimParticle p;
        p.pos = pos;
        p.prevPos = pos;
        p.vel = vel;
        p.trail[0] = pos;
        p.trailCount = 1;
        p.ageTicks = 0.0f;
        p.creationSubTick = subTick;
        p.firstTick = true;
        p.randSeed = Rand01(em.rngState) * 100.0f;

        if (uc && uc->UseParticleLifeSecs && uc->ParticleLifeSecs > 0.01f) {
            p.lifeTicks = uc->ParticleLifeSecs * kTickRate;
        }
        else {
            p.lifeTicks = 150.0f; // 10s safe fallback if infinite
        }

        if (uc) {
            // Exact FableWin CPSCUpdateNormal::UpdateAddParticle orientation setup (psc_update_normal.cpp:430-507)
            if (uc->SetOrientationFromDirection) {
                if (LenSq(p.vel) > 1e-8f) {
                    p.orientFable = OrientFromDirectionFable(p.vel);
                }
                else {
                    p.orientFable = { 0.0f, 0.0f, 0.0f, 1.0f };
                }
                p.angleRad = 0.0f;
            }
            else if (uc->UseRandomInitialRotation) {
                Vec3 rAxis = RandUnit3D(em.rngState);
                p.angleRad = Rand01(em.rngState) * kTwoPi;
                DirectX::XMStoreFloat4(&p.orientFable,
                    DirectX::XMQuaternionRotationAxis(DirectX::XMVectorSet(rAxis.x, rAxis.y, rAxis.z, 0.0f), p.angleRad));
            }
            else {
                p.angleRad = uc->InitialRotationX * kTwoPi;
                DirectX::XMVECTOR qx = DirectX::XMQuaternionRotationAxis(DirectX::XMVectorSet(1, 0, 0, 0), uc->InitialRotationX * kTwoPi);
                DirectX::XMVECTOR qy = DirectX::XMQuaternionRotationAxis(DirectX::XMVectorSet(0, 1, 0, 0), uc->InitialRotationY * kTwoPi);
                DirectX::XMVECTOR qz = DirectX::XMQuaternionRotationAxis(DirectX::XMVectorSet(0, 0, 1, 0), uc->InitialRotationZ * kTwoPi);
                DirectX::XMStoreFloat4(&p.orientFable, DirectX::XMQuaternionMultiply(DirectX::XMQuaternionMultiply(qx, qy), qz));
            }
            p.prevOrientFable = p.orientFable;
            p.prevAngleRad = p.angleRad;
            p.angleSpeedRadPerTick = RandRange(em.rngState, uc->RotationMinAngleSpeed, uc->RotationMaxAngleSpeed) * kTwoPi;
            p.rotAxis = uc->UseRandomRotationAxis
                ? RandUnit3D(em.rngState)
                : Norm({ uc->RotationAxis.X, uc->RotationAxis.Y, uc->RotationAxis.Z }, { 0.0f, 0.0f, 1.0f });
            if (std::fabs(p.angleSpeedRadPerTick) > 1e-6f && !uc->SetOrientationFromDirection) {
                DirectX::XMStoreFloat4(&p.orientChangeFable,
                    DirectX::XMQuaternionRotationAxis(DirectX::XMVectorSet(p.rotAxis.x, p.rotAxis.y, p.rotAxis.z, 0.0f), p.angleSpeedRadPerTick));
            }
            else {
                p.orientChangeFable = { 0.0f, 0.0f, 0.0f, 1.0f };
            }
        }

        sys.particles.push_back(p);
    }

    static void TickEmitter(RuntimeEmitter& em, const std::function<float(float, float)>& terrainHeightFn) {
        for (auto& sys : em.systems) {
            sys.systemAgeTicks += 1.0f;

            // Track orbit/spline tangent & CPSCSingleSprite trail history at 15 Hz
            {
                float prevSec = (std::max)(0.0f, (sys.systemAgeTicks - 1.0f) * kOneOverTickRate);
                float curSec = sys.systemAgeTicks * kOneOverTickRate;
                Vec3 prevOff = ComputeSystemExtraOffset(sys, prevSec);
                Vec3 curOff = ComputeSystemExtraOffset(sys, curSec);
                Vec3 delta = curOff - prevOff;
                if (LenSq(delta) > 1e-8f) sys.lastOrbitTangent = Norm(delta, sys.lastOrbitTangent);

                if (sys.singleSpriteComp && sys.singleSpriteComp->TrailBankIndex != 0 && sys.singleSpriteComp->MaxTrailLength > 1) {
                    Vec3 pt = sys.singleSpriteComp->StayWithEmitter ? curOff : LocalToWorldPos(em, curOff);
                    sys.singleSpriteTrail.insert(sys.singleSpriteTrail.begin(), pt);
                    size_t maxLen = static_cast<size_t>(std::clamp(sys.singleSpriteComp->MaxTrailLength, 2, 64));
                    if (sys.singleSpriteTrail.size() > maxLen) sys.singleSpriteTrail.resize(maxLen);
                }
            }

            // 1. Update existing particles (FableWin 15 Hz exact physics)
            const auto* uc = sys.updateComp;
            bool stay = uc && uc->StayWithEmitter;
            Vec3 gravAcc = uc ? Vec3{ 0.0f, 0.0f, -9.82f * uc->GravityFactor } : Vec3{};
            Vec3 windAcc = uc ? Vec3{ 1.5f * uc->WindFactor, 0.6f * uc->WindFactor, 0.0f } : Vec3{};
            Vec3 baseAcc = uc ? Vec3{
                uc->ParticleAcceleration.X * uc->ParticleAccelerationScale,
                uc->ParticleAcceleration.Y * uc->ParticleAccelerationScale,
                uc->ParticleAcceleration.Z * uc->ParticleAccelerationScale
            } : Vec3{};
            if (!stay) {
                baseAcc = LocalToWorldVec(em, baseAcc) * em.scale;
            }

            float airDrag = uc ? std::clamp(1.0f - uc->AirResistance * kOneOverTickRate, 0.0f, 1.0f) : 1.0f;
            bool hasSysLife = uc && uc->UseSystemLifeSecs && uc->SystemLifeSecs > 0.01f;
            float sysLifeTicks = hasSysLife ? (uc->SystemLifeSecs * kTickRate) : 1e9f;

            for (size_t i = 0; i < sys.particles.size(); ) {
                auto& p = sys.particles[i];
                float step = p.firstTick ? (1.0f - p.creationSubTick) : 1.0f;
                p.firstTick = false;

                p.prevPos = p.pos;
                p.prevAngleRad = p.angleRad;
                p.prevOrientFable = p.orientFable;

                // Shift 32-tick trail ring buffer (>2.0s at 15 Hz)
                int shiftTop = (std::min)(p.trailCount, kMaxTrailPts - 1);
                for (int t = shiftTop; t >= 1; --t) p.trail[t] = p.trail[t - 1];
                p.trail[0] = p.pos;
                if (p.trailCount < kMaxTrailPts) p.trailCount++;

                Vec3 acc = gravAcc + windAcc + baseAcc;

                // FableWin RandomisePosEnable applies oscillating acceleration!
                if (uc && uc->RandomisePosEnable) {
                    float tSec = (p.ageTicks + p.randSeed) * kOneOverTickRate;
                    acc.x += std::sin(tSec * uc->RandomisePosSpeed.X * kTwoPi) * uc->RandomisePosScale.X;
                    acc.y += std::sin(tSec * uc->RandomisePosSpeed.Y * kTwoPi + 1.7f) * uc->RandomisePosScale.Y;
                    acc.z += std::sin(tSec * uc->RandomisePosSpeed.Z * kTwoPi + 3.1f) * uc->RandomisePosScale.Z;
                }

                // CPSCAttractor influence
                if (sys.attractorComp && sys.attractorComp->AttractorEnabled && sys.attractorComp->AttractorInfluenceRadius > 0.01f) {
                    const auto& at = *sys.attractorComp;
                    float rad = at.AttractorInfluenceRadius;
                    auto applyAttractor = [&](const Vec3& target) {
                        Vec3 d = target - p.pos;
                        float dist = Len(d);
                        if (dist > 0.001f && dist < rad) {
                            float u = 1.0f - dist / rad;
                            float falloff = (at.AttractorInfluenceFallOff > 0) ? std::pow(u, static_cast<float>(at.AttractorInfluenceFallOff) * 0.25f) : 1.0f;
                            acc += (d * (1.0f / dist)) * (at.AttractorInfluenceForce * falloff);
                        }
                    };
                    if (at.AttractorUserPointsArray.empty()) {
                        applyAttractor(stay ? Vec3{} : em.origin);
                    }
                    else {
                        for (const auto& pt : at.AttractorUserPointsArray) {
                            Vec3 lp = { pt.X, pt.Y, pt.Z };
                            applyAttractor(stay ? lp : LocalToWorldPos(em, lp));
                        }
                    }
                }

                // FableWin exact velocity & position integration (velocity is in meters/tick!)
                p.vel += acc * (kOneOverTickRate * step);
                p.vel *= airDrag;
                p.pos += p.vel * step;
                p.angleRad += p.angleSpeedRadPerTick * step;
                if (uc && uc->SetOrientationFromDirection && LenSq(p.vel) > 1e-8f) {
                    p.orientFable = OrientFromDirectionFable(p.vel);
                }
                else if (std::fabs(p.angleSpeedRadPerTick) > 1e-6f) {
                    DirectX::XMVECTOR qCur = DirectX::XMLoadFloat4(&p.orientFable);
                    DirectX::XMVECTOR qChg = DirectX::XMLoadFloat4(&p.orientChangeFable);
                    DirectX::XMStoreFloat4(&p.orientFable, DirectX::XMQuaternionNormalize(DirectX::XMQuaternionMultiply(qCur, qChg)));
                }
                p.ageTicks += step;

                // Terrain collision
                bool died = false;
                if (uc && (uc->ParticleCollideWithGround || uc->ParticleCollideWithAnything) && terrainHeightFn) {
                    Vec3 wp = stay ? LocalToWorldPos(em, p.pos) : p.pos;
                    float groundZ = terrainHeightFn(wp.x, wp.y);
                    if (wp.z < groundZ) {
                        if (uc->ParticleDieOnCollision) {
                            died = true;
                        }
                        else {
                            if (!stay) {
                                p.pos.z = groundZ;
                                p.vel.z = std::fabs(p.vel.z) * uc->ParticleBounce;
                            }
                        }
                    }
                }

                bool expired = (uc && uc->UseParticleLifeSecs && p.ageTicks >= p.lifeTicks) ||
                               (!uc && p.ageTicks >= p.lifeTicks) ||
                               (hasSysLife && sys.systemAgeTicks >= sysLifeTicks);
                if (died || expired) {
                    sys.particles[i] = sys.particles.back();
                    sys.particles.pop_back();
                }
                else {
                    ++i;
                }
            }

            // 2. Emit new particles (FableWin CPSCEmitterGeneric::Update)
            if (sys.emitterComp) {
                const auto& ec = *sys.emitterComp;
                if (sys.lifeTimer < 0) {
                    float timeSecs = static_cast<float>(sys.lifeTimer) * kOneOverTickRate + ec.EmitterStartTime;
                    if (!ec.UseEmitterTimelineSecs || timeSecs < ec.EmitterTimelineSecs) {
                        sys.lifeTimer++;
                    }
                }
                else if (!sys.finishedGenerating) {
                    if (sys.lifeTimer == 0 && ec.NoParticlesToStart > 0) {
                        int randRange = static_cast<int>(ec.NoParticlesToStartRand);
                        int delta = (randRange > 0) ? (static_cast<int>(Rand01(em.rngState) * static_cast<float>(randRange * 2 + 1)) - randRange) : 0;
                        int count = (std::max)(0, static_cast<int>(ec.NoParticlesToStart) + delta);
                        for (int c = 0; c < count; ++c) {
                            SpawnParticle(em, sys, 0.0f);
                        }
                        if (ec.ParticlesPerSecond < 0.0001f) {
                            sys.finishedGenerating = true;
                        }
                    }
                    if (!sys.finishedGenerating && ec.ParticlesPerSecond >= 0.0001f) {
                        float interval = kTickRate / ec.ParticlesPerSecond;
                        int safety = 0;
                        while (sys.nextGenerateTime < 1.0f && safety < 32) {
                            SpawnParticle(em, sys, sys.nextGenerateTime);
                            sys.nextGenerateTime += interval;
                            safety++;
                        }
                        sys.nextGenerateTime -= 1.0f;
                    }
                    float timeSecs = static_cast<float>(sys.lifeTimer) * kOneOverTickRate + ec.EmitterStartTime;
                    if (!ec.UseEmitterTimelineSecs || timeSecs < ec.EmitterTimelineSecs) {
                        sys.lifeTimer++;
                    }
                    if (ec.UseEmitterLifeSecs && static_cast<float>(sys.lifeTimer) > ec.EmitterLifeSecs * kTickRate) {
                        sys.finishedGenerating = true;
                    }
                }
                else if (sys.particles.empty()) {
                    // Gently loop finite emitters in editor preview after 1.5s pause
                    sys.restartWaitTicks += 1.0f;
                    if (sys.restartWaitTicks >= 22.0f) {
                        InitSystemState(sys, em);
                    }
                }
            }
        }
    }

    static DirectX::XMFLOAT4 EvalColourCurve(
        float t,
        const CRGBColour& startC, const CRGBColour& midC, const CRGBColour& endC,
        bool useStart, bool useMid, bool useEnd)
    {
        auto toF = [](const CRGBColour& c) -> DirectX::XMFLOAT4 {
            return { c.R / 255.0f, c.G / 255.0f, c.B / 255.0f, c.A / 255.0f };
        };
        auto lerp4 = [](const DirectX::XMFLOAT4& a, const DirectX::XMFLOAT4& b, float u) -> DirectX::XMFLOAT4 {
            return { a.x + (b.x - a.x) * u, a.y + (b.y - a.y) * u, a.z + (b.z - a.z) * u, a.w + (b.w - a.w) * u };
        };
        t = std::clamp(t, 0.0f, 1.0f);
        DirectX::XMFLOAT4 s = toF(startC), m = toF(midC), e = toF(endC);
        if (useStart && useMid && useEnd) {
            return (t < 0.5f) ? lerp4(s, m, t * 2.0f) : lerp4(m, e, (t - 0.5f) * 2.0f);
        }
        if (useStart && useEnd) return lerp4(s, e, t);
        if (useStart && useMid) return lerp4(s, m, t);
        if (useMid && useEnd)   return lerp4(m, e, t);
        if (useStart) return s;
        if (useMid)   return m;
        if (useEnd)   return e;
        return { 1.0f, 1.0f, 1.0f, 1.0f };
    }

    static float EvalFadeCurve(float t, uint32_t fadeInEndInt, uint32_t fadeOutBeginInt, float minVal) {
        float fi = static_cast<float>(fadeInEndInt) * 0.001f;
        float fo = static_cast<float>(fadeOutBeginInt) * 0.001f;
        float f = 1.0f;
        if (fi > 0.0001f && t < fi) {
            float u = std::clamp(t / fi, 0.0f, 1.0f);
            f = 0.5f - 0.5f * std::cos(u * kPi);
        }
        else if (fo < 0.9999f && t > fo) {
            float u = std::clamp((t - fo) / (std::max)(0.0001f, 1.0f - fo), 0.0f, 1.0f);
            f = 0.5f + 0.5f * std::cos(u * kPi);
        }
        return minVal + (1.0f - minVal) * f;
    }

    void EvaluateParticleLight(const RuntimeEmitter& em, const RuntimeSystem& sys, float distFade) {
        const auto& lc = *sys.lightComp;
        float life = (lc.LightLifeSecs > 0.01f) ? lc.LightLifeSecs : 2.0f;
        float ageSec = sys.systemAgeTicks * kOneOverTickRate;
        float t = lc.LightUseLifeSecs ? std::fmod(ageSec, life) / life : std::fmod(ageSec * 0.5f, 1.0f);

        DirectX::XMFLOAT4 col = EvalColourCurve(
            t, lc.LightStartColour, lc.LightMidColour, lc.LightEndColour,
            lc.LightUseStartColour, lc.LightUseMidColour, lc.LightUseEndColour);
        float rad = lc.LightStartRenderWorldRadius + (lc.LightEndRenderWorldRadius - lc.LightStartRenderWorldRadius) * t;
        if (lc.LightWorldRadiusFadeEnable) {
            rad *= EvalFadeCurve(t, static_cast<uint32_t>((std::max)(0, lc.LightFadeInEndInteger)), static_cast<uint32_t>((std::max)(0, lc.LightFadeOutBeginInteger)), lc.LightWorldRadiusFadeMinimum);
        }
        if (lc.LightColourFadeEnable) {
            float cf = EvalFadeCurve(t, static_cast<uint32_t>((std::max)(0, lc.LightFadeInEndInteger)), static_cast<uint32_t>((std::max)(0, lc.LightFadeOutBeginInteger)), 0.0f);
            col.x *= cf; col.y *= cf; col.z *= cf;
        }
        rad *= em.scale;
        if (rad <= 0.1f) return;

        // Exact FableWin formula: inner = outer * (LightAttenuationFactor + 1) / 1000.0f
        float innerR = std::clamp(rad * static_cast<float>(lc.LightAttenuationFactor + 1) * 0.001f, 0.0f, rad * 0.95f);
        Vec3 off = ComputeSystemExtraOffset(sys, ageSec);
        DirectX::XMFLOAT3 posDX = FableToDX(LocalToWorldPos(em, off));

        PendingParticleLight dl = {};
        dl.posDX = posDX;
        dl.innerR = innerR;
        dl.col[0] = col.x * distFade;
        dl.col[1] = col.y * distFade;
        dl.col[2] = col.z * distFade;
        dl.outerR = rad;
        activeParticleLights_.push_back(dl);
    }

    static void ComputeFrameUV(const ParticleTexRes& tex, uint32_t frameIdx, float& u0, float& v0, float& u1, float& v1, float& slice) {
        if (tex.frameCount <= 1) {
            u0 = 0.0f; v0 = 0.0f; u1 = 1.0f; v1 = 1.0f; slice = 0.0f;
            return;
        }
        uint32_t f = frameIdx % tex.frameCount;
        if (tex.isSpriteSheet) {
            uint32_t cols = (std::max)(1u, tex.width / (std::max)(1u, tex.frameWidth));
            uint32_t col = f % cols;
            uint32_t row = f / cols;
            float fw = static_cast<float>(tex.frameWidth) / static_cast<float>((std::max)(1u, tex.width));
            float fh = static_cast<float>(tex.frameHeight) / static_cast<float>((std::max)(1u, tex.height));
            u0 = static_cast<float>(col) * fw;
            v0 = static_cast<float>(row) * fh;
            u1 = u0 + fw;
            v1 = v0 + fh;
            slice = 0.0f;
        }
        else {
            u0 = 0.0f; v0 = 0.0f; u1 = 1.0f; v1 = 1.0f;
            slice = static_cast<float>(f);
        }
    }

    template <typename PendingVec>
    void PushQuad(
        PendingVec& out,
        ID3D11ShaderResourceView* srv,
        uint8_t blendMode, uint8_t blendOp, bool zWrite, bool readZ, bool isLit, bool preWater,
        const DirectX::XMFLOAT3& center,
        const DirectX::XMFLOAT3& axisR,
        const DirectX::XMFLOAT3& axisU,
        float halfW, float halfH,
        float offsetX, float offsetY,
        float angleRad, bool rotateAroundCentre,
        float u0, float v0, float u1, float v1, float slice,
        const DirectX::XMFLOAT4& col)
    {
        float cs = std::cos(angleRad);
        float sn = std::sin(angleRad);

        // Quad corners in [-1..+1] with FableWin alignment offset (Flags 2/4/8/16)
        float cx[4] = { -1.0f,  1.0f,  1.0f, -1.0f };
        float cy[4] = {  1.0f,  1.0f, -1.0f, -1.0f };
        float tu[4] = { u0, u1, u1, u0 };
        float tv[4] = { v0, v0, v1, v1 };

        DirectX::XMFLOAT3 p[4];
        for (int i = 0; i < 4; ++i) {
            float lx = cx[i];
            float ly = cy[i];
            if (!rotateAroundCentre) {
                lx += offsetX;
                ly += offsetY;
            }
            float rx = (lx * cs - ly * sn);
            float ry = (lx * sn + ly * cs);
            if (rotateAroundCentre) {
                rx += offsetX;
                ry += offsetY;
            }
            rx *= halfW;
            ry *= halfH;
            p[i] = {
                center.x + axisR.x * rx + axisU.x * ry,
                center.y + axisR.y * rx + axisU.y * ry,
                center.z + axisR.z * rx + axisU.z * ry
            };
        }

        typename PendingVec::value_type q;
        q.srv = srv;
        q.blendMode = blendMode;
        q.blendOp = blendOp;
        q.zWrite = zWrite;
        q.readZ = readZ;
        q.isLit = isLit;
        q.preWater = preWater;
        q.v[0] = { p[0], { tu[0], tv[0], slice }, col };
        q.v[1] = { p[1], { tu[1], tv[1], slice }, col };
        q.v[2] = { p[2], { tu[2], tv[2], slice }, col };
        q.v[3] = { p[0], { tu[0], tv[0], slice }, col };
        q.v[4] = { p[2], { tu[2], tv[2], slice }, col };
        q.v[5] = { p[3], { tu[3], tv[3], slice }, col };
        out.push_back(q);
    }

    template <typename PendingVec>
    void EmitSingleSprite(
        const RuntimeEmitter& em,
        const RuntimeSystem& sys,
        const CPSCSingleSprite& ss,
        float interp,
        float distFade,
        bool zWrite, bool readZ, bool preWater,
        const DirectX::XMFLOAT3& camPosDX,
        const DirectX::XMFLOAT3& camRight,
        const DirectX::XMFLOAT3& camUp,
        const DirectX::XMFLOAT3& /*camFwd*/,
        PendingVec& out)
    {
        ParticleTexRes tex = GetOrCreateParticleTexture(ss.SpriteBankIndex);
        if (!tex.srv) return;

        float ageSec = (sys.systemAgeTicks + interp) * kOneOverTickRate;
        float tLife = 0.0f;
        if (sys.updateComp && sys.updateComp->UseSystemLifeSecs && sys.updateComp->SystemLifeSecs > 0.01f) {
            tLife = std::fmod(ageSec, sys.updateComp->SystemLifeSecs) / sys.updateComp->SystemLifeSecs;
        }
        else {
            float animT = (ss.AnimationTimeSecs > 0.05f) ? ss.AnimationTimeSecs : 1.0f;
            tLife = std::fmod(ageSec, animT) / animT;
        }

        DirectX::XMFLOAT4 col = EvalColourCurve(tLife, ss.StartColour, ss.MidColour, ss.EndColour, ss.UseStartColour, ss.UseMidColour, ss.UseEndColour);
        if (ss.AlphaFadeEnable) {
            col.w *= EvalFadeCurve(tLife, static_cast<uint32_t>((std::max)(0, ss.FadeInEndInteger)), static_cast<uint32_t>((std::max)(0, ss.FadeOutBeginInteger)), ss.AlphaFadeMinimum);
        }
        col.w *= distFade;
        if (col.w <= 0.002f) return;

        // Exact FableWin single-sprite premultiply for BlendMode 3/4 (no 2x alpha doubling for single sprites)
        uint8_t bm = static_cast<uint8_t>(std::clamp(ss.BlendMode, 0, 5));
        uint8_t bo = static_cast<uint8_t>(std::clamp(ss.BlendOp, 0, 2));
        if (bm == 3 || bm == 4) {
            col.x *= col.w; col.y *= col.w; col.z *= col.w;
        }

        float size = ss.StartRenderSize + (ss.EndRenderSize - ss.StartRenderSize) * tLife;
        if (ss.SizeFadeEnable) {
            size *= EvalFadeCurve(tLife, static_cast<uint32_t>((std::max)(0, ss.FadeInEndInteger)), static_cast<uint32_t>((std::max)(0, ss.FadeOutBeginInteger)), ss.SizeFadeMinimum);
        }
        float sysScale = sys.def->ScaleParticles ? (sys.def->Scale.X + sys.def->Scale.Y) * 0.5f : 1.0f;
        float halfSize = size * 0.5f * em.scale * sysScale;
        if (halfSize <= 0.002f) return;

        uint32_t frameIdx = 0;
        if (tex.frameCount > 1) {
            float animT = (ss.AnimationTimeSecs > 0.05f) ? ss.AnimationTimeSecs : 1.0f;
            frameIdx = static_cast<uint32_t>(std::fmod(ageSec / animT, 1.0f) * static_cast<float>(tex.frameCount));
        }
        float u0, v0, u1, v1, slice;
        ComputeFrameUV(tex, frameIdx, u0, v0, u1, v1, slice);

        // Exact FableWin alignment flags (2=+X, 4=-X, 8=-Y, 16=+Y)
        float offX = 0.0f, offY = 0.0f;
        if (ss.SpriteAlignment & 2) offX = 1.0f;
        else if (ss.SpriteAlignment & 4) offX = -1.0f;
        else if (ss.SpriteAlignment & 8) offY = -1.0f;
        else if (ss.SpriteAlignment & 16) offY = 1.0f;

        float angleRad = ss.InitialAngle * kTwoPi;
        bool isLit = !ss.SelfIlluminating;

        auto emitAtPos = [&](const DirectX::XMFLOAT3& posDX) {
            if (ss.CrossedSprites) {
                int nCross = std::clamp(ss.NoCrossedSprites, 1, 6);
                for (int c = 0; c < nCross; ++c) {
                    float yaw = static_cast<float>(c) * kPi / static_cast<float>(nCross);
                    DirectX::XMFLOAT3 rA = { std::cos(yaw), 0.0f, std::sin(yaw) };
                    DirectX::XMFLOAT3 uA = { 0.0f, 1.0f, 0.0f };
                    PushQuad(out, tex.srv, bm, bo, zWrite, readZ, isLit, preWater, posDX, rA, uA, halfSize, halfSize, offX, offY, angleRad, ss.RotateAroundCentre, u0, v0, u1, v1, slice, col);
                }
            }
            else if (ss.FaceMe3D && !ss.FaceMe2D) {
                DirectX::XMFLOAT3 toCam = { camPosDX.x - posDX.x, 0.0f, camPosDX.z - posDX.z };
                float l = std::sqrt(toCam.x * toCam.x + toCam.z * toCam.z);
                DirectX::XMFLOAT3 rA = (l > 1e-4f) ? DirectX::XMFLOAT3{ -toCam.z / l, 0.0f, toCam.x / l } : camRight;
                DirectX::XMFLOAT3 uA = { 0.0f, 1.0f, 0.0f };
                PushQuad(out, tex.srv, bm, bo, zWrite, readZ, isLit, preWater, posDX, rA, uA, halfSize, halfSize, offX, offY, angleRad, ss.RotateAroundCentre, u0, v0, u1, v1, slice, col);
            }
            else {
                PushQuad(out, tex.srv, bm, bo, zWrite, readZ, isLit, preWater, posDX, camRight, camUp, halfSize, halfSize, offX, offY, angleRad, ss.RotateAroundCentre, u0, v0, u1, v1, slice, col);
            }
        };

        Vec3 sysOff = ComputeSystemExtraOffset(sys, ageSec);
        if (ss.UseSplinePoints && !ss.ControlPoints.empty()) {
            for (const auto& cp : ss.ControlPoints) {
                Vec3 lp = { cp.X + sysOff.x, cp.Y + sysOff.y, cp.Z + sysOff.z };
                emitAtPos(FableToDX(LocalToWorldPos(em, lp)));
            }
        }
        else if (ss.SpriteBankIndex != 0) {
            emitAtPos(FableToDX(LocalToWorldPos(em, sysOff)));
        }

        // CPSCSingleSprite ribbon trail (TrailBankIndex != 0 && MaxTrailLength > 1)
        if (ss.TrailBankIndex != 0 && sys.singleSpriteTrail.size() >= 2 && ss.TrailWidth > 0.001f) {
            ParticleTexRes trlTex = GetOrCreateParticleTexture(ss.TrailBankIndex);
            if (trlTex.srv) {
                uint8_t tbm = static_cast<uint8_t>(std::clamp(ss.TrailBlendMode, 0, 5));
                uint8_t tbo = static_cast<uint8_t>(std::clamp(ss.TrailBlendOp, 0, 2));
                float trailHalfW = ss.TrailWidth * 0.5f * em.scale * sysScale;
                DirectX::XMFLOAT4 tc = EvalColourCurve(tLife, ss.StartColour, ss.MidColour, ss.EndColour, ss.UseStartColour, ss.UseMidColour, ss.UseEndColour);
                tc.w *= distFade;
                if (tbm == 3 || tbm == 4) { tc.x *= tc.w; tc.y *= tc.w; tc.z *= tc.w; }

                size_t segs = sys.singleSpriteTrail.size() - 1;
                DirectX::XMFLOAT3 prevPt = FableToDX(ss.StayWithEmitter ? LocalToWorldPos(em, sys.singleSpriteTrail[0]) : sys.singleSpriteTrail[0]);
                for (size_t s = 0; s < segs; ++s) {
                    Vec3 tpF = ss.StayWithEmitter ? LocalToWorldPos(em, sys.singleSpriteTrail[s + 1]) : sys.singleSpriteTrail[s + 1];
                    DirectX::XMFLOAT3 curPt = FableToDX(tpF);
                    DirectX::XMFLOAT3 seg = { curPt.x - prevPt.x, curPt.y - prevPt.y, curPt.z - prevPt.z };
                    if (seg.x * seg.x + seg.y * seg.y + seg.z * seg.z < 1e-6f) { prevPt = curPt; continue; }

                    DirectX::XMFLOAT3 toCam = { camPosDX.x - prevPt.x, camPosDX.y - prevPt.y, camPosDX.z - prevPt.z };
                    Vec3 side = Norm(Cross({ seg.x, seg.y, seg.z }, { toCam.x, toCam.y, toCam.z }), { camRight.x, camRight.y, camRight.z });
                    DirectX::XMFLOAT3 sOff = { side.x * trailHalfW, side.y * trailHalfW, side.z * trailHalfW };

                    float vStart = static_cast<float>(s) / static_cast<float>(segs);
                    float vEnd   = static_cast<float>(s + 1) / static_cast<float>(segs);
                    float a0 = 1.0f - vStart;
                    float a1 = 1.0f - vEnd;
                    DirectX::XMFLOAT4 c0 = { tc.x * a0, tc.y * a0, tc.z * a0, tc.w * a0 };
                    DirectX::XMFLOAT4 c1 = { tc.x * a1, tc.y * a1, tc.z * a1, tc.w * a1 };

                    DirectX::XMFLOAT3 p0 = { prevPt.x - sOff.x, prevPt.y - sOff.y, prevPt.z - sOff.z };
                    DirectX::XMFLOAT3 p1 = { prevPt.x + sOff.x, prevPt.y + sOff.y, prevPt.z + sOff.z };
                    DirectX::XMFLOAT3 p2 = { curPt.x  + sOff.x, curPt.y  + sOff.y, curPt.z  + sOff.z };
                    DirectX::XMFLOAT3 p3 = { curPt.x  - sOff.x, curPt.y  - sOff.y, curPt.z  - sOff.z };

                    typename PendingVec::value_type q;
                    q.srv = trlTex.srv;
                    q.blendMode = tbm;
                    q.blendOp = tbo;
                    q.zWrite = zWrite;
                    q.readZ = readZ;
                    q.isLit = isLit;
                    q.preWater = preWater;
                    q.v[0] = { p0, { 0.0f, vStart, 0.0f }, c0 };
                    q.v[1] = { p1, { 1.0f, vStart, 0.0f }, c0 };
                    q.v[2] = { p2, { 1.0f, vEnd,   0.0f }, c1 };
                    q.v[3] = { p0, { 0.0f, vStart, 0.0f }, c0 };
                    q.v[4] = { p2, { 1.0f, vEnd,   0.0f }, c1 };
                    q.v[5] = { p3, { 0.0f, vEnd,   0.0f }, c1 };
                    out.push_back(q);
                    prevPt = curPt;
                }
            }
        }
    }

    template <typename PendingVec>
    void EmitRenderSprites(
        const RuntimeEmitter& em,
        const RuntimeSystem& sys,
        const CPSCRenderSprite& rs,
        float interp,
        float distFade,
        bool zWrite, bool readZ, bool preWater,
        const DirectX::XMFLOAT3& camPosDX,
        const DirectX::XMFLOAT3& camRight,
        const DirectX::XMFLOAT3& camUp,
        const DirectX::XMFLOAT3& /*camFwd*/,
        PendingVec& out)
    {
        bool stay = sys.updateComp && sys.updateComp->StayWithEmitter;
        float sysScale = sys.def->ScaleParticles ? (sys.def->Scale.X + sys.def->Scale.Y) * 0.5f : 1.0f;

        // Exact FableWin SpriteFlags bits (engine_primitive_manager_particle_sprite_group.cpp:262-337)
        bool faceMe3D = (rs.SpriteFlags & 1) != 0;
        float offX = 0.0f, offY = 0.0f;
        if (rs.SpriteFlags & 2) offX = 1.0f;
        else if (rs.SpriteFlags & 4) offX = -1.0f;
        else if (rs.SpriteFlags & 8) offY = -1.0f;
        else if (rs.SpriteFlags & 16) offY = 1.0f;
        bool rotCentre = (rs.SpriteFlags & 32) != 0;
        bool crossed = (rs.SpriteFlags & 64) != 0;
        bool isLit = (rs.SpriteFlags & 128) != 0;

        uint8_t bm = static_cast<uint8_t>(std::min<uint32_t>(rs.BlendMode, 5));
        uint8_t bo = static_cast<uint8_t>(std::min<uint32_t>(rs.BlendOp, 2));
        uint8_t tbm = static_cast<uint8_t>(std::min<uint32_t>(rs.TrailBlendMode, 5));
        uint8_t tbo = static_cast<uint8_t>(std::min<uint32_t>(rs.TrailBlendOp, 2));

        ParticleTexRes sprTex = (rs.SpriteBankIndex != 0) ? GetOrCreateParticleTexture(rs.SpriteBankIndex) : ParticleTexRes{};
        ParticleTexRes trlTex = (rs.TrailBankIndex != 0 && rs.TrailLengthInteger > 0) ? GetOrCreateParticleTexture(rs.TrailBankIndex) : ParticleTexRes{};
        if (!sprTex.srv && !trlTex.srv) {
            sprTex = GetOrCreateParticleTexture(0);
        }

        for (const auto& p : sys.particles) {
            float ageTicks = p.ageTicks + interp;
            float t = std::clamp(ageTicks / (std::max)(1.0f, p.lifeTicks), 0.0f, 1.0f);

            DirectX::XMFLOAT4 col = EvalColourCurve(t, rs.StartColour, rs.MidColour, rs.EndColour, rs.UseStartColour, rs.UseMidColour, rs.UseEndColour);
            if (rs.AlphaFadeEnable) {
                col.w *= EvalFadeCurve(t, rs.FadeInEndInteger, rs.FadeOutBeginInteger, rs.AlphaFadeMinimum);
            }

            float size = rs.StartRenderSize + (rs.EndRenderSize - rs.StartRenderSize) * t;
            if (rs.SizeFadeEnable) {
                size *= EvalFadeCurve(t, rs.FadeInEndInteger, rs.FadeOutBeginInteger, rs.SizeFadeMinimum);
            }

            if (rs.FlickerEnable) {
                float fl = 0.5f + 0.5f * std::sin((ageTicks * kOneOverTickRate * rs.FlickerSpeed + p.randSeed) * kTwoPi);
                fl = std::clamp(fl + rs.FlickerBias, 0.0f, 1.0f);
                float minA = static_cast<float>(rs.FlickerMinAlphaInteger) * 0.001f;
                float minS = static_cast<float>(rs.FlickerMinSizeInteger) * 0.001f;
                col.w *= (minA + (1.0f - minA) * fl);
                size  *= (minS + (1.0f - minS) * fl);
            }

            col.w *= distFade;
            if (col.w <= 0.002f) continue;

            // Interpolate position between prevPos and pos for smooth 90 FPS rendering
            Vec3 pFable = p.prevPos + (p.pos - p.prevPos) * interp;
            Vec3 wFable = stay ? LocalToWorldPos(em, pFable) : pFable;
            DirectX::XMFLOAT3 posDX = FableToDX(wFable);

            // 1. Sprite quad
            if (sprTex.srv) {
                float halfSize = size * 0.5f * em.scale * sysScale;
                if (halfSize > 0.001f) {
                    // Exact FableWin sprite group alpha scale: A *= 2.0f, then premultiply RGB for modes 3/4
                    DirectX::XMFLOAT4 sc = col;
                    sc.w = (std::min)(sc.w * 2.0f, 2.0f);
                    if (bm == 3 || bm == 4) {
                        sc.x *= sc.w; sc.y *= sc.w; sc.z *= sc.w;
                    }
                    else {
                        sc.w = (std::min)(sc.w, 1.0f);
                    }

                    uint32_t frameIdx = 0;
                    if (sprTex.frameCount > 1) {
                        if (rs.ForceAnimationTime && rs.AnimationTimeSecs > 0.05f) {
                            float fPhase = std::fmod((ageTicks * kOneOverTickRate) / rs.AnimationTimeSecs, 1.0f);
                            frameIdx = static_cast<uint32_t>(fPhase * static_cast<float>(sprTex.frameCount));
                        }
                        else {
                            frameIdx = static_cast<uint32_t>(std::clamp(t, 0.0f, 0.9999f) * static_cast<float>(sprTex.frameCount));
                        }
                    }
                    float u0, v0, u1, v1, slice;
                    ComputeFrameUV(sprTex, frameIdx, u0, v0, u1, v1, slice);

                    float ang = p.prevAngleRad + (p.angleRad - p.prevAngleRad) * interp;
                    if (crossed) {
                        int nCross = std::clamp(static_cast<int>(rs.NoCrossedSprites), 1, 6);
                        for (int c = 0; c < nCross; ++c) {
                            float yaw = static_cast<float>(c) * kPi / static_cast<float>(nCross);
                            DirectX::XMFLOAT3 rA = { std::cos(yaw), 0.0f, std::sin(yaw) };
                            DirectX::XMFLOAT3 uA = { 0.0f, 1.0f, 0.0f };
                            PushQuad(out, sprTex.srv, bm, bo, zWrite, readZ, isLit, preWater, posDX, rA, uA, halfSize, halfSize, offX, offY, ang, rotCentre, u0, v0, u1, v1, slice, sc);
                        }
                    }
                    else if (faceMe3D) {
                        DirectX::XMFLOAT3 toCam = { camPosDX.x - posDX.x, 0.0f, camPosDX.z - posDX.z };
                        float l = std::sqrt(toCam.x * toCam.x + toCam.z * toCam.z);
                        DirectX::XMFLOAT3 rA = (l > 1e-4f) ? DirectX::XMFLOAT3{ -toCam.z / l, 0.0f, toCam.x / l } : camRight;
                        DirectX::XMFLOAT3 uA = { 0.0f, 1.0f, 0.0f };
                        PushQuad(out, sprTex.srv, bm, bo, zWrite, readZ, isLit, preWater, posDX, rA, uA, halfSize, halfSize, offX, offY, ang, rotCentre, u0, v0, u1, v1, slice, sc);
                    }
                    else {
                        PushQuad(out, sprTex.srv, bm, bo, zWrite, readZ, isLit, preWater, posDX, camRight, camUp, halfSize, halfSize, offX, offY, ang, rotCentre, u0, v0, u1, v1, slice, sc);
                    }
                }
            }

            // 2. Particle ribbon trail (full TrailLengthInteger * 0.001s up to 2.0s = 30 ticks at 15 Hz)
            if (trlTex.srv && p.trailCount >= 2 && rs.TrailWidth > 0.001f) {
                float trailHalfW = rs.TrailWidth * 0.5f * em.scale * sysScale;
                DirectX::XMFLOAT4 tc = col;
                if (tbm == 3 || tbm == 4) {
                    tc.x *= tc.w; tc.y *= tc.w; tc.z *= tc.w;
                }
                float trailSecs = std::clamp(static_cast<float>(rs.TrailLengthInteger) * 0.001f, 0.07f, 2.0f);
                int maxSegs = std::clamp(static_cast<int>(std::ceil(trailSecs * kTickRate)), 1, kMaxTrailPts - 1);
                int segs = (std::min)(p.trailCount - 1, maxSegs);
                DirectX::XMFLOAT3 prevPt = posDX;
                for (int s = 0; s < segs; ++s) {
                    Vec3 tpF = stay ? LocalToWorldPos(em, p.trail[s]) : p.trail[s];
                    DirectX::XMFLOAT3 curPt = FableToDX(tpF);
                    DirectX::XMFLOAT3 seg = { curPt.x - prevPt.x, curPt.y - prevPt.y, curPt.z - prevPt.z };
                    if (seg.x * seg.x + seg.y * seg.y + seg.z * seg.z < 1e-6f) { prevPt = curPt; continue; }

                    DirectX::XMFLOAT3 toCam = { camPosDX.x - prevPt.x, camPosDX.y - prevPt.y, camPosDX.z - prevPt.z };
                    Vec3 side = Norm(Cross({ seg.x, seg.y, seg.z }, { toCam.x, toCam.y, toCam.z }), { camRight.x, camRight.y, camRight.z });
                    DirectX::XMFLOAT3 sOff = { side.x * trailHalfW, side.y * trailHalfW, side.z * trailHalfW };

                    float vStart = static_cast<float>(s) / static_cast<float>(segs);
                    float vEnd   = static_cast<float>(s + 1) / static_cast<float>(segs);
                    float a0 = 1.0f - vStart;
                    float a1 = 1.0f - vEnd;
                    DirectX::XMFLOAT4 c0 = { tc.x * a0, tc.y * a0, tc.z * a0, tc.w * a0 };
                    DirectX::XMFLOAT4 c1 = { tc.x * a1, tc.y * a1, tc.z * a1, tc.w * a1 };

                    DirectX::XMFLOAT3 p0 = { prevPt.x - sOff.x, prevPt.y - sOff.y, prevPt.z - sOff.z };
                    DirectX::XMFLOAT3 p1 = { prevPt.x + sOff.x, prevPt.y + sOff.y, prevPt.z + sOff.z };
                    DirectX::XMFLOAT3 p2 = { curPt.x  + sOff.x, curPt.y  + sOff.y, curPt.z  + sOff.z };
                    DirectX::XMFLOAT3 p3 = { curPt.x  - sOff.x, curPt.y  - sOff.y, curPt.z  - sOff.z };

                    typename PendingVec::value_type q;
                    q.srv = trlTex.srv;
                    q.blendMode = tbm;
                    q.blendOp = tbo;
                    q.zWrite = zWrite;
                    q.readZ = readZ;
                    q.isLit = isLit;
                    q.preWater = preWater;
                    q.v[0] = { p0, { 0.0f, vStart, 0.0f }, c0 };
                    q.v[1] = { p1, { 1.0f, vStart, 0.0f }, c0 };
                    q.v[2] = { p2, { 1.0f, vEnd,   0.0f }, c1 };
                    q.v[3] = { p0, { 0.0f, vStart, 0.0f }, c0 };
                    q.v[4] = { p2, { 1.0f, vEnd,   0.0f }, c1 };
                    q.v[5] = { p3, { 0.0f, vEnd,   0.0f }, c1 };
                    out.push_back(q);
                    prevPt = curPt;
                }
            }
        }
    }

    template <typename PendingVec>
    void EmitRenderMeshes(
        const RuntimeEmitter& em,
        const RuntimeSystem& sys,
        const CPSCRenderMesh& rm,
        float interp,
        float distFade,
        bool zWrite, bool readZ, bool preWater,
        const DirectX::XMFLOAT3& camPosDX,
        const DirectX::XMFLOAT3& camRight,
        PendingVec& trailOut)
    {
        const ParticleMeshRes* mesh = (rm.BankIndex > 0) ? GetOrCreateParticleMesh(static_cast<uint32_t>(rm.BankIndex)) : nullptr;
        ParticleTexRes trlTex = (rm.TrailBankIndex != 0 && rm.TrailLengthInteger > 0) ? GetOrCreateParticleTexture(rm.TrailBankIndex) : ParticleTexRes{};
        if ((!mesh || !mesh->vb || !mesh->ib || mesh->subs.empty()) && !trlTex.srv) return;

        bool stay = sys.updateComp && sys.updateComp->StayWithEmitter;
        uint8_t bm = static_cast<uint8_t>(std::min<uint32_t>(rm.BlendMode, 5));
        uint8_t bo = static_cast<uint8_t>(std::min<uint32_t>(rm.BlendOp, 2));
        uint8_t tbm = static_cast<uint8_t>(std::min<uint32_t>(rm.TrailBlendMode, 5));
        uint8_t tbo = static_cast<uint8_t>(std::min<uint32_t>(rm.TrailBlendOp, 2));

        float invBsRad = (mesh && mesh->bsRadius > 1e-4f) ? (1.0f / mesh->bsRadius) : 0.01f;
        DirectX::XMMATRIX emRotDX = DirectX::XMMatrixSet(
            em.axisX.x, em.axisX.z, em.axisX.y, 0.0f,
            em.axisZ.x, em.axisZ.z, em.axisZ.y, 0.0f,
            em.axisY.x, em.axisY.z, em.axisY.y, 0.0f,
            0.0f,       0.0f,       0.0f,       1.0f);

        for (const auto& p : sys.particles) {
            float ageTicks = p.ageTicks + interp;
            float t = std::clamp(ageTicks / (std::max)(1.0f, p.lifeTicks), 0.0f, 1.0f);
            DirectX::XMFLOAT4 col = EvalColourCurve(t, rm.StartColour, rm.MidColour, rm.EndColour, rm.UseStartColour, rm.UseMidColour, rm.UseEndColour);
            if (rm.AlphaFadeEnable) {
                col.w *= EvalFadeCurve(t, rm.FadeInEndInteger, rm.FadeOutBeginInteger, rm.AlphaFadeMinimum);
            }
            if (rm.FlickerEnable) {
                float fl = 0.5f + 0.5f * std::sin((ageTicks * kOneOverTickRate * rm.FlickerSpeed + p.randSeed) * kTwoPi);
                fl = std::clamp(fl + rm.FlickerBias, 0.0f, 1.0f);
                float minA = static_cast<float>(rm.FlickerMinAlphaInteger) * 0.001f;
                col.w *= (minA + (1.0f - minA) * fl);
            }
            col.w *= distFade;
            if (col.w <= 0.002f) continue;

            Vec3 pFable = p.prevPos + (p.pos - p.prevPos) * interp;
            Vec3 wFable = stay ? LocalToWorldPos(em, pFable) : pFable;
            DirectX::XMFLOAT3 posDX = FableToDX(wFable);

            // 1. 3D Mesh Particle
            if (mesh && mesh->vb && mesh->ib && !mesh->subs.empty()) {
                DirectX::XMFLOAT4 mc = col;
                mc.w = (std::min)(mc.w * 2.0f, (bm == 3 || bm == 4) ? 2.0f : 1.0f);

                float sysScaleX = sys.def->ScaleParticles ? sys.def->Scale.X : 1.0f;
                float sysScaleY = sys.def->ScaleParticles ? sys.def->Scale.Y : 1.0f;
                float sysScaleZ = sys.def->ScaleParticles ? sys.def->Scale.Z : 1.0f;
                float sx = (rm.StartRenderSize.X + (rm.EndRenderSize.X - rm.StartRenderSize.X) * t) * sysScaleX * em.scale * invBsRad;
                float sy = (rm.StartRenderSize.Z + (rm.EndRenderSize.Z - rm.StartRenderSize.Z) * t) * sysScaleZ * em.scale * invBsRad;
                float sz = (rm.StartRenderSize.Y + (rm.EndRenderSize.Y - rm.StartRenderSize.Y) * t) * sysScaleY * em.scale * invBsRad;
                if (rm.SizeFadeEnable) {
                    float sf = EvalFadeCurve(t, rm.FadeInEndInteger, rm.FadeOutBeginInteger, rm.SizeFadeMinimum);
                    sx *= sf; sy *= sf; sz *= sf;
                }
                if (std::fabs(sx) + std::fabs(sy) + std::fabs(sz) >= 1e-6f) {
                    DirectX::XMVECTOR qPrev = DirectX::XMLoadFloat4(&p.prevOrientFable);
                    DirectX::XMVECTOR qCur = DirectX::XMLoadFloat4(&p.orientFable);
                    DirectX::XMFLOAT4 qInterp;
                    DirectX::XMStoreFloat4(&qInterp, DirectX::XMQuaternionSlerp(qPrev, qCur, interp));
                    DirectX::XMMATRIX rotDX = FableQuatToDXMatrix(qInterp);

                    DirectX::XMMATRIX centerOffset = rm.CentredOnPos
                        ? DirectX::XMMatrixTranslation(-mesh->bsCenterDX.x, -mesh->bsCenterDX.y, -mesh->bsCenterDX.z)
                        : DirectX::XMMatrixIdentity();

                    DirectX::XMMATRIX wm =
                        centerOffset *
                        DirectX::XMMatrixScaling(sx, sy, sz) *
                        rotDX *
                        emRotDX *
                        DirectX::XMMatrixTranslation(posDX.x, posDX.y, posDX.z);

                    MeshDrawItem item;
                    item.mesh = mesh;
                    item.world = DirectX::XMMatrixTranspose(wm);
                    item.color = mc;
                    item.blendMode = bm;
                    item.blendOp = bo;
                    item.zWrite = zWrite;
                    item.readZ = readZ;
                    item.preWater = preWater;
                    meshDrawList_.push_back(item);
                }
            }

            // 2. Mesh particle ribbon trail (TrailBankIndex != 0 && TrailLengthInteger > 0)
            if (trlTex.srv && p.trailCount >= 2 && rm.TrailWidth > 0.001f) {
                float sysScale = sys.def->ScaleParticles ? (sys.def->Scale.X + sys.def->Scale.Y) * 0.5f : 1.0f;
                float trailHalfW = rm.TrailWidth * 0.5f * em.scale * sysScale;
                DirectX::XMFLOAT4 tc = EvalColourCurve(t, rm.TrailStartColour, rm.TrailMidColour, rm.TrailEndColour,
                    rm.TrailUseStartColour, rm.TrailUseMidColour, rm.TrailUseEndColour);
                tc.w *= distFade;
                if (tbm == 3 || tbm == 4) { tc.x *= tc.w; tc.y *= tc.w; tc.z *= tc.w; }

                float trailSecs = std::clamp(static_cast<float>(rm.TrailLengthInteger) * 0.001f, 0.07f, 2.0f);
                int maxSegs = std::clamp(static_cast<int>(std::ceil(trailSecs * kTickRate)), 1, kMaxTrailPts - 1);
                int segs = (std::min)(p.trailCount - 1, maxSegs);
                DirectX::XMFLOAT3 prevPt = posDX;
                for (int s = 0; s < segs; ++s) {
                    Vec3 tpF = stay ? LocalToWorldPos(em, p.trail[s]) : p.trail[s];
                    DirectX::XMFLOAT3 curPt = FableToDX(tpF);
                    DirectX::XMFLOAT3 seg = { curPt.x - prevPt.x, curPt.y - prevPt.y, curPt.z - prevPt.z };
                    if (seg.x * seg.x + seg.y * seg.y + seg.z * seg.z < 1e-6f) { prevPt = curPt; continue; }

                    DirectX::XMFLOAT3 toCam = { camPosDX.x - prevPt.x, camPosDX.y - prevPt.y, camPosDX.z - prevPt.z };
                    Vec3 side = Norm(Cross({ seg.x, seg.y, seg.z }, { toCam.x, toCam.y, toCam.z }), { camRight.x, camRight.y, camRight.z });
                    DirectX::XMFLOAT3 sOff = { side.x * trailHalfW, side.y * trailHalfW, side.z * trailHalfW };

                    float vStart = static_cast<float>(s) / static_cast<float>(segs);
                    float vEnd   = static_cast<float>(s + 1) / static_cast<float>(segs);
                    float a0 = 1.0f - vStart;
                    float a1 = 1.0f - vEnd;
                    DirectX::XMFLOAT4 c0 = { tc.x * a0, tc.y * a0, tc.z * a0, tc.w * a0 };
                    DirectX::XMFLOAT4 c1 = { tc.x * a1, tc.y * a1, tc.z * a1, tc.w * a1 };

                    DirectX::XMFLOAT3 p0 = { prevPt.x - sOff.x, prevPt.y - sOff.y, prevPt.z - sOff.z };
                    DirectX::XMFLOAT3 p1 = { prevPt.x + sOff.x, prevPt.y + sOff.y, prevPt.z + sOff.z };
                    DirectX::XMFLOAT3 p2 = { curPt.x  + sOff.x, curPt.y  + sOff.y, curPt.z  + sOff.z };
                    DirectX::XMFLOAT3 p3 = { curPt.x  - sOff.x, curPt.y  - sOff.y, curPt.z  - sOff.z };

                    typename PendingVec::value_type q;
                    q.srv = trlTex.srv;
                    q.blendMode = tbm;
                    q.blendOp = tbo;
                    q.zWrite = zWrite;
                    q.readZ = readZ;
                    q.isLit = false;
                    q.preWater = preWater;
                    q.v[0] = { p0, { 0.0f, vStart, 0.0f }, c0 };
                    q.v[1] = { p1, { 1.0f, vStart, 0.0f }, c0 };
                    q.v[2] = { p2, { 1.0f, vEnd,   0.0f }, c1 };
                    q.v[3] = { p0, { 0.0f, vStart, 0.0f }, c0 };
                    q.v[4] = { p2, { 1.0f, vEnd,   0.0f }, c1 };
                    q.v[5] = { p3, { 0.0f, vEnd,   0.0f }, c1 };
                    trailOut.push_back(q);
                    prevPt = curPt;
                }
            }
        }
    }

    void RenderMeshParticles(
        const DirectX::XMMATRIX& vpMatTransposed,
        const DirectX::XMFLOAT3& camPosDX,
        const DirectX::XMFLOAT3& camForwardDX,
        const EvaluatedEnvironment& env,
        bool preWaterPass)
    {
        if (meshDrawList_.empty() || !vsMesh_ || !psMesh_) return;

        bool any = false;
        for (const auto& it : meshDrawList_) { if (it.preWater == preWaterPass) { any = true; break; } }
        if (!any) return;

        g_pd3dDeviceContext->IASetInputLayout(layoutMesh_);
        g_pd3dDeviceContext->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        g_pd3dDeviceContext->VSSetShader(vsMesh_, nullptr, 0);
        g_pd3dDeviceContext->PSSetShader(psMesh_, nullptr, 0);
        g_pd3dDeviceContext->VSSetConstantBuffers(0, 1, &cbMesh_);
        g_pd3dDeviceContext->PSSetConstantBuffers(0, 1, &cbMesh_);
        g_pd3dDeviceContext->PSSetSamplers(0, 1, &samplerWrap_);
        g_pd3dDeviceContext->RSSetState(rsNoCull_);

        float bf[4] = { 0, 0, 0, 0 };
        UINT stride = sizeof(ObjectVertex);
        UINT offset = 0;

        for (const auto& it : meshDrawList_) {
            if (it.preWater != preWaterPass || !it.mesh) continue;
            g_pd3dDeviceContext->OMSetDepthStencilState(!it.readZ ? dsNoDepth_ : (it.zWrite ? dsReadWrite_ : dsReadOnly_), 0);
            if (it.zWrite) {
                g_pd3dDeviceContext->OMSetBlendState(blendOpaque_, bf, 0xFFFFFFFF);
            }
            else {
                g_pd3dDeviceContext->OMSetBlendState(blendStates_[it.blendMode < 6 ? it.blendMode : 2][it.blendOp < 3 ? it.blendOp : 0], bf, 0xFFFFFFFF);
            }

            g_pd3dDeviceContext->IASetVertexBuffers(0, 1, &it.mesh->vb, &stride, &offset);
            g_pd3dDeviceContext->IASetIndexBuffer(it.mesh->ib, DXGI_FORMAT_R32_UINT, 0);

            for (const auto& sub : it.mesh->subs) {
                if (sub.indexCount == 0) continue;
                D3D11_MAPPED_SUBRESOURCE cm = {};
                if (SUCCEEDED(g_pd3dDeviceContext->Map(cbMesh_, 0, D3D11_MAP_WRITE_DISCARD, 0, &cm))) {
                    auto* cb = reinterpret_cast<MeshParticleCB*>(cm.pData);
                    cb->world = it.world;
                    cb->viewProj = vpMatTransposed;
                    cb->tint = it.color;
                    cb->fogColor = { env.fogColor.x, env.fogColor.y, env.fogColor.z, env.fogAlpha };
                    cb->camFog = { camPosDX.x, camPosDX.y, camPosDX.z, sub.srv ? 1.0f : 0.0f };
                    cb->camForward = { camForwardDX.x, camForwardDX.y, camForwardDX.z, 0.0f };
                    cb->fogParams = { env.fogStartZ, env.fogEndZ, static_cast<float>(it.blendMode), it.zWrite ? 1.0f : 0.0f };
                    g_pd3dDeviceContext->Unmap(cbMesh_, 0);
                }
                g_pd3dDeviceContext->PSSetShaderResources(0, 1, &sub.srv);
                g_pd3dDeviceContext->DrawIndexed(sub.indexCount, sub.indexStart, 0);
            }
        }
        g_pd3dDeviceContext->OMSetBlendState(nullptr, bf, 0xFFFFFFFF);
        g_pd3dDeviceContext->OMSetDepthStencilState(dsReadWrite_, 0);
    }

    const CParticleEmitter* GetOrLoadEmitterDef(const std::string& rawName) {
        std::string key = ToUpper(rawName);
        auto cit = emitterCache_.find(key);
        if (cit != emitterCache_.end()) return cit->second.get();

        auto iit = effectIndex_.find(key);
        if (iit == effectIndex_.end() || !effectsFile_.is_open()) {
            emitterCache_[key] = nullptr;
            return nullptr;
        }

        std::vector<uint8_t> buf(iit->second.size);
        effectsFile_.clear();
        effectsFile_.seekg(iit->second.offset, std::ios::beg);
        effectsFile_.read(reinterpret_cast<char*>(buf.data()), iit->second.size);
        if (!effectsFile_) {
            emitterCache_[key] = nullptr;
            return nullptr;
        }

        auto parsed = std::make_shared<CParticleEmitter>();
        CParticleStream stream(buf, 0);
        parsed->Parse(stream);
        emitterCache_[key] = parsed;
        return parsed.get();
    }

    ParticleTexRes GetOrCreateParticleTexture(int32_t texID) {
        if (texID <= 0) {
            return { defaultGlowSRV_, 64, 64, 64, 64, 1, false };
        }
        auto it = texCache_.find(texID);
        if (it != texCache_.end()) return it->second;

        ParticleTexRes fallback = { defaultGlowSRV_, 64, 64, 64, 64, 1, false };
        if (!g_pd3dDevice) return fallback;

        egostb::TextureBankEntry entry;
        if (!egostb::BankResolver::instance().getTextureEntryInfo(static_cast<uint32_t>(texID), entry)) {
            texCache_[texID] = fallback;
            return fallback;
        }

        uint32_t totalW = entry.width ? entry.width : entry.frameWidth;
        uint32_t totalH = entry.height ? entry.height : entry.frameHeight;
        uint32_t frameW = entry.frameWidth ? entry.frameWidth : totalW;
        uint32_t frameH = entry.frameHeight ? entry.frameHeight : totalH;
        uint32_t frameCount = entry.frameCount > 0 ? entry.frameCount : 1;
        if (totalW == 0 || totalH == 0 || totalW > 4096 || totalH > 4096 || frameCount > 256) {
            texCache_[texID] = fallback;
            return fallback;
        }

        bool isSheet = ((entry.flags & 1) != 0) ||
                       (frameW > 0 && frameH > 0 && (totalW > frameW || totalH > frameH) && frameCount > 1);
        uint32_t arraySize = isSheet ? 1 : frameCount;

        // Decompress LZO-compressed textures properly via getRawTextureData (fixing rainbow DXT noise!)
        std::vector<uint8_t> blob;
        auto fmt = static_cast<egostb::TextureFormat>(entry.format);
        if (entry.mipSize0 != 0 || arraySize <= 1) {
            uint16_t decW = 0, decH = 0;
            if (!egostb::BankResolver::instance().getRawTextureData(static_cast<uint32_t>(texID), decW, decH, fmt, blob) || blob.empty()) {
                texCache_[texID] = fallback;
                return fallback;
            }
            if (decW > 0 && decH > 0) { totalW = decW; totalH = decH; }
            if (entry.mipSize0 != 0) arraySize = 1; // getRawTextureData returns decompressed mip0
        }
        else {
            if (!egostb::BankResolver::instance().getRawTextureFullBlob(static_cast<uint32_t>(texID), blob) || blob.empty()) {
                texCache_[texID] = fallback;
                return fallback;
            }
        }

        DXGI_FORMAT dxgiFmt = DXGI_FORMAT_BC1_UNORM;
        bool isBCn = true;
        UINT blockBytes = 8;
        if (fmt == egostb::TextureFormat::ARGB8888) {
            dxgiFmt = DXGI_FORMAT_B8G8R8A8_UNORM;
            isBCn = false;
        }
        else if (fmt == egostb::TextureFormat::DXT3) {
            dxgiFmt = DXGI_FORMAT_BC2_UNORM;
            blockBytes = 16;
        }
        else if (fmt == egostb::TextureFormat::DXT5 || fmt == egostb::TextureFormat::NormalMap_DXT5) {
            dxgiFmt = DXGI_FORMAT_BC3_UNORM;
            blockBytes = 16;
        }

        if (isBCn && (totalW < 4 || totalH < 4 || (totalW & 3) != 0 || (totalH & 3) != 0)) {
            texCache_[texID] = fallback;
            return fallback;
        }

        UINT rowPitch = isBCn ? (((totalW + 3) / 4) * blockBytes) : (totalW * 4);
        size_t mip0Bytes = isBCn ? (static_cast<size_t>(rowPitch) * ((totalH + 3) / 4)) : (static_cast<size_t>(rowPitch) * totalH);
        if (blob.size() < mip0Bytes) {
            texCache_[texID] = fallback;
            return fallback;
        }

        size_t frameStride = entry.frameDataSize;
        if (frameStride < mip0Bytes) {
            frameStride = (arraySize > 1 && blob.size() / arraySize >= mip0Bytes) ? (blob.size() / arraySize) : mip0Bytes;
        }

        std::vector<D3D11_SUBRESOURCE_DATA> subs(arraySize);
        for (uint32_t f = 0; f < arraySize; ++f) {
            size_t off = static_cast<size_t>(f) * frameStride;
            subs[f].pSysMem = (off + mip0Bytes <= blob.size()) ? (blob.data() + off) : blob.data();
            subs[f].SysMemPitch = rowPitch;
            subs[f].SysMemSlicePitch = 0;
        }

        D3D11_TEXTURE2D_DESC td = {};
        td.Width = totalW;
        td.Height = totalH;
        td.MipLevels = 1;
        td.ArraySize = arraySize;
        td.Format = dxgiFmt;
        td.SampleDesc.Count = 1;
        td.Usage = D3D11_USAGE_IMMUTABLE;
        td.BindFlags = D3D11_BIND_SHADER_RESOURCE;

        ID3D11Texture2D* tex = nullptr;
        ID3D11ShaderResourceView* srv = nullptr;
        if (SUCCEEDED(g_pd3dDevice->CreateTexture2D(&td, subs.data(), &tex))) {
            D3D11_SHADER_RESOURCE_VIEW_DESC sd = {};
            sd.Format = dxgiFmt;
            sd.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2DARRAY;
            sd.Texture2DArray.MostDetailedMip = 0;
            sd.Texture2DArray.MipLevels = 1;
            sd.Texture2DArray.FirstArraySlice = 0;
            sd.Texture2DArray.ArraySize = arraySize;
            g_pd3dDevice->CreateShaderResourceView(tex, &sd, &srv);
            tex->Release();
        }

        if (!srv) {
            texCache_[texID] = fallback;
            return fallback;
        }

        ParticleTexRes res = { srv, totalW, totalH, frameW, frameH, frameCount, isSheet };
        texCache_[texID] = res;
        return res;
    }

    const ParticleMeshRes* GetOrCreateParticleMesh(uint32_t bankIndex) {
        auto it = meshCache_.find(bankIndex);
        if (it != meshCache_.end()) return it->second.vb ? &it->second : nullptr;

        ParticleMeshRes res;
        res.attempted = true;
        std::vector<uint8_t> raw;
        uint32_t entryType = 0;
        if (!egostb::BankResolver::instance().getRawMeshData(bankIndex, raw, entryType) || raw.empty()) {
            meshCache_[bankIndex] = res;
            return nullptr;
        }

        C3DMeshContent parsed;
        if (!parsed.Parse(raw, static_cast<int>(entryType)) || parsed.Primitives.empty()) {
            meshCache_[bankIndex] = res;
            return nullptr;
        }

        std::vector<ObjectVertex> verts;
        std::vector<uint32_t> inds;
        uint32_t vBase = 0;
        for (const auto& prim : parsed.Primitives) {
            if (prim.VertexCount == 0 || prim.VertexBuffer.empty()) continue;
            int reps = (prim.RepeatingMeshReps > 1) ? prim.RepeatingMeshReps : 1;
            uint32_t singleVerts = prim.VertexCount;
            bool hasBones = (prim.AnimatedBlockCount > 0);
            bool isPosComp = (prim.InitFlags & 4) != 0 && (prim.InitFlags & 0x10) == 0;
            bool isNormComp = (prim.InitFlags & 4) != 0;
            if (parsed.MeshType == 4 || (prim.VertexStride == 36 && !hasBones)) {
                isPosComp = false; isNormComp = false;
            }
            size_t iOff = isPosComp ? 4 : 12;
            size_t normOff = iOff + (hasBones ? 8 : 0);
            size_t uvOff = normOff + (isNormComp ? 4 : 12);
            if (reps > 1) {
                isPosComp = false; isNormComp = false;
                normOff = 12; uvOff = 24;
            }
            else if (!hasBones) {
                if (prim.VertexStride == 24 && !isPosComp && !isNormComp) uvOff = 16;
                else if (prim.VertexStride == 20 && isPosComp && !isNormComp) uvOff = 12;
            }

            for (uint32_t v = 0; v < singleVerts; ++v) {
                size_t off = static_cast<size_t>(v) * prim.VertexStride;
                if (off + 4 > prim.VertexBuffer.size()) break;
                float fx = 0, fy = 0, fz = 0;
                if (isPosComp) {
                    uint32_t p = *reinterpret_cast<const uint32_t*>(prim.VertexBuffer.data() + off);
                    UnpackPOSPACKED3(p, prim.Compression.Scale, prim.Compression.Offset, fx, fy, fz);
                }
                else if (off + 12 <= prim.VertexBuffer.size()) {
                    const float* r = reinterpret_cast<const float*>(prim.VertexBuffer.data() + off);
                    fx = r[0]; fy = r[1]; fz = r[2];
                }
                float u = 0, vv = 0;
                if (off + uvOff + 4 <= prim.VertexBuffer.size()) {
                    if (isNormComp) {
                        if (parsed.MeshType == 4) {
                            const uint16_t* up = reinterpret_cast<const uint16_t*>(prim.VertexBuffer.data() + off + uvOff);
                            u = static_cast<float>(up[0]) / 65535.0f; vv = static_cast<float>(up[1]) / 65535.0f;
                        }
                        else {
                            const int16_t* up = reinterpret_cast<const int16_t*>(prim.VertexBuffer.data() + off + uvOff);
                            u = DecompressUV(up[0]); vv = DecompressUV(up[1]);
                        }
                    }
                    else if (off + uvOff + 8 <= prim.VertexBuffer.size()) {
                        const float* r = reinterpret_cast<const float*>(prim.VertexBuffer.data() + off + uvOff);
                        u = r[0]; vv = r[1];
                    }
                }
                verts.push_back({ { fx, fz, fy }, { 0.0f, 1.0f, 0.0f }, { u, vv } });
            }

            uint32_t singleIndexLimit = (reps > 1 && prim.IndexCount > 0)
                ? (std::min)(prim.IndexCount, static_cast<uint32_t>(prim.IndexBuffer.size()))
                : static_cast<uint32_t>(prim.IndexBuffer.size());

            auto emitBlock = [&](uint32_t start, uint32_t pCnt, bool isStrip, int32_t matIdx) {
                uint32_t iStart = static_cast<uint32_t>(inds.size());
                if (isStrip) {
                    int parity = 0;
                    for (uint32_t k = 0; k < pCnt && start + k + 2 < singleIndexLimit; ++k) {
                        uint16_t i0 = prim.IndexBuffer[start + k], i1 = prim.IndexBuffer[start + k + 1], i2 = prim.IndexBuffer[start + k + 2];
                        if (i0 == 0xFFFF || i1 == 0xFFFF || i2 == 0xFFFF) { parity = 0; continue; }
                        if (i0 == i1 || i1 == i2 || i0 == i2 || i0 >= singleVerts || i1 >= singleVerts || i2 >= singleVerts) { parity++; continue; }
                        if (parity % 2 != 0) { inds.push_back(i0 + vBase); inds.push_back(i2 + vBase); inds.push_back(i1 + vBase); }
                        else { inds.push_back(i0 + vBase); inds.push_back(i1 + vBase); inds.push_back(i2 + vBase); }
                        parity++;
                    }
                }
                else {
                    for (uint32_t k = 0; k < pCnt * 3 && start + k < singleIndexLimit; ++k) {
                        uint16_t idx = prim.IndexBuffer[start + k];
                        if (idx != 0xFFFF && idx < singleVerts) inds.push_back(idx + vBase);
                    }
                }
                uint32_t cnt = static_cast<uint32_t>(inds.size()) - iStart;
                cnt -= (cnt % 3);
                inds.resize(iStart + cnt);
                if (cnt == 0) return;

                ParticleMeshSub sm;
                sm.indexStart = iStart;
                sm.indexCount = cnt;
                if (matIdx < 0 || matIdx >= static_cast<int32_t>(parsed.Materials.size())) matIdx = prim.MaterialIndex;
                if (matIdx >= 0 && matIdx < static_cast<int32_t>(parsed.Materials.size()) && lastAssets_) {
                    const auto& mat = parsed.Materials[matIdx];
                    if (mat.DiffuseMapID > 0) sm.srv = lastAssets_->GetOrCreateStandaloneTextureSRVById(static_cast<uint32_t>(mat.DiffuseMapID));
                    else if (mat.UseFilenames && !mat.TextureFileNames.empty()) sm.srv = lastAssets_->GetOrCreateStandaloneTextureSRV(mat.TextureFileNames[0]);
                }
                res.subs.push_back(sm);
            };

            bool processed = false;
            for (const auto& b : prim.StaticBlocks) {
                if (b.StartIndex < singleIndexLimit) {
                    emitBlock(b.StartIndex, b.PrimitiveCount, b.IsStrip, b.MaterialIndex);
                    processed = true;
                }
            }
            if (reps <= 1) {
                for (const auto& b : prim.AnimatedBlocks) {
                    if (b.StartIndex < singleIndexLimit) {
                        emitBlock(b.StartIndex, b.PrimitiveCount, b.IsStrip, prim.MaterialIndex);
                        processed = true;
                    }
                }
            }
            if (!processed && singleIndexLimit >= 3) {
                emitBlock(0, singleIndexLimit / 3, false, prim.MaterialIndex);
            }
            vBase = static_cast<uint32_t>(verts.size());
        }

        if (!verts.empty() && !inds.empty() && !res.subs.empty()) {
            // Retrieve exact Fable mesh bounding sphere for CPSCRenderMesh 1/bsRadius scaling
            if (const auto* mb = egostb::BankResolver::instance().getMeshBounds(bankIndex)) {
                if (mb->sphereRadius > 1e-4f) {
                    res.bsRadius = mb->sphereRadius;
                    res.bsCenterDX = { mb->sphereCenter[0], mb->sphereCenter[2], mb->sphereCenter[1] };
                }
            }
            else {
                DirectX::XMFLOAT3 mn = verts[0].pos, mx = verts[0].pos;
                for (const auto& v : verts) {
                    mn.x = (std::min)(mn.x, v.pos.x); mn.y = (std::min)(mn.y, v.pos.y); mn.z = (std::min)(mn.z, v.pos.z);
                    mx.x = (std::max)(mx.x, v.pos.x); mx.y = (std::max)(mx.y, v.pos.y); mx.z = (std::max)(mx.z, v.pos.z);
                }
                res.bsCenterDX = { (mn.x + mx.x) * 0.5f, (mn.y + mx.y) * 0.5f, (mn.z + mx.z) * 0.5f };
                float rx = (mx.x - mn.x) * 0.5f, ry = (mx.y - mn.y) * 0.5f, rz = (mx.z - mn.z) * 0.5f;
                res.bsRadius = (std::max)(0.01f, std::sqrt(rx * rx + ry * ry + rz * rz));
            }

            D3D11_BUFFER_DESC vbd = {};
            vbd.ByteWidth = static_cast<UINT>(verts.size() * sizeof(ObjectVertex));
            vbd.Usage = D3D11_USAGE_IMMUTABLE;
            vbd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
            D3D11_SUBRESOURCE_DATA vi = { verts.data(), 0, 0 };

            D3D11_BUFFER_DESC ibd = {};
            ibd.ByteWidth = static_cast<UINT>(inds.size() * sizeof(uint32_t));
            ibd.Usage = D3D11_USAGE_IMMUTABLE;
            ibd.BindFlags = D3D11_BIND_INDEX_BUFFER;
            D3D11_SUBRESOURCE_DATA ii = { inds.data(), 0, 0 };

            if (FAILED(g_pd3dDevice->CreateBuffer(&vbd, &vi, &res.vb)) ||
                FAILED(g_pd3dDevice->CreateBuffer(&ibd, &ii, &res.ib))) {
                if (res.vb) { res.vb->Release(); res.vb = nullptr; }
                if (res.ib) { res.ib->Release(); res.ib = nullptr; }
                res.subs.clear();
            }
        }

        meshCache_[bankIndex] = std::move(res);
        return meshCache_[bankIndex].vb ? &meshCache_[bankIndex] : nullptr;
    }

    bool EnsureInitialized() {
        if (initialized_) return true;
        if (!g_pd3dDevice) return false;

        static const char* kSpriteShaderSrc = R"(
            cbuffer SpriteCB : register(b0) {
                matrix ViewProj;
                float4 CamPos;
                float4 CamForward;
                float4 FogColor;  // rgb = fogColor, w = fogAlpha
                float4 FogParams; // x = fogStartZ, y = fogEndZ, z = blendMode, w = zWrite
                float4 EnvTint;   // rgb = envTint, w = isLit
            };

            Texture2DArray ParticleTex : register(t0);
            SamplerState LinearWrap : register(s0);

            struct VSIn {
                float3 pos     : POSITION;
                float3 uvSlice : TEXCOORD0;
                float4 col     : COLOR;
            };

            struct PSIn {
                float4 svPos    : SV_POSITION;
                float3 uvSlice  : TEXCOORD0;
                float4 col      : COLOR;
                float3 worldPos : TEXCOORD1;
            };

            PSIn ParticleVS(VSIn i) {
                PSIn o;
                o.svPos = mul(float4(i.pos, 1.0f), ViewProj);
                o.uvSlice = i.uvSlice;
                o.col = i.col;
                o.worldPos = i.pos;
                return o;
            }

            float4 ParticlePS(PSIn i) : SV_TARGET {
                float4 tex = ParticleTex.Sample(LinearWrap, i.uvSlice);
                float4 outCol;
                outCol.rgb = tex.rgb * i.col.rgb * EnvTint.rgb;
                outCol.a = tex.a * i.col.a;

                // Exact Fable view-space Z linear fog
                float viewZ = dot(i.worldPos - CamPos.xyz, CamForward.xyz);
                float fogSpan = max(1.0f, FogParams.y - FogParams.x);
                float fogF = saturate((viewZ - FogParams.x) / fogSpan) * FogColor.w;

                int bm = (int)(FogParams.z + 0.5f);
                if (FogParams.w > 0.5f) {
                    clip(outCol.a - 0.15f);
                    outCol.rgb = lerp(outCol.rgb, FogColor.rgb, fogF);
                    outCol.a = 1.0f;
                }
                else if (bm == 3 || bm == 4) {
                    // Additive / AddSmooth: premultiplied RGB already scaled by alpha, modulate by tex.a and fade to 0 in fog
                    outCol.rgb *= tex.a * (1.0f - fogF);
                    if (max(outCol.r, max(outCol.g, outCol.b)) < 0.002f) discard;
                }
                else {
                    if (bm <= 1) clip(outCol.a - (16.0f / 255.0f));
                    else clip(outCol.a - 0.002f);
                    outCol.rgb = lerp(outCol.rgb, FogColor.rgb, fogF);
                }
                return outCol;
            }
        )";

        static const char* kMeshShaderSrc = R"(
            cbuffer MeshParticleCB : register(b0) {
                matrix World;
                matrix ViewProj;
                float4 Tint;
                float4 FogColor;  // rgb = fogColor, w = fogAlpha
                float4 CamFog;    // xyz = camPos, w = hasTex
                float4 CamForward;
                float4 FogParams; // x = fogStartZ, y = fogEndZ, z = blendMode, w = zWrite
            };

            Texture2D DiffuseTex : register(t0);
            SamplerState LinearWrap : register(s0);

            struct VSIn {
                float3 pos  : POSITION;
                float3 norm : NORMAL;
                float2 uv   : TEXCOORD0;
            };

            struct PSIn {
                float4 svPos    : SV_POSITION;
                float2 uv       : TEXCOORD0;
                float3 worldPos : TEXCOORD1;
            };

            PSIn MeshParticleVS(VSIn i) {
                PSIn o;
                float4 wp = mul(float4(i.pos, 1.0f), World);
                o.svPos = mul(wp, ViewProj);
                o.uv = i.uv;
                o.worldPos = wp.xyz;
                return o;
            }

            float4 MeshParticlePS(PSIn i) : SV_TARGET {
                float4 tex = (CamFog.w > 0.5f) ? DiffuseTex.Sample(LinearWrap, i.uv) : float4(1, 1, 1, 1);
                float4 col = tex * Tint;

                // Exact Fable view-space Z linear fog
                float viewZ = dot(i.worldPos - CamFog.xyz, CamForward.xyz);
                float fogSpan = max(1.0f, FogParams.y - FogParams.x);
                float fogF = saturate((viewZ - FogParams.x) / fogSpan) * FogColor.w;

                int bm = (int)(FogParams.z + 0.5f);
                if (FogParams.w > 0.5f) {
                    clip(col.a - 0.15f);
                    col.rgb = lerp(col.rgb, FogColor.rgb, fogF);
                    col.a = 1.0f;
                }
                else if (bm == 3 || bm == 4) {
                    // Exact FableWin PSHADER_MESH_GROUP_ADDITIVE_ALPHA: premultiply RGB by alpha and fade to 0 in fog
                    col.rgb *= col.a * (1.0f - fogF);
                    if (max(col.r, max(col.g, col.b)) < 0.002f) discard;
                }
                else {
                    if (bm <= 1) clip(col.a - (16.0f / 255.0f));
                    else clip(col.a - 0.002f);
                    col.rgb = lerp(col.rgb, FogColor.rgb, fogF);
                }
                return col;
            }
        )";

        auto compile = [&](const char* src, const char* entry, const char* target, ID3DBlob** outBlob) -> bool {
            ID3DBlob* err = nullptr;
            HRESULT hr = D3DCompile(src, std::strlen(src), nullptr, nullptr, nullptr, entry, target, 0, 0, outBlob, &err);
            if (FAILED(hr)) {
                if (err) {
                    lastError = std::string("Particle shader (") + entry + "): " +
                        std::string(static_cast<const char*>(err->GetBufferPointer()), err->GetBufferSize());
                    err->Release();
                }
                return false;
            }
            if (err) err->Release();
            return true;
        };

        ID3DBlob* vsB = nullptr;
        ID3DBlob* psB = nullptr;
        if (!compile(kSpriteShaderSrc, "ParticleVS", "vs_4_0", &vsB)) return false;
        if (!compile(kSpriteShaderSrc, "ParticlePS", "ps_4_0", &psB)) { vsB->Release(); return false; }
        g_pd3dDevice->CreateVertexShader(vsB->GetBufferPointer(), vsB->GetBufferSize(), nullptr, &vsSprite_);
        g_pd3dDevice->CreatePixelShader(psB->GetBufferPointer(), psB->GetBufferSize(), nullptr, &psSprite_);

        D3D11_INPUT_ELEMENT_DESC sDesc[] = {
            { "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT,    0,  0, D3D11_INPUT_PER_VERTEX_DATA, 0 },
            { "TEXCOORD", 0, DXGI_FORMAT_R32G32B32_FLOAT,    0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0 },
            { "COLOR",    0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 24, D3D11_INPUT_PER_VERTEX_DATA, 0 },
        };
        g_pd3dDevice->CreateInputLayout(sDesc, 3, vsB->GetBufferPointer(), vsB->GetBufferSize(), &layoutSprite_);
        vsB->Release();
        psB->Release();

        ID3DBlob* mvsB = nullptr;
        ID3DBlob* mpsB = nullptr;
        if (compile(kMeshShaderSrc, "MeshParticleVS", "vs_4_0", &mvsB) &&
            compile(kMeshShaderSrc, "MeshParticlePS", "ps_4_0", &mpsB)) {
            g_pd3dDevice->CreateVertexShader(mvsB->GetBufferPointer(), mvsB->GetBufferSize(), nullptr, &vsMesh_);
            g_pd3dDevice->CreatePixelShader(mpsB->GetBufferPointer(), mpsB->GetBufferSize(), nullptr, &psMesh_);
            D3D11_INPUT_ELEMENT_DESC mDesc[] = {
                { "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0,  0, D3D11_INPUT_PER_VERTEX_DATA, 0 },
                { "NORMAL",   0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0 },
                { "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT,    0, 24, D3D11_INPUT_PER_VERTEX_DATA, 0 },
            };
            g_pd3dDevice->CreateInputLayout(mDesc, 3, mvsB->GetBufferPointer(), mvsB->GetBufferSize(), &layoutMesh_);
            mvsB->Release();
            mpsB->Release();
        }
        else {
            if (mvsB) mvsB->Release();
            if (mpsB) mpsB->Release();
        }

        D3D11_BUFFER_DESC cbd = {};
        cbd.ByteWidth = sizeof(SpriteCB);
        cbd.Usage = D3D11_USAGE_DYNAMIC;
        cbd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        cbd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        g_pd3dDevice->CreateBuffer(&cbd, nullptr, &cbSprite_);

        cbd.ByteWidth = sizeof(MeshParticleCB);
        g_pd3dDevice->CreateBuffer(&cbd, nullptr, &cbMesh_);

        // FableWin exact WRAP sampler
        D3D11_SAMPLER_DESC sd = {};
        sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
        sd.AddressU = D3D11_TEXTURE_ADDRESS_WRAP;
        sd.AddressV = D3D11_TEXTURE_ADDRESS_WRAP;
        sd.AddressW = D3D11_TEXTURE_ADDRESS_WRAP;
        sd.MaxLOD = D3D11_FLOAT32_MAX;
        g_pd3dDevice->CreateSamplerState(&sd, &samplerWrap_);

        D3D11_RASTERIZER_DESC rsd = {};
        rsd.FillMode = D3D11_FILL_SOLID;
        rsd.CullMode = D3D11_CULL_NONE;
        rsd.DepthClipEnable = TRUE;
        g_pd3dDevice->CreateRasterizerState(&rsd, &rsNoCull_);

        D3D11_DEPTH_STENCIL_DESC dsd = {};
        dsd.DepthEnable = TRUE;
        dsd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
        dsd.DepthFunc = D3D11_COMPARISON_LESS_EQUAL;
        g_pd3dDevice->CreateDepthStencilState(&dsd, &dsReadOnly_);

        dsd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
        dsd.DepthFunc = D3D11_COMPARISON_LESS;
        g_pd3dDevice->CreateDepthStencilState(&dsd, &dsReadWrite_);

        dsd.DepthEnable = FALSE;
        dsd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
        g_pd3dDevice->CreateDepthStencilState(&dsd, &dsNoDepth_);

        D3D11_BLEND_DESC opq = {};
        opq.RenderTarget[0].BlendEnable = FALSE;
        opq.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
        g_pd3dDevice->CreateBlendState(&opq, &blendOpaque_);

        // Exact FableWin blend state table (engine_primitive_render_util_inline.hpp:28-45)
        D3D11_BLEND_OP ops[3] = { D3D11_BLEND_OP_ADD, D3D11_BLEND_OP_SUBTRACT, D3D11_BLEND_OP_REV_SUBTRACT };
        for (int m = 0; m < 6; ++m) {
            for (int op = 0; op < 3; ++op) {
                D3D11_BLEND_DESC bd = {};
                bd.RenderTarget[0].BlendEnable = TRUE;
                bd.RenderTarget[0].BlendOp = ops[op];
                bd.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
                bd.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
                bd.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
                bd.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
                if (m == 3) {
                    bd.RenderTarget[0].SrcBlend = D3D11_BLEND_ONE;
                    bd.RenderTarget[0].DestBlend = D3D11_BLEND_ONE;
                }
                else if (m == 4) {
                    bd.RenderTarget[0].SrcBlend = D3D11_BLEND_ONE;
                    bd.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_COLOR;
                }
                else {
                    bd.RenderTarget[0].SrcBlend = D3D11_BLEND_SRC_ALPHA;
                    bd.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
                }
                g_pd3dDevice->CreateBlendState(&bd, &blendStates_[m][op]);
            }
        }

        // Create 64x64 soft radial glow fallback Texture2DArray SRV (for BankIndex == 0)
        {
            std::vector<uint8_t> px(64 * 64 * 4);
            for (int y = 0; y < 64; ++y) {
                for (int x = 0; x < 64; ++x) {
                    float dx = (static_cast<float>(x) + 0.5f) / 32.0f - 1.0f;
                    float dy = (static_cast<float>(y) + 0.5f) / 32.0f - 1.0f;
                    float r = std::sqrt(dx * dx + dy * dy);
                    float a = std::clamp(1.0f - r, 0.0f, 1.0f);
                    a = a * a;
                    uint8_t v = static_cast<uint8_t>(a * 255.0f);
                    size_t idx = static_cast<size_t>(y * 64 + x) * 4;
                    px[idx + 0] = 255; px[idx + 1] = 255; px[idx + 2] = 255; px[idx + 3] = v;
                }
            }
            D3D11_TEXTURE2D_DESC td = {};
            td.Width = 64; td.Height = 64; td.MipLevels = 1; td.ArraySize = 1;
            td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
            td.SampleDesc.Count = 1;
            td.Usage = D3D11_USAGE_IMMUTABLE;
            td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
            D3D11_SUBRESOURCE_DATA init = { px.data(), 64 * 4, 0 };
            ID3D11Texture2D* tex = nullptr;
            if (SUCCEEDED(g_pd3dDevice->CreateTexture2D(&td, &init, &tex))) {
                D3D11_SHADER_RESOURCE_VIEW_DESC srvD = {};
                srvD.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
                srvD.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2DARRAY;
                srvD.Texture2DArray.MipLevels = 1;
                srvD.Texture2DArray.ArraySize = 1;
                g_pd3dDevice->CreateShaderResourceView(tex, &srvD, &defaultGlowSRV_);
                tex->Release();
            }
        }

        initialized_ = true;
        return true;
    }

    bool initialized_ = false;
    std::string loadedGameRoot_;
    std::ifstream effectsFile_;
    std::unordered_map<std::string, EffectIndexEntry> effectIndex_;
    std::vector<std::string> sortedEffectNames_;
    std::unordered_map<std::string, std::shared_ptr<CParticleEmitter>> emitterCache_;

    std::unordered_map<int32_t, ParticleTexRes> texCache_;
    std::unordered_map<uint32_t, ParticleMeshRes> meshCache_;
    TerrainAssets* lastAssets_ = nullptr;

    struct PendingParticleLight {
        DirectX::XMFLOAT3 posDX = { 0.0f, 0.0f, 0.0f };
        float innerR = 0.0f;
        float col[3] = { 1.0f, 1.0f, 1.0f };
        float outerR = 1.0f;
    };

    std::vector<RuntimeEmitter> emitters_;
    std::vector<PendingParticleLight> activeParticleLights_;
    std::vector<MeshDrawItem> meshDrawList_;
    std::vector<SpriteVertex> preWaterVerts_;
    std::vector<SpriteVertex> postWaterVerts_;
    std::vector<SpriteVertex> dispVerts_;
    std::vector<DrawBatch> preWaterBatches_;
    std::vector<DrawBatch> postWaterBatches_;
    std::vector<DrawBatch> dispBatches_;

    ID3D11VertexShader* vsSprite_ = nullptr;
    ID3D11PixelShader* psSprite_ = nullptr;
    ID3D11InputLayout* layoutSprite_ = nullptr;
    ID3D11Buffer* cbSprite_ = nullptr;
    ID3D11Buffer* dynamicVB_ = nullptr;
    size_t dynamicVBCap_ = 0;

    ID3D11VertexShader* vsMesh_ = nullptr;
    ID3D11PixelShader* psMesh_ = nullptr;
    ID3D11InputLayout* layoutMesh_ = nullptr;
    ID3D11Buffer* cbMesh_ = nullptr;

    ID3D11SamplerState* samplerWrap_ = nullptr;
    ID3D11RasterizerState* rsNoCull_ = nullptr;
    ID3D11DepthStencilState* dsReadOnly_ = nullptr;
    ID3D11DepthStencilState* dsReadWrite_ = nullptr;
    ID3D11DepthStencilState* dsNoDepth_ = nullptr;
    ID3D11BlendState* blendOpaque_ = nullptr;
    ID3D11BlendState* blendStates_[6][3] = {};
    ID3D11ShaderResourceView* defaultGlowSRV_ = nullptr;

    uint32_t totalEmitters_ = 0;
    uint32_t visibleEmitters_ = 0;
    uint32_t activeParticleCount_ = 0;
    uint32_t drawnQuadCount_ = 0;
    uint32_t missingEffectCount_ = 0;
};

} // namespace WorldEditor
