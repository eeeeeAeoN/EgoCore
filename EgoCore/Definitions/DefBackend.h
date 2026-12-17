#pragma once
#include <string>
#include <vector>
#include <map>
#include <fstream>
#include <filesystem>
#include <sstream>
#include <iostream>
#include <algorithm>
#include <regex>
#include <set>
#include <shlobj.h> 
#include "TextEditor.h"
#include "ConfigBackend.h"
#include "ModPackageTracker.h"

namespace fs = std::filesystem;

enum class DefAction {
    None,
    SwitchToDef,
    SwitchToHeader,
    ExitProgram
};

struct PendingNavigation {
    DefAction Action = DefAction::None;
    std::string TargetType;
    int TargetIndex = -1;
};

struct DefEntry {
    std::string Type;
    std::string Name;
    std::string SourceFile;
    size_t StartOffset = 0;
    size_t EndOffset = 0;
};

struct EnumEntry {
    std::string Name;
    std::string FullContent;
    std::string FilePath;
    size_t StartOffset = 0;
    size_t EndOffset = 0;
};

struct DefContext {
    std::string Name;
    std::string RelativePath;
    std::string AddonFileName;
    std::map<std::string, std::vector<DefEntry>> CategorizedDefs; // Cache
    bool IsLoaded = false;

    DefContext(std::string n, std::string r, std::string a)
        : Name(n), RelativePath(r), AddonFileName(a) {
    }
    DefContext() {}
};

struct DefWorkspace {
    std::string RootPath;
    bool IsLoaded = false;

    int ActiveContextIndex = 0;
    std::vector<DefContext> Contexts;

    std::map<std::string, std::vector<DefEntry>> CategorizedDefs;
    std::string SelectedType;
    int SelectedEntryIndex = -1;
    char FilterText[128] = "";
    bool ShowMarkedOnly = false;

    std::vector<EnumEntry> AllEnums;
    int SelectedEnumIndex = -1;
    char HeaderFilter[128] = "";
    bool ShowMarkedHeadersOnly = false;

    std::unordered_map<std::string, std::vector<int>> EnumMemberLookup;
    std::unordered_map<std::string, std::vector<std::pair<std::string, int>>> DefEntryLookup;

    PendingNavigation PendingNav;
    bool TriggerUnsavedPopup = false;
    bool ShowDefsMode = true;

    std::string OriginalContent;
    float EditorFontScale = 1.0f;
    bool IsSearchOpen = false;
    char SearchBuffer[128] = "";
    bool SearchCaseSensitive = false;

    TextEditor Editor;

    DefWorkspace() {
        Contexts = {
            { "Game Defs",     "Defs",              "EgoCoreDefs_Addons.def" },
            { "Script Defs",   "Defs\\ScriptDefs",   "EgoCoreScriptDefs_Addons.def" },
            { "Frontend Defs", "Defs\\FrontEndDefs", "EgoCoreFrontEndDefs_Addons.def" }
        };

        auto lang = TextEditor::LanguageDefinition::CPlusPlus();
        Editor.SetLanguageDefinition(lang);
        Editor.SetPalette(TextEditor::GetDarkPalette());
        Editor.SetShowWhitespaces(false);
    }

    int SavedUndoIndex = 0;

    bool IsDirty() const {
        if (ShowDefsMode) {
            if (SelectedType.empty() || SelectedEntryIndex == -1) return false;
        }
        else {
            if (SelectedEnumIndex == -1) return false;
        }
        if (Editor.GetUndoIndex() == SavedUndoIndex) return false;
        return Editor.GetText() != OriginalContent;
    }
};

inline DefWorkspace g_DefWorkspace;
inline std::vector<std::string> g_AvailableSoundBanks;

static std::string CreateCommentMaskedString(const std::string& input) {
    std::string masked = input;
    bool inBlockComment = false;
    bool inLineComment = false;
    bool inString = false;

    for (size_t i = 0; i < masked.length(); ++i) {
        if (inBlockComment) {
            // End of block comment
            if (i + 1 < masked.length() && masked[i] == '*' && masked[i + 1] == '/') {
                masked[i] = ' '; masked[i + 1] = ' '; inBlockComment = false; i++;
            }
            // Replace with spaces, but keep newlines so offsets don't break
            else if (masked[i] != '\n' && masked[i] != '\r') masked[i] = ' ';
        }
        else if (inLineComment) {
            if (masked[i] == '\n') inLineComment = false;
            else if (masked[i] != '\r') masked[i] = ' ';
        }
        else if (inString) {
            if (masked[i] == '"' && (i == 0 || masked[i - 1] != '\\')) inString = false;
        }
        else {
            if (masked[i] == '"') inString = true;
            else if (i + 1 < masked.length() && masked[i] == '/' && masked[i + 1] == '*') {
                masked[i] = ' '; masked[i + 1] = ' '; inBlockComment = true; i++;
            }
            else if (i + 1 < masked.length() && masked[i] == '/' && masked[i + 1] == '/') {
                masked[i] = ' '; masked[i + 1] = ' '; inLineComment = true; i++;
            }
        }
    }
    return masked;
}

