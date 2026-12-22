#pragma once
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include "TngDocument.h"
#include "../Text/TextParser.h"

namespace WorldEditor {

struct CutsceneCommand {
    std::string actor;           // Empty for global commands, e.g. "HERO" / "RIVAL" for actor-scoped
    std::string command;         // Command name (case-preserved, e.g. "UseCamera", "WalkTo", "Speak")
    std::string commandUpper;    // Uppercase for fast dispatch
    std::vector<std::string> args;
    std::string rawText;         // Inside quotes of Macro.Add("...")
    int editorLineIdx = -1;      // 0-based line index in the text editor for live highlighting
};

struct CutsceneLightDef {
    std::string name;
    float r = 1.0f, g = 1.0f, b = 1.0f;
};

struct CutsceneEntry {
    std::string name;            // e.g. "CS_TRAVHERO_WHISPERPUB"
    std::string sourceFilePath;  // Full path to cs_*.def
    std::string sourceFileName;  // Filename only (for display/grouping)
    std::string rawDefText;      // Complete #definition CCutsceneDef ... #end_definition text

    std::vector<CutsceneCommand> setupCond;
    std::vector<CutsceneCommand> macro;
    std::vector<CutsceneCommand> skipCond;
    std::vector<CutsceneCommand> answer0;
    std::vector<CutsceneCommand> answer1;
    std::vector<CutsceneLightDef> lights;
    std::vector<std::vector<int>> lightScenes;
};

struct CutsceneValidationReport {
    std::vector<std::string> foundScriptNames;
    std::vector<std::string> missingScriptNames;
    std::vector<std::string> spawnedActors; // Created by Create/ObjectCreate/CreateNear/CrowdCreate during cutscene
    bool hasHeroRef = false;
};

class CutsceneLibrary {
public:
    std::vector<CutsceneEntry> entries;
    std::string scriptDefsDir;
    bool loaded = false;

    static std::string ToUpper(std::string s) {
        std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
        return s;
    }

    static std::string Trim(const std::string& s) {
        size_t a = 0, b = s.size();
        while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
        while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
        return s.substr(a, b - a);
    }

    void Clear() {
        entries.clear();
        scriptDefsDir.clear();
        loaded = false;
    }

    // Parses one Fable cutscene macro string matching dene_scripting_tools.cpp:894-937
    // e.g. "RIVAL.WalkTo MK_TH_WHIS2,0,FALSE" or "TintScreenTo 0.6,0.5,0,0,0.1,'230,140,140','mero'"
    static CutsceneCommand ParseMacroLine(const std::string& raw, int lineIdx = -1) {
        CutsceneCommand cmd;
        cmd.rawText = Trim(raw);
        cmd.editorLineIdx = lineIdx;
        if (cmd.rawText.empty()) return cmd;

        // First token (before first space/tab) is either "ACTOR.Command" or "Command"
        size_t sp = 0;
        while (sp < cmd.rawText.size() && !std::isspace(static_cast<unsigned char>(cmd.rawText[sp]))) ++sp;
        std::string head = cmd.rawText.substr(0, sp);
        std::string rest = (sp < cmd.rawText.size()) ? Trim(cmd.rawText.substr(sp)) : "";

        // Handle retail def typos like "HERO.LookAtNothing,FALSE" (comma glued to command without space)
        size_t headComma = head.find(',');
        if (headComma != std::string::npos) {
            std::string tail = head.substr(headComma + 1);
            head = head.substr(0, headComma);
            if (!rest.empty()) rest = tail + " " + rest;
            else rest = tail;
            rest = Trim(rest);
        }

        // Retail Fable quirk: dene_scripting_tools.cpp checks ppos < wpos (dot inside head)
        size_t dot = head.find('.');
        if (dot != std::string::npos && dot > 0) {
            cmd.actor = Trim(head.substr(0, dot));
            cmd.command = Trim(head.substr(dot + 1));
        }
        else if (dot == 0) {
            cmd.command = Trim(head.substr(1));
        }
        else {
            cmd.command = head;
        }
        cmd.commandUpper = ToUpper(cmd.command);

        // Comma-separated arguments, preserving single-quoted strings ('TEXT_CS_...', '230,140,140') and parenthesized tuples
        if (!rest.empty()) {
            std::string cur;
            bool inSingleQuote = false;
            int parenDepth = 0;
            for (size_t i = 0; i < rest.size(); ++i) {
                char c = rest[i];
                if (c == '\'') {
                    inSingleQuote = !inSingleQuote;
                    cur.push_back(c);
                }
                else if (!inSingleQuote && c == '(') {
                    parenDepth++;
                    cur.push_back(c);
                }
                else if (!inSingleQuote && c == ')') {
                    if (parenDepth > 0) parenDepth--;
                    cur.push_back(c);
                }
                else if (!inSingleQuote && parenDepth == 0 && c == ',') {
                    cmd.args.push_back(Trim(cur));
                    cur.clear();
                }
                else {
                    cur.push_back(c);
                }
            }
            if (!cur.empty() || (!rest.empty() && rest.back() == ',')) {
                cmd.args.push_back(Trim(cur));
            }
        }
        return cmd;
    }

