#pragma once
#include "BankBackend.h" 
#include "TextParser.h"
#include "BinaryParser.h" 
#include "DefBackend.h" 
#include "AudioBackend.h" 
#include "LipSyncProperties.h"
#include <string>
#include <vector>
#include <cstring>
#include <algorithm> 
#include <functional>
#include <regex>
#include <map>
#include <memory>
#include <filesystem>
#include <cmath>

inline CTextParser g_TextParser;
inline bool g_IsTextDirty = false;
inline int g_LastEntryID = -1;
inline void* g_LastBankPtr = nullptr;
inline std::string g_OriginalIdentifier = "";
inline bool g_TextRenameCascadePending = false;
inline std::map<std::string, std::shared_ptr<AudioBankParser>> g_BackgroundAudioBanks;
inline std::shared_ptr<AudioBankParser> g_CachedLinkedAudioBank;
inline bool g_LinkedMediaCacheDirty = true;

inline void ReleaseLinkedMediaAudioCache(const std::string& bankKeyLower = "") {
    if (g_CachedLinkedAudioBank) {
        bool shouldRelease = bankKeyLower.empty();
        if (!shouldRelease) {
            std::string fLower = std::filesystem::path(g_CachedLinkedAudioBank->FileName).filename().string();
            std::transform(fLower.begin(), fLower.end(), fLower.begin(), ::tolower);
            if (fLower == bankKeyLower) shouldRelease = true;
        }
        if (shouldRelease) {
            g_CachedLinkedAudioBank->Player.Reset();
            if (g_CachedLinkedAudioBank->Stream.is_open()) g_CachedLinkedAudioBank->Stream.close();
            g_CachedLinkedAudioBank.reset();
            g_LinkedMediaCacheDirty = true;
        }
    }
    if (bankKeyLower.empty()) {
        for (auto& [k, p] : g_BackgroundAudioBanks) {
            if (p) {
                p->Player.Reset();
                if (p->Stream.is_open()) p->Stream.close();
            }
        }
        g_BackgroundAudioBanks.clear();
        g_LinkedMediaCacheDirty = true;
    }
    else if (g_BackgroundAudioBanks.count(bankKeyLower)) {
        auto& p = g_BackgroundAudioBanks[bankKeyLower];
        if (p) {
            p->Player.Reset();
            if (p->Stream.is_open()) p->Stream.close();
        }
        g_BackgroundAudioBanks.erase(bankKeyLower);
        g_LinkedMediaCacheDirty = true;
    }
}

inline void ResetTextParserState() {
    g_TextParser = CTextParser();
    g_IsTextDirty = false;
    g_LastEntryID = -1;
    g_LastBankPtr = nullptr;
    g_OriginalIdentifier.clear();
    g_TextRenameCascadePending = false;
    g_LinkedMediaCacheDirty = true;
}

inline std::string WStringToString(const std::wstring& wstr) {
    if (wstr.empty()) return std::string();
    int size_needed = WideCharToMultiByte(CP_UTF8, 0, &wstr[0], (int)wstr.size(), NULL, 0, NULL, NULL);
    std::string strTo(size_needed, 0);
    WideCharToMultiByte(CP_UTF8, 0, &wstr[0], (int)wstr.size(), &strTo[0], size_needed, NULL, NULL);
    return strTo;
}

inline std::wstring StringToWString(const std::string& str) {
    if (str.empty()) return std::wstring();
    int size_needed = MultiByteToWideChar(CP_UTF8, 0, &str[0], (int)str.size(), NULL, 0);
    std::wstring wstrTo(size_needed, 0);
    MultiByteToWideChar(CP_UTF8, 0, &str[0], (int)str.size(), &wstrTo[0], size_needed);
    return wstrTo;
}

inline std::string PeekEntryName(LoadedBank* bank, uint32_t id) {
    if (!bank) return "Unknown";
    for (const auto& e : bank->Entries) {
        if (e.ID == id) return e.Name;
    }
    return "Unknown ID";
}

inline std::string EnforceLugExtension(const std::string& bankName) {
    std::string fixed = bankName;
    size_t lastDot = fixed.find_last_of('.');
    if (lastDot != std::string::npos) {
        std::string ext = fixed.substr(lastDot);
        std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
        if (ext == ".lut" || ext == ".bin") {
            fixed = fixed.substr(0, lastDot) + ".lug";
        }
    }
    else if (!fixed.empty()) {
        fixed += ".lug";
    }
    return fixed;
}

