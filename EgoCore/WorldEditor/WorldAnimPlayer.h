#pragma once
#include <string>
#include <vector>
#include <unordered_map>
#include <fstream>
#include <filesystem>
#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <cmath>
#include <directxmath.h>
#include "../Animations/AnimParser.h"

namespace WorldEditor {

struct AnimBankEntry {
    uint32_t id = 0;
    uint32_t type = 6; // 6 = standard, 7 = additive/delta
    uint32_t size = 0;
    uint32_t offset = 0;
    std::string name;
    std::vector<uint8_t> subHeader;
};

struct CachedAnimEntry {
    C3DAnimationInfo data;
    int animType = 6;
    int maxFrames = 1;
    float sampleFps = 30.0f;
};

class WorldAnimPlayer {
public:
    bool bankLoaded = false;
    std::string bankPath;
    std::string lastError;
    std::vector<AnimBankEntry> entries;
    std::unordered_map<std::string, int> nameToIndex;
    std::unordered_map<uint32_t, int> idToIndex;
    std::unordered_map<int, CachedAnimEntry> parsedCache;

    // Live playback state for selected animated Thing
    int targetThingIdx = -1;
    std::vector<std::string> targetMeshes;
    int selectedEntryIdx = -1;
    AnimParser parser;
    int activeAnimType = 6;
    bool playing = false;
    bool looping = true;
    float speed = 1.0f;
    float currentTime = 0.0f;
    int currentFrame = 0;
    int maxFrames = 0;
    float sampleFps = 30.0f;

    static std::string ToUpperKey(std::string s) {
        std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
        return s;
    }

    int FindEntryByName(const std::string& symName) const {
        if (symName.empty()) return -1;
        auto it = nameToIndex.find(ToUpperKey(symName));
        return (it != nameToIndex.end()) ? it->second : -1;
    }

    int FindEntryById(uint32_t id) const {
        auto it = idToIndex.find(id);
        return (it != idToIndex.end()) ? it->second : -1;
    }

    bool EnsureBankLoaded(const std::string& gameRoot) {
        if (bankLoaded) return true;
        if (gameRoot.empty()) return false;
        namespace fs = std::filesystem;
        // Fable TLC stores all animations (type 6 = standard, type 7 = delta) inside Data/graphics/graphics.big (BIGB) (#22)
        std::vector<fs::path> candidates = {
            fs::path(gameRoot) / "Data" / "graphics" / "graphics.big",
            fs::path(gameRoot) / "Resources" / "Data" / "graphics" / "graphics.big",
            fs::path(gameRoot) / "Data" / "Animations" / "animations.big",
            fs::path(gameRoot) / "Resources" / "Data" / "Animations" / "animations.big"
        };
        for (const auto& p : candidates) {
            if (fs::exists(p) && fs::is_regular_file(p)) {
                if (LoadBankIndex(p.string())) return true;
            }
        }
        lastError = "graphics.big not found in Data/graphics.";
        return false;
    }

