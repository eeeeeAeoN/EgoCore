#pragma once
#include <string>
#include <vector>
#include <filesystem>
#include <fstream>
#include <algorithm>
#include <regex>
#include <set>
#include <atomic>
#include <mutex>
#include <windows.h>
#include <shellapi.h>
#include "ModManagerCompiler.h"
#include "BankEditor.h"
#include "CompilerBackend.h"
#include "TngMerger.h"
#include "WldMerger.h"
#include "GtgMerger.h"
#include "WADBackend.h"
#include "egostb/stb_compiler.hpp"

namespace fs = std::filesystem;

inline int g_LaunchState = 0;
inline bool g_LaunchAfterInstall = true;
inline bool g_PendingModInstallComplete = false;
inline bool g_ResetModIniCache = false;
inline bool g_ShowFallbackLaunchPopup = false;

// --- Launch (ProcessModsAndLaunch) background state ---
// Patching banks, merging defs, and restoring/backing up files can take a
// noticeable moment on disk. This runs on a worker thread so the "Launching
// Fable" popup can keep animating instead of freezing the UI.
inline std::atomic<bool> g_IsProcessingLaunch = false;
inline std::mutex g_LaunchStatusMutex;
inline std::string g_LaunchStatus = "Preparing to launch Fable...";

inline void SetLaunchStatus(const std::string& status) {
    std::lock_guard<std::mutex> lock(g_LaunchStatusMutex);
    g_LaunchStatus = status;
}

inline std::string GetLaunchStatus() {
    std::lock_guard<std::mutex> lock(g_LaunchStatusMutex);
    return g_LaunchStatus;
}

class ModManagerBackend {
public:
    static inline std::vector<ModEntry> g_LoadedMods;
    static inline bool g_PendingDllOrConfigChanges = false;
    static inline bool g_PendingModOrderChanges = false;
    static inline std::map<std::string, std::string> g_PendingIniWrites;

    static bool HasPendingModChanges() {
        return g_AppConfig.ModSystemDirty ||
               g_AppConfig.DefSystemDirty ||
               g_AppConfig.TngSystemDirty ||
               g_AppConfig.FSESystemDirty ||
               g_PendingDllOrConfigChanges ||
               g_PendingModOrderChanges ||
               !g_PendingIniWrites.empty();
    }

    static void CommitStagedChanges() {
        // Flush any staged mod .ini config edits to disk
        for (const auto& [iniPath, content] : g_PendingIniWrites) {
            std::ofstream file(iniPath, std::ios::binary | std::ios::trunc);
            if (file.is_open()) {
                file << content;
                file.close();
            }
        }
        g_PendingIniWrites.clear();

        if (!g_LoadedMods.empty()) {
            SaveLoadOrder();
            UpdateGlobalModsIni();
        }

        g_PendingDllOrConfigChanges = false;
        g_PendingModOrderChanges = false;
    }

    static void DiscardPendingChanges() {
        g_PendingIniWrites.clear();
        g_PendingDllOrConfigChanges = false;
        g_PendingModOrderChanges = false;
        g_ResetModIniCache = true;

        g_AppConfig.ModSystemDirty = false;
        g_AppConfig.DefSystemDirty = false;
        g_AppConfig.TngSystemDirty = false;
        g_AppConfig.FSESystemDirty = false;
        SaveConfig();

        // Reload last committed mod order & enabled states from disk
        InitializeAndLoad();
    }