static std::string FormatAudioTime(float seconds) {
    int m = (int)seconds / 60;
    int s = (int)seconds % 60;
    int ms = (int)((seconds - (int)seconds) * 100);
    char buf[32];
    snprintf(buf, sizeof(buf), "%02d:%02d.%02d", m, s, ms);
    return std::string(buf);
}

inline std::string GetHeaderName(const std::string& speechBank) {
    std::string stem = speechBank;
    size_t lastDot = stem.find_last_of('.');
    if (lastDot != std::string::npos) stem = stem.substr(0, lastDot);
    std::transform(stem.begin(), stem.end(), stem.begin(), ::tolower);

    if (stem == "dialogue")             return "dialoguesnds.h";
    if (stem == "dialogue2")            return "dialoguesnds2.h";
    if (stem == "scriptdialogue")       return "scriptdialoguesnds.h";
    if (stem == "scriptdialogue2")      return "scriptdialoguesnds2.h";
    return stem + "snds.h";
}

inline std::string GetHeaderForSubBank(const std::string& subBankName) {
    std::string upper = subBankName;
    std::transform(upper.begin(), upper.end(), upper.begin(), ::toupper);

    if (upper.find("LIPSYNC_") == 0) {
        if (upper.find("_MAIN_2") != std::string::npos) return "dialoguesnds2.h";
        if (upper.find("_MAIN") != std::string::npos) return "dialoguesnds.h";
        if (upper.find("_SCRIPT_2") != std::string::npos) return "scriptdialoguesnds2.h";
        if (upper.find("_SCRIPT") != std::string::npos) return "scriptdialoguesnds.h";
    }
    return "";
}

inline int FindHeaderIndex(const std::string& headerName) {
    for (int i = 0; i < (int)g_DefWorkspace.AllEnums.size(); i++) {
        std::string path = g_DefWorkspace.AllEnums[i].FilePath;
        std::string fname = std::filesystem::path(path).filename().string();
        std::transform(fname.begin(), fname.end(), fname.begin(), ::tolower);
        std::string hLower = headerName;
        std::transform(hLower.begin(), hLower.end(), hLower.begin(), ::tolower);
        if (fname == hLower) return i;
    }
    return -1;
}

inline bool IsVanillaDialogueSoundID(const std::string& speechBank, uint32_t soundID) {
    if (soundID == 0) return false;
    std::string stem = speechBank;
    size_t dot = stem.find_last_of('.');
    if (dot != std::string::npos) stem = stem.substr(0, dot);
    std::transform(stem.begin(), stem.end(), stem.begin(), ::tolower);

    if (stem == "dialogue")        return soundID <= 12134;
    if (stem == "dialogue2")       return soundID <= 1;
    if (stem == "scriptdialogue")  return soundID <= 5310;
    if (stem == "scriptdialogue2") return soundID <= 3060;
    return false;
}

inline int32_t ResolveAudioID(const std::string& speechBank, const std::string& identifier) {
    if (speechBank.empty() || identifier.empty()) return -1;
    std::string headerName = GetHeaderName(speechBank);
    int enumIdx = FindHeaderIndex(headerName);
    if (enumIdx == -1) return -1;

    const std::string& content = g_DefWorkspace.AllEnums[enumIdx].FullContent;
    std::string idSafe = identifier;
    std::string idEscaped; idEscaped.reserve(idSafe.size() * 2); for (char ch : idSafe) { if (std::string(".^$|()[]{}*+?\\").find(ch) != std::string::npos) idEscaped.push_back('\\'); idEscaped.push_back(ch); } std::string patternStr = "\\b(SND_|TEXT_SND_)" + idEscaped + "\\s*=\\s*(\\d+)";
    std::regex re(patternStr, std::regex::icase);
    std::smatch match;
    if (std::regex_search(content, match, re)) {
        if (match.size() >= 3) {
            try { return std::stoi(match[2].str()); }
            catch (...) { return -1; }
        }
    }
    return -1;
}

inline std::string EscapeRegexLiteral(const std::string& input) {
    std::string out;
    out.reserve(input.size() * 2);
    for (char ch : input) {
        if (std::string(".^$|()[]{}*+?\\").find(ch) != std::string::npos) out.push_back('\\');
        out.push_back(ch);
    }
    return out;
}

inline std::string ResolveNameFromID(const std::string& headerName, uint32_t id) {
    int enumIdx = FindHeaderIndex(headerName);
    if (enumIdx == -1) return "";

    const std::string& content = g_DefWorkspace.AllEnums[enumIdx].FullContent;
    std::string patternStr = "([A-Za-z0-9_]+)\\s*=\\s*" + std::to_string(id) + "(?:[,\\s}]|$)";
    std::regex re(patternStr);
    std::smatch match;

    if (std::regex_search(content, match, re)) {
        if (match.size() >= 2) {
            return match[1].str();
        }
    }
    return "";
}