    bool LoadBankIndex(const std::string& path) {
        entries.clear();
        nameToIndex.clear();
        idToIndex.clear();
        parsedCache.clear();
        bankLoaded = false;
        bankPath.clear();
        lastError.clear();

        std::ifstream f(path, std::ios::binary);
        if (!f.is_open()) {
            lastError = "Failed to open " + path;
            return false;
        }
        char magic[4] = {};
        f.read(magic, 4);
        if (!f) {
            lastError = "Empty bank file: " + path;
            return false;
        }

        if (std::memcmp(magic, "BIGB", 4) == 0) {
            // Standard Fable BIGB archive (Data/graphics/graphics.big -> MBANK_ALLMESHES)
            uint32_t version = 0, footOff = 0, footSz = 0;
            f.read(reinterpret_cast<char*>(&version), 4);
            f.read(reinterpret_cast<char*>(&footOff), 4);
            f.read(reinterpret_cast<char*>(&footSz), 4);
            if (!f || footOff == 0) {
                lastError = "Invalid BIGB header in " + path;
                return false;
            }
            f.seekg(footOff, std::ios::beg);
            uint32_t bankCount = 0;
            f.read(reinterpret_cast<char*>(&bankCount), 4);
            if (!f || bankCount == 0 || bankCount > 256) {
                lastError = "Invalid BIGB footer in " + path;
                return false;
            }

            struct SubBank { std::string name; uint32_t ver = 0, cnt = 0, off = 0, sz = 0, align = 0; };
            std::vector<SubBank> sbs(bankCount);
            for (uint32_t i = 0; i < bankCount; ++i) {
                std::getline(f, sbs[i].name, '\0');
                f.read(reinterpret_cast<char*>(&sbs[i].ver), 4);
                f.read(reinterpret_cast<char*>(&sbs[i].cnt), 4);
                f.read(reinterpret_cast<char*>(&sbs[i].off), 4);
                f.read(reinterpret_cast<char*>(&sbs[i].sz), 4);
                f.read(reinterpret_cast<char*>(&sbs[i].align), 4);
            }

            auto readStr = [&]() -> std::string {
                uint32_t len = 0;
                f.read(reinterpret_cast<char*>(&len), 4);
                if (!f || len == 0 || len > 4096) return "";
                std::string s(len, '\0');
                f.read(&s[0], len);
                auto nul = s.find('\0');
                if (nul != std::string::npos) s.erase(nul);
                return s;
            };

            for (const auto& sb : sbs) {
                if (sb.cnt == 0 || sb.cnt > 250000) continue;
                f.seekg(sb.off, std::ios::beg);
                uint32_t statsCount = 0;
                f.read(reinterpret_cast<char*>(&statsCount), 4);
                if (statsCount < 1000) f.seekg(static_cast<std::streamoff>(statsCount) * 8, std::ios::cur);
                else f.seekg(-4, std::ios::cur);

                for (uint32_t i = 0; i < sb.cnt; ++i) {
                    uint32_t magicE = 0, id = 0, type = 0, size = 0, offset = 0, crc = 0;
                    f.read(reinterpret_cast<char*>(&magicE), 4);
                    f.read(reinterpret_cast<char*>(&id), 4);
                    f.read(reinterpret_cast<char*>(&type), 4);
                    f.read(reinterpret_cast<char*>(&size), 4);
                    f.read(reinterpret_cast<char*>(&offset), 4);
                    f.read(reinterpret_cast<char*>(&crc), 4);
                    if (!f) break;
                    std::string name = readStr();
                    uint32_t ts = 0, depCount = 0;
                    f.read(reinterpret_cast<char*>(&ts), 4);
                    f.read(reinterpret_cast<char*>(&depCount), 4);
                    for (uint32_t d = 0; d < depCount && f; ++d) readStr();
                    uint32_t infoSize = 0;
                    f.read(reinterpret_cast<char*>(&infoSize), 4);
                    if (!f) break;

                    if (type == 6 || type == 7) {
                        AnimBankEntry e;
                        e.id = id;
                        e.type = type;
                        e.size = size;
                        e.offset = offset;
                        e.name = std::move(name);
                        if (infoSize > 0 && infoSize < 65536) {
                            e.subHeader.resize(infoSize);
                            f.read(reinterpret_cast<char*>(e.subHeader.data()), infoSize);
                        }
                        else if (infoSize > 0) {
                            f.seekg(infoSize, std::ios::cur);
                        }
                        int idx = static_cast<int>(entries.size());
                        if (!e.name.empty()) nameToIndex[ToUpperKey(e.name)] = idx;
                        idToIndex[e.id] = idx;
                        entries.push_back(std::move(e));
                    }
                    else if (infoSize > 0) {
                        f.seekg(infoSize, std::ios::cur);
                    }
                }
            }

            bankPath = path;
            bankLoaded = !entries.empty();
            if (!bankLoaded) lastError = "No animation entries (type 6/7) found in " + path;
            return bankLoaded;
        }

        // Legacy standalone BBBB animation bank fallback
        f.seekg(0, std::ios::beg);
        uint32_t magic32 = 0, v1 = 0, v2 = 0, v3 = 0, align = 0, c1 = 0, entryCount = 0, tableOffset = 0;
        f.read(reinterpret_cast<char*>(&magic32), 4);
        f.read(reinterpret_cast<char*>(&v1), 4);
        f.read(reinterpret_cast<char*>(&v2), 4);
        f.read(reinterpret_cast<char*>(&v3), 4);
        f.read(reinterpret_cast<char*>(&align), 4);
        f.read(reinterpret_cast<char*>(&c1), 4);
        f.read(reinterpret_cast<char*>(&entryCount), 4);
        f.read(reinterpret_cast<char*>(&tableOffset), 4);
        if (!f || magic32 != 0x42424242u || entryCount == 0 || entryCount > 200000) {
            lastError = "Unsupported bank header in " + path;
            return false;
        }

        f.seekg(tableOffset, std::ios::beg);
        uint32_t devHdr[3] = {};
        f.read(reinterpret_cast<char*>(devHdr), 12);

        entries.reserve(entryCount);
        for (uint32_t i = 0; i < entryCount; ++i) {
            uint32_t nameLen = 0;
            f.read(reinterpret_cast<char*>(&nameLen), 4);
            if (!f || nameLen > 512) break;
            AnimBankEntry e;
            if (nameLen > 0) {
                e.name.resize(nameLen);
                f.read(&e.name[0], nameLen);
                while (!e.name.empty() && e.name.back() == '\0') e.name.pop_back();
            }
            uint32_t subHdrLen = 0;
            f.read(reinterpret_cast<char*>(&e.id), 4);
            f.read(reinterpret_cast<char*>(&e.type), 4);
            f.read(reinterpret_cast<char*>(&e.size), 4);
            f.read(reinterpret_cast<char*>(&e.offset), 4);
            f.read(reinterpret_cast<char*>(&subHdrLen), 4);
            if (!f) break;
            if (subHdrLen > 0 && subHdrLen < 65536) {
                e.subHeader.resize(subHdrLen);
                f.read(reinterpret_cast<char*>(e.subHeader.data()), subHdrLen);
            }
            else if (subHdrLen >= 65536) {
                break;
            }
            int idx = static_cast<int>(entries.size());
            if (!e.name.empty()) nameToIndex[ToUpperKey(e.name)] = idx;
            idToIndex[e.id] = idx;
            entries.push_back(std::move(e));
        }

        bankPath = path;
        bankLoaded = !entries.empty();
        return bankLoaded;
    }