inline void ScanSoundBanks() {
    g_AvailableSoundBanks.clear();

    auto addUniqueBank = [&](const std::string& val) {
        if (val.empty()) return;
        std::string valLower = val;
        std::transform(valLower.begin(), valLower.end(), valLower.begin(), ::tolower);
        for (const auto& s : g_AvailableSoundBanks) {
            std::string sLower = s;
            std::transform(sLower.begin(), sLower.end(), sLower.begin(), ::tolower);
            if (sLower == valLower) return;
        }
        g_AvailableSoundBanks.push_back(val);
    };

    if (g_DefWorkspace.CategorizedDefs.count("SOUND_SETUP")) {
        const auto& entries = g_DefWorkspace.CategorizedDefs["SOUND_SETUP"];
        for (const auto& entry : entries) {
            if (entry.Name == "ENGLISH_SOUND_SETUP") {
                std::ifstream file(entry.SourceFile, std::ios::binary);
                if (file.is_open()) {
                    file.seekg(entry.StartOffset);
                    size_t len = entry.EndOffset - entry.StartOffset;
                    std::string content(len, '\0');
                    file.read(&content[0], len);
                    file.close();

                    std::regex lutRegex(R"(\"([a-zA-Z0-9_\-\.]+\.lut)\")", std::regex::icase);
                    auto begin = std::sregex_iterator(content.begin(), content.end(), lutRegex);
                    auto end = std::sregex_iterator();

                    for (std::sregex_iterator i = begin; i != end; ++i) {
                        addUniqueBank((*i)[1].str());
                    }
                }
                break;
            }
        }
    }

    // Also discover any .lut speech banks present on disk under Data\Lang\<Lang>\
    // so all installed dialogue banks (including dialogue2.lut and scriptdialogue2.lut) are always available.
    std::string root = !g_DefWorkspace.RootPath.empty() ? g_DefWorkspace.RootPath : g_AppConfig.GameRootPath;
    if (!root.empty()) {
        const char* langs[] = { "English", "French", "Italian", "Chinese", "German", "Korean", "Japanese", "Spanish" };
        for (const char* l : langs) {
            std::string langDir = root + "\\Data\\Lang\\" + std::string(l);
            if (!fs::exists(langDir)) continue;
            try {
                for (const auto& f : fs::directory_iterator(langDir)) {
                    if (!f.is_regular_file()) continue;
                    std::string ext = f.path().extension().string();
                    std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
                    if (ext == ".lut") {
                        addUniqueBank(f.path().filename().string());
                    }
                }
            }
            catch (...) {}
            break;
        }
    }

    if (g_AvailableSoundBanks.empty()) {
        g_AvailableSoundBanks.push_back("dialogue.lut");
        g_AvailableSoundBanks.push_back("dialogue2.lut");
        g_AvailableSoundBanks.push_back("scriptdialogue.lut");
        g_AvailableSoundBanks.push_back("scriptdialogue2.lut");
    }
}

inline void BuildEnumMemberLookup() {
    g_DefWorkspace.EnumMemberLookup.clear();

    for (int i = 0; i < (int)g_DefWorkspace.AllEnums.size(); i++) {
        std::string content = g_DefWorkspace.AllEnums[i].FullContent;

        size_t openBrace = content.find('{');
        size_t closeBrace = content.rfind('}');
        if (openBrace == std::string::npos || closeBrace == std::string::npos) continue;

        std::string body = content.substr(openBrace + 1, closeBrace - openBrace - 1);

        std::regex re(R"(([A-Za-z0-9_]+)\s*(?:=.*?)?(?:,|$))");
        auto begin = std::sregex_iterator(body.begin(), body.end(), re);
        auto end = std::sregex_iterator();

        for (auto it = begin; it != end; ++it) {
            std::string val = (*it)[1].str();
            if (val != "force_dword" && val != "FORCE_DWORD") {
                // Force Uppercase for safe lookup
                std::string upperVal = val;
                std::transform(upperVal.begin(), upperVal.end(), upperVal.begin(), ::toupper);

                auto& vec = g_DefWorkspace.EnumMemberLookup[upperVal];
                if (std::find(vec.begin(), vec.end(), i) == vec.end()) {
                    vec.push_back(i);
                }
            }
        }
    }
}