inline uint32_t GetMaxIDInHeader(const std::string& speechBank) {
    std::string headerName = GetHeaderName(speechBank);
    int idx = FindHeaderIndex(headerName);
    if (idx == -1) return 0;

    const std::string& content = g_DefWorkspace.AllEnums[idx].FullContent;
    std::regex re("=\\s*(\\d+)");
    std::sregex_iterator next(content.begin(), content.end(), re);
    std::sregex_iterator end;

    uint32_t maxID = 0;
    while (next != end) {
        std::smatch match = *next;
        try {
            uint32_t val = std::stoul(match[1].str());
            if (val > maxID && val < 999999) maxID = val;
        }
        catch (...) {}
        next++;
    }
    return maxID;
}

inline uint32_t GetNextIDFromHeader(const std::string& speechBank) {
    uint32_t maxID = GetMaxIDInHeader(speechBank);
    return (maxID > 0) ? maxID + 1 : 20000;
}

inline uint32_t GetMaxIDInDialogueSubBank(const std::string& speechBank) {
    std::string stem = speechBank;
    size_t ld = stem.find_last_of('.');
    if (ld != std::string::npos) stem = stem.substr(0, ld);
    std::transform(stem.begin(), stem.end(), stem.begin(), ::tolower);

    std::string targetSuffix;
    if (stem == "dialogue") targetSuffix = "_MAIN";
    else if (stem == "dialogue2") targetSuffix = "_MAIN_2";
    else if (stem == "scriptdialogue") targetSuffix = "_SCRIPT";
    else if (stem == "scriptdialogue2") targetSuffix = "_SCRIPT_2";
    else if (stem == "guilddialogue") targetSuffix = "_GUILD";
    else if (stem == "creaturedialogue") targetSuffix = "_CREATURE";
    if (targetSuffix.empty()) return 0;

    auto matchesSuffix = [&](const std::string& name) -> bool {
        std::string up = name;
        std::transform(up.begin(), up.end(), up.begin(), ::toupper);
        return up.size() >= targetSuffix.size() &&
            up.compare(up.size() - targetSuffix.size(), targetSuffix.size(), targetSuffix) == 0;
    };

    uint32_t maxID = 0;

    // 1. Check pending in-memory adds in g_LipSyncState
    for (int s = 0; s < (int)g_LipSyncState.SubBanks.size(); ++s) {
        if (matchesSuffix(g_LipSyncState.SubBanks[s].Name)) {
            if (g_LipSyncState.PendingAdds.count(s)) {
                for (const auto& [id, _] : g_LipSyncState.PendingAdds[s]) {
                    if (id > maxID && id < 999999) maxID = id;
                }
            }
            break;
        }
    }

    // 2. Read the live on-disk dialogue.big subbank TOC directly (read-only, does not disturb g_OpenBanks)
    std::string dlgPath;
    for (const auto& b : g_OpenBanks) {
        if (b.Type == EBankType::Dialogue && !b.FullPath.empty() && std::filesystem::exists(b.FullPath)) {
            dlgPath = b.FullPath;
            break;
        }
    }
    if (dlgPath.empty()) {
        const char* langs[] = { "English", "French", "Italian", "Chinese", "German", "Korean", "Japanese", "Spanish" };
        for (const char* l : langs) {
            std::string p = g_AppConfig.GameRootPath + "\\Data\\Lang\\" + std::string(l) + "\\dialogue.big";
            if (std::filesystem::exists(p)) { dlgPath = p; break; }
        }
    }
    if (dlgPath.empty()) return maxID;

    std::ifstream in(dlgPath, std::ios::binary);
    if (!in.is_open()) return maxID;

    struct DlgHdr { char m[4]; uint32_t v; uint32_t fOff; uint32_t fSz; } hdr{};
    in.read((char*)&hdr, sizeof(hdr));
    if (!in.good() || strncmp(hdr.m, "BIGB", 4) != 0) return maxID;

    in.seekg(hdr.fOff, std::ios::beg);
    uint32_t bankCount = 0;
    in.read((char*)&bankCount, 4);
    if (!in.good() || bankCount > 256) return maxID;

    for (uint32_t i = 0; i < bankCount; ++i) {
        std::string sbName;
        std::getline(in, sbName, '\0');
        uint32_t ver = 0, eCount = 0, off = 0, sz = 0, align = 0;
        in.read((char*)&ver, 4);
        in.read((char*)&eCount, 4);
        in.read((char*)&off, 4);
        in.read((char*)&sz, 4);
        in.read((char*)&align, 4);
        if (!in.good()) break;

        if (matchesSuffix(sbName)) {
            in.seekg(off, std::ios::beg);
            uint32_t numTypes = 0;
            in.read((char*)&numTypes, 4);
            if (numTypes == 42) in.seekg(-4, std::ios::cur);
            else if (numTypes < 1000) in.seekg((std::streamoff)numTypes * 8, std::ios::cur);
            else in.seekg(-4, std::ios::cur);

            for (uint32_t e = 0; e < eCount && in.good(); ++e) {
                uint32_t magic = 0, id = 0, type = 0, eSz = 0, eOff = 0, crc = 0;
                in.read((char*)&magic, 4);
                in.read((char*)&id, 4);
                in.read((char*)&type, 4);
                in.read((char*)&eSz, 4);
                in.read((char*)&eOff, 4);
                in.read((char*)&crc, 4);
                if (!in.good()) break;
                if (id > maxID && id < 999999) maxID = id;

                uint32_t nameLen = 0;
                in.read((char*)&nameLen, 4);
                if (nameLen > 0 && nameLen < 4096) in.seekg(nameLen, std::ios::cur);
                in.seekg(4, std::ios::cur); // timestamp
                uint32_t depCount = 0;
                in.read((char*)&depCount, 4);
                if (!in.good() || depCount > 64) break;
                for (uint32_t d = 0; d < depCount && in.good(); ++d) {
                    uint32_t dLen = 0;
                    in.read((char*)&dLen, 4);
                    if (dLen > 0 && dLen < 4096) in.seekg(dLen, std::ios::cur);
                }
                uint32_t infoSize = 0;
                in.read((char*)&infoSize, 4);
                if (infoSize > 0 && infoSize < 1048576) in.seekg(infoSize, std::ios::cur);
            }
            break;
        }
    }
    return maxID;
}

