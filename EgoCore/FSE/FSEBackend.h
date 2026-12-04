#pragma once
#include <string>
#include <vector>
#include <filesystem>
#include <fstream>
#include <regex>
#include <iostream>
#include "TextEditor.h"
#include "ConfigBackend.h"
#include "ModPackageTracker.h"

namespace fs = std::filesystem;

enum class EFSEItemType { None, QuestMain, Entity, ExtraScript };

struct FSEEntity {
    std::string Name;
    std::string File;
    int ID;
};

struct FSEQuest {
    std::string Key;
    std::string Name;
    std::string File;
    int ID = 0;
    std::string Section;
    bool HasSection = false;
    bool IsMaster = false;
    bool NoMasterData = false;
    std::vector<FSEEntity> Entities;
    std::vector<std::string> ExtraScripts;

    std::string GetFolder() const {
        if (!File.empty()) {
            fs::path parent = fs::path(File).parent_path();
            if (!parent.empty()) return parent.generic_string();
        }
        return !Key.empty() ? Key : Name;
    }

    std::string GetMainFileStem() const {
        if (!File.empty()) {
            return fs::path(File).filename().string();
        }
        return !Key.empty() ? Key : Name;
    }
};

struct FSEDragPayload {
    int QuestIndex = -1;
    int EntityIndex = -1;
    int ScriptType = 0; // 0: Whole Quest, 1: Main Script, 2: Extra Script, 3: Entity Script
    char ExtraScriptName[128] = { 0 };
};

struct FSEWorkspace {
    bool IsInstalled = false;
    std::string FSERoot;
    std::vector<FSEQuest> Quests;

    TextEditor Editor;
    std::string ActiveFilePath;
    std::string OriginalContent;
    bool IsLoaded = false;
    bool ShowMarkedOnly = false;

    float EditorFontScale = 1.0f;
    bool IsSearchOpen = false;
    char SearchBuffer[128] = "";
    bool SearchCaseSensitive = false;

    EFSEItemType ActiveItemType = EFSEItemType::None;
    int ActiveQuestIdx = -1;
    int ActiveEntityIdx = -1;
    std::string ActiveExtraScriptName = "";

    FSEWorkspace() {
        auto lang = TextEditor::LanguageDefinition::Lua();
        Editor.SetLanguageDefinition(lang);
        Editor.SetPalette(TextEditor::GetDarkPalette());
        Editor.SetShowWhitespaces(false);
    }

    int SavedUndoIndex = 0;

    bool IsDirty() const {
        if (ActiveFilePath.empty()) return false;
        if (Editor.GetUndoIndex() == SavedUndoIndex) return false;
        return Editor.GetText() != OriginalContent;
    }
};

inline FSEWorkspace g_FSEWorkspace;

inline bool CheckFSEInstalled(const std::string& gameRoot) {
    if (gameRoot.empty()) return false;
    fs::path dllPath = fs::path(gameRoot) / "FableScriptExtender.dll";
    g_FSEWorkspace.FSERoot = (fs::path(gameRoot) / "FSE").string();
    g_FSEWorkspace.IsInstalled = fs::exists(dllPath) && fs::exists(g_FSEWorkspace.FSERoot);
    return g_FSEWorkspace.IsInstalled;
}

inline void ScanExtraScripts(FSEQuest& quest) {
    quest.ExtraScripts.clear();
    std::string folder = quest.GetFolder();
    std::string mainStem = quest.GetMainFileStem();
    fs::path questDir = fs::path(g_FSEWorkspace.FSERoot) / folder;
    if (!fs::exists(questDir)) return;

    for (const auto& entry : fs::directory_iterator(questDir)) {
        if (entry.is_regular_file() && entry.path().extension() == ".lua") {
            std::string filename = entry.path().stem().string();
            if (filename != mainStem) {
                quest.ExtraScripts.push_back(filename);
            }
        }
    }
}

