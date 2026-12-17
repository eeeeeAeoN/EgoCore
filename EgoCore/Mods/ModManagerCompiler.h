#pragma once
#include <set>
#include <string>
#include <vector>
#include <map>
#include <filesystem>
#include <fstream>
#include <algorithm>
#include <regex>
#include <functional>
#include "ConfigBackend.h"
#include "BankBackend.h"
#include "BigBankCompiler.h"
#include "DefBackend.h"
#include "BinaryParser.h"
#include "MeshCompiler.h"
#include "ParticleCompiler.h"
#include "FSEBackend.h"
#include "ModPackageTracker.h"

namespace fs = std::filesystem;

using ModBuildProgressCallback = std::function<void(float progress, const std::string& stage, const std::string& item, int current, int total)>;

struct IniLine {
    std::string Raw;
    std::string Key;
    std::string Value;
    bool IsKeyValue = false;
};

struct ModEntry {
    std::string Name;
    std::string Description;
    bool IsEnabled = false;
    bool HasDll = false;
    bool IsCoreMod = false;
    bool IsAssetMod = false;
    bool IsDefMod = false;
    bool IsTngMod = false;
    bool IsFSEMod = false;
    bool HasFadeDistances = false;
    bool HasSTBConfig = false;
    std::string ModFolderPath;
    std::string SettingsIniPath;
    std::vector<IniLine> SettingsLines;
};

struct ModAssetOverride {
    std::string ResourcePath;
    std::string HeaderPath;
    std::string MetaPath;
    std::string TexMapPath;
    std::string ParticleMapPath;
    std::string DevName;
    std::string SoundSymbol;
    std::string LipSyncSpeaker;
    int32_t EntryType = -1;
    uint32_t EntryID = 0;
    // Optional .lug audio metadata for newly added sound entries
    std::string LugGroup;
    std::string LugFullPath;
    uint16_t LugFormat = 0x0069;
    uint16_t LugChannels = 1;
    uint32_t LugSampleRate = 22050;
    uint32_t LugPriority = 1;
    float LugVolume = 1.0f;
    float LugPitch = 1.0f;
    uint32_t LugLoopCount = 0;
    bool IsHandled = false;
};

inline std::map<std::string, uint32_t> g_LiveBankIDs;
// Shared Sound ID resolution maps populated when .lut banks are patched and consumed by dialogue.big:
// headerLower (e.g. "dialoguesnds.h") -> UPPER_SOUND_SYMBOL -> resolved SoundID
inline std::map<std::string, std::map<std::string, uint32_t>> g_ResolvedSoundIDs;
// Fallback for legacy packages without SoundSymbol: headerLower -> original packaged EntryID -> resolved SoundID
inline std::map<std::string, std::map<uint32_t, uint32_t>> g_ResolvedSoundIDsByOrigID;

class ModBankPatcher {
public:
    static inline std::map<std::string, ModAssetOverride> g_ActiveModAssets;

    static void BuildMasterModIndex(const std::vector<ModEntry>& loadedMods) {
        g_ActiveModAssets.clear();
        for (auto it = loadedMods.rbegin(); it != loadedMods.rend(); ++it) {
            const auto& mod = *it;
            if (!mod.IsEnabled || !mod.IsAssetMod) continue;
            std::string modDataPath = mod.ModFolderPath + "\\Data";
            if (!fs::exists(modDataPath)) continue;

            for (const auto& entry : fs::recursive_directory_iterator(modDataPath)) {
                if (entry.is_regular_file() && entry.path().extension() == ".resource") {
                    std::string resPath = entry.path().string();
                    std::string hdrPath = resPath.substr(0, resPath.find_last_of('.')) + ".header";
                    std::string metaPath = resPath.substr(0, resPath.find_last_of('.')) + ".meta";
                    std::string entryName = entry.path().stem().string();
                    std::transform(entryName.begin(), entryName.end(), entryName.begin(), ::tolower);

                    std::string bankName = "";
                    std::string subBankName = "N/A";
                    fs::path parent = entry.path().parent_path();
                    while (parent != modDataPath && !parent.empty()) {
                        std::string pName = parent.filename().string();
                        std::string pNameLower = pName;
                        std::transform(pNameLower.begin(), pNameLower.end(), pNameLower.begin(), ::tolower);
                        if (pNameLower.find(".big") != std::string::npos || pNameLower.find(".lut") != std::string::npos || pNameLower.find(".lug") != std::string::npos) {
                            bankName = pNameLower;
                            if (entry.path().parent_path() != parent) subBankName = entry.path().parent_path().filename().string();
                            break;
                        }
                        parent = parent.parent_path();
                    }

                    if (!bankName.empty()) {
                        ModAssetOverride asset;
                        asset.ResourcePath = resPath;
                        if (fs::exists(hdrPath)) asset.HeaderPath = hdrPath;
                        if (fs::exists(metaPath)) {
                            asset.MetaPath = metaPath;
                            std::ifstream metaIn(metaPath);
                            if (metaIn.is_open()) {
                                std::string line;
                                while (std::getline(metaIn, line)) {
                                    if (!line.empty() && line.back() == '\r') line.pop_back();
                                    if (line.rfind("Type=", 0) == 0) {
                                        try { asset.EntryType = std::stoi(line.substr(5)); } catch (...) {}
                                    }
                                    else if (line.rfind("ID=", 0) == 0) {
                                        try { asset.EntryID = (uint32_t)std::stoul(line.substr(3)); } catch (...) {}
                                    }
                                    else if (line.rfind("DevName=", 0) == 0) {
                                        asset.DevName = line.substr(8);
                                    }
                                    else if (line.rfind("SoundSymbol=", 0) == 0) {
                                        asset.SoundSymbol = line.substr(12);
                                    }
                                    else if (line.rfind("LipSyncSpeaker=", 0) == 0) {
                                        asset.LipSyncSpeaker = line.substr(15);
                                    }
                                    else if (line.rfind("LugGroup=", 0) == 0) {
                                        asset.LugGroup = line.substr(9);
                                    }
                                    else if (line.rfind("LugFullPath=", 0) == 0) {
                                        asset.LugFullPath = line.substr(12);
                                    }
                                    else if (line.rfind("LugFormat=", 0) == 0) {
                                        try { asset.LugFormat = (uint16_t)std::stoul(line.substr(10)); } catch (...) {}
                                    }
                                    else if (line.rfind("LugChannels=", 0) == 0) {
                                        try { asset.LugChannels = (uint16_t)std::stoul(line.substr(12)); } catch (...) {}
                                    }
                                    else if (line.rfind("LugSampleRate=", 0) == 0) {
                                        try { asset.LugSampleRate = (uint32_t)std::stoul(line.substr(14)); } catch (...) {}
                                    }
                                    else if (line.rfind("LugPriority=", 0) == 0) {
                                        try { asset.LugPriority = (uint32_t)std::stoul(line.substr(12)); } catch (...) {}
                                    }
                                    else if (line.rfind("LugVolume=", 0) == 0) {
                                        try { asset.LugVolume = std::stof(line.substr(10)); } catch (...) {}
                                    }
                                    else if (line.rfind("LugPitch=", 0) == 0) {
                                        try { asset.LugPitch = std::stof(line.substr(9)); } catch (...) {}
                                    }
                                    else if (line.rfind("LugLoopCount=", 0) == 0) {
                                        try { asset.LugLoopCount = (uint32_t)std::stoul(line.substr(13)); } catch (...) {}
                                    }
                                }
                                metaIn.close();
                            }
                        }

                        // Key dialogue.big (and .lut) assets by canonical SoundSymbol when available so two mods
                        // authoring new lines on vanilla (same author-time ID like Dialogue_12135) never collide.
                        std::string keyLeaf = entryName;
                        if (!asset.SoundSymbol.empty() &&
                            (bankName == "dialogue.big" || (bankName.size() > 4 && bankName.substr(bankName.size() - 4) == ".lut"))) {
                            std::string symLower = asset.SoundSymbol;
                            std::transform(symLower.begin(), symLower.end(), symLower.begin(), ::tolower);
                            keyLeaf = "sym:" + symLower;
                        }
                        std::string lookupKey = bankName + "/" + subBankName + "/" + keyLeaf;

                        std::string texMapPath = resPath.substr(0, resPath.find_last_of('.')) + ".texmap";
                        if (fs::exists(texMapPath)) asset.TexMapPath = texMapPath;

                        std::string pMapPath = resPath.substr(0, resPath.find_last_of('.')) + ".particlemap";
                        if (fs::exists(pMapPath)) asset.ParticleMapPath = pMapPath;

                        g_ActiveModAssets[lookupKey] = asset;
                    }
                }
            }
        }
    }

    struct PatchSubBank {
        InternalBankInfo Info;
        std::vector<BankEntry> Entries;
        std::vector<std::vector<uint8_t>> MetaList;
        std::vector<bool> IsModded;
        std::vector<std::string> ModResPath;
    };

