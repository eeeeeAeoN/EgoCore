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

class WorldAnimPlayer {
public:
    bool bankLoaded = false;
    std::string bankPath;
    std::string lastError;
    std::vector<AnimBankEntry> entries;
    std::unordered_map<std::string, int> nameToIndex;
    std::unordered_map<uint32_t, int> idToIndex;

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

    bool LoadAnimationByIndex(int entryIdx) {
        if (!bankLoaded || entryIdx < 0 || entryIdx >= static_cast<int>(entries.size())) return false;
        const auto& e = entries[entryIdx];
        std::ifstream f(bankPath, std::ios::binary);
        if (!f.is_open()) return false;
        f.seekg(e.offset, std::ios::beg);
        std::vector<uint8_t> raw(e.size);
        if (e.size > 0) f.read(reinterpret_cast<char*>(raw.data()), e.size);
        if (!f) return false;

        parser.Data = C3DAnimationInfo();
        if (!e.subHeader.empty()) parser.Data.Deserialize(e.subHeader);
        if (!parser.Parse(raw)) {
            lastError = "Failed to parse animation: " + e.name;
            return false;
        }
        selectedEntryIdx = entryIdx;
        activeAnimType = static_cast<int>(e.type);
        currentTime = 0.0f;
        currentFrame = 0;
        maxFrames = 1;
        sampleFps = 30.0f;
        for (const auto& tr : parser.Data.Tracks) {
            if (static_cast<int>(tr.FrameCount) > maxFrames) maxFrames = static_cast<int>(tr.FrameCount);
            if (tr.SamplesPerSecond > 1.0f) sampleFps = tr.SamplesPerSecond;
        }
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

    // Evaluates bone skinning matrices in Fable Z-up space (matching EgoCore's AnimProperties.h UpdateStandaloneBones)
    static void EvaluateBoneMatrices(
        const C3DAnimationInfo& anim,
        int animType,
        float timeSec,
        int boneCount,
        const std::vector<int32_t>& parentIndices,
        const std::vector<std::string>& boneNames,
        const std::vector<DirectX::XMMATRIX>& ibm,
        const std::vector<DirectX::XMMATRIX>& bindLocal,
        std::vector<DirectX::XMMATRIX>& outSkinMats)
    {
        using namespace DirectX;
        outSkinMats.resize(boneCount);
        if (boneCount <= 0) return;

        auto cleanName = [](const std::string& str) {
            std::string res;
            for (char c : str) if (std::isalnum(static_cast<unsigned char>(c))) res += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            return res;
        };

        std::vector<XMMATRIX> localMats(boneCount);
        for (int i = 0; i < boneCount; ++i) {
            bool hasAnim = false;
            std::string cleanTarget = (i < static_cast<int>(boneNames.size())) ? cleanName(boneNames[i]) : "";
            if (!cleanTarget.empty()) {
                for (const auto& track : anim.Tracks) {
                    if (cleanTarget == cleanName(track.BoneName)) {
                        if (track.FrameCount > 0 && track.SamplesPerSecond > 0.0f) {
                            int frame = static_cast<int>(timeSec * track.SamplesPerSecond) % static_cast<int>(track.FrameCount);
                            if (frame < 0) frame += static_cast<int>(track.FrameCount);

                            if (animType == 7) {
                                Vec3 p = { 0, 0, 0 }; Vec4 q = { 0, 0, 0, 1 };
                                track.EvaluateFrame(frame, p, q);
                                XMVECTOR vPos = XMVectorSet(p.x, p.y, p.z, 1.0f);
                                XMVECTOR vRot = XMQuaternionConjugate(XMQuaternionNormalize(XMVectorSet(q.x, q.y, q.z, q.w)));
                                XMMATRIX trackMat = XMMatrixRotationQuaternion(vRot) * XMMatrixTranslationFromVector(vPos);
                                localMats[i] = XMMatrixMultiply(trackMat, bindLocal[i]);
                            }
                            else {
                                XMVECTOR s_b, r_b, t_b;
                                XMMatrixDecompose(&s_b, &r_b, &t_b, bindLocal[i]);
                                r_b = XMQuaternionConjugate(r_b);
                                Vec3 p = { XMVectorGetX(t_b), XMVectorGetY(t_b), XMVectorGetZ(t_b) };
                                Vec4 q = { XMVectorGetX(r_b), XMVectorGetY(r_b), XMVectorGetZ(r_b), XMVectorGetW(r_b) };
                                track.EvaluateFrame(frame, p, q);
                                XMVECTOR vPos = XMVectorSet(p.x, p.y, p.z, 1.0f);
                                XMVECTOR vRot = XMQuaternionConjugate(XMQuaternionNormalize(XMVectorSet(q.x, q.y, q.z, q.w)));
                                localMats[i] = XMMatrixScalingFromVector(s_b) * XMMatrixRotationQuaternion(vRot) * XMMatrixTranslationFromVector(vPos);
                            }
                            hasAnim = true;
                        }
                        break;
                    }
                }
            }
            if (!hasAnim) localMats[i] = bindLocal[i];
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