inline void LoadQuestsLua() {
    g_FSEWorkspace.Quests.clear();
    g_FSEWorkspace.IsLoaded = true;

    if (!g_FSEWorkspace.IsInstalled) return;

    std::string questsFile = (fs::path(g_FSEWorkspace.FSERoot) / "quests.lua").string();
    if (!fs::exists(questsFile)) return;

    std::ifstream file(questsFile);
    std::string line;

    FSEQuest currentQuest;
    bool inQuest = false;
    bool inEntities = false;

    std::regex questStartRegex(R"(([a-zA-Z0-9_]+)\s*=\s*\{)");
    std::regex propNameRegex(R"(\bname\s*=\s*["']([^"']*)["'])");
    std::regex propFileRegex(R"(\bfile\s*=\s*["']([^"']*)["'])");
    std::regex propIdRegex(R"(\bid\s*=\s*(\d+))");
    std::regex propSectionRegex(R"(\bsection\s*=\s*["']([^"']*)["'])");
    std::regex propIsMasterRegex(R"(\bis_master\s*=\s*(true|false))");
    std::regex propNoMasterDataRegex(R"(\bno_master_data\s*=\s*(true|false))");
    std::regex entityScriptsStartRegex(R"(\bentity_scripts\s*=\s*\{)");
    std::regex keyedEntityRegex(R"(([a-zA-Z0-9_]+)\s*=\s*\{([^}]*)\})");
    std::regex anonEntityRegex(R"(\{([^}]*)\})");

    auto parseEntitiesFromText = [&](const std::string& text) {
        std::smatch km;
        if (std::regex_search(text, km, keyedEntityRegex)) {
            FSEEntity e;
            e.Name = km[1].str();
            e.ID = 0;
            std::string body = km[2].str();
            std::smatch m;
            if (std::regex_search(body, m, propNameRegex)) e.Name = m[1].str();
            if (std::regex_search(body, m, propFileRegex)) e.File = m[1].str();
            if (std::regex_search(body, m, propIdRegex)) e.ID = std::stoi(m[1].str());
            if (!e.Name.empty() && !e.File.empty()) {
                currentQuest.Entities.push_back(e);
            }
            return;
        }

        std::sregex_iterator it(text.begin(), text.end(), anonEntityRegex);
        std::sregex_iterator end;
        for (; it != end; ++it) {
            std::string body = (*it)[1].str();
            FSEEntity e;
            e.ID = 0;
            std::smatch m;
            if (std::regex_search(body, m, propNameRegex)) e.Name = m[1].str();
            if (std::regex_search(body, m, propFileRegex)) e.File = m[1].str();
            if (std::regex_search(body, m, propIdRegex)) e.ID = std::stoi(m[1].str());
            if (!e.Name.empty() && !e.File.empty()) {
                currentQuest.Entities.push_back(e);
            }
        }
    };

    while (std::getline(file, line)) {
        size_t first = line.find_first_not_of(" \t\r\n");
        if (first == std::string::npos) continue;
        size_t last = line.find_last_not_of(" \t\r\n");
        std::string trimmed = line.substr(first, last - first + 1);

        if (trimmed.rfind("--", 0) == 0) continue;

        std::smatch match;

        if (!inQuest) {
            if (trimmed.find("Quests") != std::string::npos && trimmed.find('=') != std::string::npos) continue;

            if (std::regex_search(trimmed, match, questStartRegex)) {
                inQuest = true;
                inEntities = false;
                currentQuest = FSEQuest();
                currentQuest.Key = match[1].str();
            }
        }
        else if (!inEntities) {
            if (trimmed == "}," || trimmed == "}") {
                if (currentQuest.Name.empty() && !currentQuest.Key.empty()) {
                    currentQuest.Name = currentQuest.Key;
                }
                if (!currentQuest.Name.empty()) {
                    ScanExtraScripts(currentQuest);
                    g_FSEWorkspace.Quests.push_back(currentQuest);
                }
                inQuest = false;
                continue;
            }

            if (std::regex_search(trimmed, match, propNameRegex)) currentQuest.Name = match[1].str();
            if (std::regex_search(trimmed, match, propFileRegex)) currentQuest.File = match[1].str();
            if (std::regex_search(trimmed, match, propIdRegex)) currentQuest.ID = std::stoi(match[1].str());
            if (std::regex_search(trimmed, match, propSectionRegex)) {
                currentQuest.Section = match[1].str();
                currentQuest.HasSection = true;
            }
            if (std::regex_search(trimmed, match, propIsMasterRegex)) {
                currentQuest.IsMaster = (match[1].str() == "true");
            }
            if (std::regex_search(trimmed, match, propNoMasterDataRegex)) {
                currentQuest.NoMasterData = (match[1].str() == "true");
            }

            if (std::regex_search(trimmed, match, entityScriptsStartRegex)) {
                size_t openBrace = match.position(0) + match.length(0) - 1;
                int depth = 0;
                size_t closeBrace = std::string::npos;
                for (size_t pos = openBrace; pos < trimmed.size(); ++pos) {
                    if (trimmed[pos] == '{') depth++;
                    else if (trimmed[pos] == '}') {
                        depth--;
                        if (depth == 0) {
                            closeBrace = pos;
                            break;
                        }
                    }
                }
                if (closeBrace != std::string::npos) {
                    std::string inside = trimmed.substr(openBrace + 1, closeBrace - openBrace - 1);
                    if (!inside.empty()) {
                        parseEntitiesFromText(inside);
                    }
                }
                else {
                    inEntities = true;
                }
            }
        }
        else {
            if (trimmed == "}" || trimmed == "},") {
                inEntities = false;
            }
            else {
                parseEntitiesFromText(trimmed);
            }
        }
    }
}