    const CachedAnimEntry* GetOrLoadCachedAnimation(int entryIdx) {
        if (!bankLoaded || entryIdx < 0 || entryIdx >= static_cast<int>(entries.size())) return nullptr;
        auto it = parsedCache.find(entryIdx);
        if (it != parsedCache.end()) return &it->second;

        const auto& e = entries[static_cast<size_t>(entryIdx)];
        std::ifstream f(bankPath, std::ios::binary);
        if (!f.is_open()) return nullptr;
        f.seekg(e.offset, std::ios::beg);
        std::vector<uint8_t> raw(e.size);
        if (e.size > 0) f.read(reinterpret_cast<char*>(raw.data()), e.size);
        if (!f) return nullptr;

        AnimParser tmp;
        if (!e.subHeader.empty()) tmp.Data.Deserialize(e.subHeader);
        if (!tmp.Parse(raw)) return nullptr;

        CachedAnimEntry ce;
        ce.data = std::move(tmp.Data);
        ce.animType = static_cast<int>(e.type);
        ce.maxFrames = 1;
        ce.sampleFps = 30.0f;
        for (const auto& tr : ce.data.Tracks) {
            if (static_cast<int>(tr.FrameCount) > ce.maxFrames) ce.maxFrames = static_cast<int>(tr.FrameCount);
            if (tr.SamplesPerSecond > 1.0f) ce.sampleFps = tr.SamplesPerSecond;
        }
        auto ins = parsedCache.emplace(entryIdx, std::move(ce));
        return &ins.first->second;
    }

    bool LoadAnimationByIndex(int entryIdx) {
        const CachedAnimEntry* ce = GetOrLoadCachedAnimation(entryIdx);
        if (!ce) {
            if (entryIdx >= 0 && entryIdx < static_cast<int>(entries.size())) {
                lastError = "Failed to parse animation: " + entries[static_cast<size_t>(entryIdx)].name;
            }
            return false;
        }
        parser.Data = ce->data;
        selectedEntryIdx = entryIdx;
        activeAnimType = ce->animType;
        currentTime = 0.0f;
        currentFrame = 0;
        maxFrames = ce->maxFrames;
        sampleFps = ce->sampleFps;
        lastError.clear();
        return true;
    }

    void Stop() {
        playing = false;
        currentTime = 0.0f;
        currentFrame = 0;
    }

    bool Step(float dt) {
        if (!playing || !parser.Data.IsParsed || maxFrames <= 1) return false;
        float dur = static_cast<float>(maxFrames) / (std::max)(1.0f, sampleFps);
        currentTime += dt * speed;
        if (currentTime >= dur) {
            if (looping) currentTime = std::fmod(currentTime, dur);
            else { currentTime = dur; playing = false; }
        }
        currentFrame = std::clamp(static_cast<int>(currentTime * sampleFps), 0, maxFrames - 1);
        return true;
    }

