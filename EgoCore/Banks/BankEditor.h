#pragma once
#include "BankLoader.h"
#include "ModPackageTracker.h"

inline void UpdateFilter(LoadedBank& bank) {
    bank.FilteredIndices.clear();
    std::string filter = bank.FilterText;
    std::transform(filter.begin(), filter.end(), filter.begin(), ::tolower);

    bool isTextureBank = (bank.Type == EBankType::Textures || bank.Type == EBankType::Frontend || (bank.Type == EBankType::XboxGraphics && IsTextureSubBank(&bank)));

    for (size_t i = 0; i < bank.Entries.size(); i++) {
        if (bank.ShowMarkedOnly) {
            if (!ModPackageTracker::IsMarked(bank.FileName, bank.Entries[i].Name)) continue;
        }
        if (bank.FilterTypeMask != -1) {
            if (bank.Entries[i].Type != bank.FilterTypeMask) continue;
        }

        if (isTextureBank && bank.FilterTextureFormatMask != -1) {
            ETextureFormat fmt = PeekTextureFormatFast(bank, (int)i);
            int mappedFmt = -1;
            if (fmt == ETextureFormat::DXT1 || fmt == ETextureFormat::NormalMap_DXT1) mappedFmt = 0;
            else if (fmt == ETextureFormat::DXT3) mappedFmt = 1;
            else if (fmt == ETextureFormat::DXT5 || fmt == ETextureFormat::NormalMap_DXT5) mappedFmt = 2;
            else if (fmt == ETextureFormat::ARGB8888) mappedFmt = 3;

            if (mappedFmt != bank.FilterTextureFormatMask) continue;
        }

        if (filter.empty()) {
            bank.FilteredIndices.push_back((int)i);
            continue;
        }

        bool match = false;

        if (bank.FilterMode == EFilterMode::ID) {
            std::string idStr = std::to_string(bank.Entries[i].ID);
            if (idStr.find(filter) != std::string::npos) match = true;
        }
        else if (bank.FilterMode == EFilterMode::Speaker && bank.Type == EBankType::Text) {
            if (bank.Entries[i].Type == 0) {
                std::string spk = PeekSpeakerFast(bank, (int)i);
                std::transform(spk.begin(), spk.end(), spk.begin(), ::tolower);
                if (spk.find(filter) != std::string::npos) match = true;
            }
        }
        else {
            std::string name = bank.Entries[i].Name;
            std::transform(name.begin(), name.end(), name.begin(), ::tolower);
            std::string friendly = bank.Entries[i].FriendlyName;
            std::transform(friendly.begin(), friendly.end(), friendly.begin(), ::tolower);

            if (name.find(filter) != std::string::npos || friendly.find(filter) != std::string::npos) {
                match = true;
            }
        }

        if (match) bank.FilteredIndices.push_back((int)i);
    }
}

#include "TextureBuilder.h"
#include "BigBankCompiler.h"
#include "ParticleCompiler.h"
#include "GltfExporter.h"
#include "TextCompiler.h"
#include "LipSyncCompiler.h"
#include "TextBackend.h" 
#include <thread>
#include "MeshCompiler.h"
#include "ShaderProperties.h"
#include "ShaderCompiler.h"
#include <filesystem>

extern float g_ImportBumpFactor;

inline std::string SanitizeEnumName(std::string name) {
    size_t first = name.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return "";
    size_t last = name.find_last_not_of(" \t\r\n");
    name = name.substr(first, last - first + 1);

    std::string res;
    for (char c : name) {
        if (std::isalnum((unsigned char)c) || c == '_') res += c;
        else if (c == ' ' || c == '.' || c == '-') res += '_';
    }
    if (!res.empty() && std::isdigit((unsigned char)res[0])) res = "_" + res;
    return res;
}

inline bool IsBankHeader(const std::string& fileName) {
    std::string fn = fileName;
    std::transform(fn.begin(), fn.end(), fn.begin(), ::tolower);
    size_t lastSlash = fn.find_last_of("\\/");
    if (lastSlash != std::string::npos) fn = fn.substr(lastSlash + 1);

    return (fn == "meshdata.h" ||
            fn == "engmesh.h" ||
            fn == "textures.h" ||
            fn == "front_end_bank.h" ||
            fn == "gui_bank.h" ||
            fn == "text.h" ||
            fn == "particles.h" ||
            fn == "particles_frontend.h" ||
            fn == "dialogue_lipsync.h" ||
            fn == "dialogue_lipsync2.h" ||
            fn == "script_lipsync.h" ||
            fn == "script_lipsync2.h" ||
            fn == "gamesnds.h" ||
            fn == "dialoguesnds.h" ||
            fn == "dialoguesnds2.h" ||
            fn == "scriptdialoguesnds.h" ||
            fn == "scriptdialoguesnds2.h");
}

inline void SyncBankEnums(LoadedBank* bank) {
    if (!bank) return;

    if (g_DefWorkspace.AllEnums.empty() && !g_AppConfig.GameRootPath.empty()) {
        LoadHeadersFromDir(g_AppConfig.GameRootPath);
    }

    auto RebuildEnum = [&](const std::string& enumName, const std::vector<BankEntry>& entries, std::function<bool(const BankEntry&)> filter) {
        std::string body;
        std::set<std::string> seenNames;
        for (const auto& e : entries) {
            if (filter(e)) {
                std::string sName = SanitizeEnumName(e.Name);
                if (sName.empty() || seenNames.count(sName)) continue;
                seenNames.insert(sName);
                body += "\t" + sName + " = " + std::to_string(e.ID) + ",\n";

                std::string upperName = sName;
                std::transform(upperName.begin(), upperName.end(), upperName.begin(), ::toupper);
                if (upperName != sName && !seenNames.count(upperName)) {
                    seenNames.insert(upperName);
                    body += "\t" + upperName + " = " + std::to_string(e.ID) + ",\n";
                }
            }
        }
        ReplaceAndSaveEnum(enumName, body);
    };

    if (!bank->SubBanks.empty()) {
        int originalSubBank = bank->ActiveSubBankIndex;

        for (int s = 0; s < (int)bank->SubBanks.size(); s++) {
            if (bank->ActiveSubBankIndex != s) {
                LoadSubBankEntries(bank, s);
            }

            const std::string& sbName = bank->SubBanks[s].Name;
            std::string sbUpper = sbName;
            std::transform(sbUpper.begin(), sbUpper.end(), sbUpper.begin(), ::toupper);

            if (bank->Type == EBankType::Textures) {
                if (sbUpper == "GBANK_MAIN_PC" || sbUpper == "GBANK_MAIN") {
                    RebuildEnum("EEngineGraphic", bank->Entries, [](const BankEntry& e) { return !e.Name.empty() && e.Name[0] != '['; });
                }
                else if (sbUpper == "GBANK_GUI_PC" || sbUpper == "GBANK_GUI") {
                    RebuildEnum("EGuiGraphicBank", bank->Entries, [](const BankEntry& e) { return true; });
                }
            }
            else if (bank->Type == EBankType::Frontend) {
                RebuildEnum("EFrontEndGraphicBank", bank->Entries, [](const BankEntry& e) { return true; });
            }
            else if (bank->Type == EBankType::Graphics) {
                if (sbUpper == "MBANK_ALLMESHES") {
                    RebuildEnum("EAnimType2", bank->Entries, [](const BankEntry& e) { return e.Type == 6 || e.Type == 7 || e.Type == 9; });
                    RebuildEnum("EMeshType2", bank->Entries, [](const BankEntry& e) {
                        if (e.Type == 6 || e.Type == 7 || e.Type == 9) return false;
                        if (e.Type == 3) return StartsWith(e.Name, "CMESH");
                        return true;
                    });
                }
                else if (sbUpper == "MBANK_ENGINE") {
                    RebuildEnum("EEngineMeshType", bank->Entries, [](const BankEntry& e) { return true; });
                }
            }
            else if (bank->Type == EBankType::Text) {
                if (sbUpper.find("TEXT_") == 0 && sbUpper.find("_MAIN") != std::string::npos) {
                    RebuildEnum("EGameText", bank->Entries, [](const BankEntry& e) { return e.Type == 0 || (e.Type != 1 && e.Type != 2); });
                    RebuildEnum("ETextGroup", bank->Entries, [](const BankEntry& e) { return e.Type == 1; });
                }
            }
            else if (bank->Type == EBankType::Dialogue) {
                std::string targetEnum = "";
                if (sbUpper.find("LIPSYNC_") == 0) {
                    if (sbUpper.find("_MAIN_2") != std::string::npos) targetEnum = "ELipSync3";
                    else if (sbUpper.find("_MAIN") != std::string::npos) targetEnum = "ELipSync";
                    else if (sbUpper.find("_SCRIPT_2") != std::string::npos) targetEnum = "ELipSync4";
                    else if (sbUpper.find("_SCRIPT") != std::string::npos) targetEnum = "ELipSync2";
                }
                if (!targetEnum.empty()) {
                    RebuildEnum(targetEnum, bank->Entries, [](const BankEntry& e) { return true; });
                }
            }
            else if (bank->Type == EBankType::Effects) {
                RebuildEnum("EParticleEmitter", bank->Entries, [](const BankEntry& e) { return true; });
            }
        }

        if (originalSubBank >= 0 && originalSubBank < (int)bank->SubBanks.size() && bank->ActiveSubBankIndex != originalSubBank) {
            LoadSubBankEntries(bank, originalSubBank);
        }
    }

    if (bank->Type == EBankType::Audio && bank->LugParserPtr) {
        std::string fname = bank->FileName;
        std::transform(fname.begin(), fname.end(), fname.begin(), ::tolower);

        if (fname.find("ingame.lug") != std::string::npos) {
            std::vector<LugParser::ParsedLugEntry> sortedEntries = bank->LugParserPtr->Entries;
            std::sort(sortedEntries.begin(), sortedEntries.end(), [](const LugParser::ParsedLugEntry& a, const LugParser::ParsedLugEntry& b) {
                return a.SoundID < b.SoundID;
            });

            std::string body;
            uint32_t maxID = 0;

            for (size_t i = 0; i < sortedEntries.size(); i++) {
                std::string s = sortedEntries[i].Name;

                size_t dot = s.find_last_of('.');
                if (dot != std::string::npos) s = s.substr(0, dot);
                std::transform(s.begin(), s.end(), s.begin(), ::toupper);

                std::string formattedName = "SND_";
                for (size_t j = 0; j < s.length(); j++) {
                    if (std::isdigit((unsigned char)s[j]) && j > 0 && std::isalpha((unsigned char)s[j - 1])) {
                        formattedName += '_';
                    }
                    formattedName += s[j];
                }

                body += "\t" + formattedName + " = " + std::to_string(sortedEntries[i].SoundID) + ",\n";
                if (sortedEntries[i].SoundID > maxID) maxID = sortedEntries[i].SoundID;
            }
            body += "\tSND_LAST = " + std::to_string(maxID + 1) + "\n";

            ReplaceAndSaveEnum("SND", body);

            std::string log;
            std::string defsPath = g_AppConfig.GameRootPath + "\\Data\\Defs";
            BinaryParser::CompileSoundBinaries(defsPath, log);
        }
    }
}