    static bool FileContainsEnumFadeDistances(const std::string& filePath) {
        try {
            std::ifstream file(filePath, std::ios::binary);
            if (!file.is_open()) return false;
            std::string content((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
            file.close();

            if (content.find("EFadeDistances") == std::string::npos) {
                return false;
            }

            std::string masked = CreateCommentMaskedString(content);
            std::regex enumRegex(R"(\benum\s+(?:class\s+|struct\s+)?EFadeDistances\b)");
            return std::regex_search(masked, enumRegex);
        }
        catch (...) {
            return false;
        }
    }

    static std::string FindModSTBConfigFile(const std::string& modFolderPath) {
        if (modFolderPath.empty() || modFolderPath == g_AppConfig.GameRootPath) return "";
        std::vector<std::string> candidates = {
            modFolderPath + "\\Data\\Levels",
            modFolderPath + "\\Levels",
            modFolderPath
        };
        for (const auto& dir : candidates) {
            if (!fs::exists(dir)) continue;
            try {
                for (const auto& entry : fs::directory_iterator(dir)) {
                    if (!entry.is_regular_file()) continue;
                    std::string fname = entry.path().filename().string();
                    std::string lower = fname;
                    std::transform(lower.begin(), lower.end(), lower.begin(), ::tolower);
                    if (lower == "stbconfig.ini") {
                        return entry.path().string();
                    }
                }
            } catch (...) {}
        }
        return "";
    }

    static bool ModHasTerrainFadeIni(const ModEntry& mod) {
        if (mod.IsCoreMod || mod.ModFolderPath.empty() || mod.ModFolderPath == g_AppConfig.GameRootPath) return false;
        std::string iniPath = mod.ModFolderPath + "\\" + mod.Name + ".ini";
        if (!fs::exists(iniPath)) return false;

        std::ifstream file(iniPath);
        if (!file.is_open()) return false;

        std::string line;
        std::string section;
        while (std::getline(file, line)) {
            std::string t = line;
            t.erase(0, t.find_first_not_of(" \t\r\n"));
            while (!t.empty() && (t.back() == ' ' || t.back() == '\t' || t.back() == '\r' || t.back() == '\n')) t.pop_back();
            if (t.empty() || t[0] == ';' || t[0] == '#') continue;
            if (t.front() == '[' && t.back() == ']') {
                section = t.substr(1, t.size() - 2);
                std::transform(section.begin(), section.end(), section.begin(), ::tolower);
                continue;
            }
            if (section != "terrain") continue;
            size_t eq = t.find('=');
            if (eq == std::string::npos) continue;
            std::string key = t.substr(0, eq);
            while (!key.empty() && (key.back() == ' ' || key.back() == '\t')) key.pop_back();
            std::transform(key.begin(), key.end(), key.begin(), ::tolower);
            if (key == "foregroundfadeend") {
                std::string val = t.substr(eq + 1);
                val.erase(0, val.find_first_not_of(" \t"));
                try {
                    if (std::stof(val) > 64.0f) return true;
                } catch (...) {}
            }
        }
        return false;
    }

    static bool ModContainsEnumFadeDistances(const ModEntry& mod) {
        if (mod.IsCoreMod || mod.ModFolderPath.empty() || mod.ModFolderPath == g_AppConfig.GameRootPath) return false;
        try {
            for (const auto& file : fs::recursive_directory_iterator(mod.ModFolderPath)) {
                if (!file.is_regular_file()) continue;
                std::string ext = file.path().extension().string();
                std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
                if (ext == ".def" || ext == ".tpl" || ext == ".h" || ext == ".txt") {
                    if (FileContainsEnumFadeDistances(file.path().string())) {
                        return true;
                    }
                }
            }
        }
        catch (...) {}
        return false;
    }

    static void InitializeAndLoad() {
        g_LoadedMods.clear();
        std::string modsDir = g_AppConfig.GameRootPath + "\\Mods";

        if (!fs::exists(modsDir)) fs::create_directories(modsDir);

        std::vector<std::pair<std::string, bool>>& savedOrder = g_SavedModOrder;

        std::vector<ModEntry> discoveredMods;

        if (fs::exists(g_AppConfig.GameRootPath + "\\FableScriptExtender.dll")) {
            ModEntry fse;
            fse.Name = "FableScriptExtender";
            fse.Description = "Core Script Extender for Fable. Required for advanced DLL mods to function.";
            fse.HasDll = true;
            fse.IsCoreMod = true;
            fse.ModFolderPath = g_AppConfig.GameRootPath;
            fse.SettingsIniPath = fse.ModFolderPath + "\\FableScriptExtender.ini";
            if (fs::exists(fse.SettingsIniPath)) LoadModSettings(fse);
            discoveredMods.push_back(fse);
        }

        for (const auto& entry : fs::directory_iterator(modsDir)) {
            if (entry.is_directory()) {
                ModEntry mod;
                mod.Name = entry.path().filename().string();
                mod.ModFolderPath = entry.path().string();

                std::string infoPath = mod.ModFolderPath + "\\" + mod.Name + "_Info.txt";
                if (fs::exists(infoPath)) {
                    std::ifstream infoFile(infoPath);
                    std::string content((std::istreambuf_iterator<char>(infoFile)), std::istreambuf_iterator<char>());
                    mod.Description = content;
                }
                else {
                    mod.Description = "No description provided.";
                }

                mod.HasDll = fs::exists(mod.ModFolderPath + "\\" + mod.Name + ".dll");

                // Reset flags before deep scan
                mod.IsAssetMod = false;
                mod.IsDefMod = false;
                mod.IsTngMod = false;
                mod.IsFSEMod = false;
                mod.HasFadeDistances = false;

                if (mod.HasDll && ModHasTerrainFadeIni(mod)) {
                    mod.HasFadeDistances = true;
                    mod.IsTngMod = true;
                }

                // FSE detection: simple folder check (must have "FSE" directory)
                if (fs::exists(mod.ModFolderPath + "\\FSE") && fs::is_directory(mod.ModFolderPath + "\\FSE")) {
                    mod.IsFSEMod = true;
                }

                try {
                    for (const auto& file : fs::recursive_directory_iterator(mod.ModFolderPath)) {
                        if (file.is_regular_file()) {
                            std::string ext = file.path().extension().string();
                            std::string filename = file.path().filename().string();
                            std::string relPath = file.path().string().substr(mod.ModFolderPath.length());

                            std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
                            std::transform(filename.begin(), filename.end(), filename.begin(), ::tolower);

                            std::string lowerRelPath = relPath;
                            std::transform(lowerRelPath.begin(), lowerRelPath.end(), lowerRelPath.begin(), ::tolower);

                            // Asset Mod Condition (Binary Banks)
                            if (ext == ".resource") {
                                mod.IsAssetMod = true;
                            }

                            // Def Mod Condition
                            if (ext == ".def" || ext == ".tpl" ||
                                filename.find("sound_animation_events") != std::string::npos ||
                                filename.find("game_animation_events") != std::string::npos) {
                                mod.IsDefMod = true;
                            }

                            // Tng / Level Mod Condition
                            if (ext == ".tng" || ext == ".wld" || ext == ".gtg" || ext == ".lev") {
                                mod.IsTngMod = true;
                            }

                            // EFadeDistances trigger condition: Mod contains enum EFadeDistances to be patched into the real game
                            if ((ext == ".def" || ext == ".tpl" || ext == ".h" || ext == ".txt") && FileContainsEnumFadeDistances(file.path().string())) {
                                mod.HasFadeDistances = true;
                                mod.IsTngMod = true; // Mark as world mod as well
                                mod.IsDefMod = true;
                            }

                            // STBconfig.ini trigger condition: Mod contains custom STB compilation parameters
                            std::string lowerFname = filename;
                            std::transform(lowerFname.begin(), lowerFname.end(), lowerFname.begin(), ::tolower);
                            if (lowerFname == "stbconfig.ini") {
                                mod.HasSTBConfig = true;
                                mod.IsTngMod = true;
                            }

                            // Loose Asset Mod Condition
                            if (!mod.IsAssetMod) {
                                if (filename == "stbconfig.ini" || filename == "config.ini" ||
                                    filename == "_info.txt" || filename.ends_with("_info.txt") ||
                                    ext == ".tmp") {
                                    // Skip mod metadata and build configs
                                }
                                else if (lowerRelPath.find("\\data\\bones\\") != std::string::npos ||
                                    lowerRelPath.find("\\data\\enginecache\\") != std::string::npos ||
                                    (lowerRelPath.find("\\data\\levels\\") != std::string::npos &&
                                     ext != ".tng" && ext != ".wld" && ext != ".gtg" && ext != ".lev" && ext != ".stb" && ext != ".ism") ||
                                    lowerRelPath.find("\\data\\lightingtable\\") != std::string::npos ||
                                    lowerRelPath.find("\\data\\video\\") != std::string::npos ||
                                    lowerRelPath.find("\\data\\tattoos\\") != std::string::npos) {
                                    mod.IsAssetMod = true;
                                }
                                else if (lowerRelPath.find("\\data\\misc\\") != std::string::npos &&
                                    lowerRelPath.find("\\data\\misc\\pc\\") == std::string::npos) {
                                    if (filename != "game_animation_events.txt" && filename != "sound_animation_events.txt" &&
                                        filename != "game_animation_events.bin" && filename != "sound_animation_events.bin" &&
                                        filename != "stars.dat") {
                                        mod.IsAssetMod = true;
                                    }
                                }
                                else if (lowerRelPath.find("\\data\\sound\\") != std::string::npos) {
                                    if (ext != ".lug" && ext != ".met") mod.IsAssetMod = true;
                                }
                                else if (lowerRelPath.find("\\") == lowerRelPath.find_last_of("\\")) {
                                    if (filename == "user.ini" || filename == "userst.ini" ||
                                        filename == "dbug.ini" || filename == "dbust.ini") {
                                        mod.IsAssetMod = true;
                                    }
                                }
                            }

                            // Optimization: Break early only if all three are found
                            if (mod.IsAssetMod && mod.IsDefMod && mod.IsTngMod && mod.HasFadeDistances && mod.HasSTBConfig) {
                                break;
                            }
                        }
                    }
                }
                catch (...) {}

                mod.SettingsIniPath = mod.ModFolderPath + "\\" + mod.Name + ".ini";
                if (fs::exists(mod.SettingsIniPath)) LoadModSettings(mod);

                discoveredMods.push_back(mod);
            }
        }

        SyncWithGlobalModsIni(discoveredMods);

        for (const auto& savedMod : savedOrder) {
            auto it = std::find_if(discoveredMods.begin(), discoveredMods.end(), [&](const ModEntry& m) { return m.Name == savedMod.first; });
            if (it != discoveredMods.end()) {
                if (!it->HasDll && !it->IsCoreMod) {
                    it->IsEnabled = savedMod.second;
                }
                g_LoadedMods.push_back(*it);
                discoveredMods.erase(it);
            }
        }
        for (const auto& newMod : discoveredMods) g_LoadedMods.push_back(newMod);
    }

    static void SyncWithGlobalModsIni(std::vector<ModEntry>& modsList) {
        std::string modsIniPath = g_AppConfig.GameRootPath + "\\Mods.ini";
        if (!fs::exists(modsIniPath)) return;

        std::ifstream file(modsIniPath);
        std::string line;
        while (std::getline(file, line)) {
            size_t first = line.find_first_not_of(" \t");
            if (first != std::string::npos && line[first] == ';') continue;

            size_t eq = line.find('=');
            if (eq != std::string::npos) {
                std::string key = line.substr(0, eq);
                std::string val = line.substr(eq + 1);

                if (key == "FableScriptExtender.dll") {
                    for (auto& m : modsList) if (m.IsCoreMod) m.IsEnabled = (val.find('1') != std::string::npos);
                    continue;
                }

                size_t slash = key.find('\\');
                if (slash != std::string::npos) {
                    std::string modName = key.substr(0, slash);
                    for (auto& m : modsList) {
                        if (m.Name == modName && !m.IsCoreMod) m.IsEnabled = (val.find('1') != std::string::npos);
                    }
                }
            }
        }
    }

    static void UpdateGlobalModsIni() {
        std::string modsIniPath = g_AppConfig.GameRootPath + "\\Mods.ini";
        std::vector<std::string> newIniLines;
        bool inMods = false;
        bool sectionFound = false;

        if (fs::exists(modsIniPath)) {
            std::ifstream in(modsIniPath);
            std::string line;
            while (std::getline(in, line)) {
                std::string trimmed = line;
                trimmed.erase(0, trimmed.find_first_not_of(" \t\r\n"));

                if (trimmed.find("[Mods]") == 0) {
                    inMods = true; sectionFound = true;
                    newIniLines.push_back(line); continue;
                }
                if (inMods && !trimmed.empty() && trimmed[0] == '[') inMods = false;
                if (inMods) {
                    if (!trimmed.empty() && trimmed[0] == ';') { newIniLines.push_back(line); continue; }
                    if (trimmed.find(".dll") != std::string::npos) continue;
                }
                newIniLines.push_back(line);
            }
        }

        if (!sectionFound) newIniLines.push_back("[Mods]");

        auto it = std::find_if(newIniLines.begin(), newIniLines.end(), [](const std::string& s) { return s.find("[Mods]") != std::string::npos; });
        if (it != newIniLines.end()) {
            std::vector<std::string> injectLines;
            for (const auto& mod : g_LoadedMods) {
                if (mod.HasDll) {
                    if (mod.IsCoreMod) injectLines.push_back("FableScriptExtender.dll=" + std::string(mod.IsEnabled ? "1" : "0"));
                    else injectLines.push_back(mod.Name + "\\" + mod.Name + ".dll=" + (mod.IsEnabled ? "1" : "0"));
                }
            }
            newIniLines.insert(it + 1, injectLines.begin(), injectLines.end());
        }

        std::ofstream out(modsIniPath);
        for (const auto& l : newIniLines) out << l << "\n";
    }

    static void LoadModSettings(ModEntry& mod) {
        mod.SettingsLines.clear();
        std::ifstream file(mod.SettingsIniPath);
        std::string line;
        while (std::getline(file, line)) {
            IniLine il;
            il.Raw = line;
            size_t first = line.find_first_not_of(" \t\r\n");
            if (first != std::string::npos && line[first] != ';' && line[first] != '[') {
                size_t eqPos = line.find('=');
                if (eqPos != std::string::npos) {
                    il.IsKeyValue = true;
                    il.Key = line.substr(first, eqPos - first);
                    il.Value = line.substr(eqPos + 1);
                    il.Key.erase(il.Key.find_last_not_of(" \t\r\n") + 1);
                    il.Value.erase(0, il.Value.find_first_not_of(" \t\r\n"));
                    il.Value.erase(il.Value.find_last_not_of(" \t\r\n") + 1);
                }
            }
            mod.SettingsLines.push_back(il);
        }
    }

    static void SaveModSettings(const ModEntry& mod) {
        if (mod.SettingsIniPath.empty()) return;
        std::ofstream file(mod.SettingsIniPath);
        for (const auto& il : mod.SettingsLines) {
            if (il.IsKeyValue) file << il.Key << "=" << il.Value << "\n";
            else file << il.Raw << "\n";
        }
    }

    static void SaveLoadOrder() {
        g_SavedModOrder.clear();
        for (const auto& mod : g_LoadedMods)
            g_SavedModOrder.push_back({ mod.Name, mod.IsEnabled });
        SaveConfig();
    }

    static void DeleteMod(int index) {
        if (index < 0 || index >= g_LoadedMods.size()) return;
        if (g_LoadedMods[index].IsCoreMod) return;

        bool wasAsset = g_LoadedMods[index].IsAssetMod;
        bool wasDef = g_LoadedMods[index].IsDefMod;
        bool wasTng = g_LoadedMods[index].IsTngMod;
        bool wasFSE = g_LoadedMods[index].IsFSEMod;

        bool wasDll = g_LoadedMods[index].HasDll;
        std::string iniPath = g_LoadedMods[index].SettingsIniPath;
        if (!iniPath.empty()) g_PendingIniWrites.erase(iniPath);

        std::string path = g_LoadedMods[index].ModFolderPath;
        try { if (fs::exists(path)) fs::remove_all(path); }
        catch (...) {}

        g_LoadedMods.erase(g_LoadedMods.begin() + index);

        if (wasDll) g_PendingDllOrConfigChanges = true;
        g_PendingModOrderChanges = true;
        if (wasAsset) g_AppConfig.ModSystemDirty = true;
        if (wasDef) g_AppConfig.DefSystemDirty = true;
        if (wasTng) g_AppConfig.TngSystemDirty = true;
        if (wasFSE) g_AppConfig.FSESystemDirty = true;
    }

    static void MergeDefFile(const std::string& modFile, const std::string& targetFile) {
        std::ifstream tIn(targetFile, std::ios::binary); std::string tContent((std::istreambuf_iterator<char>(tIn)), std::istreambuf_iterator<char>()); tIn.close();
        std::ifstream mIn(modFile, std::ios::binary); std::string mContent((std::istreambuf_iterator<char>(mIn)), std::istreambuf_iterator<char>()); mIn.close();

        std::string maskedTContent = CreateCommentMaskedString(tContent);
        std::string maskedMContent = CreateCommentMaskedString(mContent);

        size_t mCursor = 0;
        while (true) {
            // Catches both "#definition" and "#definition_template"
            size_t defStart = maskedMContent.find("#definition", mCursor);
            if (defStart == std::string::npos) break;

            size_t defEnd = maskedMContent.find("#end_definition", defStart);
            if (defEnd == std::string::npos) break;
            defEnd += 15;

            std::string modBlock = mContent.substr(defStart, defEnd - defStart);
            std::string headerLine = mContent.substr(defStart, mContent.find('\n', defStart) - defStart);

            headerLine.erase(std::remove(headerLine.begin(), headerLine.end(), '\r'), headerLine.end());

            std::stringstream ss(headerLine);
            std::string dummy, type, name;
            ss >> dummy >> type >> name;

            if (!type.empty() && !name.empty()) {
                std::regex defRegex(
                    "#definition(?:_template)?[ \\t]+" + type + "[ \\t]+" + name + "[ \\t\\r\\n]"
                );

                std::smatch defMatch;
                bool found = std::regex_search(maskedTContent, defMatch, defRegex);

                if (found) {
                    size_t tStart = (size_t)defMatch.position();
                    size_t tEnd = maskedTContent.find("#end_definition", tStart);
                    if (tEnd != std::string::npos) {
                        tContent.replace(tStart, (tEnd + 15) - tStart, modBlock);
                        maskedTContent = CreateCommentMaskedString(tContent);
                    }
                }
                else {
                    tContent += "\n\n" + modBlock;
                    maskedTContent = CreateCommentMaskedString(tContent);
                }
            }
            mCursor = defEnd;
        }

        // --- Merge enum blocks (full block replacement for .def enums) ---
        std::regex enumRegex(R"(enum\s+(\w+)\s*\{[\s\S]*?\};)");
        auto mEnumBegin = std::sregex_iterator(maskedMContent.begin(), maskedMContent.end(), enumRegex);
        auto mEnumEnd = std::sregex_iterator();

        for (auto it = mEnumBegin; it != mEnumEnd; ++it) {
            std::string enumName = (*it)[1].str();
            size_t modEnumStart = it->position();
            size_t modEnumLen = it->length();

            // Use original (unmasked) content so comments inside the enum are preserved
            std::string modEnumBlock = mContent.substr(modEnumStart, modEnumLen);

            // Search target for an enum with the same name
            std::regex targetEnumRegex("enum\\s+" + enumName + "\\s*\\{[\\s\\S]*?\\};");
            std::smatch tMatch;

            if (std::regex_search(maskedTContent, tMatch, targetEnumRegex)) {
                // Replace the entire enum block in the target
                tContent.replace(tMatch.position(), tMatch.length(), modEnumBlock);
                maskedTContent = CreateCommentMaskedString(tContent);
            }
            else {
                // New enum: insert before the first #definition, or append at end
                size_t insertPos = maskedTContent.find("#definition");
                if (insertPos != std::string::npos) {
                    tContent.insert(insertPos, modEnumBlock + "\n\n");
                }
                else {
                    tContent += "\n\n" + modEnumBlock;
                }
                maskedTContent = CreateCommentMaskedString(tContent);
            }
        }

        std::ofstream out(targetFile, std::ios::binary | std::ios::trunc); out << tContent;
    }

    static void MergeHeaderFile(const std::string& modFile, const std::string& targetFile) {
        std::ifstream tIn(targetFile, std::ios::binary); std::string tContent((std::istreambuf_iterator<char>(tIn)), std::istreambuf_iterator<char>()); tIn.close();
        std::ifstream mIn(modFile, std::ios::binary); std::string mContent((std::istreambuf_iterator<char>(mIn)), std::istreambuf_iterator<char>()); mIn.close();

        std::string maskedTContent = CreateCommentMaskedString(tContent);
        std::string maskedMContent = CreateCommentMaskedString(mContent);

        std::regex enumRegex(R"(enum\s+(\w+)\s*\{([\s\S]*?)\};)");
        std::regex wordRegex(R"(([A-Za-z0-9_]+))");

        auto mBegin = std::sregex_iterator(maskedMContent.begin(), maskedMContent.end(), enumRegex);
        auto mEnd = std::sregex_iterator();

        for (auto it = mBegin; it != mEnd; ++it) {
            std::string enumName = (*it)[1].str();

            size_t bodyStart = mContent.find('{', it->position()) + 1;
            size_t bodyEnd = mContent.find('}', bodyStart);
            std::string mBodyOriginal = mContent.substr(bodyStart, bodyEnd - bodyStart);

            std::regex targetEnumRegex("enum\\s+" + enumName + "\\s*\\{([\\s\\S]*?)\\};");
            std::smatch tMatch;

            if (std::regex_search(maskedTContent, tMatch, targetEnumRegex)) {
                size_t tBodyStart = tContent.find('{', tMatch.position()) + 1;
                size_t tBodyEnd = tContent.find('}', tBodyStart);
                std::string tBodyMasked = tMatch[1].str();

                std::set<std::string> existingMembers;
                std::sregex_iterator tWordBegin(tBodyMasked.begin(), tBodyMasked.end(), wordRegex);
                for (auto wit = tWordBegin; wit != mEnd; ++wit) existingMembers.insert((*wit)[1].str());

                std::stringstream ss(mBodyOriginal); std::string line; std::string toAppend = "";
                while (std::getline(ss, line)) {
                    std::string maskedLine = CreateCommentMaskedString(line);
                    std::smatch lineMatch;

                    if (std::regex_search(maskedLine, lineMatch, wordRegex)) {
                        std::string word = lineMatch[1].str();
                        if (word != "force_dword" && word != "FORCE_DWORD") {
                            if (existingMembers.find(word) == existingMembers.end()) {

                                uint32_t finalID = 0;
                                bool useLiveID = false;

                                std::string upperWord = word;
                                std::transform(upperWord.begin(), upperWord.end(), upperWord.begin(), ::toupper);

                                if (g_LiveBankIDs.count(word)) {
                                    finalID = g_LiveBankIDs[word];
                                    useLiveID = true;
                                }
                                else if (g_LiveBankIDs.count(upperWord)) {
                                    finalID = g_LiveBankIDs[upperWord];
                                    useLiveID = true;
                                }

                                if (useLiveID) {
                                    // Override the modder's text with the true dynamic ID
                                    toAppend += "    " + word + " = " + std::to_string(finalID) + ",\n";
                                }
                                else {
                                    // Fallback for non-bank enums (like animation events)
                                    line.erase(std::remove(line.begin(), line.end(), '\r'), line.end());
                                    toAppend += "    " + line + "\n";
                                }

                                existingMembers.insert(word);
                            }
                        }
                    }
                }
                if (!toAppend.empty()) {
                    tContent.insert(tBodyEnd, toAppend);
                    maskedTContent = CreateCommentMaskedString(tContent);
                }
            }
            else {
                size_t enumStart = it->position();
                size_t enumLength = it->length();
                tContent += "\n" + mContent.substr(enumStart, enumLength) + "\n";
                maskedTContent = CreateCommentMaskedString(tContent);
            }
        }
        std::ofstream out(targetFile, std::ios::binary | std::ios::trunc);
        out << tContent;
        out.close();
    }

    static void MergeEventFile(const std::string& modFile, const std::string& targetFile) {
        std::ifstream tIn(targetFile, std::ios::binary); std::string tContent((std::istreambuf_iterator<char>(tIn)), std::istreambuf_iterator<char>()); tIn.close();
        std::ifstream mIn(modFile, std::ios::binary); std::string mContent((std::istreambuf_iterator<char>(mIn)), std::istreambuf_iterator<char>()); mIn.close();

        size_t mCursor = 0;
        while (true) {
            size_t evStart = mContent.find("BEGIN_EVENTS:", mCursor);
            if (evStart == std::string::npos) break;
            size_t evEnd = mContent.find("END_EVENTS", evStart);
            if (evEnd == std::string::npos) break;
            evEnd += 10;

            std::string modBlock = mContent.substr(evStart, evEnd - evStart);
            std::string headerLine = mContent.substr(evStart, mContent.find('\n', evStart) - evStart);

            std::string name = headerLine.substr(13);
            name.erase(0, name.find_first_not_of(" \t\r")); name.erase(name.find_last_not_of(" \t\r") + 1);

            if (!name.empty()) {
                std::string searchStr = "BEGIN_EVENTS: " + name;

                size_t tStart = 0;
                bool found = false;
                while ((tStart = tContent.find(searchStr, tStart)) != std::string::npos) {
                    size_t nextIdx = tStart + searchStr.length();
                    if (nextIdx >= tContent.length() || std::isspace((unsigned char)tContent[nextIdx])) {
                        found = true;
                        break;
                    }
                    tStart += searchStr.length();
                }

                if (found) {
                    size_t tEnd = tContent.find("END_EVENTS", tStart);
                    if (tEnd != std::string::npos) {
                        tContent.replace(tStart, (tEnd + 10) - tStart, modBlock);
                    }
                }
                else {
                    size_t insertPos = tContent.rfind("END_ANIMATION_EVENTS");
                    if (insertPos != std::string::npos) tContent.insert(insertPos, modBlock + "\n\n");
                    else tContent += "\n" + modBlock;
                }
            }
            mCursor = evEnd;
        }
        std::ofstream out(targetFile, std::ios::binary | std::ios::trunc); out << tContent;
    }

    // ========================================================================
    //  FSE MOD INSTALLATION HELPERS
    // ========================================================================

    struct ModParsedQuest {
        std::string Name;
        std::string File;
        std::vector<FSEEntity> Entities;
    };

    // Robust parser for a mod's quests.lua
    static std::vector<ModParsedQuest> ParseModQuestsLua(const std::string& filePath) {
        std::vector<ModParsedQuest> result;
        if (!fs::exists(filePath)) return result;

        std::ifstream file(filePath);
        if (!file.is_open()) return result;

        std::string line;
        ModParsedQuest currentQuest;
        bool inQuest = false;
        bool inEntities = false;

        std::regex questStartRegex(R"(([a-zA-Z0-9_]+)\s*=\s*\{)");
        std::regex propNameRegex(R"(name\s*=\s*["']([^"']+)["'])");
        std::regex propFileRegex(R"(file\s*=\s*["']([^"']+)["'])");
        std::regex entityScriptsStartRegex(R"(entity_scripts\s*=\s*\{)");
        std::regex entityBlockRegex(R"(\{([^}]+)\})");

        while (std::getline(file, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();

            // Strip Lua comments (-- ...)
            size_t commentPos = line.find("--");
            if (commentPos != std::string::npos) {
                line = line.substr(0, commentPos);
            }

            std::string trimmed = line;
            trimmed.erase(0, trimmed.find_first_not_of(" \t"));
            trimmed.erase(trimmed.find_last_not_of(" \t") + 1);
            if (trimmed.empty()) continue;

            if (!inQuest) {
                if (trimmed.find("Quests") != std::string::npos && trimmed.find('=') != std::string::npos) continue;
                std::smatch match;
                if (std::regex_search(line, match, questStartRegex)) {
                    inQuest = true;
                    inEntities = false;
                    currentQuest = ModParsedQuest();
                    currentQuest.Name = match[1].str();
                }
            }
            else if (!inEntities) {
                if (trimmed == "}," || trimmed == "}" || trimmed.find('}') == 0) {
                    if (!currentQuest.Name.empty()) {
                        result.push_back(currentQuest);
                    }
                    inQuest = false;
                    continue;
                }

                std::smatch match;
                if (std::regex_search(line, match, propNameRegex)) {
                    currentQuest.Name = match[1].str();
                }
                if (std::regex_search(line, match, propFileRegex)) {
                    currentQuest.File = match[1].str();
                }
                if (std::regex_search(line, match, entityScriptsStartRegex)) {
                    // Check if closing brace is on the same line (e.g. entity_scripts = {})
                    size_t bracePos = match.position(0) + match.length(0) - 1;
                    int depth = 0;
                    size_t closeBracePos = std::string::npos;
                    for (size_t pos = bracePos; pos < line.size(); ++pos) {
                        if (line[pos] == '{') depth++;
                        else if (line[pos] == '}') {
                            depth--;
                            if (depth == 0) {
                                closeBracePos = pos;
                                break;
                            }
                        }
                    }
                    if (closeBracePos != std::string::npos) {
                        std::string inside = line.substr(bracePos + 1, closeBracePos - bracePos - 1);
                        std::sregex_iterator it(inside.begin(), inside.end(), entityBlockRegex);
                        std::sregex_iterator end;
                        for (; it != end; ++it) {
                            std::string entContent = (*it)[1].str();
                            std::smatch eNameMatch, eFileMatch;
                            if (std::regex_search(entContent, eNameMatch, propNameRegex) &&
                                std::regex_search(entContent, eFileMatch, propFileRegex)) {
                                FSEEntity ent;
                                ent.Name = eNameMatch[1].str();
                                ent.File = eFileMatch[1].str();
                                ent.ID = 0;
                                currentQuest.Entities.push_back(ent);
                            }
                        }
                    }
                    else {
                        inEntities = true;
                    }
                }
            }
            else { // inEntities == true
                if (trimmed == "}" || trimmed == "},") {
                    inEntities = false;
                }
                else {
                    static const std::regex keyedEntRegex(R"(([a-zA-Z0-9_]+)\s*=\s*\{([^}]+)\})");
                    std::smatch km;
                    if (std::regex_search(line, km, keyedEntRegex)) {
                        std::string entContent = km[2].str();
                        std::smatch eNameMatch, eFileMatch;
                        FSEEntity ent;
                        ent.Name = km[1].str();
                        if (std::regex_search(entContent, eNameMatch, propNameRegex)) ent.Name = eNameMatch[1].str();
                        if (std::regex_search(entContent, eFileMatch, propFileRegex)) {
                            ent.File = eFileMatch[1].str();
                            ent.ID = 0;
                            currentQuest.Entities.push_back(ent);
                        }
                    }
                    else {
                        std::sregex_iterator it(line.begin(), line.end(), entityBlockRegex);
                        std::sregex_iterator end;
                        for (; it != end; ++it) {
                            std::string entContent = (*it)[1].str();
                            std::smatch eNameMatch, eFileMatch;
                            if (std::regex_search(entContent, eNameMatch, propNameRegex) &&
                                std::regex_search(entContent, eFileMatch, propFileRegex)) {
                                FSEEntity ent;
                                ent.Name = eNameMatch[1].str();
                                ent.File = eFileMatch[1].str();
                                ent.ID = 0;
                                currentQuest.Entities.push_back(ent);
                            }
                        }
                    }
                }
            }
        }

        if (inQuest && !currentQuest.Name.empty()) {
            result.push_back(currentQuest);
        }

        return result;
    }

    // Merge parsed quests from a mod into the workspace quests.
    // Higher-priority mods run first in forward pass, so claimedQuestNames prevents lower-priority overrides.
    static void PatchQuestsLua(const ModEntry& mod, std::set<std::string>& claimedQuestNames) {
        std::string modQuestsFile = mod.ModFolderPath + "\\FSE\\quests.lua";
        if (!fs::exists(modQuestsFile)) return;

        auto modQuests = ParseModQuestsLua(modQuestsFile);

        for (const auto& mq : modQuests) {
            // Never overwrite FSE_Master
            if (mq.Name == "FSE_Master" || mq.Name == "Q_SunnyvaleMaster") continue;

            // If a higher-priority mod already claimed this quest name, skip it
            if (claimedQuestNames.count(mq.Name)) continue;
            claimedQuestNames.insert(mq.Name);

            // Check if quest already exists in the workspace (e.g. vanilla quest like MazeResearch)
            bool found = false;
            for (auto& existing : g_FSEWorkspace.Quests) {
                if (existing.Name == mq.Name) {
                    existing.File = mq.File;
                    existing.Entities = mq.Entities;
                    found = true;
                    break;
                }
            }

            if (!found) {
                FSEQuest newQuest;
                newQuest.Name = mq.Name;
                newQuest.File = mq.File;
                newQuest.ID = 0;
                newQuest.Entities = mq.Entities;
                g_FSEWorkspace.Quests.push_back(newQuest);
            }
        }
    }

    // Reassign all quest and entity IDs according to specifications:
    // FSE_Master = 1000.
    // Quest IDs start at 1001, sequential.
    // Entity IDs start at 1, sequential across all quests.
    static void FinalizeQuestsLuaIDsAndSave() {
        int nextQuestID = 1001;
        int nextEntityID = 1;
        for (auto& q : g_FSEWorkspace.Quests) {
            if (q.Key == "FSE_Master" || q.Name == "FSE_Master" || q.IsMaster) {
                q.ID = 1000;
            } else {
                q.ID = nextQuestID++;
            }
            for (auto& e : q.Entities) {
                e.ID = nextEntityID++;
            }
        }
        SaveQuestsLua();
    }

    // Track deployed script folders for clean restoration
    static inline std::set<std::string> g_DeployedFSEScriptFolders;

    // Copy script folders from [Mod]/FSE into [Fable]/FSE.
    // Called in reverse priority order (lowest first, highest overwrites).
    static void DeployFSEScriptFolders(const ModEntry& mod) {
        std::string modFSEPath = mod.ModFolderPath + "\\FSE";
        std::string gameFSEPath = g_AppConfig.GameRootPath + "\\FSE";

        if (!fs::exists(modFSEPath)) return;

        for (const auto& entry : fs::directory_iterator(modFSEPath)) {
            if (!entry.is_directory()) continue;

            std::string folderName = entry.path().filename().string();
            if (folderName == "Master") continue; // Safeguard vanilla Master folder

            g_DeployedFSEScriptFolders.insert(folderName);

            // Record in persistent manifest file inside [Fable]/FSE/
            std::string manifestPath = gameFSEPath + "\\.egocore_deployed_folders.txt";
            try {
                std::ofstream mf(manifestPath, std::ios::app);
                if (mf.is_open()) {
                    mf << folderName << "\n";
                }
            }
            catch (...) {}

            std::string targetDir = gameFSEPath + "\\" + folderName;
            try {
                fs::copy(entry.path(), targetDir, fs::copy_options::recursive | fs::copy_options::overwrite_existing);
            }
            catch (...) {}
        }
    }

    // Patch text files (FinalAlbion.qst from FSE.qst, user.ini from FSEuser.ini).
    // Supports [Delete] and [Add] sections.
    static void PatchTextFile(const std::string& patchFilePath, const std::string& targetFilePath) {
        if (!fs::exists(patchFilePath) || !fs::exists(targetFilePath)) return;

        std::vector<std::string> deleteLines;
        std::vector<std::string> addLines;

        {
            std::ifstream patchFile(patchFilePath);
            std::string line;
            enum { None, Delete, Add } section = None;
            bool firstLine = true;

            while (std::getline(patchFile, line)) {
                if (firstLine) {
                    firstLine = false;
                    if (line.size() >= 3 &&
                        (unsigned char)line[0] == 0xEF &&
                        (unsigned char)line[1] == 0xBB &&
                        (unsigned char)line[2] == 0xBF) {
                        line = line.substr(3);
                    }
                }
                if (!line.empty() && line.back() == '\r') line.pop_back();

                std::string trimmed = line;
                trimmed.erase(0, trimmed.find_first_not_of(" \t"));
                trimmed.erase(trimmed.find_last_not_of(" \t") + 1);

                std::string lowerTrimmed = trimmed;
                std::transform(lowerTrimmed.begin(), lowerTrimmed.end(), lowerTrimmed.begin(), ::tolower);

                if (lowerTrimmed == "[delete]") { section = Delete; continue; }
                if (lowerTrimmed == "[add]") { section = Add; continue; }
                if (trimmed.empty()) continue;

                if (section == Delete) deleteLines.push_back(trimmed);
                else if (section == Add) addLines.push_back(line);
            }
        }

        // Read target file lines
        std::vector<std::string> targetLines;
        {
            std::ifstream targetFile(targetFilePath);
            std::string line;
            bool firstLine = true;
            while (std::getline(targetFile, line)) {
                if (firstLine) {
                    firstLine = false;
                    if (line.size() >= 3 &&
                        (unsigned char)line[0] == 0xEF &&
                        (unsigned char)line[1] == 0xBB &&
                        (unsigned char)line[2] == 0xBF) {
                        line = line.substr(3);
                    }
                }
                if (!line.empty() && line.back() == '\r') line.pop_back();
                targetLines.push_back(line);
            }
        }

        // Helper to normalize whitespace and optional trailing semicolon
        auto normalizeLine = [](const std::string& str) -> std::string {
            std::string res;
            bool inSpace = false;
            size_t start = str.find_first_not_of(" \t");
            if (start == std::string::npos) return "";
            size_t end = str.find_last_not_of(" \t");
            for (size_t i = start; i <= end; ++i) {
                char c = str[i];
                if (c == ' ' || c == '\t') {
                    if (!inSpace) { res += ' '; inSpace = true; }
                } else {
                    res += c;
                    inSpace = false;
                }
            }
            if (!res.empty() && res.back() == ';') res.pop_back();
            res.erase(res.find_last_not_of(" \t") + 1);
            return res;
        };

        // Apply deletions
        if (!deleteLines.empty()) {
            std::vector<std::string> filteredLines;
            for (const auto& tLine : targetLines) {
                std::string trimmedTarget = tLine;
                trimmedTarget.erase(0, trimmedTarget.find_first_not_of(" \t"));
                trimmedTarget.erase(trimmedTarget.find_last_not_of(" \t") + 1);
                std::string normTarget = normalizeLine(tLine);

                bool shouldDelete = false;
                for (const auto& dLine : deleteLines) {
                    if (trimmedTarget == dLine || normTarget == normalizeLine(dLine)) {
                        shouldDelete = true;
                        break;
                    }
                }
                if (!shouldDelete) filteredLines.push_back(tLine);
            }
            targetLines = filteredLines;
        }

        // Append [Add] lines (avoid exact duplicates)
        for (const auto& aLine : addLines) {
            std::string trimmedAdd = aLine;
            trimmedAdd.erase(0, trimmedAdd.find_first_not_of(" \t"));
            trimmedAdd.erase(trimmedAdd.find_last_not_of(" \t") + 1);
            if (trimmedAdd.empty()) continue;

            bool alreadyExists = false;
            for (const auto& existing : targetLines) {
                std::string trimmedExist = existing;
                trimmedExist.erase(0, trimmedExist.find_first_not_of(" \t"));
                trimmedExist.erase(trimmedExist.find_last_not_of(" \t") + 1);
                if (trimmedExist == trimmedAdd) {
                    alreadyExists = true;
                    break;
                }
            }
            if (!alreadyExists) {
                targetLines.push_back(aLine);
            }
        }

        // Write back with CRLF line endings
        std::ofstream out(targetFilePath, std::ios::trunc | std::ios::binary);
        for (const auto& l : targetLines) {
            out << l << "\r\n";
        }
    }

    // Backup the three files affected by FSE mods:
    //   [Fable]/FSE/quests.lua  ->  quests.lua.tmp
    //   [Fable]/Data/Levels/FinalAlbion.qst  ->  FinalAlbion.qst.tmp
    //   [Fable]/user.ini  ->  user.ini.tmp
    static void BackupFSEFiles() {
        auto backupOne = [](const std::string& path) {
            if (!fs::exists(path)) return;
            std::string tmpPath = path + ".tmp";
            if (!fs::exists(tmpPath)) {
                try { fs::copy_file(path, tmpPath); }
                catch (...) {}
            }
        };

        backupOne(g_AppConfig.GameRootPath + "\\FSE\\quests.lua");
        backupOne(g_AppConfig.GameRootPath + "\\Data\\Levels\\FinalAlbion.qst");
        backupOne(g_AppConfig.GameRootPath + "\\user.ini");
    }

    // Restore the three FSE-affected files from .tmp backups, and delete
    // any script folders that were deployed by FSE mods.
    static void RestoreFSEFiles() {
        auto restoreOne = [](const std::string& path) {
            std::string tmpPath = path + ".tmp";
            if (!fs::exists(tmpPath)) return;
            try {
                if (fs::exists(path)) fs::remove(path);
                fs::copy_file(tmpPath, path);
                fs::remove(tmpPath);
            }
            catch (...) {}
        };

        restoreOne(g_AppConfig.GameRootPath + "\\FSE\\quests.lua");
        restoreOne(g_AppConfig.GameRootPath + "\\Data\\Levels\\FinalAlbion.qst");
        restoreOne(g_AppConfig.GameRootPath + "\\user.ini");

        // Delete deployed script folders from [Fable]/FSE/
        std::string gameFSEPath = g_AppConfig.GameRootPath + "\\FSE";
        std::string manifestPath = gameFSEPath + "\\.egocore_deployed_folders.txt";

        std::set<std::string> foldersToDelete = g_DeployedFSEScriptFolders;

        if (fs::exists(manifestPath)) {
            std::ifstream mf(manifestPath);
            std::string folder;
            while (std::getline(mf, folder)) {
                if (!folder.empty() && folder.back() == '\r') folder.pop_back();
                if (!folder.empty()) foldersToDelete.insert(folder);
            }
            mf.close();
            try { fs::remove(manifestPath); } catch (...) {}
        }

        for (const auto& mod : g_LoadedMods) {
            if (!mod.IsFSEMod) continue;
            std::string modFSEPath = mod.ModFolderPath + "\\FSE";
            if (fs::exists(modFSEPath)) {
                for (const auto& entry : fs::directory_iterator(modFSEPath)) {
                    if (entry.is_directory()) foldersToDelete.insert(entry.path().filename().string());
                }
            }
        }

        for (const auto& folderName : foldersToDelete) {
            if (folderName == "Master") continue; // Never delete vanilla Master folder
            std::string deployedPath = gameFSEPath + "\\" + folderName;
            try {
                if (fs::exists(deployedPath)) fs::remove_all(deployedPath);
            }
            catch (...) {}
        }
        g_DeployedFSEScriptFolders.clear();
    }

    static void ProcessModsAndLaunch() {
        ProcessMods(true);
    }

    static void ProcessMods(bool launchAfter) {
        SetLaunchStatus("Reading mod load order...");

        // Only load from disk if g_LoadedMods has not been populated in this session yet
        // (so unsaved staged toggles/order in Mod Manager are preserved before committing).
        if (g_LoadedMods.empty()) {
            ModManagerBackend::InitializeAndLoad();
        }

        // Commit staged DLLs (Mods.ini), mod .ini configs, and load order now
        if (HasPendingModChanges()) {
            SetLaunchStatus("Applying DLL & configuration changes...");
            CommitStagedChanges();
        }

        bool hasActiveAssetMods = false;
        bool hasActiveDefMods = false;
        bool hasActiveTngMods = false;
        bool hasActiveFSEMods = false;
        std::set<std::string> neededBankFiles;

        for (const auto& mod : g_LoadedMods) {
            if (!mod.IsEnabled) continue;
            if (mod.IsAssetMod) {
                hasActiveAssetMods = true;
                BuildNeedListForMod(mod, neededBankFiles);
            }
            if (mod.IsDefMod) {
                hasActiveDefMods = true;
            }
            if (mod.IsTngMod) {
                hasActiveTngMods = true;
            }
            if (mod.IsFSEMod) {
                hasActiveFSEMods = true;
            }
        }

        if (!hasActiveAssetMods && !hasActiveDefMods && !hasActiveTngMods && !hasActiveFSEMods) {
            bool wasBankDirty = g_AppConfig.ModSystemDirty;
            bool wasDefDirty = g_AppConfig.DefSystemDirty;
            bool wasTngDirty = g_AppConfig.TngSystemDirty;
            bool wasFSEDirty = g_AppConfig.FSESystemDirty;
            bool anyRestored = false;

            if (wasBankDirty || wasDefDirty || wasTngDirty || wasFSEDirty) {
                // Close & drop all in-memory banks/headers/lipsync/audio caches before restoring on disk
                // so no closed-stream zombie banks or stale modded entries survive into the Editor.
                ResetWorkspaceForCompile();

                SetLaunchStatus("Restoring vanilla files...");
                anyRestored = RestoreAllTmpBackups();
            }

            g_AppConfig.ModSystemDirty = false;
            g_AppConfig.DefSystemDirty = false;
            g_AppConfig.TngSystemDirty = false;
            g_AppConfig.FSESystemDirty = false;
            SaveConfig();

            // Asset mods (text/audio/lipsync/meshes/textures) compile their synced enums into CompiledDefs
            // on install, so disabling the last asset mod MUST also recompile CompiledDefs back to vanilla.
            if (wasBankDirty || wasDefDirty || anyRestored) {
                LoadHeadersFromDir(g_AppConfig.GameRootPath);
                g_PendingGameLaunch = launchAfter;
                g_PendingModInstallComplete = !launchAfter;
                CompileAllDefs_Native();
                return;
            }

            if (launchAfter) LaunchGame();
            else g_PendingModInstallComplete = true;
            return;
        }

        // Defs depend directly on symbols in banks (meshes, textures, sounds, text).
        // If defs are dirty and there are active asset mods, the banks must be repatched and their enums synced.
        if (g_AppConfig.DefSystemDirty && hasActiveAssetMods) {
            g_AppConfig.ModSystemDirty = true;
        }

        if (!g_AppConfig.ModSystemDirty && !g_AppConfig.DefSystemDirty && !g_AppConfig.TngSystemDirty && !g_AppConfig.FSESystemDirty) {
            if (launchAfter) LaunchGame();
            else g_PendingModInstallComplete = true;
            return;
        }

        for (auto& bank : g_OpenBanks) {
            if (bank.Stream && bank.Stream->is_open()) bank.Stream->close();
            if (bank.AudioParser) {
                bank.AudioParser->Player.Reset();
                if (bank.AudioParser->Stream.is_open()) bank.AudioParser->Stream.close();
            }
            if (bank.LugParserPtr && bank.LugParserPtr->Stream.is_open()) bank.LugParserPtr->Stream.close();
        }
        ReleaseLinkedMediaAudioCache("");
        ResetLipSyncState();
        ResetTextParserState();

        ModBankPatcher::BuildMasterModIndex(g_LoadedMods);

        SetLaunchStatus("Restoring vanilla files...");
        bool anyRestored = RestoreVanillaFiles(g_AppConfig.ModSystemDirty, g_AppConfig.DefSystemDirty, g_AppConfig.TngSystemDirty);

        SetLaunchStatus("Backing up affected files...");
        if (g_AppConfig.ModSystemDirty) BackupNeededBankFiles(neededBankFiles);
        if (g_AppConfig.DefSystemDirty) BackupAffectedDefFiles();
        if (g_AppConfig.TngSystemDirty) BackupAffectedTngFiles();

        if (g_AppConfig.ModSystemDirty && hasActiveAssetMods) {
            SetLaunchStatus("Patching banks...");
            // Per-mod sequential patching: lowest priority mod first (g_LoadedMods[0] = highest priority).
            // Each mod's banks are patched, recompiled (reloaded) and have their enums synced BEFORE the
            // next mod is applied, so cross-bank dependencies (.texmap graphics->textures, IDs) resolve
            // against the real state left by the previous mod.
            g_LiveBankIDs.clear();
            g_ResolvedSoundIDs.clear();
            g_ResolvedSoundIDsByOrigID.clear();
            bool anyBankPatched = false;
            bool anyAudioBankPatched = false;
            bool firstPass = true;

            for (int mi = (int)g_LoadedMods.size() - 1; mi >= 0; --mi) {
                const ModEntry& curMod = g_LoadedMods[mi];
                if (!curMod.IsEnabled || !curMod.IsAssetMod) continue;

                std::set<std::string> modBanks;
                BuildNeedListForMod(curMod, modBanks);
                if (modBanks.empty()) continue;

                if (modBanks.count("effects.big")) { modBanks.insert("graphics.big"); modBanks.insert("textures.big"); }
                if (modBanks.count("graphics.big")) modBanks.insert("textures.big");
                if (modBanks.count("xboxeffects.big")) modBanks.insert("xboxgraphics.big");
                if (modBanks.count("xboxgraphics.big")) modBanks.insert("textures.big");

                SetLaunchStatus("Patching banks for " + curMod.Name + "...");
                g_ResolvedSoundIDsByOrigID.clear();
                ModBankPatcher::BuildMasterModIndex(std::vector<ModEntry>{ curMod });

                EnsureNeededBanksAreLoaded(modBanks);
                LoadHeadersFromDir(g_AppConfig.GameRootPath);

                // Patching hierarchy:
                // 0: Textures -> 1: Graphics -> 2: Effects -> 3: Text -> 4: Audio (.lut/.lug + *snds.h) -> 5: Dialogue (dialogue.big) -> 6: Other
                std::sort(g_OpenBanks.begin(), g_OpenBanks.end(), [](const LoadedBank& a, const LoadedBank& b) {
                    auto getOrder = [](const std::string& name) {
                        std::string n = name; std::transform(n.begin(), n.end(), n.begin(), ::tolower);
                        if (n.find("textures") != std::string::npos) return 0;
                        if (n.find("graphics") != std::string::npos) return 1;
                        if (n.find("effects") != std::string::npos) return 2;
                        if (n == "text.big") return 3;
                        if (n.size() > 4 && (n.substr(n.size() - 4) == ".lut" || n.substr(n.size() - 4) == ".lug")) return 4;
                        if (n == "dialogue.big") return 5;
                        return 6;
                        };
                    int orderA = getOrder(a.FileName);
                    int orderB = getOrder(b.FileName);
                    if (orderA != orderB) return orderA < orderB;
                    return a.FileName < b.FileName;
                    });

                for (auto& bank : g_OpenBanks) {
                    std::string bankFileName = fs::path(bank.FullPath).filename().string();
                    std::transform(bankFileName.begin(), bankFileName.end(), bankFileName.begin(), ::tolower);

                    if (modBanks.find(bankFileName) != modBanks.end()) {
                        if (bank.Type == EBankType::Audio) {
                            if (firstPass ||
                                (bank.AudioParser && !bank.AudioParser->Stream.is_open()) ||
                                (bank.LugParserPtr && !bank.LugParserPtr->Stream.is_open())) {
                                ReloadBankInPlace(&bank);
                            }
                            bank.ModifiedEntryData.clear();
                            ImplantAudioMods(&bank);
                            if (bank.IsDirty) {
                                SaveAudioBank(&bank, true);
                                bank.IsDirty = false;
                                anyBankPatched = true;
                                anyAudioBankPatched = true;
                            }
                            SyncBankEnums(&bank);
                        }
                        else {
                            // First pass reads the pristine .tmp backup; later passes read the bank as left by the previous mod.
                            std::string passSrc;
                            if (!firstPass) {
                                passSrc = bank.FullPath + ".pass";
                                std::error_code ec;
                                fs::copy_file(bank.FullPath, passSrc, fs::copy_options::overwrite_existing, ec);
                                if (ec) passSrc.clear();
                            }
                            bool patched = ModBankPatcher::PatchBankForLaunch(&bank, passSrc);
                            if (!passSrc.empty()) { std::error_code ec; fs::remove(passSrc, ec); }
                            if (patched) {
                                ReloadBankInPlace(&bank);
                                SyncBankEnums(&bank);
                                anyBankPatched = true;
                            }
                        }
                    }
                    else if (firstPass) {
                        ReloadBankInPlace(&bank);
                    }
                }
                firstPass = false;
            }
            // Restore the full merged index (used by loose asset deployment).
            ModBankPatcher::BuildMasterModIndex(g_LoadedMods);
            if (anyAudioBankPatched) {
                CompileAudioBinFiles();
            }
            if (anyBankPatched || anyRestored) {
                g_AppConfig.DefSystemDirty = true;
            }
            SetLaunchStatus("Deploying loose asset mods...");
            DeployLooseAssetMods();
        }
        else if (g_AppConfig.ModSystemDirty && anyRestored) {
            g_AppConfig.DefSystemDirty = true;
        }
        g_AppConfig.ModSystemDirty = false;

        bool stbCompilationNeeded = false;

        if (g_AppConfig.TngSystemDirty) {
            if (hasActiveTngMods) {
                SetLaunchStatus("Merging level (.tng, .wld, .gtg, .lev) mods...");
                std::string levelsDir = g_AppConfig.GameRootPath + "\\Data\\Levels";
                std::string targetWldPath = levelsDir + "\\FinalAlbion.wld";
                std::string targetGtgPath = levelsDir + "\\FinalAlbion.gtg";

                // 1. Ensure userst.ini is patched for loose level loading
                WADBackend::PatchUserstIni(g_AppConfig.GameRootPath);

                // 2. Build index of all vanilla .tng files in Data\Levels\ (mapping lowercase filename -> full path)
                std::map<std::string, std::string> vanillaTngByName;
                if (fs::exists(levelsDir)) {
                    for (const auto& entry : fs::recursive_directory_iterator(levelsDir)) {
                        if (entry.is_regular_file()) {
                            std::string ext = entry.path().extension().string();
                            std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
                            if (ext == ".tng") {
                                std::string fName = entry.path().filename().string();
                                std::transform(fName.begin(), fName.end(), fName.begin(), ::tolower);
                                vanillaTngByName[fName] = entry.path().string();
                            }
                        }
                    }
                }

                // 3. Manifest file for brand-new deployed files
                std::string manifestPath = levelsDir + "\\.egocore_deployed_level_files.txt";
                std::ofstream manifestOut(manifestPath, std::ios::app);

                // Tracking for WLD -> GTG synchronization and STB recompilation
                std::map<int, int> accumulatedRemappedMapIds;

                // Process active mods in reverse load order (lowest priority first, highest priority last)
                for (auto it = g_LoadedMods.rbegin(); it != g_LoadedMods.rend(); ++it) {
                    const auto& mod = *it;
                    if (!mod.IsEnabled || !mod.IsTngMod) continue;

                    if (mod.HasFadeDistances || ModContainsEnumFadeDistances(mod) || (mod.HasDll && ModHasTerrainFadeIni(mod)) || mod.HasSTBConfig || !FindModSTBConfigFile(mod.ModFolderPath).empty()) {
                        stbCompilationNeeded = true;
                    }

                    std::string modLevelsDir = "";
                    if (fs::exists(mod.ModFolderPath + "\\Data\\Levels")) {
                        modLevelsDir = mod.ModFolderPath + "\\Data\\Levels";
                    }
                    else if (fs::exists(mod.ModFolderPath + "\\Levels")) {
                        modLevelsDir = mod.ModFolderPath + "\\Levels";
                    }

                    // A. Check for FinalAlbion.wld in mod
                    std::string modWldPath = "";
                    if (!modLevelsDir.empty() && fs::exists(modLevelsDir + "\\FinalAlbion.wld")) {
                        modWldPath = modLevelsDir + "\\FinalAlbion.wld";
                    }
                    else if (fs::exists(mod.ModFolderPath + "\\FinalAlbion.wld")) {
                        modWldPath = mod.ModFolderPath + "\\FinalAlbion.wld";
                    }

                    if (!modWldPath.empty() && fs::exists(targetWldPath)) {
                        SetLaunchStatus("Merging FinalAlbion.wld (" + mod.Name + ")...");
                        WldMergeResult wldRes = WldMerger::ProcessWldMod(modWldPath, targetWldPath);
                        if (wldRes.mapsChanged) stbCompilationNeeded = true;
                        for (const auto& pair : wldRes.remappedMapIds) {
                            accumulatedRemappedMapIds[pair.first] = pair.second;
                        }
                    }

                    // B. Check for FinalAlbion.gtg in mod
                    std::string modGtgPath = "";
                    if (!modLevelsDir.empty() && fs::exists(modLevelsDir + "\\FinalAlbion.gtg")) {
                        modGtgPath = modLevelsDir + "\\FinalAlbion.gtg";
                    }
                    else if (fs::exists(mod.ModFolderPath + "\\FinalAlbion.gtg")) {
                        modGtgPath = mod.ModFolderPath + "\\FinalAlbion.gtg";
                    }

                    if (!modGtgPath.empty() && fs::exists(targetGtgPath)) {
                        SetLaunchStatus("Merging FinalAlbion.gtg (" + mod.Name + ")...");
                        GtgMerger::ProcessGtgMod(modGtgPath, targetGtgPath, accumulatedRemappedMapIds);
                    }

                    // C. Process .lev and .tng files in mod
                    if (!modLevelsDir.empty()) {
                        for (const auto& entry : fs::recursive_directory_iterator(modLevelsDir)) {
                            if (!entry.is_regular_file()) continue;

                            std::string filename = entry.path().filename().string();
                            std::string lowerFilename = filename;
                            std::transform(lowerFilename.begin(), lowerFilename.end(), lowerFilename.begin(), ::tolower);

                            if (lowerFilename == "finalalbion.wld" || lowerFilename == "finalalbion.gtg") continue;

                            std::string ext = entry.path().extension().string();
                            std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);

                            std::string relSubPath = entry.path().string().substr(modLevelsDir.length());
                            if (!relSubPath.empty() && (relSubPath[0] == '\\' || relSubPath[0] == '/')) {
                                relSubPath = relSubPath.substr(1);
                            }

                            std::string targetFilePath = levelsDir + "\\" + relSubPath;

                            if (ext == ".lev") {
                                bool targetExisted = fs::exists(targetFilePath);
                                fs::create_directories(fs::path(targetFilePath).parent_path());
                                fs::copy_file(entry.path(), targetFilePath, fs::copy_options::overwrite_existing);

                                if (!targetExisted) {
                                    if (manifestOut.is_open()) manifestOut << targetFilePath << "\n";
                                }
                                stbCompilationNeeded = true;
                            }
                            else if (ext == ".tng") {
                                auto itVanilla = vanillaTngByName.find(lowerFilename);
                                if (itVanilla == vanillaTngByName.end()) {
                                    // Brand-new .tng
                                    bool targetExisted = fs::exists(targetFilePath);
                                    fs::create_directories(fs::path(targetFilePath).parent_path());
                                    fs::copy_file(entry.path(), targetFilePath, fs::copy_options::overwrite_existing);

                                    if (!targetExisted) {
                                        if (manifestOut.is_open()) manifestOut << targetFilePath << "\n";
                                    }
                                    vanillaTngByName[lowerFilename] = targetFilePath;
                                }
                                else {
                                    // Existing .tng: merge with vanilla file
                                    std::string mergeTargetPath = itVanilla->second;
                                    if (fs::exists(targetFilePath)) mergeTargetPath = targetFilePath;
                                    TngMerger::ProcessTngMod(entry.path().string(), mergeTargetPath);
                                }
                            }
                        }
                    }
                    else {
                        // Fallback: check if mod has loose .tng or .lev files directly in mod folder
                        for (const auto& entry : fs::recursive_directory_iterator(mod.ModFolderPath)) {
                            if (!entry.is_regular_file()) continue;
                            std::string ext = entry.path().extension().string();
                            std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
                            if (ext != ".tng" && ext != ".lev") continue;

                            std::string filename = entry.path().filename().string();
                            std::string lowerFilename = filename;
                            std::transform(lowerFilename.begin(), lowerFilename.end(), lowerFilename.begin(), ::tolower);

                            if (ext == ".lev") {
                                std::string targetFilePath = levelsDir + "\\" + filename;
                                bool targetExisted = fs::exists(targetFilePath);
                                fs::create_directories(fs::path(targetFilePath).parent_path());
                                fs::copy_file(entry.path(), targetFilePath, fs::copy_options::overwrite_existing);
                                if (!targetExisted && manifestOut.is_open()) manifestOut << targetFilePath << "\n";
                                stbCompilationNeeded = true;
                            }
                            else if (ext == ".tng") {
                                auto itVanilla = vanillaTngByName.find(lowerFilename);
                                if (itVanilla == vanillaTngByName.end()) {
                                    std::string targetFilePath = levelsDir + "\\" + filename;
                                    bool targetExisted = fs::exists(targetFilePath);
                                    fs::create_directories(fs::path(targetFilePath).parent_path());
                                    fs::copy_file(entry.path(), targetFilePath, fs::copy_options::overwrite_existing);
                                    if (!targetExisted && manifestOut.is_open()) manifestOut << targetFilePath << "\n";
                                    vanillaTngByName[lowerFilename] = targetFilePath;
                                }
                                else {
                                    TngMerger::ProcessTngMod(entry.path().string(), itVanilla->second);
                                }
                            }
                        }
                    }
                }

                if (manifestOut.is_open()) manifestOut.close();
            }
            g_AppConfig.TngSystemDirty = false;
        }

        // --- FSE SCRIPT EXTENDER MODS ---
        if (g_AppConfig.FSESystemDirty) {
            if (hasActiveFSEMods) {
                SetLaunchStatus("Patching FSE script mods...");

                // Restore previous FSE state (files + delete deployed script folders)
                RestoreFSEFiles();

                // Create fresh backups before patching
                BackupFSEFiles();

                // Reload the (now-vanilla) quests.lua into the workspace
                CheckFSEInstalled(g_AppConfig.GameRootPath);
                LoadQuestsLua();

                // 1. Script folder deployment and text patches (reverse priority order: lowest first, highest overwrites)
                for (auto it = g_LoadedMods.rbegin(); it != g_LoadedMods.rend(); ++it) {
                    const auto& mod = *it;
                    if (!mod.IsEnabled || !mod.IsFSEMod) continue;

                    DeployFSEScriptFolders(mod);

                    // Patch FinalAlbion.qst with FSE.qst
                    std::string fseQstPath = mod.ModFolderPath + "\\FSE\\FSE.qst";
                    std::string finalAlbionPath = g_AppConfig.GameRootPath + "\\Data\\Levels\\FinalAlbion.qst";
                    if (fs::exists(fseQstPath)) PatchTextFile(fseQstPath, finalAlbionPath);

                    // Patch user.ini with FSEUser.ini (or FSEuser.ini)
                    std::string fseUserPath = mod.ModFolderPath + "\\FSE\\FSEUser.ini";
                    if (!fs::exists(fseUserPath)) fseUserPath = mod.ModFolderPath + "\\FSE\\FSEuser.ini";
                    std::string userIniPath = g_AppConfig.GameRootPath + "\\user.ini";
                    if (fs::exists(fseUserPath)) PatchTextFile(fseUserPath, userIniPath);
                }

                // 2. Quests.lua patching (forward priority order: index 0 = highest priority claims first)
                std::set<std::string> claimedQuestNames;
                for (const auto& mod : g_LoadedMods) {
                    if (!mod.IsEnabled || !mod.IsFSEMod) continue;
                    PatchQuestsLua(mod, claimedQuestNames);
                }

                // 3. Reassign IDs and save quests.lua
                FinalizeQuestsLuaIDsAndSave();
            } else {
                // No active FSE mods but dirty â€” just restore
                RestoreFSEFiles();
            }
            g_AppConfig.FSESystemDirty = false;
        }

        auto performSTBRecompileIfNeeded = [&]() {
            if (!stbCompilationNeeded) return;
            SetLaunchStatus("Recompiling Static Terrain Bank (FinalAlbion.wld)...");
            egostb::CompilerConfig stbConfig;
            stbConfig.fableRoot = g_AppConfig.GameRootPath;
            stbConfig.wldName = "FinalAlbion.wld";
            stbConfig.retailMode = true;
            stbConfig.outputIsm = true;
            stbConfig.verbose = true;
            stbConfig.textureScale = 1;

            // 1. Check if game Data\Levels\STBconfig.ini exists as base config
            std::string gameConfigPath = g_AppConfig.GameRootPath + "\\Data\\Levels\\STBconfig.ini";
            if (fs::exists(gameConfigPath)) {
                egostb::StbCompiler::loadConfigFile(gameConfigPath, stbConfig);
            }

            // 2. Load active mod STBconfig.ini files in reverse load order (lowest priority first, highest overwrites)
            for (auto it = g_LoadedMods.rbegin(); it != g_LoadedMods.rend(); ++it) {
                const auto& mod = *it;
                if (!mod.IsEnabled) continue;
                std::string cfgPath = FindModSTBConfigFile(mod.ModFolderPath);
                if (!cfgPath.empty()) {
                    egostb::StbCompiler::loadConfigFile(cfgPath, stbConfig);
                }
            }

            // Ensure critical settings remain intact
            stbConfig.fableRoot = g_AppConfig.GameRootPath;
            stbConfig.wldName = "FinalAlbion.wld";
            stbConfig.retailMode = true;
            stbConfig.verbose = true;
            stbConfig.textureScale = 1;

            stbConfig.progressCallback = [](float progress, const std::string& status) {
                int pct = (int)(progress * 100.0f);
                if (pct > 100) pct = 100;
                SetLaunchStatus("Recompiling STB (" + std::to_string(pct) + "%): " + status);
            };

            UpdateGlobalModsIni();
            egostb::StbCompiler::compileWorld(stbConfig);
            stbCompilationNeeded = false;
        };

        if (g_AppConfig.DefSystemDirty) {
            if (hasActiveDefMods) {
                SetLaunchStatus("Merging definition mods...");
                std::string dataPath = g_AppConfig.GameRootPath + "\\Data";

                // Manifest file for brand-new deployed def files
                std::string defManifestPath = dataPath + "\\Defs\\.egocore_deployed_def_files.txt";
                std::ofstream defManifestOut(defManifestPath, std::ios::app);

                for (auto it = g_LoadedMods.rbegin(); it != g_LoadedMods.rend(); ++it) {
                    const auto& mod = *it;
                    if (!mod.IsEnabled)   continue;
                    if (!mod.IsDefMod)    continue;

                    std::string modDataPath = mod.ModFolderPath + "\\Data";
                    if (!fs::exists(modDataPath)) continue;

                    for (const auto& entry : fs::recursive_directory_iterator(modDataPath)) {
                        if (!entry.is_regular_file()) continue;

                        std::string ext = entry.path().extension().string();
                        std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);

                        if (ext != ".def" && ext != ".tpl" && ext != ".txt" && ext != ".h" && ext != ".bin") continue;

                        std::string relPath = entry.path().string().substr(modDataPath.length());
                        std::string targetPath = dataPath + relPath;

                        fs::create_directories(fs::path(targetPath).parent_path());

                        if (ext == ".h" && IsBankHeader(entry.path().filename().string())) {
                            continue;
                        }

                        if (!fs::exists(targetPath)) {
                            fs::copy_file(entry.path(), targetPath);
                            if (defManifestOut.is_open()) defManifestOut << targetPath << "\n";
                            continue;
                        }
                        if (ext == ".def" || ext == ".tpl") {
                            MergeDefFile(entry.path().string(), targetPath);
                            if (FileContainsEnumFadeDistances(entry.path().string())) stbCompilationNeeded = true;
                        }
                        else if (ext == ".txt") MergeEventFile(entry.path().string(), targetPath);
                        else if (ext == ".h") {
                            MergeHeaderFile(entry.path().string(), targetPath);
                            if (FileContainsEnumFadeDistances(entry.path().string())) stbCompilationNeeded = true;
                        }
                        else if (ext == ".bin") fs::copy_file(entry.path(), targetPath, fs::copy_options::overwrite_existing);
                    }
                }
                if (defManifestOut.is_open()) defManifestOut.close();
                CompileAudioBinFiles();
            }

            performSTBRecompileIfNeeded();

            g_AppConfig.DefSystemDirty = false;
            SaveConfig();

            SetLaunchStatus("Compiling definitions...");
            g_PendingGameLaunch = launchAfter;
            g_PendingModInstallComplete = !launchAfter;
            CompileAllDefs_Native();
            return;
        }