inline std::shared_ptr<AudioBankParser> GetOrLoadAudioBank(const std::string& bankName) {
    std::string searchKey = bankName;
    std::transform(searchKey.begin(), searchKey.end(), searchKey.begin(), ::tolower);

    size_t lugPos = searchKey.find(".lug");
    if (lugPos != std::string::npos) searchKey.replace(lugPos, 4, ".lut");
    else if (searchKey.find(".") == std::string::npos) searchKey += ".lut";

    for (auto& b : g_OpenBanks) {
        if (b.Type == EBankType::Audio && b.AudioParser) {
            std::string bName = b.FileName;
            std::transform(bName.begin(), bName.end(), bName.begin(), ::tolower);
            if (bName == searchKey) {
                g_BackgroundAudioBanks[searchKey] = b.AudioParser;
                return b.AudioParser;
            }
        }
    }

    if (g_BackgroundAudioBanks.count(searchKey)) return g_BackgroundAudioBanks[searchKey];

    const char* langs[] = { "English", "French", "Italian", "Chinese", "German", "Korean", "Japanese", "Spanish" };
    for (const char* l : langs) {
        std::string path = g_AppConfig.GameRootPath + "\\Data\\Lang\\" + std::string(l) + "\\" + searchKey;
        if (std::filesystem::exists(path)) {
            auto parser = std::make_shared<AudioBankParser>();
            if (parser->Parse(path)) {
                g_BackgroundAudioBanks[searchKey] = parser;
                return parser;
            }
        }
    }
    return nullptr;
}

inline uint32_t GetMaxIDInAudioBank(std::shared_ptr<AudioBankParser> bank) {
    uint32_t maxID = 0;
    if (!bank) return 0;
    for (const auto& e : bank->Entries) {
        if (e.SoundID > maxID) maxID = e.SoundID;
    }
    return maxID;
}

// 3-way synchronized SoundID allocator: guarantees the allocated ID is strictly free
// across *snds.h, the .lut audio bank, and the matching dialogue.big lipsync subbank.
inline uint32_t GetNextSyncedSoundID(const std::string& speechBank, std::shared_ptr<AudioBankParser> audioBank = nullptr) {
    uint32_t maxID = GetMaxIDInHeader(speechBank);
    if (!audioBank) audioBank = GetOrLoadAudioBank(speechBank);
    if (audioBank) {
        uint32_t lutMax = GetMaxIDInAudioBank(audioBank);
        if (lutMax > maxID) maxID = lutMax;
    }
    uint32_t dlgMax = GetMaxIDInDialogueSubBank(speechBank);
    if (dlgMax > maxID) maxID = dlgMax;
    return (maxID > 0) ? (maxID + 1) : 20000;
}