inline void SaveQuestsLua() {
    if (!g_FSEWorkspace.IsInstalled) return;
    std::string questsFile = (fs::path(g_FSEWorkspace.FSERoot) / "quests.lua").string();

    std::ofstream out(questsFile);
    out << "Quests = {\n\n";
    for (size_t i = 0; i < g_FSEWorkspace.Quests.size(); ++i) {
        const auto& q = g_FSEWorkspace.Quests[i];
        std::string key = !q.Key.empty() ? q.Key : q.Name;
        out << "    " << key << " = {\n";
        out << "        name = \"" << q.Name << "\",\n";
        out << "        file = \"" << q.File << "\",\n";
        out << "        id = " << q.ID << ",\n";
        if (q.HasSection) {
            out << "        section = \"" << q.Section << "\",\n";
        }
        if (q.IsMaster) {
            out << "        is_master = true,\n";
        }
        if (q.NoMasterData) {
            out << "        no_master_data = true,\n";
        }
        out << "\n";
        if (q.Entities.empty()) {
            out << "        entity_scripts = {}\n";
        }
        else {
            out << "        entity_scripts = {\n";
            for (size_t j = 0; j < q.Entities.size(); ++j) {
                const auto& e = q.Entities[j];
                out << "            { name = \"" << e.Name << "\", file = \"" << e.File << "\", id = " << e.ID << " }";
                if (j < q.Entities.size() - 1) out << ",\n";
                else out << "\n";
            }
            out << "        }\n";
        }

        out << "    }";
        if (i < g_FSEWorkspace.Quests.size() - 1) out << ",\n\n";
        else out << "\n";
    }
    out << "}\n";
    out.close();
}

inline int GetNextQuestID() {
    int maxId = 4999;
    for (const auto& q : g_FSEWorkspace.Quests) {
        if (q.ID > maxId) maxId = q.ID;
    }
    return maxId + 1;
}

inline int GetNextEntityID() {
    int maxId = 1999;
    for (const auto& q : g_FSEWorkspace.Quests) {
        for (const auto& e : q.Entities) {
            if (e.ID > maxId) maxId = e.ID;
        }
    }
    return maxId + 1;
}

inline void CreateFSEFileIfMissing(const std::string& path, const std::string& defaultContent) {
    if (!fs::exists(path)) {
        fs::create_directories(fs::path(path).parent_path());
        std::ofstream file(path);
        file << defaultContent;
        file.close();
    }
}