inline void WriteBankString(std::ofstream& out, const std::string& s) {
    uint32_t len = (uint32_t)s.length(); out.write((char*)&len, 4); if (len > 0) out.write(s.data(), len);
}

inline void WriteNullTermString(std::ofstream& out, const std::string& s) {
    out.write(s.c_str(), s.length() + 1);
}

inline uint32_t GetNextFreeID(LoadedBank* bank) {
    uint32_t maxID = 0;
    if (bank->Type == EBankType::Audio && bank->AudioParser) {
        for (const auto& e : bank->AudioParser->Entries) if (e.SoundID > maxID) maxID = e.SoundID;
    }
    else {
        for (const auto& e : bank->Entries) if (e.ID > maxID) maxID = e.ID;
    }
    return (maxID > 0) ? maxID + 1 : 20000;
}

inline std::string GetPrefixForSubBank(const std::string& folderName) {
    std::string upper = folderName;
    std::transform(upper.begin(), upper.end(), upper.begin(), ::toupper);

    if (upper.find("LIPSYNC_") == 0) {
        if (upper.find("_MAIN_2") != std::string::npos) return "Dialogue2";
        if (upper.find("_MAIN") != std::string::npos) return "Dialogue";
        if (upper.find("_SCRIPT_2") != std::string::npos) return "ScriptDialogue2";
        if (upper.find("_SCRIPT") != std::string::npos) return "ScriptDialogue";
        if (upper.find("_GUILD") != std::string::npos) return "GuildDialogue";
        if (upper.find("_CREATURE") != std::string::npos) return "CreatureDialogue";
    }
    return folderName;
}

inline std::string GetSubBankNameForSpeechBank(const std::string& speechBank) {
    std::string s = speechBank;
    std::transform(s.begin(), s.end(), s.begin(), ::tolower);
    size_t dot = s.find('.');
    if (dot != std::string::npos) s = s.substr(0, dot);

    std::string targetSuffix = "";
    if (s == "dialogue") targetSuffix = "_MAIN";
    else if (s == "dialogue2") targetSuffix = "_MAIN_2";
    else if (s == "scriptdialogue") targetSuffix = "_SCRIPT";
    else if (s == "scriptdialogue2") targetSuffix = "_SCRIPT_2";
    else if (s == "guilddialogue") targetSuffix = "_GUILD";
    else if (s == "creaturedialogue") targetSuffix = "_CREATURE";

    // Dynamically match the loaded bank's language (e.g. LIPSYNC_SPANISH_MAIN) using exact suffix
    if (!targetSuffix.empty() && !g_LipSyncState.SubBanks.empty()) {
        for (const auto& sb : g_LipSyncState.SubBanks) {
            std::string sbUpper = sb.Name;
            std::transform(sbUpper.begin(), sbUpper.end(), sbUpper.begin(), ::toupper);
            if (sbUpper.size() >= targetSuffix.size() &&
                sbUpper.compare(sbUpper.size() - targetSuffix.size(), targetSuffix.size(), targetSuffix) == 0) {
                return sb.Name;
            }
        }
    }
    return "LIPSYNC_ENGLISH" + targetSuffix; // Safe fallback
}

inline void ResetAudioPlayers() {
    for (auto& [key, parser] : g_BackgroundAudioBanks) {
        if (parser) parser->Player.Reset();
    }
    for (auto& bank : g_OpenBanks) {
        if (bank.Type == EBankType::Audio && bank.AudioParser) {
            bank.AudioParser->Player.Reset();
        }
    }
}

inline bool LoadDialogueBankInBackground(bool forceRefresh) {
    if (!forceRefresh && !g_LipSyncState.SubBanks.empty()) return true;

    std::string path = "";
    const char* langs[] = { "English", "French", "Italian", "Chinese", "German", "Korean", "Japanese", "Spanish" };

    for (const char* l : langs) {
        std::string p = g_AppConfig.GameRootPath + "\\Data\\Lang\\" + std::string(l) + "\\dialogue.big";
        if (fs::exists(p)) { path = p; break; }
    }

    if (path.empty()) return false;

    if (!forceRefresh) {
        for (const auto& bank : g_OpenBanks) {
            if (bank.Type == EBankType::Dialogue && bank.FullPath == path) {
                g_LipSyncState.SubBanks = bank.SubBanks;
                g_LipSyncState.SubBankMap.clear();
                for (int i = 0; i < (int)bank.SubBanks.size(); i++) {
                    g_LipSyncState.SubBankMap[bank.SubBanks[i].Name] = i;
                }
                g_LipSyncState.FilePath = path;
                return true;
            }
        }
    }

    auto tempBank = CreateBankFromDisk(path);
    if (!tempBank) return false;

    g_LipSyncState.SubBanks = tempBank->SubBanks;
    g_LipSyncState.SubBankMap.clear();
    for (int i = 0; i < (int)tempBank->SubBanks.size(); i++) {
        g_LipSyncState.SubBankMap[tempBank->SubBanks[i].Name] = i;
    }
    g_LipSyncState.FilePath = path;

    if (tempBank->Stream && tempBank->Stream->is_open()) tempBank->Stream->close();
    return true;
}

inline void SaveAudioBank(LoadedBank* bank, bool silent) {
    if (!bank || bank->Type != EBankType::Audio) return;

    if (bank->LugParserPtr) {
        auto& lug = bank->LugParserPtr;
        if (lug->Save(lug->FileName)) {
            if (MetParser::GenerateMetFile(lug->FileName, *lug)) {
                g_SuccessMessage = "Bank (.LUG) and Metadata (.MET) recompiled successfully!";
            }
            else {
                g_SuccessMessage = "Bank (.LUG) saved, but .MET generation failed!";
            }

            std::string safeName = lug->FileName;
            std::transform(safeName.begin(), safeName.end(), safeName.begin(), ::tolower);

            if (safeName.find("ingame.lug") != std::string::npos) {
                SyncBankEnums(bank);

                std::string log;
                std::string defsPath = g_AppConfig.GameRootPath + "\\Data\\Defs";
                BinaryParser::CompileSoundBinaries(defsPath, log);

                g_SuccessMessage += "\nEnum Updated and Sound Binaries Recompiled.";
            }

            g_BankStatus = "Script Bank and Metadata Recompiled.";
            if (!silent) g_ShowSuccessPopup = true;
            ReloadBankInPlace(bank);
        }
        else {
            g_BankStatus = "Error: Failed to save .LUG bank.";
        }
    }
    else if (bank->AudioParser) {
        std::string key = bank->FileName;
        size_t dot = key.find_last_of('.');
        if (dot != std::string::npos) key = key.substr(0, dot) + ".lut";
        std::transform(key.begin(), key.end(), key.begin(), ::tolower);

        ReleaseLinkedMediaAudioCache(key);

        if (bank->AudioParser->SaveBank(bank->FullPath)) {
            g_BankStatus = "Audio Bank (.LUT) Recompiled.";
            ReloadBankInPlace(bank);
            if (!silent) {
                g_ShowSuccessPopup = true;
                g_SuccessMessage = "Audio Bank Compiled Successfully!";
            }
        }
        else {
            g_BankStatus = "Error: Failed to save .LUT bank.";
        }
    }
}

bool CreateNewTextureEntry(LoadedBank* bank, const std::string& filePath, ETextureFormat format, int type, bool generateBump = false) {
    if (!bank) return false;

    std::string candidateName = std::filesystem::path(filePath).stem().string();
    if (!IsBankEntryNameAvailable(bank, candidateName)) {
        g_BankStatus = "Import Failed: Name '" + candidateName + "' collides with an existing bank texture or dev path! Please rename the image file.";
        g_NameCollisionMessage = "Cannot import texture as '" + candidateName + "'.\n\nThis name collides with an existing bank texture or development path in the bank.\n\nIf you wish to modify that texture, select it in the bank and use 'Replace Texture' instead, or choose a different name.";
        g_ShowNameCollisionPopup = true;
        return false;
    }

    TextureBuilder::ImportOptions opts;
    opts.Format = format;
    opts.GenerateMipmaps = true;
    opts.ResizeToPowerOfTwo = true;
    opts.IsBumpmap = generateBump;
    opts.BumpFactor = g_ImportBumpFactor;

    auto result = TextureBuilder::ImportImage(filePath, opts);
    if (!result.Success) {
        g_BankStatus = "Import Failed: " + result.Error;
        return false;
    }

    BankEntry e;
    e.ID = GetNextFreeID(bank);
    e.Name = std::filesystem::path(filePath).stem().string();
    e.FriendlyName = e.Name;
    e.Type = type;
    e.Size = (uint32_t)result.FullData.size();
    e.InfoSize = (uint32_t)result.HeaderInfo.size();
    e.Offset = 0;
    e.Timestamp = 0;

    bank->Entries.push_back(e);
    int newIdx = (int)bank->Entries.size() - 1;
    bank->ModifiedEntryData[newIdx] = result.FullData;
    bank->SubheaderCache[newIdx] = result.HeaderInfo;

    bank->SelectedEntryIndex = newIdx;
    UpdateFilter(*bank);
    SelectEntry(bank, newIdx);

    return true;
}