inline void InjectHeaderDefinition(int enumIdx, const std::string& entryName, uint32_t id) {
    if (enumIdx < 0 || enumIdx >= (int)g_DefWorkspace.AllEnums.size()) return;
    auto& entry = g_DefWorkspace.AllEnums[enumIdx];

    // If the symbol already exists (case-insensitively), update its ID in place instead of creating a duplicate
    std::string symEsc = EscapeRegexLiteral(entryName);
    std::regex existingRe("\\b" + symEsc + "\\s*=\\s*\\d+", std::regex::icase);
    if (std::regex_search(entry.FullContent, existingRe)) {
        entry.FullContent = std::regex_replace(entry.FullContent, existingRe, entryName + " = " + std::to_string(id));
        if (!g_DefWorkspace.ShowDefsMode && g_DefWorkspace.SelectedEnumIndex == enumIdx) {
            g_DefWorkspace.Editor.SetText(entry.FullContent);
            g_DefWorkspace.OriginalContent = entry.FullContent;
        }
        return;
    }

    size_t closing = entry.FullContent.rfind("};");
    if (closing != std::string::npos) {
        std::string indent = "\t";
        std::string lineEnding = (entry.FullContent.find("\r\n") != std::string::npos) ? "\r\n" : "\n";
        size_t pos = closing;
        while (pos > 0) {
            size_t lineStart = entry.FullContent.rfind('\n', pos - 1);
            size_t start = (lineStart == std::string::npos) ? 0 : lineStart + 1;
            std::string line = entry.FullContent.substr(start, pos - start);
            size_t firstNonWs = line.find_first_not_of(" \t\r\n");
            if (firstNonWs != std::string::npos && line[firstNonWs] != '{') {
                indent = line.substr(0, firstNonWs);
                break;
            }
            if (lineStart == std::string::npos) break;
            pos = lineStart;
        }
        std::string prefix = (closing > 0 && entry.FullContent[closing - 1] != '\n') ? lineEnding : "";
        std::string insertion = prefix + indent + entryName + " = " + std::to_string(id) + "," + lineEnding;
        entry.FullContent.insert(closing, insertion);

        if (!g_DefWorkspace.ShowDefsMode && g_DefWorkspace.SelectedEnumIndex == enumIdx) {
            g_DefWorkspace.Editor.SetText(entry.FullContent);
            g_DefWorkspace.OriginalContent = entry.FullContent;
        }
    }
}

inline void UpdateHeaderDefinition(const std::string& speechBank, const std::string& oldID, const std::string& newID) {
    if (speechBank.empty() || oldID.empty() || newID.empty()) return;

    std::string headerName = GetHeaderName(speechBank);
    int idx = FindHeaderIndex(headerName);
    if (idx == -1) return;

    auto& entry = g_DefWorkspace.AllEnums[idx];

    std::string newUpper = newID;
    std::transform(newUpper.begin(), newUpper.end(), newUpper.begin(), ::toupper);

    std::string patternStr = "\\b(SND_|TEXT_SND_)" + EscapeRegexLiteral(oldID) + "(\\s*=\\s*\\d+)";
    std::regex re(patternStr, std::regex::icase);
    std::string replacement = "$1" + newUpper + "$2";
    std::string newContent = std::regex_replace(entry.FullContent, re, replacement);

    if (newContent != entry.FullContent) {
        entry.FullContent = newContent;
        SaveEnumEntryToDisk(idx);
    }
}

inline void SaveAssociatedHeader(const std::string& speechBank) {
    std::string hName = GetHeaderName(speechBank);
    int hIdx = FindHeaderIndex(hName);
    if (hIdx != -1) {
        SaveEnumEntryToDisk(hIdx);
    }
}

inline void RemoveHeaderDefinition(const std::string& speechBank, const std::string& identifier) {
    if (speechBank.empty() || identifier.empty()) return;

    std::string headerName = GetHeaderName(speechBank);
    int idx = FindHeaderIndex(headerName);
    if (idx == -1) return;

    auto& entry = g_DefWorkspace.AllEnums[idx];

    std::string patternStr = "[ \\t]*\\b(SND_|TEXT_SND_)" + EscapeRegexLiteral(identifier) + "\\s*=\\s*\\d+,?\\r?\\n?";
    std::regex re(patternStr, std::regex::icase);

    std::string newContent = std::regex_replace(entry.FullContent, re, "");

    if (newContent != entry.FullContent) {
        entry.FullContent = newContent;
        SaveEnumEntryToDisk(idx);
    }
}