    // Parses raw #definition CCutsceneDef text into SetupCond / Macro / SkipCond / Answer0 / Answer1 / Lights / LightScene
    static void ParseCutsceneDefText(CutsceneEntry& entry) {
        entry.setupCond.clear();
        entry.macro.clear();
        entry.skipCond.clear();
        entry.answer0.clear();
        entry.answer1.clear();
        entry.lights.clear();
        entry.lightScenes.clear();

        std::istringstream iss(entry.rawDefText);
        std::string line;
        int lineIdx = 0;
        while (std::getline(iss, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            // Strip // comments outside quotes
            bool inQ = false;
            for (size_t i = 0; i + 1 < line.size(); ++i) {
                if (line[i] == '"') inQ = !inQ;
                else if (!inQ && line[i] == '/' && line[i + 1] == '/') {
                    line = line.substr(0, i);
                    break;
                }
            }
            std::string t = Trim(line);
            if (!t.empty()) {
                auto extractQuotedArg = [&](const std::string& s, std::string& out) -> bool {
                    size_t q1 = s.find('"');
                    if (q1 == std::string::npos) return false;
                    size_t q2 = s.rfind('"');
                    if (q2 == std::string::npos || q2 <= q1) return false;
                    out = s.substr(q1 + 1, q2 - q1 - 1);
                    return true;
                };

                std::string tUp = ToUpper(t);
                if (tUp.rfind("#DEFINITION", 0) == 0) {
                    std::istringstream ls(t);
                    std::string k0, k1, k2;
                    ls >> k0 >> k1 >> k2;
                    if (!k2.empty()) entry.name = k2;
                }
                else if (tUp.rfind("SETUPCOND.ADD", 0) == 0) {
                    std::string q;
                    if (extractQuotedArg(t, q)) entry.setupCond.push_back(ParseMacroLine(q, lineIdx));
                }
                else if (tUp.rfind("MACRO.ADD", 0) == 0) {
                    std::string q;
                    if (extractQuotedArg(t, q)) entry.macro.push_back(ParseMacroLine(q, lineIdx));
                }
                else if (tUp.rfind("SKIPCOND.ADD", 0) == 0) {
                    std::string q;
                    if (extractQuotedArg(t, q)) entry.skipCond.push_back(ParseMacroLine(q, lineIdx));
                }
                else if (tUp.rfind("ANSWER0.ADD", 0) == 0) {
                    std::string q;
                    if (extractQuotedArg(t, q)) entry.answer0.push_back(ParseMacroLine(q, lineIdx));
                }
                else if (tUp.rfind("ANSWER1.ADD", 0) == 0) {
                    std::string q;
                    if (extractQuotedArg(t, q)) entry.answer1.push_back(ParseMacroLine(q, lineIdx));
                }
                else if (tUp.rfind("LIGHTS.ADD", 0) == 0) {
                    std::string q;
                    if (extractQuotedArg(t, q)) {
                        // Retail Fable format (CutsceneMacro_ReadLightScene, dene_scripting_tools.cpp:536): "NAME:r,g,b,"
                        // Also supports legacy comma-separated "NAME,r,g,b"
                        CutsceneLightDef ld;
                        size_t colonPos = q.find(':');
                        std::vector<std::string> nums;
                        if (colonPos != std::string::npos) {
                            ld.name = Trim(q.substr(0, colonPos));
                            std::istringstream ls(q.substr(colonPos + 1));
                            std::string tok;
                            while (std::getline(ls, tok, ',')) {
                                std::string tt = Trim(tok);
                                if (!tt.empty()) nums.push_back(tt);
                            }
                        }
                        else {
                            std::istringstream ls(q);
                            std::string tok;
                            std::vector<std::string> parts;
                            while (std::getline(ls, tok, ',')) {
                                std::string tt = Trim(tok);
                                if (!tt.empty()) parts.push_back(tt);
                            }
                            if (!parts.empty()) ld.name = parts[0];
                            for (size_t pi = 1; pi < parts.size(); ++pi) nums.push_back(parts[pi]);
                        }
                        if (!ld.name.empty() && nums.size() >= 3) {
                            try {
                                ld.r = std::clamp(std::stof(nums[0]) / 255.0f, 0.0f, 1.0f);
                                ld.g = std::clamp(std::stof(nums[1]) / 255.0f, 0.0f, 1.0f);
                                ld.b = std::clamp(std::stof(nums[2]) / 255.0f, 0.0f, 1.0f);
                            } catch (...) {}
                            entry.lights.push_back(ld);
                        }
                    }
                }
                else if (tUp.rfind("LIGHTSCENE.ADD", 0) == 0) {
                    std::string q;
                    if (extractQuotedArg(t, q)) {
                        std::istringstream ls(q);
                        std::string tok;
                        std::vector<int> idxs;
                        while (std::getline(ls, tok, ',')) {
                            std::string tt = Trim(tok);
                            if (tt.empty()) continue;
                            try { idxs.push_back(std::stoi(tt)); } catch (...) {}
                        }
                        entry.lightScenes.push_back(std::move(idxs));
                    }
                }
            }
            ++lineIdx;
        }
    }

    bool LoadFromGameRoot(const std::string& gameRoot) {
        if (loaded && !gameRoot.empty()) return true;
        Clear();
        if (gameRoot.empty()) return false;

        namespace fs = std::filesystem;
        fs::path root(gameRoot);
        fs::path dir = root / "Data" / "Defs" / "ScriptDefs";
        if (!fs::exists(dir)) dir = root / "Resources" / "Data" / "Defs" / "ScriptDefs";
        if (!fs::exists(dir) || !fs::is_directory(dir)) return false;

        scriptDefsDir = dir.string();
        std::vector<fs::path> defFiles;
        std::error_code ec;
        for (const auto& de : fs::directory_iterator(dir, ec)) {
            if (ec || !de.is_regular_file()) continue;
            std::string ext = ToUpper(de.path().extension().string());
            if (ext == ".DEF") defFiles.push_back(de.path());
        }
        std::sort(defFiles.begin(), defFiles.end());

        for (const auto& fp : defFiles) {
            std::ifstream in(fp, std::ios::binary);
            if (!in.is_open()) continue;
            std::string line;
            bool inCS = false;
            CutsceneEntry cur;
            std::ostringstream block;

            while (std::getline(in, line)) {
                if (!line.empty() && line.back() == '\r') line.pop_back();
                std::string t = Trim(line);
                if (!inCS) {
                    std::string tUp = ToUpper(t);
                    if (tUp.rfind("#DEFINITION", 0) == 0) {
                        std::istringstream ls(t);
                        std::string k0, k1, k2;
                        ls >> k0 >> k1 >> k2;
                        if (ToUpper(k1) == "CCUTSCENEDEF" && !k2.empty()) {
                            inCS = true;
                            cur = CutsceneEntry{};
                            cur.name = k2;
                            cur.sourceFilePath = fp.string();
                            cur.sourceFileName = fp.filename().string();
                            block.str("");
                            block.clear();
                            block << line << "\n";
                        }
                    }
                }
                else {
                    block << line << "\n";
                    std::string tUp = ToUpper(t);
                    if (tUp.rfind("#END_DEFINITION", 0) == 0) {
                        cur.rawDefText = block.str();
                        ParseCutsceneDefText(cur);
                        entries.push_back(std::move(cur));
                        inCS = false;
                    }
                }
            }
        }

        std::sort(entries.begin(), entries.end(), [](const CutsceneEntry& a, const CutsceneEntry& b) {
            return a.name < b.name;
        });
        loaded = true;
        return true;
    }

    // Upserts a #definition CCutsceneDef <name> ... #end_definition block into its source .def file
    bool SaveEntryToDisk(CutsceneEntry& entry, std::string& outErr) {
        ParseCutsceneDefText(entry);
        if (entry.name.empty()) {
            outErr = "Cutscene #definition name is empty.";
            return false;
        }
        if (entry.sourceFilePath.empty()) {
            if (scriptDefsDir.empty()) {
                outErr = "ScriptDefs directory not found.";
                return false;
            }
            entry.sourceFileName = "cs_custom.def";
            entry.sourceFilePath = (std::filesystem::path(scriptDefsDir) / entry.sourceFileName).string();
        }

        std::string content;
        {
            std::ifstream in(entry.sourceFilePath, std::ios::binary);
            if (in.is_open()) {
                std::ostringstream ss;
                ss << in.rdbuf();
                content = ss.str();
            }
        }

        std::string wantName = ToUpper(entry.name);
        std::istringstream lines(content);
        std::ostringstream out;
        std::string line;
        bool inTarget = false;
        bool replaced = false;

        std::string cleanBlock = entry.rawDefText;
        if (!cleanBlock.empty() && cleanBlock.back() != '\n') cleanBlock.push_back('\n');

        while (std::getline(lines, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            std::string t = Trim(line);
            if (!inTarget) {
                std::istringstream ls(t);
                std::string k0, k1, k2;
                ls >> k0 >> k1 >> k2;
                if (ToUpper(k0) == "#DEFINITION" && ToUpper(k1) == "CCUTSCENEDEF" && ToUpper(k2) == wantName) {
                    inTarget = true;
                    replaced = true;
                    out << cleanBlock;
                    continue;
                }
                out << line << "\n";
            }
            else {
                std::istringstream ls(t);
                std::string k0;
                ls >> k0;
                if (ToUpper(k0) == "#END_DEFINITION") {
                    inTarget = false;
                }
            }
        }

        if (!replaced) {
            out << "\n" << cleanBlock;
        }

        std::ofstream ofs(entry.sourceFilePath, std::ios::binary | std::ios::trunc);
        if (!ofs.is_open()) {
            outErr = "Cannot write to " + entry.sourceFilePath;
            return false;
        }
        std::string finalStr = out.str();
        ofs.write(finalStr.data(), static_cast<std::streamsize>(finalStr.size()));
        return ofs.good();
    }

    // Validates all referenced ScriptNames / Cameras / Markers / Actors in the cutscene against the currently loaded region
    static CutsceneValidationReport ValidateAgainstLoadedRegion(
        const CutsceneEntry& entry,
        const std::vector<TngThingRecord>& loadedRecords)
    {
        CutsceneValidationReport rep;
        std::unordered_set<std::string> sceneNames;
        for (const auto& r : loadedRecords) {
            if (!r.scriptName.empty() && r.scriptName != "NULL") {
                sceneNames.insert(ToUpper(r.scriptName));
            }
        }

        std::unordered_set<std::string> spawnedSet;
        std::unordered_set<std::string> requiredNames;
        std::vector<std::string> requiredOrder;

        auto addReq = [&](const std::string& raw) {
            std::string s = Trim(raw);
            if (s.empty() || s[0] == '\'' || s[0] == '$' || s[0] == '(') return;
            std::string u = ToUpper(s);
            if (u == "NULL" || u == "TRUE" || u == "FALSE" || u == "FOREVER" || u == "FOO" ||
                u == "LIMBO" || u == "NONE" || u == "NOTHING" || u == "PLAYER" || u == "CAMERA" ||
                u == "RETURN" || u == "RESET" || u == "CLOCK" || u == "NAME" || u == "DATA" ||
                u == "WALK" || u == "RUN" || u == "SNEAK" || u == "MELEE" || u == "RANGED" ||
                u == "DEAD" || u == "DEF" || u == "CONSEC" || u == "MAX" || u == "BLACK" ||
                u == "WHITE" || u == "RED" || u == "FIRE" || u == "OVERRIDE") return;
            if (u == "HERO") { rep.hasHeroRef = true; return; }
            // Skip purely numeric arguments
            bool allNum = true;
            for (char c : u) { if (!std::isdigit(static_cast<unsigned char>(c)) && c != '.' && c != '-' && c != '+') { allNum = false; break; } }
            if (allNum) return;
            if (requiredNames.insert(u).second) requiredOrder.push_back(s);
        };

        auto markSpawned = [&](const std::string& raw) {
            std::string s = Trim(raw);
            if (s.empty()) return;
            std::string u = ToUpper(s);
            if (u == "NULL" || u == "TRUE" || u == "FALSE") return;
            if (spawnedSet.insert(u).second) rep.spawnedActors.push_back(s);
        };

        auto scanList = [&](const std::vector<CutsceneCommand>& list) {
            for (const auto& c : list) {
                const auto& u = c.commandUpper;
                if (u == "CREATE" || u == "CREATENEAR" || u == "OBJECTCREATE") {
                    if (c.args.size() >= 2) addReq(c.args[1]);
                    if (c.args.size() >= 3) markSpawned(c.args[2]);
                    if (u == "CREATE" && c.args.size() >= 5) markSpawned(c.args[4]);
                }
                else if (u == "CROWDCREATE") {
                    if (c.args.size() >= 2) addReq(c.args[1]);
                    if (c.args.size() >= 3) markSpawned(c.args[2]);
                }
                else if (u == "CROWDCREATEMIXED") {
                    if (c.args.size() >= 3) addReq(c.args[2]);
                    if (c.args.size() >= 4) markSpawned(c.args[3]);
                }
                else if (u == "CROWDACQUIRE") {
                    if (c.args.size() >= 2 && !c.args[1].empty()) markSpawned(c.args[1]);
                    if (c.args.size() >= 1) markSpawned(c.args[0]);
                }
                else if (u == "FALLBACKACQUIRE") {
                    if (c.args.size() >= 1) markSpawned(c.args[0]);
                }
                else if (u == "GET" || u == "SCRIPTENTITY") {
                    if (c.args.size() >= 1) addReq(c.args[0]);
                    if (c.args.size() >= 2) markSpawned(c.args[1]);
                }
                else if (u == "USECAMERA" || u == "NOLOADUSECAMERA" || u == "CAMERALOOKAT" ||
                         u == "CAMERALOOKBETWEEN" || u == "CAMERAFOVLOOKBETWEEN" || u == "CAMERAFOVLOOKBETWEENPOS" ||
                         u == "REGISTERACTOR" || u == "TELEPORTTOHSP" || u == "CAMERAROTATETHING") {
                    if (!c.args.empty()) addReq(c.args[0]);
                    if ((u == "CAMERALOOKBETWEEN" || u == "CAMERAFOVLOOKBETWEEN" || u == "CAMERAFOVLOOKBETWEENPOS") && c.args.size() >= 2) {
                        addReq(c.args[1]);
                    }
                }
                else if (u == "CAMERAPATH" && c.args.size() >= 4) {
                    addReq(c.args[0]); addReq(c.args[1]); addReq(c.args[2]); addReq(c.args[3]);
                }
                else if (u == "USECAMERAFOVMARKERLIST" && c.args.size() >= 6) {
                    for (int k = 0; k < 6; ++k) addReq(c.args[k]);
                }
                else if (u == "CAMERARIG" && c.args.size() >= 2) {
                    addReq(c.args[0]); addReq(c.args[1]);
                }
                else if (u == "TELEPORT" || u == "TELEPORTTO" || u == "TELEPORTINFRONTOF" ||
                         u == "WALKTO" || u == "RUNTO" || u == "SNEAKTO" || u == "MOVETO" ||
                         u == "WALKUPTOTHING" || u == "LOOKTOTHING" || u == "LOOKAT" ||
                         u == "FOLLOWTHING" || u == "FOLLOWNAVROUTE" || u == "WAITFORUNDERRADIUS") {
                    if (!c.args.empty()) addReq(c.args[0]);
                }
                else if (u == "TELEPORTTHING" || u == "PUTINFRONTOF") {
                    if (c.args.size() >= 1) addReq(c.args[0]);
                    if (c.args.size() >= 2) addReq(c.args[1]);
                }
                else if (u == "SLIDETELEPORT") {
                    if (c.actor.empty() && c.args.size() >= 3) {
                        addReq(c.args[0]); addReq(c.args[1]); addReq(c.args[2]);
                    }
                    else if (!c.actor.empty() && c.args.size() >= 2) {
                        addReq(c.args[0]); addReq(c.args[1]);
                    }
                }
            }
        };

        scanList(entry.setupCond);
        scanList(entry.macro);
        scanList(entry.answer0);
        scanList(entry.answer1);

        for (const auto& name : requiredOrder) {
            std::string u = ToUpper(name);
            if (spawnedSet.count(u)) continue;
            if (sceneNames.count(u)) rep.foundScriptNames.push_back(name);
            else rep.missingScriptNames.push_back(name);
        }
        return rep;
    }
};

// Loads Data/Misc/game_animation_events.txt for exact WaitForAnimationEvent timing
class CutsceneAnimEventBank {
public:
    struct AnimEventEntry {
        std::string eventNameUpper;
        float normalizedTime = 0.5f; // 0.0 .. 1.0
    };

    bool loaded = false;
    std::string loadedRoot;
    std::unordered_map<std::string, std::vector<AnimEventEntry>> eventsByAnim;

    void Clear() {
        loaded = false;
        loadedRoot.clear();
        eventsByAnim.clear();
    }

    bool EnsureLoaded(const std::string& gameRoot) {
        if (loaded && loadedRoot == gameRoot) return true;
        Clear();
        if (gameRoot.empty()) return false;
        loadedRoot = gameRoot;

        namespace fs = std::filesystem;
        std::vector<fs::path> candidates = {
            fs::path(gameRoot) / "Data" / "Misc" / "game_animation_events.txt",
            fs::path(gameRoot) / "Resources" / "Data" / "Misc" / "game_animation_events.txt"
        };
        std::string foundPath;
        for (const auto& c : candidates) {
            if (fs::exists(c)) { foundPath = c.string(); break; }
        }
        if (foundPath.empty()) return false;

        std::ifstream f(foundPath);
        if (!f.is_open()) return false;

        std::string line, curAnim;
        while (std::getline(f, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            std::string t = CutsceneLibrary::Trim(line);
            if (t.empty()) continue;
            std::string tUp = CutsceneLibrary::ToUpper(t);
            if (tUp.rfind("BEGIN_EVENTS:", 0) == 0) {
                curAnim = CutsceneLibrary::ToUpper(CutsceneLibrary::Trim(t.substr(13)));
            }
            else if (tUp == "END_EVENTS") {
                curAnim.clear();
            }
            else if (!curAnim.empty()) {
                std::istringstream iss(t);
                std::string evName;
                float normT = 0.5f;
                if (iss >> evName >> normT) {
                    eventsByAnim[curAnim].push_back({ CutsceneLibrary::ToUpper(evName), std::clamp(normT, 0.0f, 1.0f) });
                }
            }
        }
        loaded = !eventsByAnim.empty();
        return loaded;
    }

    // Returns normalized event time [0..1] if found on animName (or matching with/without ANIM_ prefix)
    bool FindEventTime(const std::string& gameRoot, const std::string& animName, const std::string& eventName, float& outNormTime) {
        EnsureLoaded(gameRoot);
        if (eventsByAnim.empty() || animName.empty() || eventName.empty()) return false;
        std::string evUp = CutsceneLibrary::ToUpper(CutsceneLibrary::Trim(eventName));
        std::string aUp = CutsceneLibrary::ToUpper(CutsceneLibrary::Trim(animName));

        auto checkKey = [&](const std::string& key) -> bool {
            auto it = eventsByAnim.find(key);
            if (it == eventsByAnim.end()) return false;
            for (const auto& e : it->second) {
                if (e.eventNameUpper == evUp) {
                    outNormTime = e.normalizedTime;
                    return true;
                }
            }
            return false;
        };

        if (checkKey(aUp)) return true;
        if (aUp.rfind("ANIM_", 0) == 0) {
            if (checkKey(aUp.substr(5))) return true;
        }
        else {
            if (checkKey("ANIM_" + aUp)) return true;
        }
        return false;
    }
};

enum class ETextGroupSelect {
    None = 0,
    Random,
    RandomNoRepeat,
    Sequential
};

// Lightweight on-demand resolver for Data/Lang/<Lang>/text.big (supports single entries & TEXT_GROUP selection methods)
class CutsceneTextBank {
public:
    struct EntryMeta {
        uint32_t id = 0;
        uint32_t type = 0;
        uint32_t size = 0;
        uint32_t offset = 0;
    };

    bool loaded = false;
    std::string bankPath;
    std::unordered_map<std::string, EntryMeta> byName;
    std::unordered_map<uint32_t, EntryMeta> byId;
    std::unordered_map<std::string, std::pair<std::string, std::string>> resolvedCache; // key -> (speaker, utf8Text)
    std::unordered_map<std::string, std::vector<uint32_t>> groupItemsCache;
    std::unordered_map<std::string, int> groupCursor;
    std::unordered_map<std::string, int> groupLastRandom;

    void Clear() {
        loaded = false;
        bankPath.clear();
        byName.clear();
        byId.clear();
        resolvedCache.clear();
        groupItemsCache.clear();
        groupCursor.clear();
        groupLastRandom.clear();
    }

    static std::string WideToUtf8(const std::wstring& w) {
        std::string out;
        out.reserve(w.size());
        for (wchar_t ch : w) {
            uint32_t cp = static_cast<uint32_t>(ch);
            if (cp < 0x80u) {
                out.push_back(static_cast<char>(cp));
            }
            else if (cp < 0x800u) {
                out.push_back(static_cast<char>(0xC0u | (cp >> 6)));
                out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
            }
            else {
                out.push_back(static_cast<char>(0xE0u | ((cp >> 12) & 0x0Fu)));
                out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
                out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
            }
        }
        return out;
    }

    bool EnsureLoaded(const std::string& gameRoot) {
        if (loaded) return true;
        if (gameRoot.empty()) return false;
        namespace fs = std::filesystem;
        const char* langs[] = { "English", "French", "Italian", "German", "Spanish", "Chinese", "Korean", "Japanese" };
        std::string foundPath;
        for (const char* l : langs) {
            fs::path p1 = fs::path(gameRoot) / "Data" / "Lang" / l / "text.big";
            if (fs::exists(p1)) { foundPath = p1.string(); break; }
            fs::path p2 = fs::path(gameRoot) / "Resources" / "Data" / "Lang" / l / "text.big";
            if (fs::exists(p2)) { foundPath = p2.string(); break; }
        }
        if (foundPath.empty()) return false;

        std::ifstream f(foundPath, std::ios::binary);
        if (!f.is_open()) return false;

        char magic[4] = {};
        uint32_t ver = 0, footOff = 0, footSz = 0;
        f.read(magic, 4);
        f.read(reinterpret_cast<char*>(&ver), 4);
        f.read(reinterpret_cast<char*>(&footOff), 4);
        f.read(reinterpret_cast<char*>(&footSz), 4);
        if (!f || std::memcmp(magic, "BIGB", 4) != 0) return false;

        f.seekg(footOff, std::ios::beg);
        uint32_t bankCount = 0;
        f.read(reinterpret_cast<char*>(&bankCount), 4);
        if (!f || bankCount == 0 || bankCount > 256) return false;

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
                if (infoSize > 0) f.seekg(infoSize, std::ios::cur);

                EntryMeta m{ id, type, size, offset };
                if (!name.empty()) byName[CutsceneLibrary::ToUpper(name)] = m;
                byId[id] = m;
            }
        }

        bankPath = foundPath;
        loaded = !byName.empty();
        return loaded;
    }

    bool ResolveTag(
        const std::string& gameRoot,
        const std::string& tag,
        std::string& outSpeaker,
        std::string& outText,
        ETextGroupSelect groupSelect = ETextGroupSelect::None)
    {
        std::string key = CutsceneLibrary::ToUpper(CutsceneLibrary::Trim(tag));
        if (key.empty()) return false;
        if (groupSelect == ETextGroupSelect::None) {
            auto cit = resolvedCache.find(key);
            if (cit != resolvedCache.end()) {
                outSpeaker = cit->second.first;
                outText = cit->second.second;
                return !outText.empty();
            }
        }
        if (!EnsureLoaded(gameRoot)) return false;

        auto decodeById = [&](uint32_t id, std::string& spk, std::string& txt) -> bool {
            auto git = byId.find(id);
            if (git == byId.end()) return false;
            const auto& gm = git->second;
            if (gm.size == 0 || gm.size > 1024 * 1024) return false;
            std::ifstream f(bankPath, std::ios::binary);
            if (!f.is_open()) return false;
            f.seekg(gm.offset, std::ios::beg);
            std::vector<uint8_t> graw(gm.size);
            f.read(reinterpret_cast<char*>(graw.data()), gm.size);
            CTextParser gp;
            if (f && gp.Parse(graw, static_cast<int>(gm.type)) && gp.IsParsed && !gp.TextData.Content.empty()) {
                spk = gp.TextData.Speaker;
                txt = WideToUtf8(gp.TextData.Content);
                return true;
            }
            return false;
        };

        auto pickGroupItem = [&](const std::vector<uint32_t>& items) -> uint32_t {
            if (items.empty()) return 0;
            int n = static_cast<int>(items.size());
            int pick = 0;
            if (groupSelect == ETextGroupSelect::Random && n > 1) {
                pick = std::rand() % n;
            }
            else if (groupSelect == ETextGroupSelect::RandomNoRepeat && n > 1) {
                int last = groupLastRandom.count(key) ? groupLastRandom[key] : -1;
                pick = std::rand() % n;
                if (pick == last) pick = (pick + 1) % n;
                groupLastRandom[key] = pick;
            }
            else if (groupSelect == ETextGroupSelect::Sequential && n > 1) {
                int& cur = groupCursor[key];
                pick = cur % n;
                cur = (cur + 1) % n;
            }
            return items[static_cast<size_t>(pick)];
        };

        auto gcit = groupItemsCache.find(key);
        if (gcit != groupItemsCache.end() && !gcit->second.empty()) {
            uint32_t chosenId = pickGroupItem(gcit->second);
            return decodeById(chosenId, outSpeaker, outText);
        }

        auto it = byName.find(key);
        if (it == byName.end()) {
            resolvedCache[key] = { "", "" };
            return false;
        }
        const EntryMeta& m = it->second;
        if (m.size == 0 || m.size > 1024 * 1024) return false;
        std::ifstream f(bankPath, std::ios::binary);
        if (!f.is_open()) return false;
        f.seekg(m.offset, std::ios::beg);
        std::vector<uint8_t> raw(m.size);
        f.read(reinterpret_cast<char*>(raw.data()), m.size);
        if (!f) return false;

        CTextParser parser;
        if (!parser.Parse(raw, static_cast<int>(m.type)) || !parser.IsParsed) {
            resolvedCache[key] = { "", "" };
            return false;
        }
        if (parser.IsGroup && !parser.GroupData.Items.empty()) {
            std::vector<uint32_t> ids;
            ids.reserve(parser.GroupData.Items.size());
            for (const auto& item : parser.GroupData.Items) ids.push_back(item.ID);
            groupItemsCache[key] = ids;
            uint32_t chosenId = pickGroupItem(ids);
            std::string spk, txt;
            if (decodeById(chosenId, spk, txt)) {
                outSpeaker = spk;
                outText = txt;
                return true;
            }
            return false;
        }
        if (!parser.TextData.Content.empty()) {
            outSpeaker = parser.TextData.Speaker;
            outText = WideToUtf8(parser.TextData.Content);
            resolvedCache[key] = { outSpeaker, outText };
            return true;
        }
        resolvedCache[key] = { "", "" };
        return false;
    }
};

} // namespace WorldEditor