    static bool PatchBankForLaunch(LoadedBank* bank, const std::string& sourceOverride = "") {
        std::string tmpPath = sourceOverride.empty() ? (bank->FullPath + ".tmp") : sourceOverride;
        if (!fs::exists(tmpPath)) return false;

        std::ifstream in(tmpPath, std::ios::binary);
        std::ofstream out(bank->FullPath, std::ios::binary);
        if (!in.is_open() || !out.is_open()) return false;

        std::string lowerBankName = bank->FileName;
        std::transform(lowerBankName.begin(), lowerBankName.end(), lowerBankName.begin(), ::tolower);

        std::vector<char> zeroBuffer(2048, 0);
        struct BIGHeader { char m[4]; uint32_t v; uint32_t fOff; uint32_t fSize; } header;
        in.read((char*)&header, sizeof(header));
        out.write((char*)&header, sizeof(header));

        uint32_t pos = (uint32_t)out.tellp();
        if (pos < 2048) out.write(zeroBuffer.data(), 2048 - pos);
        uint32_t currentDataOffset = (uint32_t)out.tellp();

        in.seekg(header.fOff, std::ios::beg);
        uint32_t bankCount = 0;
        in.read((char*)&bankCount, 4);

        std::vector<PatchSubBank> subBanks;
        uint32_t highestID = 0;

        for (uint32_t i = 0; i < bankCount; i++) {
            PatchSubBank psb;
            std::getline(in, psb.Info.Name, '\0');
            in.read((char*)&psb.Info.Version, 4);
            in.read((char*)&psb.Info.EntryCount, 4);
            in.read((char*)&psb.Info.Offset, 4);
            in.read((char*)&psb.Info.Size, 4);
            in.read((char*)&psb.Info.Align, 4);
            subBanks.push_back(psb);
        }

        for (auto& psb : subBanks) {
            in.seekg(psb.Info.Offset, std::ios::beg);
            uint32_t numTypes = 0;
            in.read((char*)&numTypes, 4);
            if (numTypes < 1000) in.seekg(numTypes * 8, std::ios::cur); else in.seekg(-4, std::ios::cur);

            for (uint32_t e = 0; e < psb.Info.EntryCount; ++e) {
                BankEntry entry;
                uint32_t magic;
                in.read((char*)&magic, 4); in.read((char*)&entry.ID, 4); in.read((char*)&entry.Type, 4);
                in.read((char*)&entry.Size, 4); in.read((char*)&entry.Offset, 4); in.read((char*)&entry.CRC, 4);

                uint32_t nameLen = 0; in.read((char*)&nameLen, 4);
                if (nameLen > 0) {
                    entry.Name.resize(nameLen, '\0');
                    in.read(&entry.Name[0], nameLen);
                    entry.Name.erase(std::remove(entry.Name.begin(), entry.Name.end(), '\0'), entry.Name.end());
                }

                in.read((char*)&entry.Timestamp, 4);
                uint32_t depCount = 0; in.read((char*)&depCount, 4);
                for (uint32_t d = 0; d < depCount; d++) {
                    uint32_t dLen = 0; in.read((char*)&dLen, 4);
                    if (dLen > 0) {
                        std::string dep(dLen, '\0'); in.read(&dep[0], dLen);
                        dep.erase(std::remove(dep.begin(), dep.end(), '\0'), dep.end());
                        entry.Dependencies.push_back(dep);
                    }
                    else {
                        // Preserve empty dependency strings (critical for dialogue.big's dep[0]="" + dep[1]=speaker layout)
                        entry.Dependencies.push_back("");
                    }
                }

                in.read((char*)&entry.InfoSize, 4);
                std::vector<uint8_t> metaData(entry.InfoSize);
                if (entry.InfoSize > 0) in.read((char*)metaData.data(), entry.InfoSize);
                if (entry.ID > highestID) highestID = entry.ID;

                bool isModded = false;
                std::string modResPath = "";
                std::string matchedKey = "";

                // Never match dialogue.big entries by raw filename (e.g. Dialogue_12135): all lipsync overrides
                // and additions MUST resolve through SoundSymbol / live *snds.h SoundID in the pass below.
                if (lowerBankName != "dialogue.big") {
                    std::string entryNameLower = entry.Name;
                    std::transform(entryNameLower.begin(), entryNameLower.end(), entryNameLower.begin(), ::tolower);
                    std::string key = lowerBankName + "/" + psb.Info.Name + "/" + entryNameLower;

                    std::string normNameLower = NormalizeBankEntryName(entry.Name);
                    std::transform(normNameLower.begin(), normNameLower.end(), normNameLower.begin(), ::tolower);
                    std::string normKey = lowerBankName + "/" + psb.Info.Name + "/" + normNameLower;

                    if (g_ActiveModAssets.count(key)) {
                        matchedKey = key;
                    }
                    else if (g_ActiveModAssets.count(normKey)) {
                        matchedKey = normKey;
                    }
                }

                if (!matchedKey.empty()) {
                    isModded = true;
                    modResPath = g_ActiveModAssets[matchedKey].ResourcePath;
                    entry.Size = (uint32_t)fs::file_size(modResPath);
                    if (g_ActiveModAssets[matchedKey].EntryType != -1) {
                        entry.Type = g_ActiveModAssets[matchedKey].EntryType;
                    }
                    if (!g_ActiveModAssets[matchedKey].HeaderPath.empty()) {
                        entry.InfoSize = (uint32_t)fs::file_size(g_ActiveModAssets[matchedKey].HeaderPath);
                        metaData.resize(entry.InfoSize);
                        std::ifstream hdrIn(g_ActiveModAssets[matchedKey].HeaderPath, std::ios::binary);
                        hdrIn.read((char*)metaData.data(), entry.InfoSize);


                    }
                    else { entry.InfoSize = 0; metaData.clear(); }
                    g_ActiveModAssets[matchedKey].IsHandled = true;
                }
                psb.Entries.push_back(entry);
                psb.MetaList.push_back(metaData);
                psb.IsModded.push_back(isModded);
                psb.ModResPath.push_back(modResPath);
            }
        }

        struct PendingNewEntry {
            std::string Key;
            ModAssetOverride* Asset;
            uint32_t ResolvedID;
        };
        std::map<std::string, std::vector<PendingNewEntry>> pendingPerSubbank;

        for (auto& [key, asset] : g_ActiveModAssets) {
            if (asset.IsHandled) continue;
            size_t firstSlash = key.find('/'); size_t lastSlash = key.find_last_of('/');
            if (firstSlash == std::string::npos || lastSlash == std::string::npos || firstSlash == lastSlash) continue;

            std::string bName = key.substr(0, firstSlash);
            if (bName != lowerBankName) continue;
            std::string sbName = key.substr(firstSlash + 1, lastSlash - firstSlash - 1);

            PendingNewEntry pne;
            pne.Key = key;
            pne.Asset = &asset;
            pne.ResolvedID = asset.EntryID;
            pendingPerSubbank[sbName].push_back(pne);
        }

        for (auto& [sbName, pendingList] : pendingPerSubbank) {
            PatchSubBank* targetPSB = nullptr;
            for (auto& psb : subBanks) { if (psb.Info.Name == sbName) { targetPSB = &psb; break; } }

            // Cross-language fallback for dialogue.big (e.g. LIPSYNC_ENGLISH_MAIN -> LIPSYNC_GERMAN_MAIN)
            if (!targetPSB && lowerBankName == "dialogue.big") {
                std::string sbUpper = sbName;
                std::transform(sbUpper.begin(), sbUpper.end(), sbUpper.begin(), ::toupper);
                std::string wantSuffix;
                if (sbUpper.find("_MAIN_2") != std::string::npos) wantSuffix = "_MAIN_2";
                else if (sbUpper.find("_MAIN") != std::string::npos) wantSuffix = "_MAIN";
                else if (sbUpper.find("_SCRIPT_2") != std::string::npos) wantSuffix = "_SCRIPT_2";
                else if (sbUpper.find("_SCRIPT") != std::string::npos) wantSuffix = "_SCRIPT";

                if (!wantSuffix.empty()) {
                    for (auto& psb : subBanks) {
                        std::string psbUpper = psb.Info.Name;
                        std::transform(psbUpper.begin(), psbUpper.end(), psbUpper.begin(), ::toupper);
                        if (wantSuffix == "_MAIN" && psbUpper.find("_MAIN_2") != std::string::npos) continue;
                        if (wantSuffix == "_SCRIPT" && psbUpper.find("_SCRIPT_2") != std::string::npos) continue;
                        if (psbUpper.find(wantSuffix) != std::string::npos) { targetPSB = &psb; break; }
                    }
                }
            }
            if (!targetPSB) continue;

            // For dialogue.big, IDs are scoped per sub-bank and must match the resolved .lut / *snds.h SoundID
            bool isDialogueBank = (lowerBankName == "dialogue.big");
            std::string dialogueHeaderLower;
            std::map<std::string, uint32_t> liveHeaderSymbols;
            if (isDialogueBank) {
                dialogueHeaderLower = GetHeaderForSubBank(targetPSB->Info.Name);
                std::transform(dialogueHeaderLower.begin(), dialogueHeaderLower.end(), dialogueHeaderLower.begin(), ::tolower);
                int hIdx = FindHeaderIndex(dialogueHeaderLower);
                if (hIdx != -1) {
                    std::regex entryRegex(R"(([A-Za-z0-9_]+)\s*=\s*(\d+))");
                    std::string masked = CreateCommentMaskedString(g_DefWorkspace.AllEnums[hIdx].FullContent);
                    for (auto it = std::sregex_iterator(masked.begin(), masked.end(), entryRegex); it != std::sregex_iterator(); ++it) {
                        std::string sym = (*it)[1].str();
                        if (sym == "force_dword" || sym == "FORCE_DWORD") continue;
                        std::transform(sym.begin(), sym.end(), sym.begin(), ::toupper);
                        try { liveHeaderSymbols[sym] = (uint32_t)std::stoul((*it)[2].str()); } catch (...) {}
                    }
                }
            }

            std::set<uint32_t> usedIDs;
            uint32_t localHighestID = highestID;
            if (isDialogueBank) {
                localHighestID = 0;
                for (auto& eU : targetPSB->Entries) {
                    usedIDs.insert(eU.ID);
                    if (eU.ID > localHighestID) localHighestID = eU.ID;
                }
            }
            else {
                for (auto& psbU : subBanks) for (auto& eU : psbU.Entries) usedIDs.insert(eU.ID);
            }

            std::vector<PendingNewEntry> toAppend;
            for (auto& item : pendingList) {
                uint32_t syncedSoundID = 0;
                if (isDialogueBank && !dialogueHeaderLower.empty()) {
                    if (!item.Asset->SoundSymbol.empty()) {
                        std::string symUpper = item.Asset->SoundSymbol;
                        std::transform(symUpper.begin(), symUpper.end(), symUpper.begin(), ::toupper);
                        if (g_ResolvedSoundIDs.count(dialogueHeaderLower) &&
                            g_ResolvedSoundIDs[dialogueHeaderLower].count(symUpper)) {
                            syncedSoundID = g_ResolvedSoundIDs[dialogueHeaderLower][symUpper];
                        }
                        else if (liveHeaderSymbols.count(symUpper)) {
                            // Covers vanilla overrides and cross-mod lipsync overrides where .lut wasn't in this mod
                            syncedSoundID = liveHeaderSymbols[symUpper];
                        }
                    }
                    if (syncedSoundID == 0 && item.Asset->EntryID > 0) {
                        if (g_ResolvedSoundIDsByOrigID.count(dialogueHeaderLower) &&
                            g_ResolvedSoundIDsByOrigID[dialogueHeaderLower].count(item.Asset->EntryID)) {
                            syncedSoundID = g_ResolvedSoundIDsByOrigID[dialogueHeaderLower][item.Asset->EntryID];
                        }
                        else if (item.Asset->SoundSymbol.empty() && usedIDs.count(item.Asset->EntryID)) {
                            // Legacy package without SoundSymbol overriding an existing lipsync entry by ID
                            syncedSoundID = item.Asset->EntryID;
                        }
                    }
                }

                if (syncedSoundID > 0) {
                    // Check if targetPSB already has an entry with this resolved SoundID -> replace in place
                    bool replacedExisting = false;
                    for (size_t idx = 0; idx < targetPSB->Entries.size(); ++idx) {
                        if (targetPSB->Entries[idx].ID == syncedSoundID) {
                            targetPSB->Entries[idx].Size = (uint32_t)fs::file_size(item.Asset->ResourcePath);
                            if (item.Asset->EntryType != -1) targetPSB->Entries[idx].Type = item.Asset->EntryType;
                            else if (targetPSB->Entries[idx].Type == 0) targetPSB->Entries[idx].Type = 1;
                            if (targetPSB->Entries[idx].Dependencies.empty()) {
                                std::string spk = !item.Asset->LipSyncSpeaker.empty() ? item.Asset->LipSyncSpeaker : "SPEAKER_FEMALE1";
                                targetPSB->Entries[idx].Dependencies.push_back("");
                                if (targetPSB->Entries[idx].Size > 0) targetPSB->Entries[idx].Dependencies.push_back(spk);
                            }
                            if (!item.Asset->HeaderPath.empty() && fs::exists(item.Asset->HeaderPath)) {
                                targetPSB->Entries[idx].InfoSize = (uint32_t)fs::file_size(item.Asset->HeaderPath);
                                targetPSB->MetaList[idx].resize(targetPSB->Entries[idx].InfoSize);
                                std::ifstream hdrIn(item.Asset->HeaderPath, std::ios::binary);
                                hdrIn.read((char*)targetPSB->MetaList[idx].data(), targetPSB->Entries[idx].InfoSize);
                            }
                            targetPSB->IsModded[idx] = true;
                            targetPSB->ModResPath[idx] = item.Asset->ResourcePath;
                            item.Asset->IsHandled = true;
                            replacedExisting = true;
                            break;
                        }
                    }
                    if (replacedExisting) continue;

                    item.ResolvedID = syncedSoundID;
                    usedIDs.insert(syncedSoundID);
                    if (syncedSoundID > localHighestID) localHighestID = syncedSoundID;
                    toAppend.push_back(item);
                    continue;
                }

                if (item.ResolvedID != 0 && usedIDs.count(item.ResolvedID)) item.ResolvedID = 0; // ID taken by an earlier mod/vanilla
                if (item.ResolvedID == 0) {
                    localHighestID++;
                    item.ResolvedID = localHighestID;
                    usedIDs.insert(localHighestID);
                } else if (item.ResolvedID > localHighestID) {
                    localHighestID = item.ResolvedID;
                }
                toAppend.push_back(item);
            }
            if (!isDialogueBank) highestID = localHighestID;

            std::sort(toAppend.begin(), toAppend.end(), [](const PendingNewEntry& a, const PendingNewEntry& b) {
                return a.ResolvedID < b.ResolvedID;
            });

            for (auto& item : toAppend) {
                auto& asset = *item.Asset;
                BankEntry newEntry;
                newEntry.ID = item.ResolvedID;
                if (isDialogueBank) {
                    std::string prefix = GetPrefixForSubBank(targetPSB->Info.Name);
                    newEntry.Name = prefix + "_" + std::to_string(newEntry.ID);
                }
                else if (!asset.DevName.empty()) newEntry.Name = asset.DevName;
                else newEntry.Name = fs::path(asset.ResourcePath).stem().string();
                if (asset.EntryType != -1) {
                    newEntry.Type = asset.EntryType;
                }
                else if (lowerBankName == "graphics.big" || lowerBankName == "xboxgraphics.big" || isDialogueBank) {
                    newEntry.Type = 1;
                }
                else {
                    newEntry.Type = 0;
                }
                newEntry.Size = (uint32_t)fs::file_size(asset.ResourcePath);
                newEntry.Offset = 0; newEntry.CRC = 0; newEntry.Timestamp = 0;

                // Match Fable's dialogue.big dependency layout (dep[0] = "", dep[1] = speaker)
                if (isDialogueBank) {
                    std::string spk = !asset.LipSyncSpeaker.empty() ? asset.LipSyncSpeaker : "SPEAKER_FEMALE1";
                    newEntry.Dependencies.push_back("");
                    if (newEntry.Size > 0) newEntry.Dependencies.push_back(spk);
                }

                std::vector<uint8_t> newMeta;
                if (!asset.HeaderPath.empty() && fs::exists(asset.HeaderPath)) {
                    newEntry.InfoSize = (uint32_t)fs::file_size(asset.HeaderPath);
                    newMeta.resize(newEntry.InfoSize);
                    std::ifstream hdrIn(asset.HeaderPath, std::ios::binary);
                    hdrIn.read((char*)newMeta.data(), newEntry.InfoSize);
                }
                else { newEntry.InfoSize = 0; }

                targetPSB->Entries.push_back(newEntry);
                targetPSB->MetaList.push_back(newMeta);
                targetPSB->IsModded.push_back(true);
                targetPSB->ModResPath.push_back(asset.ResourcePath);
                asset.IsHandled = true;
            }
        }

        for (const auto& psb : subBanks) {
            for (const auto& entry : psb.Entries) {
                if (!entry.Name.empty()) {
                    g_LiveBankIDs[entry.Name] = entry.ID;

                    std::string upperName = entry.Name;
                    std::transform(upperName.begin(), upperName.end(), upperName.begin(), ::toupper);
                    g_LiveBankIDs[upperName] = entry.ID;

                    std::string normName = NormalizeBankEntryName(entry.Name);
                    if (normName != entry.Name) {
                        g_LiveBankIDs[normName] = entry.ID;
                        std::string normUpper = normName;
                        std::transform(normUpper.begin(), normUpper.end(), normUpper.begin(), ::toupper);
                        g_LiveBankIDs[normUpper] = entry.ID;
                    }

                    std::string sanitized = entry.Name;
                    for (char& c : sanitized) {
                        if (!std::isalnum(c)) c = '_';
                        else c = (char)std::toupper(c);
                    }
                    if (!sanitized.empty() && std::isdigit(sanitized[0])) sanitized = "_" + sanitized;
                    g_LiveBankIDs[sanitized] = entry.ID;
                }
            }
        }

        for (auto& psb : subBanks) {
            uint32_t sbAlign = (psb.Info.Align == 0) ? 1 : psb.Info.Align;
            for (size_t i = 0; i < psb.Entries.size(); ++i) {
                auto& entry = psb.Entries[i];
                if (sbAlign > 1) {
                    uint32_t p = (uint32_t)out.tellp(); uint32_t r = p % sbAlign;
                    if (r != 0) { out.write(zeroBuffer.data(), sbAlign - r); currentDataOffset += (sbAlign - r); }
                }

                uint32_t savedOriginalOffset = entry.Offset;
                entry.Offset = currentDataOffset;
                if (entry.Size > 0) {
                    if (psb.IsModded[i]) {
                        std::string resPathStr = psb.ModResPath[i];
                        std::ifstream resIn(resPathStr, std::ios::binary);
                        std::vector<uint8_t> buffer(entry.Size);
                        resIn.read((char*)buffer.data(), entry.Size);

                        // --- APPLY .TEXMAP TO MESHES ---
                        if ((lowerBankName == "graphics.big" || lowerBankName == "xboxgraphics.big") &&
                            (entry.Type == 1 || entry.Type == 2 || entry.Type == 4 || entry.Type == 5)) {

                            std::string texMapPath = resPathStr.substr(0, resPathStr.find_last_of('.')) + ".texmap";
                            if (fs::exists(texMapPath)) {
                                C3DMeshContent meshContext;
                                meshContext.ParseEntryMetadata(psb.MetaList[i]);

                                if (meshContext.EntryMeta.HasData && meshContext.EntryMeta.LODCount > 0) {
                                    std::map<std::string, std::string> textureMap;
                                    std::ifstream tIn(texMapPath);
                                    std::string line;


                                    while (std::getline(tIn, line)) {
                                        line.erase(std::remove(line.begin(), line.end(), '\r'), line.end());
                                        line.erase(std::remove(line.begin(), line.end(), '\n'), line.end());

                                        size_t eqPos = line.find('=');
                                        if (eqPos != std::string::npos) {
                                            std::string key = line.substr(0, eqPos);
                                            std::string val = line.substr(eqPos + 1);

                                            val.erase(val.find_last_not_of(" \t") + 1);
                                            val.erase(0, val.find_first_not_of(" \t"));

                                            std::transform(val.begin(), val.end(), val.begin(), ::toupper);

                                            textureMap[key] = val;
                                        }
                                    }

                                    std::vector<uint8_t> newPayload;
                                    size_t offset = 0;
                                    bool meshChanged = false;
                                    std::vector<int32_t> allLODTextureIDs;

                                    auto addTextureID = [&](int32_t id) {
                                        if (id > 0 && std::find(allLODTextureIDs.begin(), allLODTextureIDs.end(), id) == allLODTextureIDs.end()) {
                                            allLODTextureIDs.push_back(id);
                                        }
                                    };

                                    for (uint32_t lod = 0; lod < meshContext.EntryMeta.LODCount; lod++) {
                                        uint32_t sz = meshContext.EntryMeta.LODSizes[lod];
                                        if (offset + sz <= buffer.size()) {
                                            std::vector<uint8_t> slice(buffer.begin() + offset, buffer.begin() + offset + sz);
                                            C3DMeshContent lodMesh;

                                            if (lodMesh.Parse(slice, entry.Type)) {
                                                if (lod == 0) {
                                                    // Recover accurate bounds from LOD 0 header if previously corrupted
                                                    memcpy(meshContext.EntryMeta.BoundingSphereCenter, lodMesh.BoundingSphereCenter, 12);
                                                    meshContext.EntryMeta.BoundingSphereRadius = lodMesh.BoundingSphereRadius;
                                                    memcpy(meshContext.EntryMeta.BoundingBoxMin, lodMesh.BoundingBoxMin, 12);
                                                    memcpy(meshContext.EntryMeta.BoundingBoxMax, lodMesh.BoundingBoxMax, 12);
                                                }

                                                bool lodChanged = false;
                                                for (size_t mIdx = 0; mIdx < lodMesh.Materials.size(); mIdx++) {
                                                    auto& mat = lodMesh.Materials[mIdx];
                                                    std::string baseKey = std::to_string(lod) + "," + std::to_string(mIdx) + ",";

                                                    auto applyTex = [&](const std::string& type, int32_t& outID) {
                                                        std::string lookup = baseKey + type;
                                                        if (textureMap.count(lookup)) {
                                                            std::string targetTex = textureMap[lookup];

                                                            std::string altSlash = targetTex;
                                                            for (char& c : altSlash) { if (c == '/') c = '\\'; }
                                                            std::string altSlashFwd = targetTex;
                                                            for (char& c : altSlashFwd) { if (c == '\\') c = '/'; }
                                                            if (g_LiveBankIDs.count(targetTex)) {
                                                                outID = g_LiveBankIDs[targetTex];
                                                                mat.UseFilenames = false;
                                                                meshChanged = true;
                                                                lodChanged = true;
                                                            }
                                                            else if (g_LiveBankIDs.count(altSlash)) {
                                                                outID = g_LiveBankIDs[altSlash];
                                                                mat.UseFilenames = false;
                                                                meshChanged = true;
                                                                lodChanged = true;
                                                            }
                                                            else if (g_LiveBankIDs.count(altSlashFwd)) {
                                                                outID = g_LiveBankIDs[altSlashFwd];
                                                                mat.UseFilenames = false;
                                                                meshChanged = true;
                                                                lodChanged = true;
                                                            }
                                                        }
                                                    };

                                                    applyTex("Diffuse", mat.DiffuseMapID);
                                                    applyTex("Bump", mat.BumpMapID);
                                                    applyTex("Reflect", mat.ReflectionMapID);
                                                    applyTex("Illum", mat.IlluminationMapID);
                                                    applyTex("Decal", mat.DecalID);

                                                    addTextureID(mat.DiffuseMapID);
                                                    addTextureID(mat.BumpMapID);
                                                    addTextureID(mat.ReflectionMapID);
                                                    addTextureID(mat.IlluminationMapID);
                                                    addTextureID(mat.DecalID);
                                                }

                                                if (lodChanged) {
                                                    std::vector<uint8_t> compiled = MeshCompiler::CompileSingleLOD(lodMesh);
                                                    meshContext.EntryMeta.LODSizes[lod] = (uint32_t)compiled.size();
                                                    newPayload.insert(newPayload.end(), compiled.begin(), compiled.end());
                                                }
                                                else {
                                                    newPayload.insert(newPayload.end(), slice.begin(), slice.end());
                                                }
                                            }
                                            else {
                                                newPayload.insert(newPayload.end(), slice.begin(), slice.end());
                                            }
                                        }
                                        offset += sz;
                                    }

                                    // Preserve any trailing ghost LOD or auxiliary chunk (shadow LOD / helpers)
                                    if (offset < buffer.size()) {
                                        newPayload.insert(newPayload.end(), buffer.begin() + offset, buffer.end());
                                    }

                                    bool texturesMismatch = (allLODTextureIDs != meshContext.EntryMeta.TextureIDs);
                                    if ((meshChanged || texturesMismatch) && !newPayload.empty()) {
                                        meshContext.EntryMeta.TextureIDs = allLODTextureIDs;
                                        buffer = newPayload;
                                        entry.Size = (uint32_t)buffer.size();
                                        psb.MetaList[i] = meshContext.SerializeEntryMetadata();
                                        entry.InfoSize = (uint32_t)psb.MetaList[i].size();
                                    }
                                }
                            }
                        }
                       // --- APPLY .PARTICLEMAP TO EFFECTS ---
                        if (lowerBankName == "effects.big") {
                            std::string pMapPath = resPathStr.substr(0, resPathStr.find_last_of('.')) + ".particlemap";
                            if (fs::exists(pMapPath)) {
                                CParticleEmitter emitter;
                                CParticleStream pStream(buffer);
                                emitter.Parse(pStream);

                                std::map<std::string, std::string> particleMap;
                                std::ifstream pIn(pMapPath);
                                std::string line;


                                while (std::getline(pIn, line)) {
                                    line.erase(std::remove(line.begin(), line.end(), '\r'), line.end());
                                    line.erase(std::remove(line.begin(), line.end(), '\n'), line.end());

                                    size_t eqPos = line.find('=');
                                    if (eqPos != std::string::npos) {
                                        std::string key = line.substr(0, eqPos);
                                        std::string val = line.substr(eqPos + 1);

                                        val.erase(val.find_last_not_of(" \t") + 1);
                                        val.erase(0, val.find_first_not_of(" \t"));

                                        std::transform(val.begin(), val.end(), val.begin(), ::toupper);

                                        particleMap[key] = val;
                                    }
                                }

                                bool emitterChanged = false;

                                for (size_t sIdx = 0; sIdx < emitter.Systems.size(); ++sIdx) {
                                    auto& sys = emitter.Systems[sIdx];
                                    for (size_t cIdx = 0; cIdx < sys.Components.size(); ++cIdx) {
                                        auto& comp = sys.Components[cIdx];
                                        std::string baseKey = std::to_string(sIdx) + "," + std::to_string(cIdx) + ",";

                                        auto applyID = [&](const std::string& type, int32_t& outID) {
                                            std::string lookup = baseKey + type;
                                            if (particleMap.count(lookup)) {
                                                std::string targetName = particleMap[lookup];

                                                if (g_LiveBankIDs.count(targetName)) {
                                                    outID = g_LiveBankIDs[targetName];
                                                    emitterChanged = true;
                                                }

                                            }
                                        };

                                        if (auto* rs = dynamic_cast<CPSCRenderSprite*>(comp.get())) {
                                            applyID("SpriteBank", rs->SpriteBankIndex); applyID("TrailBank", rs->TrailBankIndex);
                                        }
                                        else if (auto* rm = dynamic_cast<CPSCRenderMesh*>(comp.get())) {
                                            applyID("MeshBank", rm->BankIndex); applyID("TrailBank", rm->TrailBankIndex);
                                        }
                                        else if (auto* dr = dynamic_cast<CPSCDecalRenderer*>(comp.get())) {
                                            applyID("DecalBank", dr->DecalBankIndex);
                                        }
                                        else if (auto* ss = dynamic_cast<CPSCSingleSprite*>(comp.get())) {
                                            applyID("SpriteBank", ss->SpriteBankIndex); applyID("TrailBank", ss->TrailBankIndex);
                                        }
                                    }
                                }

                                if (emitterChanged) {
                                    buffer = ParticleCompiler::Compile(emitter);
                                    entry.Size = (uint32_t)buffer.size();
                                }
                            }
                        }
                        out.write((const char*)buffer.data(), entry.Size);
                    }
                    else {
                        std::streampos returnPos = in.tellg();
                        in.seekg(savedOriginalOffset, std::ios::beg);
                        std::vector<char> rawBuffer(entry.Size);
                        in.read(rawBuffer.data(), entry.Size);
                        out.write(rawBuffer.data(), entry.Size);
                        in.seekg(returnPos, std::ios::beg);
                    }
                }
                currentDataOffset += entry.Size;
            }
        }

        uint32_t tocPos = (uint32_t)out.tellp();
        if (tocPos % 2048 != 0) out.write(zeroBuffer.data(), 2048 - (tocPos % 2048));

        for (auto& psb : subBanks) {
            psb.Info.Offset = (uint32_t)out.tellp();
            psb.Info.EntryCount = (uint32_t)psb.Entries.size();

            std::map<uint32_t, uint32_t> typeCounts;
            for (const auto& e : psb.Entries) typeCounts[e.Type]++;
            uint32_t nTypes = (uint32_t)typeCounts.size();
            out.write((char*)&nTypes, 4);
            for (const auto& [type, count] : typeCounts) {
                uint32_t t = type; uint32_t c = count;
                out.write((char*)&t, 4); out.write((char*)&c, 4);
            }

            for (size_t i = 0; i < psb.Entries.size(); i++) {
                const auto& e = psb.Entries[i];
                uint32_t magic = 42; out.write((char*)&magic, 4);
                out.write((char*)&e.ID, 4); out.write((char*)&e.Type, 4); out.write((char*)&e.Size, 4);
                out.write((char*)&e.Offset, 4); out.write((char*)&e.CRC, 4);
                uint32_t nameLen = (uint32_t)e.Name.length(); out.write((char*)&nameLen, 4);
                if (nameLen > 0) out.write(e.Name.c_str(), nameLen);
                out.write((char*)&e.Timestamp, 4);

                uint32_t dCount = (uint32_t)e.Dependencies.size(); out.write((char*)&dCount, 4);
                for (const auto& dep : e.Dependencies) {
                    uint32_t dLen = (uint32_t)dep.length(); out.write((char*)&dLen, 4);
                    if (dLen > 0) out.write(dep.c_str(), dLen);
                }
                out.write((char*)&e.InfoSize, 4);
                if (e.InfoSize > 0) out.write((char*)psb.MetaList[i].data(), e.InfoSize);
            }
            psb.Info.Size = (uint32_t)out.tellp() - psb.Info.Offset;
        }

        uint32_t footerStart = (uint32_t)out.tellp();
        uint32_t outBankCount = (uint32_t)subBanks.size();
        out.write((char*)&outBankCount, 4);

        for (const auto& psb : subBanks) {
            out.write(psb.Info.Name.c_str(), psb.Info.Name.length() + 1);
            out.write((char*)&psb.Info.Version, 4);
            out.write((char*)&psb.Info.EntryCount, 4);
            out.write((char*)&psb.Info.Offset, 4);
            out.write((char*)&psb.Info.Size, 4);
            out.write((char*)&psb.Info.Align, 4);
        }

        uint32_t footerSize = (uint32_t)out.tellp() - footerStart;
        out.seekp(0, std::ios::beg);
        header.fOff = footerStart; header.fSize = footerSize;
        out.write((char*)&header, sizeof(header));

        in.close(); out.close();
        return true;
    }
};