    // Evaluates local bone TRS matrices with smooth frame interpolation (XMQuaternionSlerp + position lerp)
    // and exact looping vs clamped end-frame behavior (so stayOnLastFrame holds FrameCount-1 instead of wrapping to 0).
    static void EvaluateLocalBonePose(
        const C3DAnimationInfo& anim,
        int animType,
        float timeSec,
        bool looping,
        int boneCount,
        const std::vector<std::string>& boneNames,
        const std::vector<DirectX::XMMATRIX>& bindLocal,
        std::vector<DirectX::XMVECTOR>& outScale,
        std::vector<DirectX::XMVECTOR>& outRot,
        std::vector<DirectX::XMVECTOR>& outPos)
    {
        using namespace DirectX;
        outScale.resize(boneCount);
        outRot.resize(boneCount);
        outPos.resize(boneCount);
        if (boneCount <= 0) return;

        auto cleanName = [](const std::string& str) {
            std::string res;
            res.reserve(str.size());
            for (char c : str) if (std::isalnum(static_cast<unsigned char>(c))) res += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            return res;
        };

        // Pre-clean track names once per call
        std::vector<std::string> cleanTracks(anim.Tracks.size());
        for (size_t ti = 0; ti < anim.Tracks.size(); ++ti) {
            cleanTracks[ti] = cleanName(anim.Tracks[ti].BoneName);
        }

        for (int i = 0; i < boneCount; ++i) {
            XMVECTOR s_b, r_b, t_b;
            XMMatrixDecompose(&s_b, &r_b, &t_b, bindLocal[i]);
            outScale[i] = s_b;
            outRot[i] = r_b;
            outPos[i] = t_b;

            std::string cleanTarget = (i < static_cast<int>(boneNames.size())) ? cleanName(boneNames[i]) : "";
            if (cleanTarget.empty()) continue;

            for (size_t ti = 0; ti < anim.Tracks.size(); ++ti) {
                if (cleanTarget != cleanTracks[ti]) continue;
                const auto& track = anim.Tracks[ti];
                if (track.FrameCount == 0 || track.SamplesPerSecond <= 0.0f) break;

                const int fc = static_cast<int>(track.FrameCount);
                int f0 = 0, f1 = 0;
                float frac = 0.0f;
                if (fc > 1) {
                    float fExact = timeSec * track.SamplesPerSecond;
                    if (looping) {
                        float fMod = std::fmod(fExact, static_cast<float>(fc));
                        if (fMod < 0.0f) fMod += static_cast<float>(fc);
                        f0 = static_cast<int>(std::floor(fMod)) % fc;
                        f1 = (f0 + 1) % fc;
                        frac = fMod - std::floor(fMod);
                    }
                    else {
                        float fClamped = std::clamp(fExact, 0.0f, static_cast<float>(fc - 1));
                        f0 = static_cast<int>(std::floor(fClamped));
                        f1 = (std::min)(f0 + 1, fc - 1);
                        frac = fClamped - static_cast<float>(f0);
                    }
                }

                auto evalInterpolated = [&](const Vec3& defP, const Vec4& defQ, XMVECTOR& vPos, XMVECTOR& vRot) {
                    Vec3 p0 = defP, p1 = defP;
                    Vec4 q0 = defQ, q1 = defQ;
                    track.EvaluateFrame(f0, p0, q0);
                    if (f1 != f0 && frac > 1e-4f) {
                        track.EvaluateFrame(f1, p1, q1);
                        vPos = XMVectorLerp(XMVectorSet(p0.x, p0.y, p0.z, 1.0f), XMVectorSet(p1.x, p1.y, p1.z, 1.0f), frac);
                        XMVECTOR xq0 = XMQuaternionNormalize(XMVectorSet(q0.x, q0.y, q0.z, q0.w));
                        XMVECTOR xq1 = XMQuaternionNormalize(XMVectorSet(q1.x, q1.y, q1.z, q1.w));
                        if (XMVectorGetX(XMQuaternionDot(xq0, xq1)) < 0.0f) xq1 = XMVectorNegate(xq1);
                        vRot = XMQuaternionConjugate(XMQuaternionNormalize(XMQuaternionSlerp(xq0, xq1, frac)));
                    }
                    else {
                        vPos = XMVectorSet(p0.x, p0.y, p0.z, 1.0f);
                        vRot = XMQuaternionConjugate(XMQuaternionNormalize(XMVectorSet(q0.x, q0.y, q0.z, q0.w)));
                    }
                };

                if (animType == 7) {
                    XMVECTOR dPos, dRot;
                    evalInterpolated({ 0, 0, 0 }, { 0, 0, 0, 1 }, dPos, dRot);
                    XMMATRIX trackMat = XMMatrixRotationQuaternion(dRot) * XMMatrixTranslationFromVector(dPos);
                    XMMATRIX combined = XMMatrixMultiply(trackMat, bindLocal[i]);
                    XMMatrixDecompose(&outScale[i], &outRot[i], &outPos[i], combined);
                }
                else {
                    XMVECTOR rConj = XMQuaternionConjugate(r_b);
                    Vec3 defP = { XMVectorGetX(t_b), XMVectorGetY(t_b), XMVectorGetZ(t_b) };
                    Vec4 defQ = { XMVectorGetX(rConj), XMVectorGetY(rConj), XMVectorGetZ(rConj), XMVectorGetW(rConj) };
                    XMVECTOR vPos, vRot;
                    evalInterpolated(defP, defQ, vPos, vRot);
                    outScale[i] = s_b;
                    outRot[i] = vRot;
                    outPos[i] = vPos;
                }
                break;
            }
        }
    }