inline void AddTextureFrame(LoadedBank* bank, int entryIdx, const std::string& filePath, TextureBuilder::ImportOptions opts) {
    if (!bank->StagedEntries.count(entryIdx)) SaveEntryChanges(bank);
    auto& stagedTex = bank->StagedEntries[entryIdx].Texture;

    int x, y, c;
    stbi_uc* pixels = stbi_load(filePath.c_str(), &x, &y, &c, 4);
    if (!pixels) { g_BankStatus = "Error loading frame."; return; }

    int physW = opts.ResizeToPowerOfTwo ? TextureBuilder::RoundToPow2(x) : x;
    int physH = opts.ResizeToPowerOfTwo ? TextureBuilder::RoundToPow2(y) : y;

    int oldW = stagedTex->Header.Width ? stagedTex->Header.Width : stagedTex->Header.FrameWidth;
    int oldH = stagedTex->Header.Height ? stagedTex->Header.Height : stagedTex->Header.FrameHeight;

    if (oldW != physW || oldH != physH) {
        for (auto& frame : stagedTex->RawFrames) {
            std::vector<uint8_t> resized(physW * physH * 4);
            stbir_resize_uint8(frame.data(), oldW, oldH, 0, resized.data(), physW, physH, 0, 4);
            frame = resized;
        }

        stagedTex->Header.Width = physW;
        stagedTex->Header.FrameWidth = physW;
        stagedTex->Header.Height = physH;
        stagedTex->Header.FrameHeight = physH;
    }

    std::vector<uint8_t> rgba(physW * physH * 4);
    if (physW != x || physH != y) {
        stbir_resize_uint8(pixels, x, y, 0, rgba.data(), physW, physH, 0, 4);
    }
    else {
        memcpy(rgba.data(), pixels, physW * physH * 4);
    }
    stbi_image_free(pixels);

    if (opts.IsBumpmap) {
        TextureBuilder::ConvertRGBAToFableNormalMap(rgba, physW, physH, opts.BumpFactor);
    }

    stagedTex->RawFrames.push_back(rgba);
    stagedTex->Header.FrameCount = (uint16_t)stagedTex->RawFrames.size();
    stagedTex->TargetFormat = opts.Format;

    SelectEntry(bank, entryIdx);
    g_BankStatus = "Frame Added (Staged).";
}

inline void DeleteTextureFrame(LoadedBank* bank, int entryIdx, int frameIdx) {
    if (!bank->StagedEntries.count(entryIdx)) SaveEntryChanges(bank);
    auto& stagedTex = bank->StagedEntries[entryIdx].Texture;

    if (stagedTex->RawFrames.size() > 1 && frameIdx < stagedTex->RawFrames.size()) {
        stagedTex->RawFrames.erase(stagedTex->RawFrames.begin() + frameIdx);
        stagedTex->Header.FrameCount = (uint16_t)stagedTex->RawFrames.size();
        SelectEntry(bank, entryIdx); g_BankStatus = "Frame Deleted (Staged).";
    }
    else {
        g_BankStatus = "Cannot delete last frame.";
    }
}

inline void ReplaceTextureFrame(LoadedBank* bank, int entryIdx, int frameIdx, const std::string& filePath, TextureBuilder::ImportOptions opts) {
    if (!bank->StagedEntries.count(entryIdx)) SaveEntryChanges(bank);
    auto& stagedTex = bank->StagedEntries[entryIdx].Texture;

    int x, y, c;
    stbi_uc* pixels = stbi_load(filePath.c_str(), &x, &y, &c, 4);
    if (!pixels) { g_BankStatus = "Error loading frame."; return; }

    int physW = opts.ResizeToPowerOfTwo ? TextureBuilder::RoundToPow2(x) : x;
    int physH = opts.ResizeToPowerOfTwo ? TextureBuilder::RoundToPow2(y) : y;

    int oldW = stagedTex->Header.Width ? stagedTex->Header.Width : stagedTex->Header.FrameWidth;
    int oldH = stagedTex->Header.Height ? stagedTex->Header.Height : stagedTex->Header.FrameHeight;

    if (oldW != physW || oldH != physH) {
        for (auto& frame : stagedTex->RawFrames) {
            std::vector<uint8_t> resized(physW * physH * 4);
            stbir_resize_uint8(frame.data(), oldW, oldH, 0, resized.data(), physW, physH, 0, 4);
            frame = resized;
        }

        stagedTex->Header.Width = physW;
        stagedTex->Header.FrameWidth = physW;
        stagedTex->Header.Height = physH;
        stagedTex->Header.FrameHeight = physH;
    }

    std::vector<uint8_t> rgba(physW * physH * 4);
    if (physW != x || physH != y) {
        stbir_resize_uint8(pixels, x, y, 0, rgba.data(), physW, physH, 0, 4);
    }
    else {
        memcpy(rgba.data(), pixels, physW * physH * 4);
    }
    stbi_image_free(pixels);

    if (opts.IsBumpmap) {
        TextureBuilder::ConvertRGBAToFableNormalMap(rgba, physW, physH, opts.BumpFactor);
    }

    if (frameIdx < stagedTex->RawFrames.size()) {
        stagedTex->RawFrames[frameIdx] = rgba;
        stagedTex->TargetFormat = opts.Format;

        SelectEntry(bank, entryIdx);
        g_BankStatus = "Frame Replaced (Staged).";
    }
}

inline void CreateNewAnimationEntry(LoadedBank* bank, const std::string& gltfPath, int animType) {
    if (!bank) return;

    C3DAnimationInfo newAnim;
    newAnim.Duration = 1.0f;
    newAnim.NonLoopingDuration = 1.0f;
    newAnim.IsCyclic = true;
    newAnim.HasHelper = false;
    newAnim.Rotation = 0.0f;
    newAnim.MovementVector = { 0.0f, 0.0f, 0.0f };
    newAnim.ObjectName = std::filesystem::path(gltfPath).stem().string();

    int outType = animType;
    std::string err = GltfAnimImporter::Import(gltfPath, g_ActiveMeshContent, newAnim, outType);
    if (!err.empty()) {
        g_ShowSuccessPopup = true;
        g_SuccessMessage = "Import Error: " + err;
        return;
    }

    if (!newAnim.BoneMaskBits.empty()) outType = 9;
    if (outType == 7) {
        newAnim.MovementVector = { 0.0f, 0.0f, 0.0f };
        newAnim.HelperTracks.erase(std::remove_if(newAnim.HelperTracks.begin(), newAnim.HelperTracks.end(),
            [](const AnimTrack& t) { return t.BoneName == ""; }), newAnim.HelperTracks.end());
    }

    uint32_t newID = GetNextFreeID(bank);
    BankEntry entry;
    entry.ID = newID;
    std::string fname = newAnim.ObjectName;
    std::transform(fname.begin(), fname.end(), fname.begin(), ::toupper);
    entry.Name = fname;
    entry.FriendlyName = fname;
    entry.Type = outType;
    entry.Size = 0;      // Will be calculated during Flush
    entry.InfoSize = 0;  // Same here
    entry.Offset = 0;
    entry.Timestamp = 0;

    bank->Entries.push_back(entry);
    int newIndex = (int)bank->Entries.size() - 1;

    StagedEntry staged;
    staged.Anim = std::make_shared<C3DAnimationInfo>(newAnim);
    bank->StagedEntries[newIndex] = staged;

    bank->FilterText[0] = '\0';
    UpdateFilter(*bank);
    SelectEntry(bank, newIndex);

    g_ShowSuccessPopup = true;
    g_SuccessMessage = "Animation Entry Created: " + fname + "\n(Staged for Compilation)";
}

inline bool CreateNewMeshEntry(LoadedBank* bank, const std::string& gltfPath, int type, int reps, bool forceRecalculate = false) {
    if (!bank) return false;

    std::string fname = std::filesystem::path(gltfPath).stem().string();
    std::transform(fname.begin(), fname.end(), fname.begin(), ::toupper);

    uint32_t newID = GetNextFreeID(bank);
    BankEntry be;
    be.ID = newID;
    be.Type = type;
    be.Name = fname;
    be.FriendlyName = fname;
    be.Size = 0;
    be.InfoSize = 0;
    be.Offset = 0;
    be.Timestamp = 0;

    if (type == 3) {
        CBBMParser newBBM;
        std::string err = GltfMeshImporter::ImportType3(gltfPath, fname, newBBM);
        if (!err.empty()) {
            g_ShowSuccessPopup = true;
            g_SuccessMessage = "Import Error: " + err;
            return false;
        }
        bank->Entries.push_back(be);
        int newIndex = (int)bank->Entries.size() - 1;

        StagedEntry staged;
        staged.Physics = std::make_shared<CBBMParser>(newBBM);
        bank->StagedEntries[newIndex] = staged;

        bank->FilterText[0] = '\0';
        UpdateFilter(*bank);
        SelectEntry(bank, newIndex);
        return true;
    }

    C3DMeshContent newMesh;
    std::string err;

    if (type == 1) err = GltfMeshImporter::ImportType1(gltfPath, fname, newMesh);
    else if (type == 2) err = GltfMeshImporter::ImportType2(gltfPath, fname, newMesh, reps);
    else if (type == 4) err = GltfMeshImporter::ImportType4(gltfPath, fname, newMesh);
    else if (type == 5) err = GltfMeshImporter::ImportType5(gltfPath, fname, newMesh, forceRecalculate);

    if (!err.empty()) {
        g_ShowSuccessPopup = true;
        g_SuccessMessage = "Import Error: " + err;
        return false;
    }

    newMesh.EntryMeta.PhysicsIndex = 0;
    newMesh.EntryMeta.LODCount = 1;
    newMesh.EntryMeta.LODErrors.clear();

    bank->Entries.push_back(be);
    int newIndex = (int)bank->Entries.size() - 1;

    StagedEntry staged;
    staged.MeshLODs.push_back(std::make_shared<C3DMeshContent>(newMesh));
    staged.MeshMeta = newMesh.EntryMeta;

    bank->StagedEntries[newIndex] = staged;
    bank->FilterText[0] = '\0';
    UpdateFilter(*bank);
    SelectEntry(bank, newIndex);

    return true;
}

inline bool RenameTextureEntry(LoadedBank* bank, int entryIdx, const std::string& newName) {
    if (entryIdx < 0 || !bank) return false;
    if (newName.empty()) return false;

    if (!IsBankEntryNameAvailable(bank, newName, entryIdx)) {
        g_BankStatus = "Rename Failed: Name '" + newName + "' collides with an existing bank entry or dev path!";
        g_NameCollisionMessage = "Cannot rename entry to '" + newName + "'.\n\nThis name collides with an existing bank entry or development path in the bank.\n\nPlease choose a different, unique name.";
        g_ShowNameCollisionPopup = true;
        return false;
    }

    bank->Entries[entryIdx].Name = newName;
    bank->Entries[entryIdx].FriendlyName = newName;
    UpdateFilter(*bank);
    return true;
}