class ModManagerCompiler {
public:
    static std::string ExtractLanguageFromPath(const std::string& fullPath) {
        std::string lowerPath = fullPath;
        std::transform(lowerPath.begin(), lowerPath.end(), lowerPath.begin(), ::tolower);
        size_t langPos = lowerPath.find("\\lang\\");
        if (langPos == std::string::npos) langPos = lowerPath.find("/lang/");
        if (langPos != std::string::npos) {
            size_t start = langPos + 6;
            size_t end = fullPath.find_first_of("\\/", start);
            if (end != std::string::npos) return fullPath.substr(start, end - start);
        }
        return "English";
    }

    static std::string GetTargetDirectoryForEntry(const StagedModPackageEntry& entry, const std::string& modRoot) {
        std::string basePath = "";
        std::string bankCategory = entry.BankName;
        std::string finalSubBank = entry.SubBankName;
        if (finalSubBank != "N/A" && !finalSubBank.empty()) {
            if (finalSubBank == "GBANK_MAIN") finalSubBank = "GBANK_MAIN_PC";
            else if (finalSubBank == "GBANK_GUI") finalSubBank = "GBANK_GUI_PC";
            else if (finalSubBank == "GBANK_FRONT_END") finalSubBank = "GBANK_FRONT_END_PC";
            else if (finalSubBank == "PARTICLE_MAIN") finalSubBank = "PARTICLE_MAIN_PC";
        }

        if (entry.BankType == EBankType::Graphics || entry.BankType == EBankType::XboxGraphics) {
            if (finalSubBank == "GBANK_MAIN_PC" || finalSubBank == "GBANK_GUI_PC") basePath = "Data\\Graphics\\pc";
            else basePath = "Data\\Graphics";
        }
        else if (entry.BankType == EBankType::Textures || entry.BankType == EBankType::Frontend) basePath = "Data\\Graphics\\pc";
        else if (entry.BankType == EBankType::Effects) basePath = "Data\\Misc\\pc";
        else if (entry.BankType == EBankType::Shaders) basePath = "Data\\Shaders\\pc";
        else if (entry.BankType == EBankType::Audio) {
            std::string lowerBank = entry.BankName;
            std::transform(lowerBank.begin(), lowerBank.end(), lowerBank.begin(), ::tolower);
            if (lowerBank.find(".lut") != std::string::npos) basePath = "Data\\Lang\\" + ExtractLanguageFromPath(entry.SourceFullPath);
            else basePath = "Data\\Sound";
        }
        else if (entry.BankType == EBankType::Dialogue || entry.BankType == EBankType::Text || entry.BankType == EBankType::Fonts) basePath = "Data\\Lang\\" + ExtractLanguageFromPath(entry.SourceFullPath);
        else basePath = "Data\\Unknown";

        if (finalSubBank != "N/A" && !finalSubBank.empty()) return modRoot + "\\" + basePath + "\\" + bankCategory + "\\" + finalSubBank;
        return modRoot + "\\" + basePath + "\\" + bankCategory;
    }