    // Evaluates bone skinning matrices in Fable Z-up space with optional smooth cross-fade from a previous animation
    static void EvaluateBoneMatrices(
        const C3DAnimationInfo& anim,
        int animType,
        float timeSec,
        int boneCount,
        const std::vector<int32_t>& parentIndices,
        const std::vector<std::string>& boneNames,
        const std::vector<DirectX::XMMATRIX>& ibm,
        const std::vector<DirectX::XMMATRIX>& bindLocal,
        std::vector<DirectX::XMMATRIX>& outSkinMats,
        bool looping = true,
        const C3DAnimationInfo* prevAnim = nullptr,
        int prevAnimType = 6,
        float prevTimeSec = 0.0f,
        bool prevLooping = true,
        float blendAlpha = 1.0f)
    {
        using namespace DirectX;
        outSkinMats.resize(boneCount);
        if (boneCount <= 0) return;

        std::vector<XMVECTOR> curS, curR, curP;
        EvaluateLocalBonePose(anim, animType, timeSec, looping, boneCount, boneNames, bindLocal, curS, curR, curP);

        std::vector<XMMATRIX> localMats(boneCount);
        if (prevAnim && prevAnim->IsParsed && blendAlpha < 0.999f) {
            float a = std::clamp(blendAlpha, 0.0f, 1.0f);
            std::vector<XMVECTOR> prevS, prevR, prevP;
            EvaluateLocalBonePose(*prevAnim, prevAnimType, prevTimeSec, prevLooping, boneCount, boneNames, bindLocal, prevS, prevR, prevP);
            for (int i = 0; i < boneCount; ++i) {
                XMVECTOR s = XMVectorLerp(prevS[i], curS[i], a);
                XMVECTOR p = XMVectorLerp(prevP[i], curP[i], a);
                XMVECTOR q0 = XMQuaternionNormalize(prevR[i]);
                XMVECTOR q1 = XMQuaternionNormalize(curR[i]);
                if (XMVectorGetX(XMQuaternionDot(q0, q1)) < 0.0f) q1 = XMVectorNegate(q1);
                XMVECTOR r = XMQuaternionNormalize(XMQuaternionSlerp(q0, q1, a));
                localMats[i] = XMMatrixScalingFromVector(s) * XMMatrixRotationQuaternion(r) * XMMatrixTranslationFromVector(p);
            }
        }
        else {
            for (int i = 0; i < boneCount; ++i) {
                localMats[i] = XMMatrixScalingFromVector(curS[i]) * XMMatrixRotationQuaternion(curR[i]) * XMMatrixTranslationFromVector(curP[i]);
            }
        }

        std::vector<XMMATRIX> globalMats(boneCount);
        std::vector<uint8_t> computed(boneCount, 0);
        std::function<void(int)> computeGlobal = [&](int idx) {
            if (computed[idx]) return;
            int p = (idx < static_cast<int>(parentIndices.size())) ? parentIndices[idx] : -1;
            if (p >= 0 && p < boneCount && p != idx) {
                computeGlobal(p);
                globalMats[idx] = XMMatrixMultiply(localMats[idx], globalMats[p]);
            }
            else {
                globalMats[idx] = localMats[idx];
            }
            computed[idx] = 1;
        };

        for (int i = 0; i < boneCount; ++i) {
            computeGlobal(i);
            outSkinMats[i] = XMMatrixMultiply(ibm[i], globalMats[i]);
        }
    }
};

} // namespace WorldEditor