inline void CreateNewDialogueEntry(LoadedBank* bank) {
    if (!bank) return;
    uint32_t newID = GetNextFreeID(bank);

    std::string prefix = "Dialogue";
    if (bank->ActiveSubBankIndex >= 0 && bank->ActiveSubBankIndex < bank->SubBanks.size()) {
        prefix = GetPrefixForSubBank(bank->SubBanks[bank->ActiveSubBankIndex].Name);
    }
    std::string name = prefix + "_" + std::to_string(newID);

    auto blob = CLipSyncParser::GenerateEmpty(1.0f);
    BankEntry newEntry; newEntry.ID = newID; newEntry.Name = name; newEntry.FriendlyName = name; newEntry.Type = 1;
    newEntry.Offset = 0; newEntry.Size = (uint32_t)blob.Raw.size(); newEntry.InfoSize = (uint32_t)blob.Info.size();

    bank->Entries.push_back(newEntry);
    int newIndex = (int)bank->Entries.size() - 1;
    bank->ModifiedEntryData[newIndex] = blob.Raw; bank->SubheaderCache[newIndex] = blob.Info;

    if (bank->Type == EBankType::Dialogue && EnsureLipSyncLoaded()) {
        int sbIdx = 0;
        if (bank->ActiveSubBankIndex >= 0 && bank->ActiveSubBankIndex < bank->SubBanks.size()) {
            std::string subName = bank->SubBanks[bank->ActiveSubBankIndex].Name;
            if (g_LipSyncState.SubBankMap.count(subName)) sbIdx = g_LipSyncState.SubBankMap[subName];
        }
        AddedEntryData ae; ae.Type = 1; ae.NamePrefix = prefix; ae.Raw = blob.Raw; ae.Info = blob.Info;
        g_LipSyncState.PendingAdds[sbIdx][newID] = ae;
    }

    bank->FilterText[0] = '\0'; UpdateFilter(*bank); SelectEntry(bank, newIndex);
    g_BankStatus = "Added Dialogue Entry: " + name;
}

inline void CreateNewTextEntry(LoadedBank* bank, int type) {
    if (!bank) return;
    BankEntry newEntry; newEntry.ID = GetNextFreeID(bank); newEntry.Type = type; newEntry.Offset = 0; newEntry.Size = 0;

    newEntry.Name = "NEW_ENTRY_" + std::to_string(newEntry.ID);
    newEntry.FriendlyName = newEntry.Name;

    StagedEntry staged;

    if (type == 0) {
        CTextEntry t; t.Content = L"New Text Content";
        t.Identifier = newEntry.Name;
        staged.Text = std::make_shared<CTextEntry>(t);
    }
    else {
        CTextGroup g;
        staged.TextGroup = std::make_shared<CTextGroup>(g);
    }

    bank->Entries.push_back(newEntry);
    int newIndex = (int)bank->Entries.size() - 1;
    bank->StagedEntries[newIndex] = staged;

    bank->FilterText[0] = '\0'; UpdateFilter(*bank); SelectEntry(bank, newIndex);
    g_BankStatus = "Added and Staged Text Entry ID " + std::to_string(newEntry.ID);
}

inline void CreateNewParticleEntry(LoadedBank* bank) {
    if (!bank) return;
    uint32_t newID = GetNextFreeID(bank);

    BankEntry be;
    be.ID = newID;
    be.Type = 0;
    // Format 1: ALL CAPS for the Bank Entry
    be.Name = "NEWPARTICLE_" + std::to_string(newID);
    be.FriendlyName = be.Name;
    be.Size = 0;
    be.InfoSize = 0;
    be.Offset = 0;
    be.Timestamp = 0;

    CParticleEmitter newEmitter;
    // Format 2: CamelCase for the Emitter Node
    newEmitter.Name = "NewParticle_" + std::to_string(newID);
    newEmitter.Magic = 0x64;

    CParticleSystem sys;
    sys.Name = "System 1";

    auto emitterComp = CreateComponent("CPSCEmitterGeneric");
    if (emitterComp) {
        emitterComp->ClassName = "CPSCEmitterGeneric";
        sys.Components.push_back(emitterComp);
    }

    newEmitter.Systems.push_back(sys);

    bank->Entries.push_back(be);
    int newIndex = (int)bank->Entries.size() - 1;

    StagedEntry staged;
    staged.Particle = std::make_shared<CParticleEmitter>(newEmitter);
    bank->StagedEntries[newIndex] = staged;

    // CRITICAL FIX: Eagerly compile to RAM so SelectEntry doesn't fail and ghost old data!
    bank->ModifiedEntryData[newIndex] = ParticleCompiler::Compile(newEmitter);
    bank->Entries[newIndex].Size = (uint32_t)bank->ModifiedEntryData[newIndex].size();

    bank->FilterText[0] = '\0';
    UpdateFilter(*bank);
    SelectEntry(bank, newIndex);

    g_ActiveParticleEmitter = newEmitter;
    g_BankStatus = "Added and Staged new Particle Emitter.";
}

namespace fs = std::filesystem;

inline void ExportAllShaders(LoadedBank* bank, const std::string& baseDir) {
    if (!bank || bank->Type != EBankType::Shaders || baseDir.empty()) return;

    int originalSubBank = bank->ActiveSubBankIndex;
    int exportCount = 0;

    for (int s = 0; s < (int)bank->SubBanks.size(); s++) {
        LoadSubBankEntries(bank, s);

        std::string currentDir = baseDir + "\\" + bank->SubBanks[s].Name;
        std::error_code ec;
        fs::create_directories(currentDir, ec);

        for (int i = 0; i < (int)bank->Entries.size(); i++) {
            const auto& e = bank->Entries[i];
            if (e.Size == 0 || e.Size > 50000000) continue;

            try {
                std::vector<uint8_t> rawData;
                if (bank->ModifiedEntryData.count(i)) {
                    rawData = bank->ModifiedEntryData[i];
                }
                else {
                    bank->Stream->clear();
                    bank->Stream->seekg(e.Offset, std::ios::beg);
                    rawData.resize(e.Size);
                    bank->Stream->read((char*)rawData.data(), e.Size);
                }

                if (rawData.empty()) continue;

                CShaderParser parser;
                parser.Parse(rawData);

                if (parser.IsParsed && !parser.DecompiledText.empty()) {
                    std::string safeName = e.Name;
                    for (char& c : safeName) {
                        if (c == '/' || c == '\\' || c == ':' || c == '*' || c == '?' || c == '"' || c == '<' || c == '>' || c == '|') {
                            c = '_';
                        }
                    }

                    std::string filePath = currentDir + "\\" + std::to_string(e.ID) + "_" + safeName + ".txt";
                    std::ofstream out(filePath, std::ios::trunc | std::ios::binary);
                    if (out.is_open()) {
                        out << parser.DecompiledText;
                        out.close();
                        exportCount++;
                    }
                }
            }
            catch (...) {}
        }
    }

    // Restore UI state
    if (originalSubBank >= 0 && originalSubBank < (int)bank->SubBanks.size()) {
        LoadSubBankEntries(bank, originalSubBank);
    }

    g_BankStatus = "Exported " + std::to_string(exportCount) + " shaders.";
    g_ShowSuccessPopup = true;
    g_SuccessMessage = "Exported " + std::to_string(exportCount) + " shaders across all sub-banks.";
}