    static std::string SanitizeForEnum(const std::string& name, bool forceUpper = true) {
        std::string out = name;
        for (char& c : out) {
            if (!std::isalnum(c)) c = '_';
            else if (forceUpper) c = (char)std::toupper(c);
        }
        if (!out.empty() && std::isdigit(out[0])) out = "_" + out;
        if (out.empty()) out = "UNKNOWN_ENTRY";
        return out;
    }

    static void GenerateEnumHeaders(const std::string& modName, const std::vector<StagedModPackageEntry>& entries) {
        std::string baseHeaderPath = fs::current_path().string() + "\\ExportedMods\\" + modName + "\\Data\\Defs\\RetailHeaders";
        std::string pcHeaderPath = baseHeaderPath + "\\pc";

        std::map<std::string, std::map<std::string, std::vector<StagedModPackageEntry>>> filesToGenerate;

        for (const auto& entry : entries) {
            std::string targetFile = ""; std::string enumName = ""; bool isPcPath = false;
            if (entry.BankType == EBankType::Fonts || entry.BankType == EBankType::Shaders || entry.BankType == EBankType::Audio) continue;

            if (entry.BankType == EBankType::Graphics || entry.BankType == EBankType::XboxGraphics) {
                if (entry.SubBankName == "MBANK_ALLMESHES") {
                    targetFile = "meshdata.h";
                    if (entry.EntryType >= 1 && entry.EntryType <= 5) enumName = "EMeshType2";
                    else if (entry.EntryType >= 6 && entry.EntryType <= 10) enumName = "EAnimType2";
                }
            }
            else if (entry.BankType == EBankType::Text) {
                if (entry.EntryType == 0) { targetFile = "text.h"; enumName = "EGameText"; }
                else if (entry.EntryType == 1) { targetFile = "text.h"; enumName = "ETextGroup"; }
            }
            else if (entry.BankType == EBankType::Dialogue && entry.EntryType == 1) {
                std::string sub = entry.SubBankName;
                if (sub.find("_MAIN_2") != std::string::npos) { targetFile = "dialogue_lipsync2.h"; enumName = "ELipSync3"; }
                else if (sub.find("_MAIN") != std::string::npos) { targetFile = "dialogue_lipsync.h"; enumName = "ELipSync"; }
                else if (sub.find("_SCRIPT_2") != std::string::npos) { targetFile = "script_lipsync2.h"; enumName = "ELipSync4"; }
                else if (sub.find("_SCRIPT") != std::string::npos) { targetFile = "script_lipsync.h"; enumName = "ELipSync2"; }
            }
            else if (entry.BankType == EBankType::Effects) {
                targetFile = "particles.h"; enumName = "EParticleEmitter"; isPcPath = true;
            }
            else if (entry.BankType == EBankType::Textures || entry.BankType == EBankType::Frontend) {
                if (entry.EntryName.find('\\') != std::string::npos || entry.EntryName.find('/') != std::string::npos || (entry.EntryName.size() >= 2 && entry.EntryName.substr(0, 2) == "[\\")) continue;
                isPcPath = true; std::string sub = entry.SubBankName;
                if (sub == "GBANK_MAIN_PC" || sub == "GBANK_MAIN") { targetFile = "textures.h"; enumName = "EEngineGraphic"; }
                else if (sub == "GBANK_GUI_PC" || sub == "GBANK_GUI") { targetFile = "gui_bank.h"; enumName = "EGuiGraphicBank"; }
                else if (sub == "GBANK_FRONT_END" || sub == "GBANK_FRONT_END_PC") { targetFile = "front_end_bank.h"; enumName = "EFrontEndGraphicBank"; }
            }

            if (!targetFile.empty() && !enumName.empty()) {
                std::string fullPath = (isPcPath ? pcHeaderPath : baseHeaderPath) + "\\" + targetFile;
                filesToGenerate[fullPath][enumName].push_back(entry);
            }
        }

        if (!fs::exists(baseHeaderPath)) fs::create_directories(baseHeaderPath);
        if (!fs::exists(pcHeaderPath)) fs::create_directories(pcHeaderPath);

        for (const auto& [filePath, enumsMap] : filesToGenerate) {
            std::ofstream outFile(filePath);
            if (!outFile.is_open()) continue;

            outFile << "#pragma once\n\n";

            for (const auto& [name, enumEntries] : enumsMap) {
                outFile << "enum " << name << "\n{\n";
                bool isLipSync = (name.find("LipSync") != std::string::npos);

                for (const auto& e : enumEntries) {

                    uint32_t trueId = e.EntryID;

                    for (const auto& b : g_OpenBanks) {
                        if (b.FileName == e.BankName) {
                            for (size_t i = 0; i < b.Entries.size(); i++) {
                                if (b.Entries[i].Name == e.EntryName) {
                                    trueId = b.Entries[i].ID;
                                    break;
                                }
                            }
                            break;
                        }
                    }

                    outFile << "    " << SanitizeForEnum(e.EntryName, !isLipSync) << " = " << trueId << ",\n";
                }
                outFile << "};\n\n";
            }
            outFile.close();
        }
    }