inline void BuildDefEntryLookup() {
    g_DefWorkspace.DefEntryLookup.clear();
    for (const auto& [type, entries] : g_DefWorkspace.CategorizedDefs) {
        for (int i = 0; i < (int)entries.size(); i++) {
            // Force Uppercase for safe lookup
            std::string upperName = entries[i].Name;
            std::transform(upperName.begin(), upperName.end(), upperName.begin(), ::toupper);

            g_DefWorkspace.DefEntryLookup[upperName].push_back({ type, i });
        }
    }
}

inline void LoadHeadersFromDir(const std::string& rootPath) {
    g_DefWorkspace.AllEnums.clear();
    std::set<std::string> visitedFiles;
    std::regex enumRegex(R"(enum\s+(\w+)\s*(\{[\s\S]*?\};))");
    std::string searchPath = rootPath + "\\Data\\Defs";
    try {
        if (!fs::exists(searchPath)) return;
        for (const auto& entry : fs::recursive_directory_iterator(searchPath)) {
            std::string pathStr = entry.path().string();
            std::string pathLower = pathStr;
            std::transform(pathLower.begin(), pathLower.end(), pathLower.begin(), ::tolower);
            if (pathLower.find("devheaders") != std::string::npos) continue;
            if (pathLower.find("retailheaders") != std::string::npos && pathLower.find("xbox") != std::string::npos) continue;
            std::string ext = entry.path().extension().string();
            if (ext == ".h" || ext == ".def") {
                if (visitedFiles.count(pathStr)) continue;
                visitedFiles.insert(pathStr);
                std::ifstream file(entry.path(), std::ios::binary);
                if (file.is_open()) {
                    std::stringstream buffer;
                    buffer << file.rdbuf();
                    std::string content = buffer.str();

                    // Create the safe Ghost string
                    std::string maskedContent = CreateCommentMaskedString(content);

                    // Run regex on the Ghost string (Commented enums are invisible)
                    auto words_begin = std::sregex_iterator(maskedContent.begin(), maskedContent.end(), enumRegex);
                    auto words_end = std::sregex_iterator();

                    for (std::sregex_iterator i = words_begin; i != words_end; ++i) {
                        std::smatch match = *i;
                        EnumEntry newEnum;
                        newEnum.Name = match[1].str();
                        newEnum.FilePath = pathStr;
                        newEnum.StartOffset = match.position(0);
                        newEnum.EndOffset = newEnum.StartOffset + match.length(0);

                        // Extract actual data using original content so inner comments are preserved
                        newEnum.FullContent = content.substr(newEnum.StartOffset, newEnum.EndOffset - newEnum.StartOffset);
                        g_DefWorkspace.AllEnums.push_back(newEnum);
                    }
                }
            }
        }
    }
    catch (...) {}
    std::sort(g_DefWorkspace.AllEnums.begin(), g_DefWorkspace.AllEnums.end(), [](const EnumEntry& a, const EnumEntry& b) { return a.Name < b.Name; });
    if (g_AppConfig.EnableLookupGeneration) BuildEnumMemberLookup();
}

inline std::vector<std::string> GetEnumMembers(const std::string& enumName) {
    std::vector<std::string> members;

    int idx = -1;
    for (int i = 0; i < (int)g_DefWorkspace.AllEnums.size(); i++) {
        if (g_DefWorkspace.AllEnums[i].Name == enumName) {
            idx = i;
            break;
        }
    }
    if (idx == -1) return members;

    std::string content = g_DefWorkspace.AllEnums[idx].FullContent;

    size_t openBrace = content.find('{');
    size_t closeBrace = content.rfind('}');
    if (openBrace == std::string::npos || closeBrace == std::string::npos) return members;

    std::string body = content.substr(openBrace + 1, closeBrace - openBrace - 1);

    std::regex re(R"(([A-Z0-9_]+)\s*(?:=.*?)?(?:,|$))");
    auto begin = std::sregex_iterator(body.begin(), body.end(), re);
    auto end = std::sregex_iterator();

    for (auto i = begin; i != end; ++i) {
        std::smatch match = *i;
        std::string val = match[1].str();
        if (val != "force_dword" && val != "FORCE_DWORD") {
            members.push_back(val);
        }
    }
    return members;
}