inline void CreateFSEQuest(const std::string& name) {
    FSEQuest q;
    q.Key = name;
    q.Name = name;
    q.File = name + "/" + name;
    q.ID = GetNextQuestID();
    g_FSEWorkspace.Quests.push_back(q);
    SaveQuestsLua();

    std::string path = (fs::path(g_FSEWorkspace.FSERoot) / name / (name + ".lua")).string();
    std::string content = "-- Quest: " + name + "\n\nfunction Init(Quest)\nend\n\nfunction Main(Quest)\nend\n\nfunction OnPersist(Quest, Context)\nend\n";
    CreateFSEFileIfMissing(path, content);

    std::string qstPath = (fs::path(g_AppConfig.GameRootPath) / "Data" / "Levels" / "FinalAlbion.qst").string();
    std::ofstream qstFile(qstPath, std::ios::app);
    if (qstFile.is_open()) {
        qstFile << "AddQuest(\"" << name << "\",\t\t\tFALSE);\n";
        qstFile.close();
    }
}

inline void CreateFSEEntity(int questIdx, const std::string& name) {
    if (questIdx < 0 || questIdx >= g_FSEWorkspace.Quests.size()) return;
    FSEQuest& q = g_FSEWorkspace.Quests[questIdx];
    std::string folder = q.GetFolder();

    FSEEntity e;
    e.Name = name;
    e.File = folder + "/Entities/" + name;
    e.ID = GetNextEntityID();
    q.Entities.push_back(e);
    SaveQuestsLua();

    std::string path = (fs::path(g_FSEWorkspace.FSERoot) / folder / "Entities" / (name + ".lua")).string();
    std::string content = "-- Entity: " + name + "\n\nfunction Init(questObject, meObject)\nend\n\nfunction Main(questObject, meObject)\nend\n";
    CreateFSEFileIfMissing(path, content);
}

inline void CreateFSEScript(int questIdx, const std::string& name) {
    if (questIdx < 0 || questIdx >= g_FSEWorkspace.Quests.size()) return;
    FSEQuest& q = g_FSEWorkspace.Quests[questIdx];

    std::string path = (fs::path(g_FSEWorkspace.FSERoot) / q.GetFolder() / (name + ".lua")).string();
    std::string content = "-- Script: " + name + "\n\nfunction Init(Quest)\nend\n";
    CreateFSEFileIfMissing(path, content);

    q.ExtraScripts.push_back(name);
}