inline void ImportAllShaders(LoadedBank* bank, const std::string& baseDir) {
    if (!bank || bank->Type != EBankType::Shaders || baseDir.empty()) return;

    int originalSubBank = bank->ActiveSubBankIndex;
    int importCount = 0;
    int skipCount = 0;
    bool needsFullReload = false;

    for (int s = 0; s < bank->SubBanks.size(); s++) {
        std::string currentDir = baseDir + "\\" + bank->SubBanks[s].Name;
        if (!fs::exists(currentDir)) continue;

        LoadSubBankEntries(bank, s);

        // Clear maps to prevent cross-contamination between sub-banks
        bank->ModifiedEntryData.clear();
        bank->StagedEntries.clear();

        bool subBankHasChanges = false;

        for (const auto& entry : fs::directory_iterator(currentDir)) {
            if (entry.is_regular_file() && entry.path().extension() == ".txt") {
                std::string filename = entry.path().stem().string();
                size_t underscorePos = filename.find('_');

                if (underscorePos != std::string::npos) {
                    try {
                        uint32_t id = std::stoul(filename.substr(0, underscorePos));

                        int targetIdx = -1;
                        for (int i = 0; i < bank->Entries.size(); i++) {
                            if (bank->Entries[i].ID == id) { targetIdx = i; break; }
                        }

                        if (targetIdx != -1) {
                            std::ifstream in(entry.path(), std::ios::binary);
                            std::string newText((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());

                            std::vector<uint8_t> rawData;
                            bank->Stream->clear();
                            bank->Stream->seekg(bank->Entries[targetIdx].Offset, std::ios::beg);
                            rawData.resize(bank->Entries[targetIdx].Size);
                            bank->Stream->read((char*)rawData.data(), bank->Entries[targetIdx].Size);

                            CShaderParser currentParser;
                            currentParser.Parse(rawData);

                            // Delta Check
                            if (!currentParser.IsParsed || currentParser.DecompiledText != newText) {
                                StagedEntry staged;
                                staged.ShaderCode = std::make_shared<std::string>(newText);
                                bank->StagedEntries[targetIdx] = staged;
                                importCount++;
                                subBankHasChanges = true;
                            }
                            else {
                                skipCount++;
                            }
                        }
                    }
                    catch (...) {}
                }
            }
        }

        if (subBankHasChanges) {
            // Flush and compile immediately to isolate the indices
            FlushStagedEntries(bank);
            BigBankCompiler::Compile(bank);
            needsFullReload = true;
        }
    }

    if (needsFullReload) {
        ReloadBankInPlace(bank);
    }
    else if (originalSubBank >= 0 && originalSubBank < bank->SubBanks.size()) {
        LoadSubBankEntries(bank, originalSubBank);
    }

    g_BankStatus = "Imported " + std::to_string(importCount) + " shaders.";
    g_ShowSuccessPopup = true;
    g_SuccessMessage = "Compiled " + std::to_string(importCount) + " modified shaders to the bank.\nSkipped " + std::to_string(skipCount) + " identical shaders.";
}

inline void DuplicateBankEntry(LoadedBank* bank, int sourceIndex) {
    if (!bank || sourceIndex < 0 || sourceIndex >= bank->Entries.size()) return;

    if (bank->Type == EBankType::Audio) {
        if (bank->LugParserPtr) {
            bank->LugParserPtr->CloneEntry(sourceIndex);
            bank->Entries.clear(); bank->FilteredIndices.clear();
            for (size_t k = 0; k < bank->LugParserPtr->Entries.size(); k++) {
                BankEntry be;
                be.ID = bank->LugParserPtr->Entries[k].SoundID;
                be.Name = bank->LugParserPtr->Entries[k].Name;
                be.FriendlyName = be.Name;
                be.Size = bank->LugParserPtr->Entries[k].Length;
                be.Offset = bank->LugParserPtr->Entries[k].Offset;
                bank->Entries.push_back(be);
                bank->FilteredIndices.push_back((int)k);
            }
            UpdateFilter(*bank);
            g_BankStatus = "Duplicated Script Entry";
            return;
        }
        else if (bank->AudioParser) {
            if (bank->AudioParser->CloneEntry(sourceIndex)) {
                std::string headerName = GetHeaderName(bank->FileName);
                std::map<uint32_t, std::string> friendlyNames = BuildFriendlyNameMap(headerName);
                bank->Entries.clear(); bank->FilteredIndices.clear();
                for (int i = 0; i < bank->AudioParser->Entries.size(); i++) {
                    const auto& ae = bank->AudioParser->Entries[i];
                    BankEntry be; be.ID = ae.SoundID; be.Name = "Sound ID " + std::to_string(ae.SoundID);
                    if (friendlyNames.count(be.ID)) be.FriendlyName = friendlyNames[be.ID]; else be.FriendlyName = be.Name;
                    be.Size = ae.Length; be.Offset = ae.Offset; be.Type = 999;
                    bank->Entries.push_back(be); bank->FilteredIndices.push_back(i);
                }
                UpdateFilter(*bank); g_BankStatus = "Duplicated Audio Entry";
            }
            return;
        }
    }

    BankEntry newEntry = bank->Entries[sourceIndex];
    newEntry.ID = GetNextFreeID(bank);

    std::string prefix = "Dialogue";
    if (bank->Type == EBankType::Dialogue) {
        if (bank->ActiveSubBankIndex >= 0 && bank->ActiveSubBankIndex < bank->SubBanks.size()) {
            prefix = GetPrefixForSubBank(bank->SubBanks[bank->ActiveSubBankIndex].Name);
        }
        newEntry.Name = prefix + "_" + std::to_string(newEntry.ID);
        newEntry.FriendlyName = newEntry.Name;
    }
    else {
        newEntry.Name += "_Copy"; newEntry.FriendlyName += "_Copy";
    }

    newEntry.Offset = 0;

    std::vector<uint8_t> sourceData;
    if (bank->ModifiedEntryData.count(sourceIndex)) sourceData = bank->ModifiedEntryData[sourceIndex];
    else {
        bank->Stream->clear(); bank->Stream->seekg(bank->Entries[sourceIndex].Offset, std::ios::beg);
        sourceData.resize(bank->Entries[sourceIndex].Size); bank->Stream->read((char*)sourceData.data(), bank->Entries[sourceIndex].Size);
    }

    if (bank->Type == EBankType::Text && newEntry.Type == 0) {
        CTextParser p; p.Parse(sourceData, newEntry.Type);
        if (p.IsParsed) {
            p.TextData.Identifier += "_COPY";
            newEntry.Name = p.TextData.Identifier;
            newEntry.FriendlyName = p.TextData.Identifier;
            sourceData = p.Recompile();
        }
    }
    else if (bank->Type == EBankType::Effects) {
        CParticleEmitter tempEmitter;
        CParticleStream pStream(sourceData);
        tempEmitter.Parse(pStream);
        tempEmitter.Name = newEntry.Name;
        sourceData = ParticleCompiler::Compile(tempEmitter);
    }

    newEntry.Size = (uint32_t)sourceData.size();
    bank->Entries.push_back(newEntry);
    int newIndex = (int)bank->Entries.size() - 1;
    bank->ModifiedEntryData[newIndex] = sourceData;

    std::vector<uint8_t> infoData;
    if (bank->SubheaderCache.count(sourceIndex)) {
        infoData = bank->SubheaderCache[sourceIndex];
        bank->SubheaderCache[newIndex] = infoData;
    }

    if (bank->Type == EBankType::Dialogue && EnsureLipSyncLoaded()) {
        int sbIdx = 0;
        if (bank->ActiveSubBankIndex >= 0 && bank->ActiveSubBankIndex < bank->SubBanks.size()) {
            std::string subName = bank->SubBanks[bank->ActiveSubBankIndex].Name;
            if (g_LipSyncState.SubBankMap.count(subName)) sbIdx = g_LipSyncState.SubBankMap[subName];
        }
        AddedEntryData ae; ae.Type = newEntry.Type; ae.NamePrefix = prefix;
        ae.Raw = sourceData; ae.Info = infoData;
        ae.Dependencies = newEntry.Dependencies;
        g_LipSyncState.PendingAdds[sbIdx][newEntry.ID] = ae;
    }

    UpdateFilter(*bank); SelectEntry(bank, newIndex);
    g_BankStatus = "Duplicated Entry ID " + std::to_string(newEntry.ID);
}

inline void DeleteBankEntry(LoadedBank* bank, int index) {
    if (!bank || index < 0 || index >= (int)bank->Entries.size()) return;

    if (bank->Entries.size() <= 1) {
        g_BankStatus = "Cannot delete the last remaining entry.";
        return;
    }

    std::string entryNameToDelete = bank->Entries[index].Name;
    ModPackageTracker::RemoveMark(bank->FileName, entryNameToDelete);

    uint32_t targetID = bank->Entries[index].ID;

    if (bank->Type == EBankType::Audio) {
        if (bank->LugParserPtr) {
            bank->LugParserPtr->DeleteEntry(index);
            bank->Entries.erase(bank->Entries.begin() + index);
            bank->IsDirty = true;
            UpdateFilter(*bank);
            bank->SelectedEntryIndex = -1;
            return;
        }
        else if (bank->AudioParser) {
            bank->AudioParser->DeleteEntry(index);
            bank->Entries.erase(bank->Entries.begin() + index);
            bank->IsDirty = true;
            UpdateFilter(*bank);
            bank->SelectedEntryIndex = -1;
            return;
        }
    }

    if (bank->Type == EBankType::Dialogue) {
        if (EnsureLipSyncLoaded()) {
            int sbIdx = 0;
            if (bank->ActiveSubBankIndex >= 0 && bank->ActiveSubBankIndex < bank->SubBanks.size()) {
                std::string currentName = bank->SubBanks[bank->ActiveSubBankIndex].Name;
                if (g_LipSyncState.SubBankMap.count(currentName)) {
                    sbIdx = g_LipSyncState.SubBankMap[currentName];
                }
            }
            g_LipSyncState.PendingDeletes[sbIdx].insert(targetID);
            if (g_LipSyncState.PendingAdds.count(sbIdx)) {
                g_LipSyncState.PendingAdds[sbIdx].erase(targetID);
            }
        }
    }

    bank->Entries.erase(bank->Entries.begin() + index);
    if (bank->ModifiedEntryData.count(index)) bank->ModifiedEntryData.erase(index);
    if (bank->SubheaderCache.count(index)) bank->SubheaderCache.erase(index);
    if (bank->StagedEntries.count(index)) bank->StagedEntries.erase(index);

    std::map<int, std::vector<uint8_t>> newCache; for (auto& [k, v] : bank->ModifiedEntryData) if (k < index) newCache[k] = v; else if (k > index) newCache[k - 1] = v;
    bank->ModifiedEntryData = newCache;
    std::map<int, std::vector<uint8_t>> newMeta; for (auto& [k, v] : bank->SubheaderCache) if (k < index) newMeta[k] = v; else if (k > index) newMeta[k - 1] = v;
    bank->SubheaderCache = newMeta;
    std::map<int, StagedEntry> newStaged; for (auto& [k, v] : bank->StagedEntries) if (k < index) newStaged[k] = v; else if (k > index) newStaged[k - 1] = v;
    bank->StagedEntries = newStaged;

    bank->IsDirty = true;
    bank->SelectedEntryIndex = -1; UpdateFilter(*bank);
}

inline void FlushStagedEntries(LoadedBank* bank) {
    if (!bank || bank->StagedEntries.empty()) return;

    for (auto& [idx, staged] : bank->StagedEntries) {
        BankEntry& e = bank->Entries[idx];
        std::vector<uint8_t> newBytes;
        std::vector<uint8_t> newInfo;

        if (staged.Anim) {
            newInfo = staged.Anim->Serialize();
            newBytes = AnimCompiler::Compile(*staged.Anim);
            e.InfoSize = (uint32_t)newInfo.size();
        }
        else if (!staged.MeshLODs.empty()) {
            newBytes.clear();
            staged.MeshMeta.LODSizes.clear();

            for (size_t i = 0; i < staged.MeshLODs.size(); i++) {
                auto& lod = staged.MeshLODs[i];
                //lod->AutoCalculateBounds();
                std::vector<uint8_t> lodBytes = MeshCompiler::CompileSingleLOD(*lod);

                // --- I have no idea why I didn't append a ghost LOD to static meshes before and it didn't crash. TO INVESTIGATE! ---
                if ((e.Type == 2 || e.Type == 5 || e.Type == 1 || e.Type == 4) && i == staged.MeshLODs.size() - 1) {
                    C3DMeshContent ghostLOD = *lod;

                    ghostLOD.Materials.clear();
                    ghostLOD.MaterialCount = 0;
                    ghostLOD.Primitives.clear();
                    ghostLOD.PrimitiveCount = 0;
                    ghostLOD.TotalStaticBlocks = 0;
                    ghostLOD.TotalAnimatedBlocks = 0;

                    std::vector<uint8_t> ghostBytes = MeshCompiler::CompileSingleLOD(ghostLOD);

                    staged.MeshMeta.LODSizes.push_back((uint32_t)lodBytes.size());
                    newBytes.insert(newBytes.end(), lodBytes.begin(), lodBytes.end());
                    newBytes.insert(newBytes.end(), ghostBytes.begin(), ghostBytes.end());
                }
                else {
                    staged.MeshMeta.LODSizes.push_back((uint32_t)lodBytes.size());
                    newBytes.insert(newBytes.end(), lodBytes.begin(), lodBytes.end());
                }
            }

            staged.MeshMeta.LODCount = (uint32_t)staged.MeshLODs.size();

            memcpy(staged.MeshMeta.BoundingSphereCenter, staged.MeshLODs[0]->BoundingSphereCenter, 12);
            staged.MeshMeta.BoundingSphereRadius = staged.MeshLODs[0]->BoundingSphereRadius;
            memcpy(staged.MeshMeta.BoundingBoxMin, staged.MeshLODs[0]->BoundingBoxMin, 12);
            memcpy(staged.MeshMeta.BoundingBoxMax, staged.MeshLODs[0]->BoundingBoxMax, 12);

            staged.MeshMeta.TextureIDs.clear();
            for (const auto& mat : staged.MeshLODs[0]->Materials) {
                auto addTex = [&](int id) { if (id > 0 && std::find(staged.MeshMeta.TextureIDs.begin(), staged.MeshMeta.TextureIDs.end(), id) == staged.MeshMeta.TextureIDs.end()) staged.MeshMeta.TextureIDs.push_back(id); };
                addTex(mat.DiffuseMapID); addTex(mat.BumpMapID); addTex(mat.ReflectionMapID); addTex(mat.IlluminationMapID); addTex(mat.DecalID);
            }

            staged.MeshMeta.HasData = true;

            auto serializeMeta = [&](const CMeshEntryMetadata& m) {
                std::vector<uint8_t> d;
                auto W = [&](const void* v, size_t l) { size_t s = d.size(); d.resize(s + l); memcpy(d.data() + s, v, l); };
                W(&m.PhysicsIndex, 4); W(m.BoundingSphereCenter, 12); W(&m.BoundingSphereRadius, 4); W(m.BoundingBoxMin, 12); W(m.BoundingBoxMax, 12);
                W(&m.LODCount, 4); for (uint32_t s : m.LODSizes) W(&s, 4);
                W(&m.SafeBoundingRadius, 4); for (float err : m.LODErrors) W(&err, 4);
                uint32_t tC = (uint32_t)m.TextureIDs.size(); W(&tC, 4); for (int32_t id : m.TextureIDs) W(&id, 4);
                return d;
                };
            newInfo = serializeMeta(staged.MeshMeta);
            e.InfoSize = (uint32_t)newInfo.size();
        }
        else if (staged.Physics) {
            newBytes = MeshCompiler::CompilePhysics(*staged.Physics);

            e.InfoSize = 0;
            newInfo.clear();

            e.Type = TYPE_STATIC_PHYSICS_MESH;
        }
        else if (staged.Texture) {
            TextureBuilder::ImportOptions opts;
            opts.Format = staged.Texture->TargetFormat;
            opts.GenerateMipmaps = true;

            int w = staged.Texture->Header.Width ? staged.Texture->Header.Width : staged.Texture->Header.FrameWidth;
            int h = staged.Texture->Header.Height ? staged.Texture->Header.Height : staged.Texture->Header.FrameHeight;

            newBytes.clear();

            newInfo = bank->SubheaderCache[idx];
            if (newInfo.size() < sizeof(CGraphicHeader)) {
                newInfo.resize(sizeof(CGraphicHeader) + sizeof(CPixelFormatInit));
            }
            CGraphicHeader* headerToPatch = (CGraphicHeader*)newInfo.data();

            headerToPatch->Width = w;
            headerToPatch->Height = h;
            headerToPatch->FrameWidth = w;
            headerToPatch->FrameHeight = h;

            for (size_t i = 0; i < staged.Texture->RawFrames.size(); i++) {
                auto result = TextureBuilder::CompileFromRGBA(staged.Texture->RawFrames[i], w, h, opts);
                if (i == 0) {
                    headerToPatch->MipmapLevels = ((CGraphicHeader*)result.HeaderInfo.data())->MipmapLevels;
                    headerToPatch->FrameDataSize = ((CGraphicHeader*)result.HeaderInfo.data())->FrameDataSize;
                }
                newBytes.insert(newBytes.end(), result.FullData.begin(), result.FullData.end());
            }

            headerToPatch->FrameCount = (uint16_t)staged.Texture->RawFrames.size();
            headerToPatch->MipSize0 = 0;

            switch (opts.Format) {
            case ETextureFormat::DXT1:
            case ETextureFormat::NormalMap_DXT1:
                if (headerToPatch->TransparencyType != 2) headerToPatch->TransparencyType = 0;
                break;
            case ETextureFormat::DXT3: headerToPatch->TransparencyType = 1; break;
            case ETextureFormat::DXT5:
            case ETextureFormat::NormalMap_DXT5: headerToPatch->TransparencyType = 3; break;
            case ETextureFormat::ARGB8888: headerToPatch->TransparencyType = 255; break;
            default: break;
            }

            memcpy(&staged.Texture->Header, headerToPatch, sizeof(CGraphicHeader));

            e.InfoSize = (uint32_t)newInfo.size();

        }
        else if (staged.Text || staged.TextGroup || staged.NarratorList) {
            CTextParser tempParser;
            if (staged.Text) { tempParser.TextData = *staged.Text; tempParser.IsGroup = false; tempParser.IsNarratorList = false; }
            else if (staged.TextGroup) { tempParser.GroupData = *staged.TextGroup; tempParser.IsGroup = true; tempParser.IsNarratorList = false; }
            else if (staged.NarratorList) { tempParser.NarratorStrings = *staged.NarratorList; tempParser.IsGroup = false; tempParser.IsNarratorList = true; }
            newBytes = tempParser.Recompile();
            e.InfoSize = 0;
        }
        else if (staged.LipSync) {
            CLipSyncParser tempParser;
            tempParser.Data = *staged.LipSync;
            newBytes = tempParser.Recompile();
            float duration = tempParser.Data.Duration;
            newInfo.resize(4); memcpy(newInfo.data(), &duration, 4);
            e.InfoSize = 4;

            if (EnsureLipSyncLoaded()) {
                int sbIdx = 0;
                if (bank->ActiveSubBankIndex >= 0 && bank->ActiveSubBankIndex < bank->SubBanks.size()) {
                    std::string subName = bank->SubBanks[bank->ActiveSubBankIndex].Name;
                    if (g_LipSyncState.SubBankMap.count(subName)) sbIdx = g_LipSyncState.SubBankMap[subName];
                }

                std::string prefix = e.Name;
                size_t underscore = prefix.find_last_of('_');
                if (underscore != std::string::npos) prefix = prefix.substr(0, underscore);

                AddedEntryData ae;
                ae.Type = e.Type;
                ae.NamePrefix = prefix;
                ae.Raw = newBytes;
                ae.Info = newInfo;
                ae.Dependencies = e.Dependencies;

                g_LipSyncState.PendingAdds[sbIdx][e.ID] = ae;
            }
        }
        else if (staged.Particle) {
            newBytes = ParticleCompiler::Compile(*staged.Particle);
            e.InfoSize = 0;
        }
        else if (staged.ShaderCode) {
            printf("[Shader] FlushStagedEntries reached for idx %d\n", idx);
            printf("[Shader] Code length: %zu\n", staged.ShaderCode->length());
            printf("[Shader] Code preview: %.50s\n", staged.ShaderCode->c_str());

            std::vector<uint8_t> sourceData;
            if (bank->ModifiedEntryData.count(idx)) {
                sourceData = bank->ModifiedEntryData[idx];
                printf("[Shader] Source from ModifiedEntryData, size: %zu\n", sourceData.size());
            }
            else {
                bank->Stream->clear();
                bank->Stream->seekg(e.Offset, std::ios::beg);
                sourceData.resize(e.Size);
                bank->Stream->read((char*)sourceData.data(), e.Size);
                printf("[Shader] Source from stream, size: %zu\n", sourceData.size());
            }

            std::string compileError;
            std::vector<uint8_t> compiledBytes = ShaderCompiler::Compile(*staged.ShaderCode, sourceData, compileError);

            if (!compiledBytes.empty()) {
                newBytes = compiledBytes;
                e.InfoSize = 0;
            }
            else {
                g_ShaderCompileError = compileError;
                g_ShowShaderErrorPopup = true;
                g_BankStatus = "Shader Compile Error: Check Popup";
                continue;
            }
        }

        if (!newBytes.empty()) {
            bank->ModifiedEntryData[idx] = newBytes;
            e.Size = (uint32_t)newBytes.size();
        }
        if (!newInfo.empty()) {
            bank->SubheaderCache[idx] = newInfo;
        }
    }

    bank->StagedEntries.clear();
}

inline void SaveBigBank(LoadedBank* bank) {

    FlushStagedEntries(bank);

    if (g_ShowShaderErrorPopup) return;

    if (bank->Type == EBankType::Text) {
        if (TextCompiler::CompileTextBank(bank)) {
            SyncBankEnums(bank);
            g_BankStatus = "Text Bank Recompiled.";
            ReloadBankInPlace(bank);

            bool hasLipSyncEdits = !g_LipSyncState.PendingAdds.empty() || !g_LipSyncState.PendingDeletes.empty();
            bool hasRenameCascade = g_TextRenameCascadePending;
            g_TextRenameCascadePending = false;
            bool mediaModified = hasLipSyncEdits || hasRenameCascade;
            std::vector<int> closedAudioTabsForSave;
            for (auto& [key, parser] : g_BackgroundAudioBanks) {
                if (parser->IsLoaded && (parser->IsDirty || !parser->ModifiedCache.empty())) {
                    // Ensure no secondary handle to the same .lut blocks SaveBank's remove/rename
                    if (g_CachedLinkedAudioBank && g_CachedLinkedAudioBank.get() != parser.get()) {
                        g_CachedLinkedAudioBank->Player.Reset();
                        if (g_CachedLinkedAudioBank->Stream.is_open()) g_CachedLinkedAudioBank->Stream.close();
                        g_CachedLinkedAudioBank.reset();
                        g_LinkedMediaCacheDirty = true;
                    }
                    for (int i = 0; i < (int)g_OpenBanks.size(); ++i) {
                        auto& b = g_OpenBanks[i];
                        if (b.Type == EBankType::Audio && b.AudioParser && b.AudioParser.get() != parser.get()) {
                            std::string bLower = b.FileName;
                            std::transform(bLower.begin(), bLower.end(), bLower.begin(), ::tolower);
                            if (bLower == key && b.AudioParser->Stream.is_open()) {
                                b.AudioParser->Player.Reset();
                                b.AudioParser->Stream.close();
                                closedAudioTabsForSave.push_back(i);
                            }
                        }
                    }
                    parser->SaveBank(parser->FileName);
                    parser->ModifiedCache.clear();
                    parser->IsDirty = false;
                }
            }
            if (!mediaModified) {
                for (int idx : closedAudioTabsForSave) {
                    if (idx < (int)g_OpenBanks.size()) {
                        ReloadBankInPlace(&g_OpenBanks[idx]);
                    }
                }
            }

            if (mediaModified) {
                g_BankStatus = "Compiling Linked Media (Cascade)...";

                ResetAudioPlayers();
                std::vector<int> closedBankIndices;

                for (auto& [key, parser] : g_BackgroundAudioBanks) {
                    if (parser->Stream.is_open()) {
                        parser->Stream.close();
                    }
                }

                for (int i = 0; i < (int)g_OpenBanks.size(); ++i) {
                    auto& b = g_OpenBanks[i];
                    if (b.Type == EBankType::Audio && b.AudioParser) {
                        if (b.AudioParser->Stream.is_open()) {
                            b.AudioParser->Stream.close();
                        }
                        closedBankIndices.push_back(i);
                    }
                    else if (b.Type == EBankType::Dialogue) {
                        if (b.Stream && b.Stream->is_open()) {
                            b.Stream->close();
                        }
                        closedBankIndices.push_back(i);
                    }
                }

                if (g_LipSyncState.Stream && g_LipSyncState.Stream->is_open()) {
                    g_LipSyncState.Stream->close();
                }

                for (int i = 0; i < (int)g_DefWorkspace.AllEnums.size(); ++i) {
                    std::string fpLower = g_DefWorkspace.AllEnums[i].FilePath;
                    std::transform(fpLower.begin(), fpLower.end(), fpLower.begin(), ::tolower);
                    if (fpLower.find("dialoguesnds") != std::string::npos || fpLower.find("scriptdialoguesnds") != std::string::npos) {
                        SaveEnumEntryToDisk(i);
                    }
                }

                for (auto& [key, parser] : g_BackgroundAudioBanks) {
                    if (parser->IsLoaded && !parser->ModifiedCache.empty()) {
                        parser->SaveBank(parser->FileName);
                        parser->ModifiedCache.clear();
                    }
                }

                std::string log;
                std::string defsPath = g_AppConfig.GameRootPath + "\\Data\\Defs";
                BinaryParser::CompileSoundBinaries(defsPath, log);

                if (LoadDialogueBankInBackground(true)) {
                    LoadedBank* dialogueTab = nullptr;
                    for (auto& b : g_OpenBanks) {
                        if (b.Type == EBankType::Dialogue && b.FullPath == g_LipSyncState.FilePath) {
                            dialogueTab = &b;
                            break;
                        }
                    }

                    if (hasLipSyncEdits) {
                        if (!g_LipSyncState.Stream) {
                            g_LipSyncState.Stream = std::make_unique<std::fstream>();
                        }

                        if (g_LipSyncState.Stream->is_open()) {
                            g_LipSyncState.Stream->close();
                        }

                        g_LipSyncState.Stream->open(
                            g_LipSyncState.FilePath,
                            std::ios::binary | std::ios::in | std::ios::out
                        );

                        if (g_LipSyncState.Stream->is_open()) {
                            if (LipSyncCompiler::CompileLipSyncFromState(g_LipSyncState)) {
                                g_LipSyncState.PendingAdds.clear();
                                g_LipSyncState.PendingDeletes.clear();
                                g_LipSyncState.CachedSubBankIndex = -1;

                                g_LipSyncState.Stream->close();

                                if (dialogueTab) {
                                    ReloadBankInPlace(dialogueTab);
                                    SyncBankEnums(dialogueTab);
                                }
                                else {
                                    auto tempDlg = CreateBankFromDisk(g_LipSyncState.FilePath);
                                    if (tempDlg) {
                                        SyncBankEnums(tempDlg.get());
                                        if (tempDlg->Stream && tempDlg->Stream->is_open()) tempDlg->Stream->close();
                                    }
                                }
                                g_BankStatus = "Dialogue Bank Compiled Successfully (Cascade)!";
                            }
                            else {
                                g_BankStatus = "Error: Failed to recompile dialogue.big.";
                                g_LipSyncState.Stream->close();
                                if (dialogueTab) ReloadBankInPlace(dialogueTab);
                            }
                        }
                        else {
                            g_BankStatus = "Error: Could not open dialogue.big for writing!";
                        }
                    }
                    else {
                        // Rename-only cascade: reload dialogue.big and sync enums so FriendlyNames & headers refresh
                        if (dialogueTab) {
                            ReloadBankInPlace(dialogueTab);
                            SyncBankEnums(dialogueTab);
                        }
                        else {
                            auto tempDlg = CreateBankFromDisk(g_LipSyncState.FilePath);
                            if (tempDlg) {
                                SyncBankEnums(tempDlg.get());
                                if (tempDlg->Stream && tempDlg->Stream->is_open()) tempDlg->Stream->close();
                            }
                        }
                    }
                }

                for (auto& [key, parser] : g_BackgroundAudioBanks) {
                    parser->Parse(parser->FileName);
                }

                for (int idx : closedBankIndices) {
                    if (idx < g_OpenBanks.size()) {
                        auto& b = g_OpenBanks[idx];
                        if (!(b.Type == EBankType::Dialogue && b.FullPath == g_LipSyncState.FilePath)) {
                            ReloadBankInPlace(&b);
                        }
                    }
                }

                g_LinkedMediaCacheDirty = true;
                g_BankStatus = "Chain Complete!";
            }

            g_ShowSuccessPopup = true;
            g_SuccessMessage = "Text Bank & Linked Media Compiled Successfully!";
        }
        else {
            g_BankStatus = "Text Bank Compilation Failed.";
        }
    }
    else if (bank->Type == EBankType::Dialogue) {
        if (g_LipSyncState.Stream && g_LipSyncState.Stream->is_open()) g_LipSyncState.Stream->close();
        if (bank->Stream && bank->Stream->is_open()) bank->Stream->close();

        g_LipSyncState.FilePath = bank->FullPath;

        if (LoadDialogueBankInBackground(true)) {
            if (!g_LipSyncState.Stream) {
                g_LipSyncState.Stream = std::make_unique<std::fstream>();
            }

            g_LipSyncState.Stream->open(
                g_LipSyncState.FilePath,
                std::ios::binary | std::ios::in | std::ios::out
            );

            if (g_LipSyncState.Stream->is_open()) {
                if (LipSyncCompiler::CompileLipSyncFromState(g_LipSyncState)) {
                    g_LipSyncState.PendingAdds.clear();
                    g_LipSyncState.PendingDeletes.clear();
                    g_LipSyncState.CachedSubBankIndex = -1;
                    g_LipSyncState.Stream->close();
                    ReloadBankInPlace(bank);
                    SyncBankEnums(bank);
                    g_BankStatus = "Dialogue Bank Recompiled Successfully.";
                    g_ShowSuccessPopup = true;
                    g_SuccessMessage = "Dialogue Bank Compiled Successfully!";
                }
            }
            else {
                g_BankStatus = "Error: Could not open dialogue.big for writing!";
                ReloadBankInPlace(bank);
            }
        }
    }
    else if (bank->Type == EBankType::Audio) {
        SaveAudioBank(bank);
    }
    else if (bank->Type == EBankType::Textures || bank->Type == EBankType::Frontend || bank->Type == EBankType::Graphics || bank->Type == EBankType::Effects || bank->Type == EBankType::Fonts || bank->Type == EBankType::Shaders) {
        if (BigBankCompiler::Compile(bank)) {
            ReloadBankInPlace(bank);
            SyncBankEnums(bank);
            g_BankStatus = "Bank Recompiled Successfully.";
            g_ShowSuccessPopup = true;
            g_SuccessMessage = "Bank & Headers Compiled Successfully!";
        }
        else {
            g_BankStatus = "Error: Failed to compile bank.";
        }
    }
}

inline void SaveEntryChanges(LoadedBank* bank) {
    if (!bank || bank->SelectedEntryIndex == -1) return;
    BankEntry& e = bank->Entries[bank->SelectedEntryIndex];
    StagedEntry staged;

    if ((bank->Type == EBankType::Graphics || (bank->Type == EBankType::XboxGraphics && IsGraphicsSubBank(bank))) && (e.Type == 6 || e.Type == 7 || e.Type == 9)) {
        if (g_AnimParser.Data.IsParsed) {
            staged.Anim = std::make_shared<C3DAnimationInfo>(g_AnimParser.Data);
            g_BankStatus = "Animation staged for compilation.";
        }
    }
    else if ((bank->Type == EBankType::Graphics || (bank->Type == EBankType::XboxGraphics && IsGraphicsSubBank(bank))) && e.Type == 3) {
        if (g_BBMParser.IsParsed) {
            staged.Physics = std::make_shared<CBBMParser>(g_BBMParser);
            g_BankStatus = "Physics Mesh staged for compilation.";
        }
    }
    else if ((bank->Type == EBankType::Graphics || (bank->Type == EBankType::XboxGraphics && IsGraphicsSubBank(bank))) && IsSupportedMesh(e.Type)) {
        bool savedBoneCfg = false;
        std::string savedBoneFile;
        std::string boneSaveErr;
        if (g_BoneConfigDirty && g_CurrentBoneConfig.IsLoaded && !g_CurrentBoneConfig.FileName.empty()) {
            if (SaveCurrentBoneConfigFile(&boneSaveErr)) {
                savedBoneCfg = true;
                savedBoneFile = g_CurrentBoneConfig.FileName;
            }
            else {
                g_BankStatus = boneSaveErr.empty() ? "Failed to save .bncfg file." : boneSaveErr;
                return;
            }
        }

        if (g_BoneConfigTabFocused && !g_MeshEntryDirty && !bank->StagedEntries.count(bank->SelectedEntryIndex)) {
            if (savedBoneCfg) {
                g_BankStatus = "Saved bone config: " + savedBoneFile;
            }
            else {
                g_BankStatus = "No bone config changes to save.";
            }
            return;
        }

        if (g_ActiveMeshContent.IsParsed) {
            if (bank->StagedEntries.count(bank->SelectedEntryIndex)) {
                staged = bank->StagedEntries[bank->SelectedEntryIndex];
            }
            else {
                staged.MeshMeta = g_ActiveMeshContent.EntryMeta;
                size_t offset = 0;
                for (uint32_t i = 0; i < staged.MeshMeta.LODCount; i++) {
                    size_t sz = staged.MeshMeta.LODSizes[i];
                    std::vector<uint8_t> slice(sz);
                    if (offset + sz <= bank->CurrentEntryRawData.size()) {
                        memcpy(slice.data(), bank->CurrentEntryRawData.data() + offset, sz);
                    }
                    auto lodMesh = std::make_shared<C3DMeshContent>();
                    lodMesh->ParseEntryMetadata(bank->SubheaderCache[bank->SelectedEntryIndex]);
                    lodMesh->Parse(slice, e.Type);
                    staged.MeshLODs.push_back(lodMesh);
                    offset += sz;
                }
            }
            if (bank->SelectedLOD < staged.MeshLODs.size()) {
                staged.MeshLODs[bank->SelectedLOD] = std::make_shared<C3DMeshContent>(g_ActiveMeshContent);
            }
            g_MeshEntryDirty = false;
            g_BankStatus = savedBoneCfg
                ? ("Mesh LOD staged & saved " + savedBoneFile + ".")
                : "Mesh LOD staged for compilation.";
        }
    }
    else if (bank->Type == EBankType::Textures || bank->Type == EBankType::Frontend || (bank->Type == EBankType::XboxGraphics && IsTextureSubBank(bank))) {
        if (!g_TextureParser.PendingName.empty() && g_TextureParser.PendingName != e.Name) {
            if (!RenameTextureEntry(bank, bank->SelectedEntryIndex, g_TextureParser.PendingName)) {
                g_TextureParser.PendingName = e.Name;
                return;
            }
        }
        if (g_TextureParser.IsParsed) {
            if (bank->StagedEntries.count(bank->SelectedEntryIndex)) {
                // Entry already staged (e.g. by ReplaceTextureFrame/AddTextureFrame).
                // Those functions write directly to StagedEntries — do NOT clobber their work.
                g_BankStatus = "Texture already staged.";
                UpdateFilter(*bank);
                return;
            }
            else {
                auto texInfo = std::make_shared<StagedTextureInfo>();
                texInfo->Header = g_TextureParser.Header;
                texInfo->TargetFormat = g_TextureParser.DecodedFormat;

                uint32_t w = texInfo->Header.Width ? texInfo->Header.Width : texInfo->Header.FrameWidth;
                uint32_t h = texInfo->Header.Height ? texInfo->Header.Height : texInfo->Header.FrameHeight;
                uint32_t frames = (texInfo->Header.FrameCount > 0) ? texInfo->Header.FrameCount : 1;

                for (uint32_t f = 0; f < frames; f++) {
                    const uint8_t* src = g_TextureParser.DecodedPixels.data() + (f * g_TextureParser.TrueFrameStride);
                    texInfo->RawFrames.push_back(TextureUtils::DecompressFrameToRGBA(src, w, h, texInfo->TargetFormat));
                }
                staged.Texture = texInfo;
            }
            g_BankStatus = "Texture staged for compilation.";
        }
    }
    else if (bank->Type == EBankType::Text) {
        if (g_TextParser.IsGroup) {
            staged.TextGroup = std::make_shared<CTextGroup>(g_TextParser.GroupData);
        }
        else if (g_TextParser.IsNarratorList) {
            staged.NarratorList = std::make_shared<std::vector<std::string>>(g_TextParser.NarratorStrings);
        }
        else {
            std::string prevIdentifier = g_OriginalIdentifier;
            g_TextParser.TextData.SpeechBank = EnforceLugExtension(g_TextParser.TextData.SpeechBank);
            if (!prevIdentifier.empty() &&
                prevIdentifier != g_TextParser.TextData.Identifier &&
                !g_TextParser.TextData.SpeechBank.empty()) {
                int32_t oldSoundID = ResolveAudioID(g_TextParser.TextData.SpeechBank, prevIdentifier);
                if (oldSoundID > 0) {
                    UpdateHeaderDefinition(g_TextParser.TextData.SpeechBank, prevIdentifier, g_TextParser.TextData.Identifier);
                    std::string binLog;
                    BinaryParser::CompileSoundBinaries(g_AppConfig.GameRootPath + "\\Data\\Defs", binLog);
                    g_TextRenameCascadePending = true;
                    g_LinkedMediaCacheDirty = true;
                }
            }
            if (!g_TextParser.TextData.SpeechBank.empty()) SaveAssociatedHeader(g_TextParser.TextData.SpeechBank);

            // Preserve existing vanilla TOC entry names when Identifier was empty or differed from e.Name
            // (so editing/linking media on an unvoiced vanilla entry never renames its EGameText enum symbol).
            if (!g_TextParser.TextData.Identifier.empty() &&
                (e.Name.empty() || e.Name.rfind("NEW_ENTRY_", 0) == 0 || e.Name == prevIdentifier)) {
                e.Name = g_TextParser.TextData.Identifier;
                e.FriendlyName = e.Name;
            }
            g_OriginalIdentifier = g_TextParser.TextData.Identifier;

            staged.Text = std::make_shared<CTextEntry>(g_TextParser.TextData);
        }
        g_IsTextDirty = false;
        g_BankStatus = "Text Entry staged for compilation.";
    }
    else if (bank->Type == EBankType::Dialogue && g_LipSyncParser.Data.IsParsed) {
        staged.LipSync = std::make_shared<CLipSyncData>(g_LipSyncParser.Data);
        g_BankStatus = "LipSync Entry staged for compilation.";
    }
    else if (bank->Type == EBankType::Shaders) {
        staged.ShaderCode = std::make_shared<std::string>(g_ShaderTextEditor.GetText());
        g_BankStatus = "Shader assembly staged for compilation.";
    }
    else if (bank->Type == EBankType::Audio && bank->LugParserPtr) {
        bank->LugParserPtr->Entries[bank->SelectedEntryIndex] = g_ActiveAudioEntry;
        
        // --- Not an ideal implementation. I don't care bite me! I don't get paid to do this.

        bank->LugParserPtr->IsDirty = true;
        g_BankStatus = "Audio Metadata staged to RAM.";

        StagedEntry dummy;
        bank->StagedEntries[bank->SelectedEntryIndex] = dummy;

        UpdateFilter(*bank);
        return;
    }
    else if (bank->Type == EBankType::Effects) {
        if (g_ActiveParticleEmitter.Magic != 0) {
            staged.Particle = std::make_shared<CParticleEmitter>(g_ActiveParticleEmitter);

            bank->ModifiedEntryData[bank->SelectedEntryIndex] = ParticleCompiler::Compile(g_ActiveParticleEmitter);
            e.Size = (uint32_t)bank->ModifiedEntryData[bank->SelectedEntryIndex].size();

            g_BankStatus = "Particle Emitter staged for compilation.";
        }
    }
    if (!staged.MeshLODs.empty() || staged.Anim || staged.Physics || staged.Texture || staged.Text || staged.TextGroup || staged.NarratorList || staged.LipSync || staged.ShaderCode || staged.Particle) {
        bank->StagedEntries[bank->SelectedEntryIndex] = staged;
    }

    UpdateFilter(*bank);
}

inline bool ResolveTextEntryLinkedMedia(
    LoadedBank* bank, int entryIdx,
    std::string& outSpeechBank, std::string& outIdentifier, int32_t& outSoundID)
{
    outSpeechBank.clear();
    outIdentifier.clear();
    outSoundID = -1;
    if (!bank || bank->Type != EBankType::Text || entryIdx < 0 || entryIdx >= (int)bank->Entries.size()) return false;
    if (bank->Entries[entryIdx].Type != 0) return false;

    if (bank->StagedEntries.count(entryIdx) && bank->StagedEntries[entryIdx].Text) {
        outSpeechBank = bank->StagedEntries[entryIdx].Text->SpeechBank;
        outIdentifier = bank->StagedEntries[entryIdx].Text->Identifier;
    }
    else if (bank->ModifiedEntryData.count(entryIdx)) {
        CTextParser p;
        if (p.Parse(bank->ModifiedEntryData[entryIdx], 0)) {
            outSpeechBank = p.TextData.SpeechBank;
            outIdentifier = p.TextData.Identifier;
        }
    }
    else if (bank->Stream && bank->Stream->is_open() && bank->Entries[entryIdx].Size > 0) {
        bank->Stream->clear();
        bank->Stream->seekg(bank->Entries[entryIdx].Offset, std::ios::beg);
        std::vector<uint8_t> buf(bank->Entries[entryIdx].Size);
        bank->Stream->read((char*)buf.data(), bank->Entries[entryIdx].Size);
        CTextParser p;
        if (p.Parse(buf, 0)) {
            outSpeechBank = p.TextData.SpeechBank;
            outIdentifier = p.TextData.Identifier;
        }
    }

    if (outIdentifier.empty()) outIdentifier = bank->Entries[entryIdx].Name;
    if (outSpeechBank.empty() || outIdentifier.empty()) return false;

    if (g_DefWorkspace.AllEnums.empty() && !g_AppConfig.GameRootPath.empty()) {
        LoadHeadersFromDir(g_AppConfig.GameRootPath);
    }
    outSoundID = ResolveAudioID(outSpeechBank, outIdentifier);
    return outSoundID > 0;
}

inline void DeleteLinkedMedia(const std::string& speechBankName, const std::string& identifier, bool forceDeleteVanilla) {
    int32_t soundID = ResolveAudioID(speechBankName, identifier);
    if (soundID == -1) {
        g_BankStatus = "Error: Could not resolve Sound ID for deletion.";
        return;
    }

    // When unlinking from the Text Properties '-' button (forceDeleteVanilla == false), preserve vanilla
    // sound/lipsync entries so mod packages stay safe; when deleting a text entry and user explicitly chooses
    // to delete linked media (forceDeleteVanilla == true), remove from *snds.h/.bin, .lut, and dialogue.big.
    if (!forceDeleteVanilla && IsVanillaDialogueSoundID(speechBankName, (uint32_t)soundID)) {
        g_BankStatus = "Unlinked vanilla media from text entry (Sound Bank cleared).";
        return;
    }

    RemoveHeaderDefinition(speechBankName, identifier);
    {
        std::string binLog;
        BinaryParser::CompileSoundBinaries(g_AppConfig.GameRootPath + "\\Data\\Defs", binLog);
    }

    auto audioParser = GetOrLoadAudioBank(speechBankName);

    if (audioParser) {
        int idx = -1;
        for (int i = 0; i < (int)audioParser->Entries.size(); i++) {
            if (audioParser->Entries[i].SoundID == (uint32_t)soundID) {
                idx = i;
                break;
            }
        }

        if (idx != -1) {
            audioParser->DeleteEntry(idx);
            for (auto& b : g_OpenBanks) {
                if (b.Type == EBankType::Audio && b.AudioParser == audioParser) {
                    if (idx < b.Entries.size()) {
                        b.Entries.erase(b.Entries.begin() + idx);
                        if (b.SelectedEntryIndex == idx) b.SelectedEntryIndex = -1;
                        UpdateFilter(b);
                    }
                    break;
                }
            }
        }
    }

    if (LoadDialogueBankInBackground(true)) {
        std::string subName = GetSubBankNameForSpeechBank(speechBankName);
        if (!subName.empty() && g_LipSyncState.SubBankMap.count(subName)) {
            int sbIdx = g_LipSyncState.SubBankMap[subName];
            g_LipSyncState.PendingDeletes[sbIdx].insert((uint32_t)soundID);
            if (g_LipSyncState.PendingAdds.count(sbIdx)) {
                g_LipSyncState.PendingAdds[sbIdx].erase((uint32_t)soundID);
            }
        }
    }

    g_BankStatus = "Linked Media Marked for Deletion (Pending Recompile)...";
}