    static void GenerateAudioDefs(const std::string& modName, const std::vector<StagedModPackageEntry>& entries) {
        std::string defsDir = fs::current_path().string() + "\\ExportedMods\\" + modName + "\\Data\\Defs";
        std::map<std::string, std::vector<StagedModPackageEntry>> audioMap;

        for (const auto& e : entries) {
            if (e.BankType == EBankType::Audio) {
                std::string lowerBank = e.BankName;
                std::transform(lowerBank.begin(), lowerBank.end(), lowerBank.begin(), ::tolower);
                std::string targetHeader = "";

                if (lowerBank == "dialogue.lut") targetHeader = "dialoguesnds.h";
                else if (lowerBank == "dialogue2.lut") targetHeader = "dialoguesnds2.h";
                else if (lowerBank == "scriptdialogue.lut") targetHeader = "scriptdialoguesnds.h";
                else if (lowerBank == "scriptdialogue2.lut") targetHeader = "scriptdialoguesnds2.h";
                else if (lowerBank == "ingame.lug") targetHeader = "gamesnds.h";

                if (!targetHeader.empty()) {
                    audioMap[targetHeader].push_back(e);
                }
            }
        }

        if (audioMap.empty()) return;
        if (!fs::exists(defsDir)) fs::create_directories(defsDir);

        std::regex entryRegex(R"(([A-Za-z0-9_]+)\s*=\s*(\d+))");

        for (const auto& [headerName, modEntries] : audioMap) {
            std::string vanillaContent = "";

            std::string sourcePath = g_AppConfig.GameRootPath + "\\Data\\Defs\\" + headerName;
            std::ifstream inFile(sourcePath, std::ios::binary);

            if (inFile.is_open()) {
                vanillaContent = std::string((std::istreambuf_iterator<char>(inFile)), std::istreambuf_iterator<char>());
                inFile.close();
            }
            else {
                for (const auto& enumEntry : g_DefWorkspace.AllEnums) {
                    if (fs::path(enumEntry.FilePath).filename().string() == headerName) {
                        vanillaContent = enumEntry.FullContent;
                        break;
                    }
                }
            }

            if (vanillaContent.empty()) continue;

            std::set<std::string> existingNames;
            std::sregex_iterator begin(vanillaContent.begin(), vanillaContent.end(), entryRegex);
            std::sregex_iterator end;
            for (auto it = begin; it != end; ++it) existingNames.insert((*it)[1].str());

            std::string newEntriesStr = "";
            for (const auto& e : modEntries) {
                std::string sanitized = "";

                if (headerName == "gamesnds.h") {
                    std::string rawName = e.EntryName;
                    size_t extPos = rawName.find(".wav");
                    if (extPos != std::string::npos) rawName = rawName.substr(0, extPos);
                    sanitized = "SND_" + rawName;
                    std::transform(sanitized.begin(), sanitized.end(), sanitized.begin(), ::toupper);
                    sanitized = SanitizeForEnum(sanitized, true);
                }
                else {
                    std::regex specificIdRegex(R"(([A-Za-z0-9_]+)\s*=\s*)" + std::to_string(e.EntryID) + R"(\b)");
                    std::sregex_iterator idBegin(vanillaContent.begin(), vanillaContent.end(), specificIdRegex);

                    if (idBegin != end) sanitized = (*idBegin)[1].str();
                    else sanitized = "SND_" + SanitizeForEnum(e.EntryName, true);
                }

                if (existingNames.find(sanitized) == existingNames.end()) {
                    newEntriesStr += "    " + sanitized + " = " + std::to_string(e.EntryID) + ",\n";
                    existingNames.insert(sanitized);
                }
            }

            if (!newEntriesStr.empty()) {
                size_t insertPos = vanillaContent.find_last_of('}');
                if (insertPos != std::string::npos) {
                    vanillaContent.insert(insertPos, newEntriesStr);
                }
            }

            std::string outHeaderPath = defsDir + "\\" + headerName;
            std::ofstream hFile(outHeaderPath);
            if (hFile.is_open()) {
                hFile << vanillaContent;
                hFile.close();
            }
        }
    }