inline void LoadFSEScriptContent(const std::string& relativePath, EFSEItemType type, int questIdx, int entityIdx = -1, const std::string& extraName = "") {
    std::string fullPath = (fs::path(g_FSEWorkspace.FSERoot) / (relativePath + ".lua")).string();

    g_FSEWorkspace.ActiveItemType = type;
    g_FSEWorkspace.ActiveQuestIdx = questIdx;
    g_FSEWorkspace.ActiveEntityIdx = entityIdx;
    g_FSEWorkspace.ActiveExtraScriptName = extraName;
    g_FSEWorkspace.ActiveFilePath = fullPath;

    if (fs::exists(fullPath)) {
        std::ifstream file(fullPath);
        std::string content((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
        g_FSEWorkspace.Editor.SetText(content);
        g_FSEWorkspace.OriginalContent = g_FSEWorkspace.Editor.GetText();
        g_FSEWorkspace.SavedUndoIndex = g_FSEWorkspace.Editor.GetUndoIndex();
    }
    else {
        g_FSEWorkspace.Editor.SetText("-- File not found: " + relativePath);
        g_FSEWorkspace.OriginalContent = "";
        g_FSEWorkspace.SavedUndoIndex = g_FSEWorkspace.Editor.GetUndoIndex();
    }
}

inline void SaveActiveFSEScript() {
    if (g_FSEWorkspace.ActiveFilePath.empty()) return;
    std::ofstream out(g_FSEWorkspace.ActiveFilePath);
    out << g_FSEWorkspace.Editor.GetText();
    out.close();
    g_FSEWorkspace.OriginalContent = g_FSEWorkspace.Editor.GetText();
    g_FSEWorkspace.SavedUndoIndex = g_FSEWorkspace.Editor.GetUndoIndex();
}

inline void DeleteFSEQuest(int questIdx) {
    if (questIdx < 0 || questIdx >= (int)g_FSEWorkspace.Quests.size()) return;
    auto& q = g_FSEWorkspace.Quests[questIdx];
    std::string questNameToDelete = q.Name;
    ModPackageTracker::RemoveMarksForQuest(questNameToDelete);
    ModPackageTracker::RemoveMark("FSE", questNameToDelete + ".lua");

    std::error_code ec;
    fs::remove_all(fs::path(g_FSEWorkspace.FSERoot) / q.GetFolder(), ec);
    g_FSEWorkspace.Quests.erase(g_FSEWorkspace.Quests.begin() + questIdx);
    SaveQuestsLua();

    std::string qstPath = (fs::path(g_AppConfig.GameRootPath) / "Data" / "Levels" / "FinalAlbion.qst").string();
    if (fs::exists(qstPath)) {
        std::ifstream qstIn(qstPath);
        std::vector<std::string> lines;
        std::string line;

        std::string targetPrefix = "AddQuest(\"" + questNameToDelete + "\"";

        while (std::getline(qstIn, line)) {
            if (line.find(targetPrefix) == std::string::npos) {
                lines.push_back(line);
            }
        }
        qstIn.close();

        std::ofstream qstOut(qstPath);
        for (const auto& l : lines) {
            qstOut << l << "\n";
        }
        qstOut.close();
    }

    if (g_FSEWorkspace.ActiveQuestIdx == questIdx) {
        g_FSEWorkspace.ActiveFilePath = "";
        g_FSEWorkspace.Editor.SetText("");
        g_FSEWorkspace.ActiveItemType = EFSEItemType::None;
        g_FSEWorkspace.ActiveQuestIdx = -1;
    }
    else if (g_FSEWorkspace.ActiveQuestIdx > questIdx) {
        g_FSEWorkspace.ActiveQuestIdx--;
    }
}

inline void DeleteFSEEntity(int questIdx, int entityIdx) {
    if (questIdx < 0 || questIdx >= (int)g_FSEWorkspace.Quests.size()) return;
    auto& q = g_FSEWorkspace.Quests[questIdx];
    if (entityIdx < 0 || entityIdx >= (int)q.Entities.size()) return;
    auto& e = q.Entities[entityIdx];
    ModPackageTracker::RemoveMark("FSE", e.Name + ".lua");
    std::error_code ec;
    fs::remove(fs::path(g_FSEWorkspace.FSERoot) / (e.File + ".lua"), ec);
    q.Entities.erase(q.Entities.begin() + entityIdx);
    SaveQuestsLua();

    if (g_FSEWorkspace.ActiveQuestIdx == questIdx && g_FSEWorkspace.ActiveEntityIdx == entityIdx) {
        g_FSEWorkspace.ActiveFilePath = "";
        g_FSEWorkspace.Editor.SetText("");
        g_FSEWorkspace.ActiveItemType = EFSEItemType::None;
        g_FSEWorkspace.ActiveEntityIdx = -1;
    }
    else if (g_FSEWorkspace.ActiveQuestIdx == questIdx && g_FSEWorkspace.ActiveEntityIdx > entityIdx) {
        g_FSEWorkspace.ActiveEntityIdx--;
    }
}

inline void DeleteFSEScript(int questIdx, const std::string& scriptName) {
    if (questIdx < 0 || questIdx >= (int)g_FSEWorkspace.Quests.size()) return;
    auto& q = g_FSEWorkspace.Quests[questIdx];
    ModPackageTracker::RemoveMark("FSE", scriptName + ".lua");
    std::error_code ec;
    fs::remove(fs::path(g_FSEWorkspace.FSERoot) / q.GetFolder() / (scriptName + ".lua"), ec);
    auto it = std::find(q.ExtraScripts.begin(), q.ExtraScripts.end(), scriptName);
    if (it != q.ExtraScripts.end()) q.ExtraScripts.erase(it);
    SaveQuestsLua();

    if (g_FSEWorkspace.ActiveQuestIdx == questIdx && g_FSEWorkspace.ActiveExtraScriptName == scriptName) {
        g_FSEWorkspace.ActiveFilePath = "";
        g_FSEWorkspace.Editor.SetText("");
        g_FSEWorkspace.ActiveItemType = EFSEItemType::None;
        g_FSEWorkspace.ActiveExtraScriptName = "";
    }
}

inline void DuplicateFSEQuest(int questIdx) {
    if (questIdx < 0 || questIdx >= (int)g_FSEWorkspace.Quests.size()) return;
    const FSEQuest orig = g_FSEWorkspace.Quests[questIdx];

    std::string newQuestName = GenerateDuplicateName(orig.Name, [&](const std::string& candidate) {
        for (const auto& q : g_FSEWorkspace.Quests) {
            if (q.Name == candidate) return true;
        }
        return false;
    });

    fs::path origDir = fs::path(g_FSEWorkspace.FSERoot) / orig.GetFolder();
    fs::path newDir = fs::path(g_FSEWorkspace.FSERoot) / newQuestName;

    std::error_code ec;
    if (fs::exists(origDir)) {
        fs::copy(origDir, newDir, fs::copy_options::recursive | fs::copy_options::overwrite_existing, ec);
    }
    else {
        fs::create_directories(newDir, ec);
    }

    fs::path oldMainFile = newDir / (orig.GetMainFileStem() + ".lua");
    fs::path newMainFile = newDir / (newQuestName + ".lua");
    if (fs::exists(oldMainFile) && oldMainFile != newMainFile) {
        fs::rename(oldMainFile, newMainFile, ec);
    }

    FSEQuest newQ;
    newQ.Key = newQuestName;
    newQ.Name = newQuestName;
    newQ.File = newQuestName + "/" + newQuestName;
    newQ.ID = GetNextQuestID();
    newQ.ExtraScripts = orig.ExtraScripts;

    for (const auto& e : orig.Entities) {
        FSEEntity newEnt;
        newEnt.Name = e.Name;
        newEnt.File = newQuestName + "/Entities/" + e.Name;
        newEnt.ID = GetNextEntityID();
        newQ.Entities.push_back(newEnt);
    }

    g_FSEWorkspace.Quests.push_back(newQ);
    SaveQuestsLua();

    std::string qstPath = (fs::path(g_AppConfig.GameRootPath) / "Data" / "Levels" / "FinalAlbion.qst").string();
    std::ofstream qstFile(qstPath, std::ios::app);
    if (qstFile.is_open()) {
        qstFile << "AddQuest(\"" << newQuestName << "\",\t\t\tFALSE);\n";
        qstFile.close();
    }

    int newIdx = (int)g_FSEWorkspace.Quests.size() - 1;
    LoadFSEScriptContent(newQ.File, EFSEItemType::QuestMain, newIdx);
}

inline void DuplicateFSEEntity(int questIdx, int entityIdx) {
    if (questIdx < 0 || questIdx >= (int)g_FSEWorkspace.Quests.size()) return;
    FSEQuest& q = g_FSEWorkspace.Quests[questIdx];
    if (entityIdx < 0 || entityIdx >= (int)q.Entities.size()) return;
    const FSEEntity orig = q.Entities[entityIdx];

    std::string newName = GenerateDuplicateName(orig.Name, [&](const std::string& candidate) {
        for (const auto& e : q.Entities) {
            if (e.Name == candidate) return true;
        }
        return false;
    });

    FSEEntity newEnt;
    newEnt.Name = newName;
    newEnt.File = q.GetFolder() + "/Entities/" + newName;
    newEnt.ID = GetNextEntityID();

    std::string oldPath = (fs::path(g_FSEWorkspace.FSERoot) / (orig.File + ".lua")).string();
    std::string newPath = (fs::path(g_FSEWorkspace.FSERoot) / (newEnt.File + ".lua")).string();

    std::error_code ec;
    fs::create_directories(fs::path(newPath).parent_path(), ec);
    if (fs::exists(oldPath)) {
        fs::copy_file(oldPath, newPath, fs::copy_options::overwrite_existing, ec);
    }
    else {
        std::string defaultContent = "-- Entity: " + newName + "\n\nfunction Init(questObject, meObject)\nend\n\nfunction Main(questObject, meObject)\nend\n";
        CreateFSEFileIfMissing(newPath, defaultContent);
    }

    q.Entities.push_back(newEnt);
    SaveQuestsLua();

    int newEntIdx = (int)q.Entities.size() - 1;
    LoadFSEScriptContent(newEnt.File, EFSEItemType::Entity, questIdx, newEntIdx);
}

inline void DuplicateFSEScript(int questIdx, const std::string& scriptName) {
    if (questIdx < 0 || questIdx >= (int)g_FSEWorkspace.Quests.size()) return;
    FSEQuest& q = g_FSEWorkspace.Quests[questIdx];

    std::string newName = GenerateDuplicateName(scriptName, [&](const std::string& candidate) {
        for (const auto& s : q.ExtraScripts) {
            if (s == candidate) return true;
        }
        return false;
    });

    std::string folder = q.GetFolder();
    std::string oldPath = (fs::path(g_FSEWorkspace.FSERoot) / folder / (scriptName + ".lua")).string();
    std::string newPath = (fs::path(g_FSEWorkspace.FSERoot) / folder / (newName + ".lua")).string();

    std::error_code ec;
    fs::create_directories(fs::path(newPath).parent_path(), ec);
    if (fs::exists(oldPath)) {
        fs::copy_file(oldPath, newPath, fs::copy_options::overwrite_existing, ec);
    }
    else {
        std::string defaultContent = "-- Script: " + newName + "\n\nfunction Init(Quest)\nend\n";
        CreateFSEFileIfMissing(newPath, defaultContent);
    }

    q.ExtraScripts.push_back(newName);
    SaveQuestsLua();

    LoadFSEScriptContent(folder + "/" + newName, EFSEItemType::ExtraScript, questIdx, -1, newName);
}

inline void DeleteActiveFSEItem() {
    if (g_FSEWorkspace.ActiveItemType == EFSEItemType::None) return;

    if (g_FSEWorkspace.ActiveItemType == EFSEItemType::QuestMain) {
        DeleteFSEQuest(g_FSEWorkspace.ActiveQuestIdx);
    }
    else if (g_FSEWorkspace.ActiveItemType == EFSEItemType::Entity) {
        DeleteFSEEntity(g_FSEWorkspace.ActiveQuestIdx, g_FSEWorkspace.ActiveEntityIdx);
    }
    else if (g_FSEWorkspace.ActiveItemType == EFSEItemType::ExtraScript) {
        DeleteFSEScript(g_FSEWorkspace.ActiveQuestIdx, g_FSEWorkspace.ActiveExtraScriptName);
    }

    g_FSEWorkspace.ActiveFilePath = "";
    g_FSEWorkspace.Editor.SetText("");
    g_FSEWorkspace.ActiveItemType = EFSEItemType::None;
}

inline void FindNextInFSEEditor() {
    if (!g_FSEWorkspace.IsLoaded) return;
    std::string query = g_FSEWorkspace.SearchBuffer;
    if (query.empty()) return;
    auto lines = g_FSEWorkspace.Editor.GetTextLines();
    auto cursor = g_FSEWorkspace.Editor.GetCursorPosition();
    int startLine = cursor.mLine;
    int startCol = cursor.mColumn + 1;
    auto charsMatch = [](char a, char b, bool caseSensitive) { if (caseSensitive) return a == b; return std::tolower(a) == std::tolower(b); };
    auto searchInLine = [&](const std::string& line, size_t fromCol) -> int {
        if (fromCol >= line.length()) return -1;
        if (line.length() - fromCol < query.length()) return -1;
        for (size_t i = fromCol; i <= line.length() - query.length(); i++) {
            bool match = true;
            for (size_t j = 0; j < query.length(); j++) { if (!charsMatch(line[i + j], query[j], g_FSEWorkspace.SearchCaseSensitive)) { match = false; break; } }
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
            if (foundCol != -1) { TextEditor::Coordinates pos(i, foundCol); g_FSEWorkspace.Editor.SetCursorPosition(pos); return; }
        }
    }
}