inline void ScanFileForDefs(const fs::path& filePath) {
    std::ifstream file(filePath, std::ios::binary);
    if (!file.is_open()) return;
    std::string content((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());

    // Create the safe Ghost string
    std::string maskedContent = CreateCommentMaskedString(content);

    size_t cursor = 0;
    while (true) {
        // Search using the Ghost string (Commented-out defs are invisible here)
        size_t defStart = maskedContent.find("#definition", cursor);
        if (defStart == std::string::npos) break;
        size_t defEnd = maskedContent.find("#end_definition", defStart);
        if (defEnd == std::string::npos) break;
        defEnd += 15;

        size_t lineEnd = content.find('\n', defStart);
        std::string headerLine = content.substr(defStart, lineEnd - defStart);
        std::stringstream ss(headerLine);
        std::string token, type, name;
        ss >> token >> type >> name;

        if (!type.empty() && !name.empty()) {
            DefEntry entry;
            entry.Type = type; entry.Name = name; entry.SourceFile = filePath.string();
            entry.StartOffset = defStart; entry.EndOffset = defEnd;
            g_DefWorkspace.CategorizedDefs[type].push_back(entry);
        }
        cursor = defEnd;
    }
}

inline void LoadDefsFromFolder(const std::string& rootPath, bool forceScan = false) {
    g_DefWorkspace.IsLoaded = false;
    g_DefWorkspace.RootPath = rootPath;
    if (g_DefWorkspace.ActiveContextIndex < 0 || g_DefWorkspace.ActiveContextIndex >= g_DefWorkspace.Contexts.size()) g_DefWorkspace.ActiveContextIndex = 0;

    DefContext& ctx = g_DefWorkspace.Contexts[g_DefWorkspace.ActiveContextIndex];

    // FAST PATH: Pull from Cache
    if (!forceScan && ctx.IsLoaded) {
        g_DefWorkspace.CategorizedDefs = ctx.CategorizedDefs;
        g_DefWorkspace.SelectedType = ""; g_DefWorkspace.SelectedEntryIndex = -1; g_DefWorkspace.Editor.SetText("");
        g_DefWorkspace.IsLoaded = true;
        LoadHeadersFromDir(rootPath);
        ScanSoundBanks();

        return;
    }

    // SLOW PATH: Hard Drive Scan
    g_DefWorkspace.CategorizedDefs.clear();
    std::string searchPath = rootPath + "\\Data\\" + ctx.RelativePath;
    std::vector<std::string> visitedPaths;
    if (fs::exists(searchPath)) {
        for (const auto& entry : fs::recursive_directory_iterator(searchPath)) {
            std::string pathStr = entry.path().string();
            std::string pathLower = pathStr;
            std::transform(pathLower.begin(), pathLower.end(), pathLower.begin(), ::tolower);
            if (pathLower.find("devheaders") != std::string::npos) continue;
            if (g_DefWorkspace.ActiveContextIndex == 0) {
                if (pathLower.find("\\scriptdefs") != std::string::npos || pathLower.find("/scriptdefs") != std::string::npos) continue;
                if (pathLower.find("\\frontenddefs") != std::string::npos || pathLower.find("/frontenddefs") != std::string::npos) continue;
            }
            if (entry.is_regular_file()) {
                std::string ext = entry.path().extension().string();
                if (ext == ".def" || ext == ".tpl") {
                    bool alreadyScanned = false;
                    for (const auto& v : visitedPaths) { if (v == pathStr) { alreadyScanned = true; break; } }
                    if (!alreadyScanned) { visitedPaths.push_back(pathStr); ScanFileForDefs(entry.path()); }
                }
            }
        }
    }

    // Save to Cache
    ctx.CategorizedDefs = g_DefWorkspace.CategorizedDefs;
    ctx.IsLoaded = true;

    LoadHeadersFromDir(rootPath);
    ScanSoundBanks();
    g_DefWorkspace.SelectedType = ""; g_DefWorkspace.SelectedEntryIndex = -1; g_DefWorkspace.Editor.SetText("");

    if (g_AppConfig.EnableLookupGeneration) BuildDefEntryLookup();

    g_DefWorkspace.IsLoaded = true;
}

inline void CreateNewDef(const std::string& type) {
    if (g_DefWorkspace.RootPath.empty()) return;
    std::string baseName = "New_Entry";
    std::string candidateName = baseName;
    int counter = 1;
    auto& entries = g_DefWorkspace.CategorizedDefs[type];
    bool exists;
    do {
        exists = false;
        for (const auto& e : entries) { if (e.Name == candidateName) { exists = true; break; } }
        if (exists) { candidateName = baseName + "_" + std::to_string(counter++); }
    } while (exists);
    DefContext& ctx = g_DefWorkspace.Contexts[g_DefWorkspace.ActiveContextIndex];
    std::string targetFile = g_DefWorkspace.RootPath + "\\Data\\" + ctx.RelativePath + "\\" + ctx.AddonFileName;
    fs::path p(targetFile);
    if (!fs::exists(p.parent_path())) fs::create_directories(p.parent_path());
    std::ofstream file(targetFile, std::ios::app);
    if (file.is_open()) {
        file << "\n\n";
        file << "#definition " << type << " " << candidateName << "\n\n";
        file << "// Contents\n\n";
        file << "#end_definition\n";
        file.close();
        LoadDefsFromFolder(g_DefWorkspace.RootPath, true);
    }
}

inline void DeleteDefEntry(const DefEntry& entry) {
    std::string bankFileName = std::filesystem::path(entry.SourceFile).filename().string();
    ModPackageTracker::RemoveMark(bankFileName, entry.Name);

    std::ifstream inFile(entry.SourceFile, std::ios::binary);
    if (!inFile.is_open()) return;
    std::string content((std::istreambuf_iterator<char>(inFile)), std::istreambuf_iterator<char>());
    inFile.close();
    if (content.size() < entry.EndOffset) return;
    size_t cutStart = entry.StartOffset;
    size_t cutEnd = entry.EndOffset;
    while (cutStart > 0) {
        size_t lineStart = content.rfind('\n', cutStart - 1);
        if (lineStart == std::string::npos) lineStart = 0; else lineStart += 1;
        if (lineStart >= cutStart) break;
        size_t prevLineEnd = (lineStart > 0) ? lineStart - 1 : 0;
        size_t prevLineStart = content.rfind('\n', (prevLineEnd > 0 ? prevLineEnd - 1 : 0));
        if (prevLineStart == std::string::npos) prevLineStart = 0; else prevLineStart += 1;
        std::string line = content.substr(prevLineStart, prevLineEnd - prevLineStart);
        size_t firstNonSpace = line.find_first_not_of(" \t\r");
        bool isDeletable = false;
        if (firstNonSpace == std::string::npos) isDeletable = true;
        else {
            if (line.substr(firstNonSpace, 2) == "//") isDeletable = true;
            if (line.find("#end_definition") != std::string::npos) isDeletable = false;
            if (line.find("#definition") != std::string::npos) isDeletable = false;
        }
        if (isDeletable) { cutStart = prevLineStart; if (cutStart == 0) break; }
        else break;
    }
    while (cutEnd < content.size()) {
        char c = content[cutEnd];
        if (isspace((unsigned char)c)) { cutEnd++; continue; }
        if (content.compare(cutEnd, 2, "//") == 0) {
            size_t nextLine = content.find('\n', cutEnd);
            if (nextLine == std::string::npos) cutEnd = content.size(); else cutEnd = nextLine + 1;
            continue;
        }
        break;
    }
    std::string pre = content.substr(0, cutStart);
    std::string post = content.substr(cutEnd);
    std::ofstream outFile(entry.SourceFile, std::ios::binary);
    outFile << pre << post;
    outFile.close();
    LoadDefsFromFolder(g_DefWorkspace.RootPath, true);
    g_DefWorkspace.SelectedEntryIndex = -1; g_DefWorkspace.SelectedType = ""; g_DefWorkspace.Editor.SetText("");
}

inline void SaveDefEntry(DefEntry& entry) {
    std::string newContent = g_DefWorkspace.Editor.GetText();

    std::string maskedNew = CreateCommentMaskedString(newContent);

    size_t firstDef = maskedNew.find("#definition");
    if (firstDef != std::string::npos) {
        newContent = newContent.substr(firstDef);
        maskedNew = maskedNew.substr(firstDef);
    }
    else {
        std::string correctToken = "#definition";
        if (g_DefWorkspace.OriginalContent.find("#definition_template") != std::string::npos) {
            correctToken = "#definition_template";
        }

        newContent = correctToken + " " + entry.Type + " " + entry.Name + "\n" + newContent;
        maskedNew = CreateCommentMaskedString(newContent);
    }
    size_t lastEnd = maskedNew.rfind("#end_definition");
    if (lastEnd != std::string::npos) {
        newContent = newContent.substr(0, lastEnd + 15);
    }
    else {
        if (!newContent.empty() && newContent.back() != '\n') newContent += "\n";
        newContent += "#end_definition";
    }

    std::ifstream inFile(entry.SourceFile, std::ios::binary);
    std::string fileContent((std::istreambuf_iterator<char>(inFile)), std::istreambuf_iterator<char>());
    inFile.close();

    if (fileContent.size() < entry.EndOffset) return;

    std::string pre = fileContent.substr(0, entry.StartOffset);
    std::string post = fileContent.substr(entry.EndOffset);
    std::string finalContent = pre + newContent + post;

    std::ofstream outFile(entry.SourceFile, std::ios::binary);
    outFile << finalContent;
    outFile.close();

    long long sizeDiff = (long long)newContent.size() - (long long)(entry.EndOffset - entry.StartOffset);

    for (auto& [t, list] : g_DefWorkspace.CategorizedDefs) {
        for (auto& other : list) {
            if (other.SourceFile == entry.SourceFile && other.StartOffset > entry.StartOffset) {
                other.StartOffset += sizeDiff;
                other.EndOffset += sizeDiff;
            }
        }
    }
    entry.EndOffset += sizeDiff;

    g_DefWorkspace.Editor.SetText(newContent);
    g_DefWorkspace.OriginalContent = g_DefWorkspace.Editor.GetText();
    g_DefWorkspace.SavedUndoIndex = g_DefWorkspace.Editor.GetUndoIndex();

    std::stringstream ss(newContent);
    std::string line;
    while (std::getline(ss, line)) {
        if (line.find("#definition") != std::string::npos) {
            std::stringstream ls(line);
            std::string temp, type, name;
            ls >> temp >> type >> name;
            if (!name.empty()) { entry.Name = name; } break;
        }
    }

    g_DefWorkspace.Contexts[g_DefWorkspace.ActiveContextIndex].CategorizedDefs = g_DefWorkspace.CategorizedDefs;
}

inline void SaveHeaderEntry(EnumEntry& entry) {
    std::string newContent = g_DefWorkspace.Editor.GetText();
    std::ifstream inFile(entry.FilePath, std::ios::binary);
    std::string fileContent((std::istreambuf_iterator<char>(inFile)), std::istreambuf_iterator<char>());
    inFile.close();
    if (fileContent.size() < entry.EndOffset) return;
    std::string pre = fileContent.substr(0, entry.StartOffset);
    std::string post = fileContent.substr(entry.EndOffset);
    std::string finalContent = pre + newContent + post;
    std::ofstream outFile(entry.FilePath, std::ios::binary);
    outFile << finalContent; outFile.close();
    long long sizeDiff = (long long)newContent.size() - (long long)(entry.EndOffset - entry.StartOffset);
    for (auto& other : g_DefWorkspace.AllEnums) {
        if (other.FilePath == entry.FilePath && other.StartOffset > entry.StartOffset) {
            other.StartOffset += sizeDiff; other.EndOffset += sizeDiff;
        }
    }
    entry.EndOffset += sizeDiff;
    entry.FullContent = newContent;
    g_DefWorkspace.Editor.SetText(newContent);
    g_DefWorkspace.OriginalContent = g_DefWorkspace.Editor.GetText();
    g_DefWorkspace.SavedUndoIndex = g_DefWorkspace.Editor.GetUndoIndex();
}

inline void LoadDefContent(DefEntry& entry);

inline void DuplicateDefEntry(DefEntry entry) {
    if (entry.SourceFile.empty() || !fs::exists(entry.SourceFile)) return;

    std::ifstream inFile(entry.SourceFile, std::ios::binary);
    if (!inFile.is_open()) return;
    std::string content((std::istreambuf_iterator<char>(inFile)), std::istreambuf_iterator<char>());
    inFile.close();

    if (content.size() < entry.EndOffset || entry.StartOffset >= entry.EndOffset) return;

    std::string entryBlock = content.substr(entry.StartOffset, entry.EndOffset - entry.StartOffset);
    std::string entryType = entry.Type;
    std::string entryName = entry.Name;
    std::string sourceFile = entry.SourceFile;

    auto& entries = g_DefWorkspace.CategorizedDefs[entryType];
    std::string newName = GenerateDuplicateName(entryName, [&](const std::string& candidate) {
        for (const auto& e : entries) {
            if (e.Name == candidate) return true;
        }
        return false;
    });

    size_t firstLineEnd = entryBlock.find('\n');
    std::string headerLine = (firstLineEnd != std::string::npos) ? entryBlock.substr(0, firstLineEnd) : entryBlock;
    size_t namePos = headerLine.rfind(entryName);
    std::string replacedBlock = entryBlock;
    if (namePos != std::string::npos) {
        replacedBlock.replace(namePos, entryName.length(), newName);
    }

    std::ofstream outFile(sourceFile, std::ios::app | std::ios::binary);
    if (outFile.is_open()) {
        outFile << "\n\n" << replacedBlock << "\n";
        outFile.close();
    }

    LoadDefsFromFolder(g_DefWorkspace.RootPath, true);
    g_DefWorkspace.SelectedType = entryType;
    auto& newEntries = g_DefWorkspace.CategorizedDefs[entryType];
    for (int i = 0; i < (int)newEntries.size(); ++i) {
        if (newEntries[i].Name == newName) {
            g_DefWorkspace.SelectedEntryIndex = i;
            LoadDefContent(newEntries[i]);
            break;
        }
    }
}

inline void LoadDefContent(DefEntry& entry) {
    std::ifstream file(entry.SourceFile, std::ios::binary);
    if (!file.is_open()) return;
    file.seekg(entry.StartOffset);
    size_t len = entry.EndOffset - entry.StartOffset;
    std::string buffer(len, '\0');
    file.read(&buffer[0], len);
    g_DefWorkspace.Editor.SetText(buffer);
    g_DefWorkspace.OriginalContent = g_DefWorkspace.Editor.GetText();
    g_DefWorkspace.SavedUndoIndex = g_DefWorkspace.Editor.GetUndoIndex();
}

inline void LoadHeaderContent(EnumEntry& entry) {
    g_DefWorkspace.Editor.SetText(entry.FullContent);
    g_DefWorkspace.OriginalContent = g_DefWorkspace.Editor.GetText();
    g_DefWorkspace.SavedUndoIndex = g_DefWorkspace.Editor.GetUndoIndex();
}

inline void FindNextInEditor() {
    if (!g_DefWorkspace.IsLoaded) return;
    std::string query = g_DefWorkspace.SearchBuffer;
    if (query.empty()) return;
    auto lines = g_DefWorkspace.Editor.GetTextLines();
    auto cursor = g_DefWorkspace.Editor.GetCursorPosition();
    int startLine = cursor.mLine;
    int startCol = cursor.mColumn + 1;
    auto charsMatch = [](char a, char b, bool caseSensitive) { if (caseSensitive) return a == b; return std::tolower(a) == std::tolower(b); };
    auto searchInLine = [&](const std::string& line, size_t fromCol) -> int {
        if (fromCol >= line.length()) return -1;
        if (line.length() - fromCol < query.length()) return -1;
        for (size_t i = fromCol; i <= line.length() - query.length(); i++) {
            bool match = true;
            for (size_t j = 0; j < query.length(); j++) { if (!charsMatch(line[i + j], query[j], g_DefWorkspace.SearchCaseSensitive)) { match = false; break; } }
            if (match) return (int)i;
        } return -1;
        };
    for (int pass = 0; pass < 2; pass++) {
        int beginLine = (pass == 0) ? startLine : 0;
        int endLine = (pass == 0) ? (int)lines.size() : startLine + 1;
        for (int i = beginLine; i < endLine; i++) {
            if (i >= (int)lines.size()) continue;
            int searchFrom = (pass == 0 && i == startLine) ? startCol : 0;
            int foundCol = searchInLine(lines[i], searchFrom);
            if (foundCol != -1) { TextEditor::Coordinates pos(i, foundCol); g_DefWorkspace.Editor.SetCursorPosition(pos); return; }
        }
    }
}

inline bool ReplaceAndSaveEnum(const std::string& enumName, const std::string& newBody) {
    int idx = -1;
    for (int i = 0; i < (int)g_DefWorkspace.AllEnums.size(); i++) {
        if (g_DefWorkspace.AllEnums[i].Name == enumName) {
            idx = i; break;
        }
    }
    if (idx == -1) return false;

    EnumEntry& entry = g_DefWorkspace.AllEnums[idx];

    std::string newContent = "enum " + enumName + "\n{\n" + newBody + "};";

    std::ifstream inFile(entry.FilePath, std::ios::binary);
    if (!inFile.is_open()) return false;
    std::string fileContent((std::istreambuf_iterator<char>(inFile)), std::istreambuf_iterator<char>());
    inFile.close();

    size_t startOff = entry.StartOffset;
    size_t endOff = entry.EndOffset;
    if (fileContent.size() < endOff || startOff >= endOff) {
        std::string masked = CreateCommentMaskedString(fileContent);
        std::regex re("enum\\s+" + entry.Name + "\\s*\\{[\\s\\S]*?\\};");
        std::smatch m;
        if (!std::regex_search(masked, m, re)) return false;
        startOff = (size_t)m.position(0);
        endOff = startOff + (size_t)m.length(0);
        entry.StartOffset = startOff;
        entry.EndOffset = endOff;
    }

    std::string pre = fileContent.substr(0, startOff);
    std::string post = fileContent.substr(endOff);
    std::string finalContent = pre + newContent + post;

    std::ofstream outFile(entry.FilePath, std::ios::binary | std::ios::trunc);
    if (!outFile.is_open()) return false;
    outFile << finalContent;
    outFile.close();

    long long sizeDiff = (long long)newContent.size() - (long long)(endOff - startOff);

    for (auto& other : g_DefWorkspace.AllEnums) {
        if (other.FilePath == entry.FilePath && other.StartOffset > startOff) {
            other.StartOffset += sizeDiff;
            other.EndOffset += sizeDiff;
        }
    }
    entry.EndOffset = startOff + newContent.size();
    entry.FullContent = newContent;

    if (g_DefWorkspace.ShowDefsMode == false && g_DefWorkspace.SelectedEnumIndex == idx) {
        g_DefWorkspace.Editor.SetText(newContent);
        g_DefWorkspace.OriginalContent = newContent;
        g_DefWorkspace.SavedUndoIndex = g_DefWorkspace.Editor.GetUndoIndex();
    }
    return true;
}

inline bool SaveEnumEntryToDisk(int idx) {
    if (idx < 0 || idx >= (int)g_DefWorkspace.AllEnums.size()) return false;
    EnumEntry& entry = g_DefWorkspace.AllEnums[idx];

    std::ifstream inFile(entry.FilePath, std::ios::binary);
    if (!inFile.is_open()) {
        std::ofstream outFile(entry.FilePath, std::ios::binary | std::ios::trunc);
        if (!outFile.is_open()) return false;
        outFile << entry.FullContent;
        outFile.close();
        entry.StartOffset = 0;
        entry.EndOffset = entry.FullContent.size();
        return true;
    }
    std::string fileContent((std::istreambuf_iterator<char>(inFile)), std::istreambuf_iterator<char>());
    inFile.close();

    size_t startOff = entry.StartOffset;
    size_t endOff = entry.EndOffset;
    if (fileContent.size() < endOff || startOff >= endOff) {
        std::string masked = CreateCommentMaskedString(fileContent);
        std::regex re("enum\\s+" + entry.Name + "\\s*\\{[\\s\\S]*?\\};");
        std::smatch m;
        if (!std::regex_search(masked, m, re)) {
            std::ofstream outFile(entry.FilePath, std::ios::binary | std::ios::trunc);
            if (!outFile.is_open()) return false;
            outFile << entry.FullContent;
            outFile.close();
            entry.StartOffset = 0;
            entry.EndOffset = entry.FullContent.size();
            return true;
        }
        startOff = (size_t)m.position(0);
        endOff = startOff + (size_t)m.length(0);
        entry.StartOffset = startOff;
        entry.EndOffset = endOff;
    }

    std::string pre = fileContent.substr(0, startOff);
    std::string post = fileContent.substr(endOff);
    std::string finalContent = pre + entry.FullContent + post;

    std::ofstream outFile(entry.FilePath, std::ios::binary | std::ios::trunc);
    if (!outFile.is_open()) return false;
    outFile << finalContent;
    outFile.close();

    long long sizeDiff = (long long)entry.FullContent.size() - (long long)(endOff - startOff);
    for (auto& other : g_DefWorkspace.AllEnums) {
        if (other.FilePath == entry.FilePath && other.StartOffset > startOff) {
            other.StartOffset += sizeDiff;
            other.EndOffset += sizeDiff;
        }
    }
    entry.EndOffset = startOff + entry.FullContent.size();

    if (g_DefWorkspace.ShowDefsMode == false && g_DefWorkspace.SelectedEnumIndex == idx) {
        g_DefWorkspace.Editor.SetText(entry.FullContent);
        g_DefWorkspace.OriginalContent = entry.FullContent;
        g_DefWorkspace.SavedUndoIndex = g_DefWorkspace.Editor.GetUndoIndex();
    }
    return true;
}