    static void BuildPackageStructure(const std::string& modName, const std::vector<StagedModPackageEntry>& entries,
        ModBuildProgressCallback progressCb = nullptr) {
        if (modName.empty() || entries.empty()) return;

        const int totalWork = (int)entries.size();

        if (progressCb) progressCb(0.02f, "Initializing...", "Loading game definitions", 0, totalWork);

        if (!g_DefWorkspace.IsLoaded && !g_AppConfig.GameRootPath.empty()) {
            LoadDefsFromFolder(g_AppConfig.GameRootPath);
        }

        if (progressCb) progressCb(0.05f, "Preparing banks...", "Saving pending bank modifications", 0, totalWork);

        for (auto& bank : g_OpenBanks) {
            if (!bank.StagedEntries.empty() || !bank.ModifiedEntryData.empty()) {
                if (bank.Type == EBankType::Audio) SaveAudioBank(&bank);
                else SaveBigBank(&bank);
            }
        }

        std::string modRoot = fs::current_path().string() + "\\ExportedMods\\" + modName;
        if (!fs::exists(modRoot)) fs::create_directories(modRoot);

        std::map<std::string, std::string> defFiles;
        std::map<std::string, std::string> headerFiles;
        std::map<std::string, std::string> eventFiles;

        for (size_t entryIdx = 0; entryIdx < entries.size(); ++entryIdx) {
            const auto& entry = entries[entryIdx];
            float baseProgress = 0.05f + 0.85f * ((float)entryIdx / (float)(totalWork > 0 ? totalWork : 1));

            if (progressCb) {
                std::string catDesc = "Packaging asset";
                if (entry.Category == EModAssetCategory::BankEntry) catDesc = "Processing bank entry";
                else if (entry.Category == EModAssetCategory::Definition) catDesc = "Extracting definition";
                else if (entry.Category == EModAssetCategory::Header) catDesc = "Extracting header";
                else if (entry.Category == EModAssetCategory::AnimationEvent) catDesc = "Exporting anim event";
                else if (entry.Category == EModAssetCategory::FSEScript) catDesc = "Exporting script";

                progressCb(baseProgress, catDesc, entry.EntryName, (int)(entryIdx + 1), totalWork);
            }

            if (entry.Category != EModAssetCategory::BankEntry) {
                if (entry.Category == EModAssetCategory::FSEScript) continue;

                std::string sourcePath = entry.SourceFullPath;
                std::replace(sourcePath.begin(), sourcePath.end(), '/', '\\');

                std::string lowerPath = sourcePath;
                std::transform(lowerPath.begin(), lowerPath.end(), lowerPath.begin(), ::tolower);

                size_t dataPos = lowerPath.find("\\data\\");
                if (dataPos != std::string::npos) {

                    std::string relativePath = sourcePath.substr(dataPos);
                    if (relativePath.length() > 0 && relativePath[0] == '\\') relativePath = relativePath.substr(1);

                    std::string targetFilePath = modRoot + "\\" + relativePath;

                    if (entry.Category == EModAssetCategory::Definition) {
                        auto ExtractDefFromMap = [&](const std::map<std::string, std::vector<DefEntry>>& mapToSearch) -> bool {
                            for (const auto& [type, defList] : mapToSearch) {
                                for (const auto& def : defList) {
                                    if (def.Name == entry.EntryName) {
                                        std::string defSrc = def.SourceFile;
                                        std::string entSrc = entry.SourceFullPath;
                                        std::transform(defSrc.begin(), defSrc.end(), defSrc.begin(), ::tolower);
                                        std::transform(entSrc.begin(), entSrc.end(), entSrc.begin(), ::tolower);
                                        std::replace(defSrc.begin(), defSrc.end(), '/', '\\');
                                        std::replace(entSrc.begin(), entSrc.end(), '/', '\\');

                                        bool match = (defSrc == entSrc);
                                        if (!match) {
                                            size_t defData = defSrc.find("\\data\\");
                                            size_t entData = entSrc.find("\\data\\");
                                            if (defData != std::string::npos && entData != std::string::npos) {
                                                match = (defSrc.substr(defData) == entSrc.substr(entData));
                                            }
                                        }

                                        if (match) {
                                            std::ifstream inFile(def.SourceFile, std::ios::binary | std::ios::ate);
                                            if (inFile.is_open()) {
                                                std::streamsize fileSize = inFile.tellg();
                                                if (fileSize > 0 && def.EndOffset <= (size_t)fileSize && def.EndOffset > def.StartOffset) {
                                                    inFile.seekg(def.StartOffset, std::ios::beg);
                                                    std::string buffer(def.EndOffset - def.StartOffset, '\0');
                                                    if (inFile.read(&buffer[0], buffer.size())) {
                                                        defFiles[targetFilePath] += buffer + "\n\n";
                                                    }
                                                }
                                                inFile.close();
                                            }
                                            return true;
                                        }
                                    }
                                }
                            }
                            return false;
                            };

                        if (!ExtractDefFromMap(g_DefWorkspace.CategorizedDefs)) {
                            for (const auto& context : g_DefWorkspace.Contexts) {
                                if (ExtractDefFromMap(context.CategorizedDefs)) break;
                            }
                        }
                    }
                    else if (entry.Category == EModAssetCategory::Header) {
                        for (const auto& enumEntry : g_DefWorkspace.AllEnums) {
                            if (enumEntry.Name == entry.EntryName) {
                                headerFiles[targetFilePath] += enumEntry.FullContent + "\n\n";
                                break;
                            }
                        }
                    }
                    else if (entry.Category == EModAssetCategory::AnimationEvent) {
                        EventFile* fileToSearch = (entry.TypeName == "Sound Event") ? &g_EventWorkspace.SoundEvents : &g_EventWorkspace.GameEvents;
                        for (const auto& ev : fileToSearch->Events) {
                            if (ev.AnimName == entry.EntryName) {
                                eventFiles[targetFilePath] += "BEGIN_EVENTS: " + ev.AnimName + "\n" + ev.Content;
                                if (!ev.Content.empty() && ev.Content.back() != '\n') eventFiles[targetFilePath] += "\n";
                                eventFiles[targetFilePath] += "END_EVENTS\n\n";
                                break;
                            }
                        }
                    }
                }
                continue;
            }

            std::string targetDir = GetTargetDirectoryForEntry(entry, modRoot);
            if (!fs::exists(targetDir)) fs::create_directories(targetDir);

            LoadedBank* targetBank = nullptr;
            for (auto& b : g_OpenBanks) { if (b.FileName == entry.BankName) { targetBank = &b; break; } }
            if (!targetBank) continue;

            // Ensure the correct sub-bank is loaded into targetBank->Entries before looking up the entry
            if (!targetBank->SubBanks.empty() && !entry.SubBankName.empty() && entry.SubBankName != "N/A") {
                std::string wantSb = entry.SubBankName;
                std::transform(wantSb.begin(), wantSb.end(), wantSb.begin(), ::tolower);
                bool needSwitch = true;
                if (targetBank->ActiveSubBankIndex >= 0 && targetBank->ActiveSubBankIndex < (int)targetBank->SubBanks.size()) {
                    std::string curSb = targetBank->SubBanks[targetBank->ActiveSubBankIndex].Name;
                    std::transform(curSb.begin(), curSb.end(), curSb.begin(), ::tolower);
                    if (curSb == wantSb) needSwitch = false;
                }
                if (needSwitch) {
                    for (int s = 0; s < (int)targetBank->SubBanks.size(); ++s) {
                        std::string sbNameLower = targetBank->SubBanks[s].Name;
                        std::transform(sbNameLower.begin(), sbNameLower.end(), sbNameLower.begin(), ::tolower);
                        if (sbNameLower == wantSb) {
                            LoadSubBankEntries(targetBank, s);
                            break;
                        }
                    }
                }
            }

            int entryIndex = -1;
            for (int i = 0; i < (int)targetBank->Entries.size(); ++i) {
                if (targetBank->Entries[i].ID == entry.EntryID) { entryIndex = i; break; }
            }
            if (entryIndex == -1) continue;

            const auto& bankEntry = targetBank->Entries[entryIndex];

            // Resolve canonical uppercase SoundSymbol for .lut audio entries and dialogue.big lipsync entries
            std::string soundSymbol = "";
            if (targetBank->Type == EBankType::Audio && !targetBank->LugParserPtr) {
                if (!entry.EntryName.empty() && entry.EntryName.rfind("Sound ID ", 0) != 0) {
                    soundSymbol = entry.EntryName;
                }
                else if (!bankEntry.FriendlyName.empty() && bankEntry.FriendlyName.rfind("Sound ID ", 0) != 0) {
                    soundSymbol = bankEntry.FriendlyName;
                }
                else {
                    auto fMap = BuildFriendlyNameMap(GetHeaderName(entry.BankName));
                    if (fMap.count(bankEntry.ID)) soundSymbol = fMap[bankEntry.ID];
                }
            }
            else if (targetBank->Type == EBankType::Dialogue) {
                std::string hdrName = GetHeaderForSubBank(entry.SubBankName);
                if (!hdrName.empty()) {
                    auto fMap = BuildFriendlyNameMap(hdrName);
                    if (fMap.count(bankEntry.ID)) soundSymbol = fMap[bankEntry.ID];
                }
            }
            if (!soundSymbol.empty()) {
                std::transform(soundSymbol.begin(), soundSymbol.end(), soundSymbol.begin(), ::toupper);
            }

            // Use canonical SoundSymbol as the packaged filename for dialogue.big & .lut entries when known
            // so exported filenames are meaningful and never collide across mods on author-time numeric IDs.
            std::string safeEntryName = NormalizeBankEntryName(
                (!soundSymbol.empty() && (targetBank->Type == EBankType::Dialogue || (targetBank->Type == EBankType::Audio && !targetBank->LugParserPtr)))
                ? soundSymbol
                : entry.EntryName);
            std::string resourcePath = targetDir + "\\" + safeEntryName + ".resource";

            std::string metaPath = targetDir + "\\" + safeEntryName + ".meta";
            std::ofstream metaFile(metaPath);
            if (metaFile.is_open()) {
                metaFile << "Type=" << bankEntry.Type << "\n";
                metaFile << "ID=" << bankEntry.ID << "\n";
                if (!entry.TypeName.empty()) {
                    metaFile << "TypeName=" << entry.TypeName << "\n";
                }
                if (!entry.EntryName.empty()) {
                    metaFile << "DevName=" << entry.EntryName << "\n";
                }
                if (!soundSymbol.empty()) {
                    metaFile << "SoundSymbol=" << soundSymbol << "\n";
                }
                if (targetBank->Type == EBankType::Dialogue) {
                    std::string speakerDep;
                    for (const auto& d : bankEntry.Dependencies) {
                        if (!d.empty()) { speakerDep = d; break; }
                    }
                    if (!speakerDep.empty()) {
                        metaFile << "LipSyncSpeaker=" << speakerDep << "\n";
                    }
                }
                if (targetBank->Type == EBankType::Audio && targetBank->LugParserPtr &&
                    entryIndex >= 0 && entryIndex < (int)targetBank->LugParserPtr->Entries.size()) {
                    const auto& le = targetBank->LugParserPtr->Entries[entryIndex];
                    metaFile << "LugGroup=" << le.GroupName << "\n";
                    metaFile << "LugFullPath=" << le.FullPath << "\n";
                    metaFile << "LugFormat=" << le.FormatTag << "\n";
                    metaFile << "LugChannels=" << le.Channels << "\n";
                    metaFile << "LugSampleRate=" << le.SampleRate << "\n";
                    metaFile << "LugPriority=" << le.Priority << "\n";
                    metaFile << "LugVolume=" << le.Volume << "\n";
                    metaFile << "LugPitch=" << le.Pitch << "\n";
                    metaFile << "LugLoopCount=" << le.LoopCount << "\n";
                }
                metaFile.close();
            }

            std::vector<uint8_t> finalResourceData;

            if (targetBank->Type == EBankType::Audio && targetBank->LugParserPtr) {
                finalResourceData = targetBank->LugParserPtr->GetAudioBlob(entryIndex);
            }
            else if (targetBank->Type == EBankType::Audio && targetBank->AudioParser) {
                finalResourceData = targetBank->AudioParser->GetRawBlob(entryIndex);
            }
            else if (targetBank->ModifiedEntryData.count(entryIndex)) {
                finalResourceData = targetBank->ModifiedEntryData[entryIndex];
            }
            else if (bankEntry.Size > 0) {
                std::ifstream diskStream;
                std::istream* activeStream = nullptr;

                if (targetBank->Stream && targetBank->Stream->is_open()) activeStream = targetBank->Stream.get();
                else { diskStream.open(targetBank->FullPath, std::ios::binary); if (diskStream.is_open()) activeStream = &diskStream; }

                if (activeStream) {
                    activeStream->clear();
                    activeStream->seekg(bankEntry.Offset, std::ios::beg);
                    finalResourceData.resize(bankEntry.Size);
                    activeStream->read((char*)finalResourceData.data(), bankEntry.Size);
                }
                if (diskStream.is_open()) diskStream.close();
            }

            if (!finalResourceData.empty()) {
                if ((targetBank->Type == EBankType::Graphics || targetBank->Type == EBankType::XboxGraphics) &&
                    (bankEntry.Type == 1 || bankEntry.Type == 2 || bankEntry.Type == 4 || bankEntry.Type == 5)) {

                    C3DMeshContent meshContext;
                    if (targetBank->SubheaderCache.count(entryIndex)) {
                        meshContext.ParseEntryMetadata(targetBank->SubheaderCache[entryIndex]);
                    }

                    if (meshContext.EntryMeta.HasData && meshContext.EntryMeta.LODCount > 0) {
                        auto nameMap = BuildTextureDevNameMap();
                        std::vector<uint8_t> finalPayload;
                        size_t offset = 0;
                        bool success = true;

                        for (uint32_t lod = 0; lod < meshContext.EntryMeta.LODCount; lod++) {
                            if (progressCb && meshContext.EntryMeta.LODCount > 1) {
                                float lodFraction = ((float)lod / (float)meshContext.EntryMeta.LODCount) * (0.85f / (float)(totalWork > 0 ? totalWork : 1));
                                progressCb(baseProgress + lodFraction, "Compiling mesh LODs...", entry.EntryName + " (LOD " + std::to_string(lod + 1) + "/" + std::to_string(meshContext.EntryMeta.LODCount) + ")", (int)(entryIdx + 1), totalWork);
                            }
                            uint32_t sz = meshContext.EntryMeta.LODSizes[lod];
                            if (offset + sz <= finalResourceData.size()) {
                                std::vector<uint8_t> slice(finalResourceData.begin() + offset, finalResourceData.begin() + offset + sz);
                                C3DMeshContent lodMesh;

                                if (lodMesh.Parse(slice, bankEntry.Type)) {
                                    for (auto& mat : lodMesh.Materials) {
                                        mat.TextureFileNames.assign(4, "");
                                        if (nameMap.count(mat.DiffuseMapID)) mat.TextureFileNames[0] = nameMap[mat.DiffuseMapID];
                                        if (nameMap.count(mat.BumpMapID)) mat.TextureFileNames[1] = nameMap[mat.BumpMapID];
                                        if (nameMap.count(mat.ReflectionMapID)) mat.TextureFileNames[2] = nameMap[mat.ReflectionMapID];
                                        if (nameMap.count(mat.IlluminationMapID)) mat.TextureFileNames[3] = nameMap[mat.IlluminationMapID];

                                        mat.UseFilenames = false;
                                        for (const auto& s : mat.TextureFileNames) { if (!s.empty()) mat.UseFilenames = true; }
                                    }

                                    std::vector<uint8_t> compiled = MeshCompiler::CompileSingleLOD(lodMesh);
                                    meshContext.EntryMeta.LODSizes[lod] = (uint32_t)compiled.size();
                                    finalPayload.insert(finalPayload.end(), compiled.begin(), compiled.end());
                                }
                                else { success = false; break; }
                            }
                            else { success = false; break; }
                            offset += sz;
                        }

                        // Preserve any trailing ghost LOD or auxiliary chunk (shadow LOD / helpers)
                        if (offset < finalResourceData.size()) {
                            finalPayload.insert(finalPayload.end(), finalResourceData.begin() + offset, finalResourceData.end());
                        }

                        if (success && !finalPayload.empty()) {
                            finalResourceData = finalPayload;
                            targetBank->SubheaderCache[entryIndex] = meshContext.SerializeEntryMetadata();
                        }
                    }
                }

                std::ofstream resFile(resourcePath, std::ios::binary);
                if (resFile.is_open()) {
                    resFile.write((const char*)finalResourceData.data(), finalResourceData.size());
                    resFile.close();
                }

                if (!finalResourceData.empty() &&
                    (targetBank->Type == EBankType::Graphics || targetBank->Type == EBankType::XboxGraphics) &&
                    (bankEntry.Type == 1 || bankEntry.Type == 2 || bankEntry.Type == 4 || bankEntry.Type == 5)) {

                    C3DMeshContent meshContext;
                    if (targetBank->SubheaderCache.count(entryIndex)) {
                        meshContext.ParseEntryMetadata(targetBank->SubheaderCache[entryIndex]);
                    }

                    if (meshContext.EntryMeta.HasData && meshContext.EntryMeta.LODCount > 0) {
                        auto nameMap = BuildTextureDevNameMap();
                        std::string texMapContent = "";
                        size_t offset = 0;

                        for (uint32_t lod = 0; lod < meshContext.EntryMeta.LODCount; lod++) {
                            if (progressCb && meshContext.EntryMeta.LODCount > 1) {
                                float lodFraction = ((float)lod / (float)meshContext.EntryMeta.LODCount) * (0.85f / (float)(totalWork > 0 ? totalWork : 1));
                                progressCb(baseProgress + lodFraction, "Compiling mesh LODs...", entry.EntryName + " (LOD " + std::to_string(lod + 1) + "/" + std::to_string(meshContext.EntryMeta.LODCount) + ")", (int)(entryIdx + 1), totalWork);
                            }
                            uint32_t sz = meshContext.EntryMeta.LODSizes[lod];
                            if (offset + sz <= finalResourceData.size()) {
                                std::vector<uint8_t> slice(finalResourceData.begin() + offset, finalResourceData.begin() + offset + sz);
                                C3DMeshContent lodMesh;

                                if (lodMesh.Parse(slice, bankEntry.Type)) {
                                    for (size_t mIdx = 0; mIdx < lodMesh.Materials.size(); mIdx++) {
                                        const auto& mat = lodMesh.Materials[mIdx];

                                        auto writeMap = [&](const std::string& type, int32_t id) {
                                            if (id > 0 && nameMap.count(id)) {
                                                texMapContent += std::to_string(lod) + "," + std::to_string(mIdx) + "," + type + "=" + nameMap[id] + "\n";
                                            }
                                            };

                                        writeMap("Diffuse", mat.DiffuseMapID);
                                        writeMap("Bump", mat.BumpMapID);
                                        writeMap("Reflect", mat.ReflectionMapID);
                                        writeMap("Illum", mat.IlluminationMapID);
                                        writeMap("Decal", mat.DecalID);
                                    }
                                }
                            }
                            offset += sz;
                        }

                        if (!texMapContent.empty()) {
                            std::string texMapPath = targetDir + "\\" + safeEntryName + ".texmap";
                            std::ofstream tFile(texMapPath);
                            if (tFile.is_open()) {
                                tFile << texMapContent;
                                tFile.close();
                            }
                        }

                        if (!finalResourceData.empty() && targetBank->Type == EBankType::Effects) {
                            CParticleEmitter emitter;
                            CParticleStream pStream(finalResourceData);
                            emitter.Parse(pStream);

                            auto texNameMap = BuildTextureDevNameMap();
                            auto meshNameMap = BuildFriendlyNameMap("meshdata.h");
                            std::string pMapContent = "";

                            for (size_t sIdx = 0; sIdx < emitter.Systems.size(); ++sIdx) {
                                const auto& sys = emitter.Systems[sIdx];
                                for (size_t cIdx = 0; cIdx < sys.Components.size(); ++cIdx) {
                                    const auto& comp = sys.Components[cIdx];
                                    std::string baseKey = std::to_string(sIdx) + "," + std::to_string(cIdx) + ",";

                                    auto writeMap = [&](const std::string& type, int32_t id, bool isMesh) {
                                        if (id > 0) {
                                            if (isMesh && meshNameMap.count(id)) {
                                                pMapContent += baseKey + type + "=" + meshNameMap[id] + "\n";
                                            }
                                            else if (!isMesh && texNameMap.count(id)) {
                                                pMapContent += baseKey + type + "=" + texNameMap[id] + "\n";
                                            }
                                        }
                                        };

                                    if (auto* rs = dynamic_cast<CPSCRenderSprite*>(comp.get())) {
                                        writeMap("SpriteBank", rs->SpriteBankIndex, false);
                                        writeMap("TrailBank", rs->TrailBankIndex, false);
                                    }
                                    else if (auto* rm = dynamic_cast<CPSCRenderMesh*>(comp.get())) {
                                        writeMap("MeshBank", rm->BankIndex, true);
                                        writeMap("TrailBank", rm->TrailBankIndex, false);
                                    }
                                    else if (auto* dr = dynamic_cast<CPSCDecalRenderer*>(comp.get())) {
                                        writeMap("DecalBank", dr->DecalBankIndex, false);
                                    }
                                    else if (auto* ss = dynamic_cast<CPSCSingleSprite*>(comp.get())) {
                                        writeMap("SpriteBank", ss->SpriteBankIndex, false);
                                        writeMap("TrailBank", ss->TrailBankIndex, false);
                                    }
                                }
                            }

                            if (!pMapContent.empty()) {
                                std::string pMapPath = targetDir + "\\" + safeEntryName + ".particlemap";
                                std::ofstream pFile(pMapPath);
                                if (pFile.is_open()) { pFile << pMapContent; pFile.close(); }
                            }
                        }
                    }
                }
            }

            if (bankEntry.InfoSize > 0 && targetBank->SubheaderCache.count(entryIndex)) {
                std::string headerPath = targetDir + "\\" + safeEntryName + ".header";
                std::ofstream hdrFile(headerPath, std::ios::binary);
                if (hdrFile.is_open()) {
                    std::vector<uint8_t> metaData = targetBank->SubheaderCache[entryIndex];



                    hdrFile.write((const char*)metaData.data(), metaData.size());
                    hdrFile.close();
                }
            }
        }

        auto WriteMappedFiles = [](const std::map<std::string, std::string>& fileMap, const std::string& header, const std::string& footer) {
            for (const auto& [filePath, content] : fileMap) {
                if (content.empty()) continue;

                std::string finalDir = std::filesystem::path(filePath).parent_path().string();
                if (!std::filesystem::exists(finalDir)) {
                    std::filesystem::create_directories(finalDir);
                }

                std::ofstream outFile(filePath, std::ios::binary | std::ios::trunc);
                if (outFile.is_open()) {
                    if (!header.empty()) outFile << header;
                    outFile << content;
                    if (!footer.empty()) outFile << footer;
                    outFile.close();
                }
            }
            };

        if (progressCb) progressCb(0.92f, "Writing definition files...", "Mapped defs and headers", totalWork, totalWork);
        WriteMappedFiles(defFiles, "", "");
        WriteMappedFiles(headerFiles, "#pragma once\n\n", "");
        WriteMappedFiles(eventFiles, "BEGIN_ANIMATION_EVENTS\n\n", "END_ANIMATION_EVENTS\n");

        // Bank headers (RetailHeaders and audio definitions) are generated dynamically
        // by SyncBankEnums when the mod's bank assets are patched on the user's system.
        // Static bank header stubs are no longer exported into mod packages to prevent ID conflicts.
        // GenerateEnumHeaders(modName, entries);
        // GenerateAudioDefs(modName, entries);

        // --- HANDLE FSE SCRIPT ENTRIES ---
        if (progressCb) progressCb(0.98f, "Exporting FSE scripts...", "Generating quest and entity scripts", totalWork, totalWork);
        std::set<std::string> fseQuestsToExport;
        bool hasFSEEntries = false;

        for (const auto& entry : entries) {
            if (entry.Category == EModAssetCategory::FSEScript) {
                hasFSEEntries = true;

                // Extract base quest name from SubBankName (e.g. "MyQuest" from "MyQuest" or "MyQuest/Entities")
                std::string qName = entry.SubBankName;
                size_t slashPos = qName.find('/');
                if (slashPos != std::string::npos) qName = qName.substr(0, slashPos);
                size_t backslashPos = qName.find('\\');
                if (backslashPos != std::string::npos) qName = qName.substr(0, backslashPos);
                fseQuestsToExport.insert(qName);

                // Determine target directory inside mod's FSE folder
                std::string subDir = entry.SubBankName;
                std::replace(subDir.begin(), subDir.end(), '/', '\\');
                std::string targetDir = modRoot + "\\FSE\\" + subDir;
                try { fs::create_directories(targetDir); } catch (...) {}

                std::string targetFile = targetDir + "\\" + entry.EntryName;

                if (fs::exists(entry.SourceFullPath)) {
                    try { fs::copy_file(entry.SourceFullPath, targetFile, fs::copy_options::overwrite_existing); }
                    catch (...) {}
                }
            }
        }

        // Generate ExportedMods/<ModName>/FSE/quests.lua for exported FSE quests
        if (hasFSEEntries && !fseQuestsToExport.empty()) {
            std::string fseDir = modRoot + "\\FSE";
            try { fs::create_directories(fseDir); } catch (...) {}

            std::string questsLuaPath = fseDir + "\\quests.lua";
            std::ofstream qFile(questsLuaPath);
            if (qFile.is_open()) {
                qFile << "-- Auto-generated by EgoCore Mod Package Builder\n";
                qFile << "Quests = {\n";
                for (const auto& qName : fseQuestsToExport) {
                    const FSEQuest* foundQuest = nullptr;
                    for (const auto& q : g_FSEWorkspace.Quests) {
                        if (q.Name == qName) {
                            foundQuest = &q;
                            break;
                        }
                    }

                    if (foundQuest) {
                        qFile << "    " << foundQuest->Name << " = {\n";
                        qFile << "        name = \"" << foundQuest->Name << "\",\n";
                        qFile << "        file = \"" << foundQuest->File << "\",\n";
                        qFile << "        entity_scripts = {\n";
                        for (const auto& ent : foundQuest->Entities) {
                            qFile << "            { name = \"" << ent.Name << "\", file = \"" << ent.File << "\" },\n";
                        }
                        qFile << "        },\n";
                        qFile << "    },\n";
                    }
                    else {
                        qFile << "    " << qName << " = {\n";
                        qFile << "        name = \"" << qName << "\",\n";
                        qFile << "        file = \"" << qName << "/" << qName << "\",\n";
                        qFile << "        entity_scripts = {},\n";
                        qFile << "    },\n";
                    }
                }
                qFile << "}\n";
                qFile.close();
            }
        }

        // Generate Mod_Info.txt if not present
        std::string infoPath = modRoot + "\\" + modName + "_Info.txt";
        if (!fs::exists(infoPath)) {
            std::ofstream info(infoPath);
            if (info.is_open()) {
                info << modName << "\nCreated with EgoCore Mod Package Builder.\n";
                info.close();
            }
        }

        if (progressCb) progressCb(1.0f, "Package build complete!", "All files written successfully", totalWork, totalWork);
    }
};