        performSTBRecompileIfNeeded();

        // Since we closed open bank streams above, clear workspace caches so the Editor reloads cleanly.
        ResetWorkspaceForCompile();

        g_AppConfig.DefSystemDirty = false;
        SaveConfig();
        if (launchAfter) {
            SetLaunchStatus("Launching game...");
            LaunchGame();
        }
        else {
            SetLaunchStatus("Mods installed!");
            g_PendingModInstallComplete = true;
        }
    }

    static bool RestoreVanillaFiles(bool restoreBanks, bool restoreDefs, bool restoreTngs) {
        std::string dataPath = g_AppConfig.GameRootPath + "\\Data";
        if (!fs::exists(dataPath)) return false;
        bool anyRestored = false;

        // 1. Clean up brand-new deployed level files recorded in manifest
        if (restoreTngs) {
            std::string manifestPath = dataPath + "\\Levels\\.egocore_deployed_level_files.txt";
            if (fs::exists(manifestPath)) {
                std::ifstream mf(manifestPath);
                if (mf.is_open()) {
                    std::string line;
                    while (std::getline(mf, line)) {
                        size_t first = line.find_first_not_of(" \t\r\n");
                        if (first == std::string::npos) continue;
                        size_t last = line.find_last_not_of(" \t\r\n");
                        std::string filePath = line.substr(first, last - first + 1);

                        try {
                            if (fs::exists(filePath)) {
                                fs::remove(filePath);
                                // Clean up parent directory if empty (excluding Data/Levels and Data/Levels/FinalAlbion)
                                fs::path parent = fs::path(filePath).parent_path();
                                fs::path levelsDir = fs::path(dataPath) / "Levels";
                                fs::path faDir = levelsDir / "FinalAlbion";
                                if (parent != levelsDir && parent != faDir && fs::is_directory(parent) && fs::is_empty(parent)) {
                                    fs::remove(parent);
                                }
                            }
                            std::string tmpPath = filePath + ".tmp";
                            if (fs::exists(tmpPath)) {
                                fs::remove(tmpPath);
                            }
                        }
                        catch (...) {}
                    }
                    mf.close();
                }
                try { fs::remove(manifestPath); } catch (...) {}
            }
        }

        // 2. Clean up brand-new deployed def files recorded in manifest
        if (restoreDefs) {
            std::string defManifestPath = dataPath + "\\Defs\\.egocore_deployed_def_files.txt";
            if (fs::exists(defManifestPath)) {
                std::ifstream mf(defManifestPath);
                if (mf.is_open()) {
                    std::string line;
                    while (std::getline(mf, line)) {
                        size_t first = line.find_first_not_of(" \t\r\n");
                        if (first == std::string::npos) continue;
                        size_t last = line.find_last_not_of(" \t\r\n");
                        std::string filePath = line.substr(first, last - first + 1);

                        try {
                            if (fs::exists(filePath)) {
                                fs::remove(filePath);
                            }
                            std::string tmpPath = filePath + ".tmp";
                            if (fs::exists(tmpPath)) {
                                fs::remove(tmpPath);
                            }
                            // Clean up parent directory if empty (excluding Data/Defs, ScriptDefs, FrontEndDefs)
                            fs::path parent = fs::path(filePath).parent_path();
                            fs::path defsDir = fs::path(dataPath) / "Defs";
                            fs::path scriptDefsDir = defsDir / "ScriptDefs";
                            fs::path frontEndDefsDir = defsDir / "FrontEndDefs";
                            if (parent != defsDir && parent != scriptDefsDir && parent != frontEndDefsDir &&
                                fs::is_directory(parent) && fs::is_empty(parent)) {
                                fs::remove(parent);
                            }
                        }
                        catch (...) {}
                    }
                    mf.close();
                }
                try { fs::remove(defManifestPath); } catch (...) {}
            }
        }

        // 2. Restore .tmp backups
        for (const auto& entry : fs::recursive_directory_iterator(dataPath)) {
            if (!entry.is_regular_file()) continue;
            if (entry.path().extension() != ".tmp") continue;

            std::string tmpPath = entry.path().string();
            std::string originalPath = tmpPath.substr(0, tmpPath.length() - 4);
            std::string origExt = fs::path(originalPath).extension().string();
            std::transform(origExt.begin(), origExt.end(), origExt.begin(), ::tolower);

            bool isBank = (origExt == ".big" || origExt == ".lut" || origExt == ".lug" || origExt == ".met");
            std::string origFnameLower = fs::path(originalPath).filename().string();
            std::transform(origFnameLower.begin(), origFnameLower.end(), origFnameLower.begin(), ::tolower);
            bool isBankHeader = (origExt == ".h" && IsBankHeader(origFnameLower));
            bool isAudioBin = (origExt == ".bin" && (
                origFnameLower == "gamesnds.bin" ||
                origFnameLower == "dialoguesnds.bin" ||
                origFnameLower == "dialoguesnds2.bin" ||
                origFnameLower == "scriptdialoguesnds.bin" ||
                origFnameLower == "scriptdialoguesnds2.bin"));
            bool isDef = (origExt == ".def" || origExt == ".tpl" || origExt == ".txt" || (origExt == ".h" && !isBankHeader) || (origExt == ".bin" && !isAudioBin));
            bool isLevelFile = (origExt == ".tng" || origExt == ".wld" || origExt == ".gtg" || origExt == ".lev" || origExt == ".stb" || origExt == ".ism");
            bool isLooseAsset = (!isBank && !isBankHeader && !isAudioBin && !isDef && !isLevelFile && origExt != ".qst" && origExt != ".lua" && origExt != ".ini");

            // Group Loose Assets, Bank Headers, and Audio Bins with Bank restoration (Asset Mods)
            if ((restoreBanks && (isBank || isBankHeader || isAudioBin || isLooseAsset)) || (restoreDefs && isDef) || (restoreTngs && isLevelFile)) {
                try {
                    if (fs::exists(originalPath)) fs::remove(originalPath);
                    fs::rename(tmpPath, originalPath);
                    if (isBank || isBankHeader || isAudioBin || isDef) anyRestored = true;
                }
                catch (...) {}
            }
        }
        return anyRestored;
    }

    static bool RestoreAllTmpBackups() {
        bool anyRestored = RestoreVanillaFiles(true, true, true);
        RestoreFSEFiles();
        return anyRestored;
    }

    static void BackupNeededBankFiles(const std::set<std::string>& neededBankFileNames) {
        std::string dataPath = g_AppConfig.GameRootPath + "\\Data";
        if (!fs::exists(dataPath)) return;

        std::set<std::string> expandedNeeds = neededBankFileNames;
        for (const auto& name : neededBankFileNames) {
            if (name.size() > 4 && name.substr(name.size() - 4) == ".lug") {
                expandedNeeds.insert(name.substr(0, name.size() - 4) + ".met");
            }
            if (name == "ingame.lug") {
                expandedNeeds.insert("gamesnds.h");
                expandedNeeds.insert("gamesnds.bin");
            }
            else if (name == "dialogue.lut") {
                expandedNeeds.insert("dialoguesnds.h");
                expandedNeeds.insert("dialoguesnds.bin");
            }
            else if (name == "dialogue2.lut") {
                expandedNeeds.insert("dialoguesnds2.h");
                expandedNeeds.insert("dialoguesnds2.bin");
            }
            else if (name == "scriptdialogue.lut") {
                expandedNeeds.insert("scriptdialoguesnds.h");
                expandedNeeds.insert("scriptdialoguesnds.bin");
            }
            else if (name == "scriptdialogue2.lut") {
                expandedNeeds.insert("scriptdialoguesnds2.h");
                expandedNeeds.insert("scriptdialoguesnds2.bin");
            }
            else if (name == "text.big") {
                expandedNeeds.insert("text.h");
            }
            else if (name == "dialogue.big") {
                expandedNeeds.insert("dialogue_lipsync.h");
                expandedNeeds.insert("dialogue_lipsync2.h");
                expandedNeeds.insert("script_lipsync.h");
                expandedNeeds.insert("script_lipsync2.h");
            }
            else if (name == "textures.big") {
                expandedNeeds.insert("textures.h");
                expandedNeeds.insert("gui_bank.h");
            }
            else if (name == "frontend.big") {
                expandedNeeds.insert("front_end_bank.h");
            }
            else if (name == "graphics.big" || name == "xboxgraphics.big") {
                expandedNeeds.insert("meshdata.h");
                expandedNeeds.insert("engmesh.h");
            }
            else if (name == "effects.big" || name == "xboxeffects.big") {
                expandedNeeds.insert("particles.h");
                expandedNeeds.insert("particles_frontend.h");
            }
        }

        for (const auto& entry : fs::recursive_directory_iterator(dataPath)) {
            if (!entry.is_regular_file()) continue;

            std::string fName = entry.path().filename().string();
            std::transform(fName.begin(), fName.end(), fName.begin(), ::tolower);

            if (expandedNeeds.count(fName)) {
                std::string tmpPath = entry.path().string() + ".tmp";
                if (!fs::exists(tmpPath)) {
                    try { fs::copy_file(entry.path(), tmpPath); }
                    catch (...) {}
                }
            }
        }
    }

    static void BackupAffectedDefFiles() {
        std::string dataPath = g_AppConfig.GameRootPath + "\\Data";
        if (!fs::exists(dataPath)) return;

        // Load manifest of already-deployed brand new files so we never back them up into .tmp
        std::string defManifestPath = dataPath + "\\Defs\\.egocore_deployed_def_files.txt";
        std::set<std::string> deployedDefFiles;
        if (fs::exists(defManifestPath)) {
            std::ifstream mf(defManifestPath);
            if (mf.is_open()) {
                std::string line;
                while (std::getline(mf, line)) {
                    size_t first = line.find_first_not_of(" \t\r\n");
                    if (first == std::string::npos) continue;
                    size_t last = line.find_last_not_of(" \t\r\n");
                    deployedDefFiles.insert(line.substr(first, last - first + 1));
                }
                mf.close();
            }
        }

        for (const auto& mod : g_LoadedMods) {
            if (!mod.IsEnabled || !mod.IsDefMod) continue;

            if (mod.HasFadeDistances || ModContainsEnumFadeDistances(mod)) {
                std::string levelsDir = dataPath + "\\Levels";
                for (const auto& f : { "\\FinalAlbion_RT.stb", "\\FinalAlbion_RT.ism", "\\FinalAlbion.stb", "\\FinalAlbion.ism" }) {
                    std::string p = levelsDir + f;
                    if (fs::exists(p) && !fs::exists(p + ".tmp")) {
                        try { fs::copy_file(p, p + ".tmp"); } catch (...) {}
                    }
                }
            }

            std::string modDataPath = mod.ModFolderPath + "\\Data";
            if (!fs::exists(modDataPath)) continue;

            for (const auto& entry : fs::recursive_directory_iterator(modDataPath)) {
                if (!entry.is_regular_file()) continue;

                std::string ext = entry.path().extension().string();
                std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
                if (ext != ".def" && ext != ".tpl" && ext != ".txt" && ext != ".h" && ext != ".bin") continue;

                std::string relPath = entry.path().string().substr(modDataPath.length());
                std::string targetPath = dataPath + relPath;

                // Never backup brand-new files tracked in manifest
                if (deployedDefFiles.count(targetPath)) continue;

                // Only backup files that actually exist in the game directory.
                // New files (vanilla doesn't have them) don't need a backup.
                if (!fs::exists(targetPath)) continue;

                std::string tmpPath = targetPath + ".tmp";
                if (!fs::exists(tmpPath)) {
                    try { fs::copy_file(targetPath, tmpPath); }
                    catch (...) {}
                }
            }
        }
    }

    static void BackupAffectedLevelFiles() {
        std::string levelsDir = g_AppConfig.GameRootPath + "\\Data\\Levels";
        if (!fs::exists(levelsDir)) return;

        std::string manifestPath = levelsDir + "\\.egocore_deployed_level_files.txt";
        std::set<std::string> deployedLevelFiles;
        if (fs::exists(manifestPath)) {
            std::ifstream mf(manifestPath);
            if (mf.is_open()) {
                std::string line;
                while (std::getline(mf, line)) {
                    size_t first = line.find_first_not_of(" \t\r\n");
                    if (first == std::string::npos) continue;
                    size_t last = line.find_last_not_of(" \t\r\n");
                    deployedLevelFiles.insert(line.substr(first, last - first + 1));
                }
                mf.close();
            }
        }

        auto backupFile = [&](const std::string& path) {
            if (deployedLevelFiles.count(path)) return;
            if (!fs::exists(path)) return;
            std::string tmpPath = path + ".tmp";
            if (!fs::exists(tmpPath)) {
                try { fs::copy_file(path, tmpPath); }
                catch (...) {}
            }
        };

        // Build index of vanilla .tng files in Data\Levels\ by lowercase filename
        std::map<std::string, std::string> vanillaTngByName;
        for (const auto& entry : fs::recursive_directory_iterator(levelsDir)) {
            if (entry.is_regular_file()) {
                std::string ext = entry.path().extension().string();
                std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
                if (ext == ".tng") {
                    std::string fn = entry.path().filename().string();
                    std::transform(fn.begin(), fn.end(), fn.begin(), ::tolower);
                    vanillaTngByName[fn] = entry.path().string();
                }
            }
        }

        for (const auto& mod : g_LoadedMods) {
            if (!mod.IsEnabled || !mod.IsTngMod) continue;

            std::string modLevelsDir = "";
            if (fs::exists(mod.ModFolderPath + "\\Data\\Levels")) modLevelsDir = mod.ModFolderPath + "\\Data\\Levels";
            else if (fs::exists(mod.ModFolderPath + "\\Levels")) modLevelsDir = mod.ModFolderPath + "\\Levels";

            // WLD check
            bool hasWld = (!modLevelsDir.empty() && fs::exists(modLevelsDir + "\\FinalAlbion.wld")) ||
                          fs::exists(mod.ModFolderPath + "\\FinalAlbion.wld");
            if (hasWld || mod.HasFadeDistances || ModContainsEnumFadeDistances(mod) || (mod.HasDll && ModHasTerrainFadeIni(mod)) || mod.HasSTBConfig || !FindModSTBConfigFile(mod.ModFolderPath).empty()) {
                backupFile(levelsDir + "\\FinalAlbion.wld");
                backupFile(levelsDir + "\\FinalAlbion_RT.stb");
                backupFile(levelsDir + "\\FinalAlbion_RT.ism");
                backupFile(levelsDir + "\\FinalAlbion.stb");
                backupFile(levelsDir + "\\FinalAlbion.ism");
            }

            // GTG check
            bool hasGtg = (!modLevelsDir.empty() && fs::exists(modLevelsDir + "\\FinalAlbion.gtg")) ||
                          fs::exists(mod.ModFolderPath + "\\FinalAlbion.gtg");
            if (hasGtg) {
                backupFile(levelsDir + "\\FinalAlbion.gtg");
            }

            // Scan mod levels folder for .lev and .tng files
            if (!modLevelsDir.empty()) {
                for (const auto& entry : fs::recursive_directory_iterator(modLevelsDir)) {
                    if (!entry.is_regular_file()) continue;

                    std::string filename = entry.path().filename().string();
                    std::string lowerFilename = filename;
                    std::transform(lowerFilename.begin(), lowerFilename.end(), lowerFilename.begin(), ::tolower);

                    std::string ext = entry.path().extension().string();
                    std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);

                    std::string relSubPath = entry.path().string().substr(modLevelsDir.length());
                    if (!relSubPath.empty() && (relSubPath[0] == '\\' || relSubPath[0] == '/')) relSubPath = relSubPath.substr(1);
                    std::string targetFilePath = levelsDir + "\\" + relSubPath;

                    if (ext == ".lev") {
                        backupFile(targetFilePath);
                    }
                    else if (ext == ".tng") {
                        auto it = vanillaTngByName.find(lowerFilename);
                        if (it != vanillaTngByName.end()) {
                            backupFile(it->second);
                        }
                        backupFile(targetFilePath);
                    }
                }
            }
        }
    }

    static void BackupAffectedTngFiles() {
        BackupAffectedLevelFiles();
    }

    static void DeployLooseAssetMods() {
        std::string gameRoot = g_AppConfig.GameRootPath;

        for (auto it = g_LoadedMods.rbegin(); it != g_LoadedMods.rend(); ++it) {
            const auto& mod = *it;
            if (!mod.IsEnabled || !mod.IsAssetMod) continue;

            try {
                for (const auto& file : fs::recursive_directory_iterator(mod.ModFolderPath)) {
                    if (!file.is_regular_file()) continue;

                    std::string modFilePath = file.path().string();
                    std::string relPath = modFilePath.substr(mod.ModFolderPath.length());

                    std::string lowerRelPath = relPath;
                    std::transform(lowerRelPath.begin(), lowerRelPath.end(), lowerRelPath.begin(), ::tolower);

                    std::string filename = file.path().filename().string();
                    std::transform(filename.begin(), filename.end(), filename.begin(), ::tolower);

                    std::string ext = file.path().extension().string();
                    std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);

                    // --- Gatekeeper Logic ---
                    // Exclude mod metadata, build configs, and temp files
                    if (filename == "stbconfig.ini" || filename == "config.ini" ||
                        filename == "_info.txt" || filename.ends_with("_info.txt") ||
                        ext == ".tmp") {
                        continue;
                    }

                    bool isAllowed = false;

                    if (lowerRelPath.find("\\data\\bones\\") != std::string::npos ||
                        lowerRelPath.find("\\data\\enginecache\\") != std::string::npos ||
                        (lowerRelPath.find("\\data\\levels\\") != std::string::npos &&
                         ext != ".tng" && ext != ".wld" && ext != ".gtg" && ext != ".lev" && ext != ".stb" && ext != ".ism") ||
                        lowerRelPath.find("\\data\\lightingtable\\") != std::string::npos ||
                        lowerRelPath.find("\\data\\video\\") != std::string::npos ||
                        lowerRelPath.find("\\data\\tattoos\\") != std::string::npos) {
                        isAllowed = true;
                    }
                    else if (lowerRelPath.find("\\data\\misc\\") != std::string::npos &&
                        lowerRelPath.find("\\data\\misc\\pc\\") == std::string::npos) {
                        if (filename != "game_animation_events.txt" && filename != "sound_animation_events.txt" &&
                            filename != "game_animation_events.bin" && filename != "sound_animation_events.bin" &&
                            filename != "stars.dat") {
                            isAllowed = true;
                        }
                    }
                    else if (lowerRelPath.find("\\data\\sound\\") != std::string::npos) {
                        if (ext != ".lug" && ext != ".met") isAllowed = true;
                    }
                    else if (lowerRelPath.find("\\") == lowerRelPath.find_last_of("\\")) {
                        if (filename == "user.ini" || filename == "userst.ini" ||
                            filename == "dbug.ini" || filename == "dbust.ini") {
                            isAllowed = true;
                        }
                    }

                    if (!isAllowed) continue;

                    // --- The Replacement Logic ---
                    std::string targetPath = gameRoot + relPath;
                    std::string tmpPath = targetPath + ".tmp";

                    fs::create_directories(fs::path(targetPath).parent_path());

                    if (fs::exists(targetPath)) {
                        if (fs::exists(tmpPath)) {
                            fs::remove(targetPath);
                            fs::copy_file(tmpPath, targetPath);
                            fs::copy_file(targetPath, tmpPath, fs::copy_options::overwrite_existing);
                        }
                        else {
                            fs::copy_file(targetPath, tmpPath);
                        }
                        fs::copy_file(modFilePath, targetPath, fs::copy_options::overwrite_existing);
                    }
                    else {
                        fs::copy_file(modFilePath, targetPath, fs::copy_options::overwrite_existing);
                    }
                }
            }
            catch (...) {}
        }
    }

    static void LaunchGame() {
        std::string exePath = g_AppConfig.GameRootPath + "\\Fable.exe";
        if (fs::exists(exePath)) {
            ShellExecuteA(NULL, "open", exePath.c_str(), NULL, g_AppConfig.GameRootPath.c_str(), SW_SHOWDEFAULT);
            exit(0);
        }
        else {
            g_ShowFallbackLaunchPopup = true;
        }
    }

private:
    static void CompileAudioBinFiles() {
        std::string defsDir = g_AppConfig.GameRootPath + "\\Data\\Defs";
        if (!fs::exists(defsDir)) return;
        std::string log;
        BinaryParser::CompileSoundBinaries(defsDir, log);
    }

    static void EnsureNeededBanksAreLoaded(const std::set<std::string>& neededFiles) {
        std::set<std::string> missingBanks;
        for (const auto& needed : neededFiles) {
            if (needed.find(".big") == std::string::npos && needed.find(".lut") == std::string::npos && needed.find(".lug") == std::string::npos) continue;

            bool found = false;
            for (const auto& bank : g_OpenBanks) {
                std::string bName = fs::path(bank.FullPath).filename().string();
                std::transform(bName.begin(), bName.end(), bName.begin(), ::tolower);
                if (bName == needed) { found = true; break; }
            }
            if (!found) missingBanks.insert(needed);
        }

        if (missingBanks.empty()) return;
        std::string dataPath = g_AppConfig.GameRootPath + "\\Data";
        if (!fs::exists(dataPath)) return;

        for (const auto& entry : fs::recursive_directory_iterator(dataPath)) {
            if (entry.is_regular_file()) {
                std::string fName = entry.path().filename().string();
                std::transform(fName.begin(), fName.end(), fName.begin(), ::tolower);

                if (missingBanks.count(fName)) {
                    LoadBank(entry.path().string());
                    missingBanks.erase(fName);
                    if (missingBanks.empty()) break;
                }
            }
        }
    }

    static void ImplantAudioMods(LoadedBank* bank) {
        if (!bank) return;
        std::string lowerBankName = bank->FileName;
        std::transform(lowerBankName.begin(), lowerBankName.end(), lowerBankName.begin(), ::tolower);
        bool audioInjected = false;

        auto readFileBytes = [](const std::string& path, std::vector<uint8_t>& outBuf) -> bool {
            std::ifstream resFile(path, std::ios::binary | std::ios::ate);
            if (!resFile.is_open()) return false;
            std::streamsize size = resFile.tellg();
            if (size <= 0) return false;
            resFile.seekg(0, std::ios::beg);
            outBuf.resize((size_t)size);
            return (bool)resFile.read((char*)outBuf.data(), size);
        };

        // --- CASE 1: .LUG Scripted Audio Bank (e.g. ingame.lug) ---
        if (bank->LugParserPtr) {
            auto& lug = bank->LugParserPtr;
            std::map<std::string, int> existingByName;
            uint32_t maxID = 0;
            for (int i = 0; i < (int)lug->Entries.size(); ++i) {
                std::string nLower = lug->Entries[i].Name;
                std::transform(nLower.begin(), nLower.end(), nLower.begin(), ::tolower);
                existingByName[nLower] = i;
                if (lug->Entries[i].SoundID > maxID) maxID = lug->Entries[i].SoundID;
            }

            for (auto& [key, asset] : ModBankPatcher::g_ActiveModAssets) {
                if (asset.IsHandled) continue;
                size_t firstSlash = key.find('/');
                if (firstSlash == std::string::npos) continue;
                if (key.substr(0, firstSlash) != lowerBankName) continue;

                std::vector<uint8_t> buffer;
                if (!readFileBytes(asset.ResourcePath, buffer)) continue;

                size_t lastSlash = key.find_last_of('/');
                std::string keyEntryLower = (lastSlash != std::string::npos) ? key.substr(lastSlash + 1) : key;
                std::string devLower = asset.DevName;
                std::transform(devLower.begin(), devLower.end(), devLower.begin(), ::tolower);

                int matchIdx = -1;
                if (!devLower.empty() && existingByName.count(devLower)) matchIdx = existingByName[devLower];
                else if (existingByName.count(keyEntryLower)) matchIdx = existingByName[keyEntryLower];

                if (matchIdx != -1) {
                    auto& le = lug->Entries[matchIdx];
                    le.CachedData = buffer;
                    le.Length = (uint32_t)buffer.size();
                    le.LoopEnd = le.Length;
                }
                else {
                    maxID = (maxID > 0) ? (maxID + 1) : 20000;
                    LugParser::ParsedLugEntry le;
                    le.OriginalIndex = -1;
                    le.SoundID = maxID;
                    le.Name = !asset.DevName.empty() ? asset.DevName : fs::path(asset.ResourcePath).stem().string();
                    le.FullPath = !asset.LugFullPath.empty() ? asset.LugFullPath : le.Name;
                    le.GroupName = !asset.LugGroup.empty() ? asset.LugGroup : "Default";
                    le.FormatTag = asset.LugFormat;
                    le.Channels = asset.LugChannels;
                    le.SampleRate = asset.LugSampleRate;
                    le.Priority = asset.LugPriority;
                    le.Volume = asset.LugVolume;
                    le.Pitch = asset.LugPitch;
                    le.LoopCount = asset.LugLoopCount;
                    le.Probability = 100.0f;
                    le.Flag_Check2 = true;
                    le.RawMeta.Driver.FlagCheck2 = 1;

                    // Parse RIFF fmt chunk from buffer if present to ensure format fields are exact
                    if (buffer.size() >= 36 && memcmp(buffer.data(), "RIFF", 4) == 0) {
                        size_t c = 12;
                        while (c + 8 <= buffer.size()) {
                            uint32_t cid = *(uint32_t*)&buffer[c];
                            uint32_t csz = *(uint32_t*)&buffer[c + 4];
                            if (memcmp(&cid, "fmt ", 4) == 0 && c + 8 + 16 <= buffer.size()) {
                                le.FormatTag = *(uint16_t*)&buffer[c + 8];
                                le.Channels = *(uint16_t*)&buffer[c + 10];
                                le.SampleRate = *(uint32_t*)&buffer[c + 12];
                                break;
                            }
                            c += 8 + csz;
                        }
                    }

                    le.CachedData = buffer;
                    le.Length = (uint32_t)buffer.size();
                    le.LoopStart = 0;
                    le.LoopEnd = le.Length;

                    std::string addedLower = le.Name;
                    std::transform(addedLower.begin(), addedLower.end(), addedLower.begin(), ::tolower);
                    existingByName[addedLower] = (int)lug->Entries.size();
                    lug->Entries.push_back(le);
                }

                asset.IsHandled = true;
                audioInjected = true;
            }

            if (audioInjected) {
                lug->IsDirty = true;
                bank->IsDirty = true;
            }
            return;
        }

        // --- CASE 2: .LUT Dialogue Audio Bank (dialogue.lut, dialogue2.lut, scriptdialogue.lut, scriptdialogue2.lut) ---
        if (bank->AudioParser) {
            auto& ap = bank->AudioParser;
            std::string headerName = GetHeaderName(bank->FileName);
            std::string headerLower = headerName;
            std::transform(headerLower.begin(), headerLower.end(), headerLower.begin(), ::tolower);

            int hIdx = FindHeaderIndex(headerName);
            std::map<std::string, uint32_t> headerSymbols;
            uint32_t maxID = 0;

            if (hIdx != -1) {
                std::regex entryRegex(R"(([A-Za-z0-9_]+)\s*=\s*(\d+))");
                std::string masked = CreateCommentMaskedString(g_DefWorkspace.AllEnums[hIdx].FullContent);
                for (auto it = std::sregex_iterator(masked.begin(), masked.end(), entryRegex); it != std::sregex_iterator(); ++it) {
                    std::string sym = (*it)[1].str();
                    if (sym == "force_dword" || sym == "FORCE_DWORD") continue;
                    std::string symUpper = sym;
                    std::transform(symUpper.begin(), symUpper.end(), symUpper.begin(), ::toupper);
                    uint32_t id = 0;
                    try { id = (uint32_t)std::stoul((*it)[2].str()); } catch (...) { continue; }
                    headerSymbols[symUpper] = id;
                    if (id > maxID && id < 999999) maxID = id;
                }
            }

            std::map<uint32_t, int> existingLutIdxByID;
            for (int i = 0; i < (int)ap->Entries.size(); ++i) {
                uint32_t sid = ap->Entries[i].SoundID;
                existingLutIdxByID[sid] = i;
                if (sid > maxID && sid < 999999) maxID = sid;
            }

            // 3-way ID sync: also account for the max ID already present in the matching dialogue.big subbank
            // so newly allocated SoundIDs can never collide with an existing lipsync entry.
            uint32_t dialogueMaxID = GetMaxIDInDialogueSubBank(bank->FileName);
            if (dialogueMaxID > maxID && dialogueMaxID < 999999) maxID = dialogueMaxID;

            bool headerModified = false;

            for (auto& [key, asset] : ModBankPatcher::g_ActiveModAssets) {
                if (asset.IsHandled) continue;
                size_t firstSlash = key.find('/');
                if (firstSlash == std::string::npos) continue;
                if (key.substr(0, firstSlash) != lowerBankName) continue;

                std::vector<uint8_t> buffer;
                if (!readFileBytes(asset.ResourcePath, buffer)) continue;

                // Determine the SND_ symbol name for this .lut entry
                std::string symUpper = asset.SoundSymbol;
                if (symUpper.empty() && !asset.DevName.empty() && asset.DevName.rfind("Sound ID ", 0) != 0) {
                    symUpper = asset.DevName;
                }
                std::transform(symUpper.begin(), symUpper.end(), symUpper.begin(), ::toupper);

                uint32_t targetID = 0;
                bool isNewSymbol = false;

                if (!symUpper.empty() && headerSymbols.count(symUpper)) {
                    // Existing symbol (vanilla override or earlier mod) -> reuse exact ID
                    targetID = headerSymbols[symUpper];
                }
                else if (symUpper.empty() && asset.EntryID > 0 && existingLutIdxByID.count(asset.EntryID)) {
                    // Legacy override matched by original SoundID
                    targetID = asset.EntryID;
                }
                else {
                    // Brand-new dialogue audio entry -> allocate next free ID
                    maxID++;
                    targetID = maxID;
                    if (!symUpper.empty()) isNewSymbol = true;
                }

                // Stamp resolved SoundID into the first 4 bytes of the .lut blob header
                if (buffer.size() >= 4) {
                    memcpy(buffer.data(), &targetID, 4);
                }

                if (existingLutIdxByID.count(targetID)) {
                    int idx = existingLutIdxByID[targetID];
                    ap->Entries[idx].Length = (uint32_t)buffer.size();
                }
                else {
                    LookupEntry newEntry;
                    newEntry.SoundID = targetID;
                    newEntry.Length = (uint32_t)buffer.size();
                    newEntry.Offset = 0;
                    existingLutIdxByID[targetID] = (int)ap->Entries.size();
                    ap->Entries.push_back(newEntry);
                }

                ap->ModifiedCache[targetID] = buffer;

                if (isNewSymbol && hIdx != -1) {
                    InjectHeaderDefinition(hIdx, symUpper, targetID);
                    headerSymbols[symUpper] = targetID;
                    headerModified = true;
                }

                if (!symUpper.empty()) {
                    g_ResolvedSoundIDs[headerLower][symUpper] = targetID;
                }
                if (asset.EntryID > 0) {
                    g_ResolvedSoundIDsByOrigID[headerLower][asset.EntryID] = targetID;
                }

                asset.IsHandled = true;
                audioInjected = true;
            }

            if (headerModified && hIdx != -1) {
                SaveEnumEntryToDisk(hIdx);
            }

            if (audioInjected) {
                ap->IsDirty = true;
                bank->IsDirty = true;
            }
        }
    }

    static void BuildNeedListForMod(const ModEntry& mod, std::set<std::string>& outNeedList) {
        std::string modDataPath = mod.ModFolderPath + "\\Data";
        if (!fs::exists(modDataPath)) return;

        for (const auto& entry : fs::recursive_directory_iterator(modDataPath)) {
            if (entry.is_directory()) {
                std::string dirName = entry.path().filename().string();
                if (dirName.size() > 4) {
                    std::string ext = dirName.substr(dirName.size() - 4);
                    std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
                    if (ext == ".big" || ext == ".lut" || ext == ".lug") {
                        std::transform(dirName.begin(), dirName.end(), dirName.begin(), ::tolower);
                        outNeedList.insert(dirName);
                    }
                }
            }
            else if (entry.is_regular_file()) {
                std::string ext = entry.path().extension().string();
                std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
                if (ext == ".h" || ext == ".bin") {
                    std::string fName = entry.path().filename().string();
                    std::transform(fName.begin(), fName.end(), fName.begin(), ::tolower);
                    outNeedList.insert(fName);
                }
            }
        }
    }
};
