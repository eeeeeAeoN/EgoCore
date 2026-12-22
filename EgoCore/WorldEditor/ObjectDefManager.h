#pragma once
#include <string>
#include <vector>
#include <unordered_map>
#include <unordered_set>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <algorithm>
#include <cctype>

namespace WorldEditor {

namespace fs = std::filesystem;

struct ParticleAttachDef {
    std::string attachPointName; // helper or dummy name, or "" for object origin
    std::string particleName;
    float radius = 10.0f;
    bool isDummy = false;
};

struct DefAnimEntry {
    std::string logicalName;   // e.g. "ST_IDLE", "ST_WALK", "DOOR_OPEN"
    std::string bankAnimName;  // e.g. "ANIM_HERO_WALK"
    std::string group;         // Animation.StartGroup("STAND") / "" if ungrouped
    bool isCombat = false;     // true if registered via Animation.AddCombat
};

struct DefAnimRemoveEntry {
    std::string logicalName;
    std::string group; // empty = remove ungrouped / all if ungrouped; non-empty = remove only in that group
};

struct ObjectGraphicDef {
    std::string defName;
    std::string defCategory;
    std::string parentName;
    bool isTemplate = false;
    std::string graphicType;
    std::string meshName;
    std::vector<std::string> extraMeshes;
    std::vector<float> extraMeshFadeDistances;
    std::vector<std::string> replaceableMeshes; // <CReplaceableMeshDef> Meshes.Add(...) (index 0 = OFF, index 1 = ON for CTCLight)
    std::vector<std::string> bodyPartHeads;
    std::vector<std::string> bodyPartTorsos;
    std::vector<std::string> bodyPartLegs;
    std::vector<ParticleAttachDef> attachedParticles;
    std::string smokeGeneratorParticle;
    float smokeGenerationDistance = 32.0f;
    std::string highlightParticle;
    float renderSizeX = 1.0f;
    bool hasRenderSizeX = false;
    float fadeDistance = 2000.0f;
    bool hasFadeDistance = false;
    bool isSelfIlluminating = false;
    bool hasSelfIllum = false;
    bool isLoadableGlobal = false;
    bool hasIsLoadableGlobal = false;
    bool isEditorMarker = false;
    bool isCreature = false;

    // Retail Fable creature locomotion & navigation defaults (meters per 15Hz frame)
    float maxWalkingSpeed = 0.0f;
    bool hasMaxWalkingSpeed = false;
    float maxJoggingSpeed = 0.0f;
    bool hasMaxJoggingSpeed = false;
    float maxRunningSpeed = 0.0f;
    bool hasMaxRunningSpeed = false;
    float maxSlowWalkingSpeed = 0.0f;
    bool hasMaxSlowWalkingSpeed = false;
    float navRadius = 0.45f;
    bool hasNavRadius = false;
    float minPathCost = 1.0f;
    bool hasMinPathCost = false;
    float maxPathCost = 2.0f;
    bool hasMaxPathCost = false;

    // Raw & resolved Components.Add / Components.Remove (#23)
    std::vector<std::string> rawAddedCTCs;
    std::vector<std::string> rawRemovedCTCs;
    std::vector<std::string> defaultCTCs;

    // Raw & resolved Animation.Add / Animation.Remove (#22)
    std::vector<DefAnimEntry> rawAddedAnims;
    std::vector<DefAnimRemoveEntry> rawRemovedAnims;
    std::vector<DefAnimEntry> animations;

    bool HasDefaultCTC(const std::string& ctcName) const {
        for (const auto& c : defaultCTCs) {
            if (c == ctcName) return true;
        }
        return false;
    }

    bool hasWeatherMask = false;
    // <CLightDef> / <CSpotLightDef> properties (exact retail CLightDef::Transfer defaults from tc_register.cpp:2173-2190)
    bool hasLight = false;
    bool isSpotLight = false;
    uint32_t lightFieldsSet = 0;
    enum LightFieldBit : uint32_t {
        LF_IS_SPOT       = 1u << 0,
        LF_START_ACTIVE  = 1u << 1,
        LF_INVERTED      = 1u << 2,
        LF_COLOR_R       = 1u << 3,
        LF_COLOR_G       = 1u << 4,
        LF_COLOR_B       = 1u << 5,
        LF_INNER_RADIUS  = 1u << 6,
        LF_OUTER_RADIUS  = 1u << 7,
        LF_FLICKER       = 1u << 8,
        LF_FLICKER_SPEED = 1u << 9,
        LF_SPOT_ANGLE    = 1u << 10,
        LF_SPOT_WIDTH    = 1u << 11,
        LF_DAYLIGHT_ATT  = 1u << 12,
        LF_FADE_IN_S     = 1u << 13,
        LF_FADE_IN_E     = 1u << 14,
        LF_FADE_OUT_S    = 1u << 15,
        LF_FADE_OUT_E    = 1u << 16,
        LF_SUNLIGHT_ATT  = 1u << 17,
    };
    bool lightStartActive = true;
    bool lightInverted = false;
    float lightColor[3] = { 1.0f, 1.0f, 1.0f };
    float lightInnerRadius = 1.0f;
    float lightOuterRadius = 4.0f;
    float lightFlicker = 0.0f;
    float lightFlickerSpeed = 0.3f;
    float lightSpotAngle = 0.0f; // Turns (0 = straight down, 0.25 = horizontal)
    float lightSpotWidth = 2.0f; // Cone diameter in meters at OuterRadius
    bool lightDaylightAttenuator = false;
    float lightDaylightFadeInStart = 0.0f;
    float lightDaylightFadeInEnd = 12.0f;
    float lightDaylightFadeOutStart = 12.0f;
    float lightDaylightFadeOutEnd = 0.0f;
    bool lightSunlightAttenuator = false;
};

class ObjectDefManager {
public:
    bool loaded = false;

    void Clear() {
        defs_.clear();
        switchFallbackMesh_ = "MESH_MARKER_SWITCH";
        loaded = false;
        loadedRoot_.clear();
    }

    bool LoadFromGameRoot(const std::string& gameRoot) {
        if (gameRoot.empty()) return false;
        if (loaded && loadedRoot_ == gameRoot) return true;

        Clear();
        loadedRoot_ = gameRoot;

        fs::path root(gameRoot);
        fs::path defsDir = root / "Data" / "Defs";
        if (!fs::exists(defsDir)) {
            defsDir = root / "Resources" / "Data" / "Defs";
        }
        if (!fs::exists(defsDir) || !fs::is_directory(defsDir)) return false;

        // Load .tpl template files FIRST, then .def files so base templates inherit properly (#22, #23)
        std::vector<std::string> tplFiles, defFiles;
        std::error_code ec;
        for (const auto& entry : fs::directory_iterator(defsDir, ec)) {
            if (ec || !entry.is_regular_file()) continue;
            std::string ext = ToLower(entry.path().extension().string());
            if (ext == ".tpl") tplFiles.push_back(entry.path().string());
            else if (ext == ".def") defFiles.push_back(entry.path().string());
        }
        std::sort(tplFiles.begin(), tplFiles.end());
        std::sort(defFiles.begin(), defFiles.end());
        for (const auto& p : tplFiles) ParseDefFile(p);
        for (const auto& p : defFiles) ParseDefFile(p);

        ResolveInheritance();
        ApplyEditorMarkerFallbacksAndTags();
        loaded = !defs_.empty();
        return loaded;
    }

    const ObjectGraphicDef* Find(const std::string& defName) const {
        if (defName.empty()) return nullptr;
        auto it = defs_.find(ToUpper(defName));
        return (it != defs_.end()) ? &it->second : nullptr;
    }

    const std::unordered_map<std::string, ObjectGraphicDef>& GetAllDefs() const { return defs_; }
    size_t GetDefCount() const { return defs_.size(); }

private:
    static std::string ToUpper(std::string s) {
        std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
        return s;
    }

    static std::string ToLower(std::string s) {
        std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return s;
    }

    static std::string Trim(const std::string& s) {
        size_t a = s.find_first_not_of(" \t\r\n");
        if (a == std::string::npos) return "";
        size_t b = s.find_last_not_of(" \t\r\n;");
        return s.substr(a, b - a + 1);
    }

    static std::string StripQuotes(std::string s) {
        s = Trim(s);
        if (s.size() >= 2 && s.front() == '"' && s.back() == '"') {
            return s.substr(1, s.size() - 2);
        }
        return s;
    }

    static float ParseFadeDistanceToken(const std::string& val) {
        std::string up = ToUpper(val);
        if (up.find("BUILDING_INTERNAL") != std::string::npos) return 65.0f;
        if (up.find("VERY_SHORT") != std::string::npos) return 55.0f;
        if (up.find("SHORT") != std::string::npos) return 110.0f;
        if (up.find("MEDIUM") != std::string::npos) return 200.0f;
        if (up.find("EXTRA_LONG") != std::string::npos || up.find("VERY_LONG") != std::string::npos) return 750.0f;
        if (up.find("LONG") != std::string::npos) return 360.0f;
        if (up.find("INFINITE") != std::string::npos || up.find("NEVER") != std::string::npos) return 4000.0f;
        try {
            float f = std::stof(up);
            if (f > 1.0f) return f;
        }
        catch (...) {}
        return 2000.0f;
    }

    static bool IsMarkerMeshName(const std::string& meshName) {
        std::string up = ToUpper(meshName);
        return up.rfind("MESH_MARKER_", 0) == 0 ||
               up == "MESH_OBJECT_HOLY_START" ||
               up == "MESH_OBJECT_POINTER";
    }

    void ParseDefFile(const std::string& path) {
        std::ifstream f(path);
        if (!f.is_open()) return;

        bool inDef = false;
        bool inGlobal = false;
        bool inLightDef = false;
        bool inParticleAttacher = false;
        bool inSmokeGen = false;
        bool inHighlight = false;
        bool inInventoryItem = false;
        bool inReplaceableMesh = false;
        std::string curAnimGroup;
        ObjectGraphicDef cur;

        std::string line;
        while (std::getline(f, line)) {
            size_t cpos = line.find("//");
            if (cpos != std::string::npos) line.resize(cpos);
            std::string t = Trim(line);
            if (t.empty()) continue;

            std::istringstream iss(t);
            std::string tok;
            iss >> tok;
            if (tok.empty()) continue;

            if (tok == "#definition" || tok == "#definition_template") {
                std::string cat, name, kw, parent;
                iss >> cat >> name >> kw >> parent;
                std::string catUp = ToUpper(cat);
                inGlobal = (catUp == "GLOBAL");
                if (!name.empty() &&
                    (catUp == "OBJECT" || catUp == "BUILDING" || catUp == "CREATURE" ||
                     catUp == "HOLY_SITE" || catUp == "SWITCH" || catUp == "PHYSICAL_SWITCH" ||
                     catUp == "THING" || catUp == "MARKER" || catUp == "VILLAGE" ||
                     catUp == "CAMERA_POINT" || catUp == "PARTICLE_EMITTER" || catUp == "LIGHT" ||
                     catUp == "REGION_ENTRANCE" || catUp == "REGION_EXIT" || catUp == "NAVIGATION_SEED")) {
                    inDef = true;
                    inLightDef = false;
                    inParticleAttacher = false;
                    inSmokeGen = false;
                    inHighlight = false;
                    inInventoryItem = false;
                    inReplaceableMesh = false;
                    curAnimGroup.clear();
                    cur = ObjectGraphicDef{};
                    cur.defCategory = catUp;
                    cur.defName = StripQuotes(name);
                    cur.isTemplate = (tok == "#definition_template");
                    if (ToLower(kw) == "specialises" && !parent.empty()) {
                        cur.parentName = StripQuotes(parent);
                    }
                }
                else {
                    inDef = false;
                }
            }
            else if (tok == "#end_definition") {
                if (inDef && !cur.defName.empty()) {
                    defs_[ToUpper(cur.defName)] = std::move(cur);
                }
                inDef = false;
                inGlobal = false;
                inLightDef = false;
                inParticleAttacher = false;
                inSmokeGen = false;
                inHighlight = false;
                inReplaceableMesh = false;
            }
            else if (inGlobal) {
                std::string val;
                std::getline(iss, val);
                val = StripQuotes(val);
                if (tok == "SwitchGraphic.BankIndex" && !val.empty() && ToUpper(val) != "NULL" && val != "0") {
                    switchFallbackMesh_ = val;
                }
            }
            else if (inDef) {
                if (tok == "<CLightDef>" || tok == "<CSpotLightDef>") {
                    inLightDef = true;
                    cur.hasLight = true;
                    if (tok == "<CSpotLightDef>") { cur.isSpotLight = true; cur.lightFieldsSet |= ObjectGraphicDef::LF_IS_SPOT; }
                    continue;
                }
                if (tok == "<\\CLightDef>" || tok == "<\\CSpotLightDef>") {
                    inLightDef = false;
                    continue;
                }
                if (t.find("CTCSpotLight") != std::string::npos) {
                    cur.hasLight = true;
                    cur.isSpotLight = true;
                    cur.lightFieldsSet |= ObjectGraphicDef::LF_IS_SPOT;
                }
                else if (t.find("CTCLight") != std::string::npos) {
                    cur.hasLight = true;
                }

                if (inLightDef) {
                    std::string lval;
                    std::getline(iss, lval);
                    lval = StripQuotes(lval);
                    try {
                        if (tok == "InnerRadius") { cur.lightInnerRadius = std::stof(lval); cur.lightFieldsSet |= ObjectGraphicDef::LF_INNER_RADIUS; }
                        else if (tok == "OuterRadius") { cur.lightOuterRadius = std::stof(lval); cur.lightFieldsSet |= ObjectGraphicDef::LF_OUTER_RADIUS; }
                        else if (tok == "Flicker") { cur.lightFlicker = std::stof(lval); cur.lightFieldsSet |= ObjectGraphicDef::LF_FLICKER; }
                        else if (tok == "FlickerSpeed") { cur.lightFlickerSpeed = std::stof(lval); cur.lightFieldsSet |= ObjectGraphicDef::LF_FLICKER_SPEED; }
                        else if (tok == "Angle") { cur.lightSpotAngle = std::stof(lval); cur.lightFieldsSet |= ObjectGraphicDef::LF_SPOT_ANGLE; }
                        else if (tok == "Width") { cur.lightSpotWidth = std::stof(lval); cur.lightFieldsSet |= ObjectGraphicDef::LF_SPOT_WIDTH; }
                        else if (tok == "Colour.R") { cur.lightColor[0] = std::clamp(std::stof(lval) / 255.0f, 0.0f, 1.0f); cur.lightFieldsSet |= ObjectGraphicDef::LF_COLOR_R; }
                        else if (tok == "Colour.G") { cur.lightColor[1] = std::clamp(std::stof(lval) / 255.0f, 0.0f, 1.0f); cur.lightFieldsSet |= ObjectGraphicDef::LF_COLOR_G; }
                        else if (tok == "Colour.B") { cur.lightColor[2] = std::clamp(std::stof(lval) / 255.0f, 0.0f, 1.0f); cur.lightFieldsSet |= ObjectGraphicDef::LF_COLOR_B; }
                        else if (tok == "Colour") {
                            int r = 255, g = 255, b = 255, a = 255;
                            size_t lp = lval.find('(');
                            if (lp != std::string::npos && sscanf_s(lval.c_str() + lp + 1, " %d , %d , %d , %d", &r, &g, &b, &a) >= 3) {
                                cur.lightColor[0] = std::clamp(r / 255.0f, 0.0f, 1.0f);
                                cur.lightColor[1] = std::clamp(g / 255.0f, 0.0f, 1.0f);
                                cur.lightColor[2] = std::clamp(b / 255.0f, 0.0f, 1.0f);
                                cur.lightFieldsSet |= (ObjectGraphicDef::LF_COLOR_R | ObjectGraphicDef::LF_COLOR_G | ObjectGraphicDef::LF_COLOR_B);
                            }
                        }
                        else if (tok == "DaylightAttenuator") {
                            std::string vl = ToLower(lval);
                            cur.lightDaylightAttenuator = (vl == "true" || vl == "1");
                            cur.lightFieldsSet |= ObjectGraphicDef::LF_DAYLIGHT_ATT;
                        }
                        else if (tok == "DaylightAttenuatorFadeInStart") { cur.lightDaylightFadeInStart = std::stof(lval); cur.lightFieldsSet |= ObjectGraphicDef::LF_FADE_IN_S; }
                        else if (tok == "DaylightAttenuatorFadeInEnd") { cur.lightDaylightFadeInEnd = std::stof(lval); cur.lightFieldsSet |= ObjectGraphicDef::LF_FADE_IN_E; }
                        else if (tok == "DaylightAttenuatorFadeOutStart") { cur.lightDaylightFadeOutStart = std::stof(lval); cur.lightFieldsSet |= ObjectGraphicDef::LF_FADE_OUT_S; }
                        else if (tok == "DaylightAttenuatorFadeOutEnd") { cur.lightDaylightFadeOutEnd = std::stof(lval); cur.lightFieldsSet |= ObjectGraphicDef::LF_FADE_OUT_E; }
                        else if (tok == "SunlightAttenuator") {
                            std::string vl = ToLower(lval);
                            cur.lightSunlightAttenuator = (vl == "true" || vl == "1");
                            cur.lightFieldsSet |= ObjectGraphicDef::LF_SUNLIGHT_ATT;
                        }
                        else if (tok == "Inverted") {
                            std::string vl = ToLower(lval);
                            cur.lightInverted = (vl == "true" || vl == "1");
                            cur.lightFieldsSet |= ObjectGraphicDef::LF_INVERTED;
                        }
                        else if (tok == "StartActive") {
                            std::string vl = ToLower(lval);
                            cur.lightStartActive = (vl == "true" || vl == "1");
                            cur.lightFieldsSet |= ObjectGraphicDef::LF_START_ACTIVE;
                        }
                    }
                    catch (...) {}
                    continue;
                }

                if (tok == "<CParticleAttacherDef>") { inParticleAttacher = true; continue; }
                if (tok == "<\\CParticleAttacherDef>") { inParticleAttacher = false; continue; }
                if (tok == "<CSmokeGeneratorDef>") { inSmokeGen = true; continue; }
                if (tok == "<\\CSmokeGeneratorDef>") { inSmokeGen = false; continue; }
                if (tok == "<CHighlightItemDef>") { inHighlight = true; continue; }
                if (tok == "<\\CHighlightItemDef>") { inHighlight = false; continue; }
                if (tok == "<CInventoryItemDef>") { inInventoryItem = true; continue; }
                if (tok == "<\\CInventoryItemDef>") { inInventoryItem = false; continue; }
                if (inInventoryItem) continue; // Keep top-level 3D Graphic.BankIndex (don't overwrite with HUD_ICON_*)

                if (tok == "<CReplaceableMeshDef>") { inReplaceableMesh = true; continue; }
                if (tok == "<\\CReplaceableMeshDef>") { inReplaceableMesh = false; continue; }
                if (inReplaceableMesh) {
                    size_t addPos = t.find("Meshes.Add(");
                    if (addPos != std::string::npos) {
                        size_t lp = t.find('(', addPos);
                        size_t rp = t.find(')', lp);
                        if (lp != std::string::npos && rp != std::string::npos && rp > lp + 1) {
                            std::string argsStr = t.substr(lp + 1, rp - lp - 1);
                            size_t comma = argsStr.find(',');
                            std::string mName = (comma != std::string::npos) ? StripQuotes(argsStr.substr(comma + 1)) : StripQuotes(argsStr);
                            if (!mName.empty() && ToUpper(mName) != "NULL" && mName != "0") {
                                cur.replaceableMeshes.push_back(mName);
                            }
                        }
                    }
                    continue;
                }

                if (inParticleAttacher) {
                    size_t infoPos = t.find("CParticleAttachmentInfo(");
                    if (infoPos != std::string::npos) {
                        size_t lp = t.find('(', infoPos);
                        size_t rp = t.find(')', lp);
                        if (lp != std::string::npos && rp != std::string::npos && rp > lp + 1) {
                            std::string argsStr = t.substr(lp + 1, rp - lp - 1);
                            std::vector<std::string> args;
                            std::stringstream ss(argsStr);
                            std::string item;
                            while (std::getline(ss, item, ',')) {
                                args.push_back(StripQuotes(item));
                            }
                            if (args.size() >= 2 && !args[1].empty() && ToUpper(args[1]) != "NULL" && args[1] != "0") {
                                ParticleAttachDef pa;
                                pa.attachPointName = args[0];
                                pa.particleName = args[1];
                                if (args.size() >= 3) { try { pa.radius = std::stof(args[2]); } catch (...) {} }
                                if (args.size() >= 4) {
                                    std::string bu = ToUpper(args[3]);
                                    pa.isDummy = (bu == "TRUE" || bu == "1");
                                }
                                cur.attachedParticles.push_back(std::move(pa));
                            }
                        }
                    }
                    continue;
                }
                if (inSmokeGen) {
                    std::string sval;
                    std::getline(iss, sval);
                    sval = StripQuotes(sval);
                    if (tok == "ParticleEmitter" && !sval.empty() && ToUpper(sval) != "NULL" && sval != "0") {
                        cur.smokeGeneratorParticle = sval;
                    }
                    else if (tok == "GenerationDistance") {
                        try { cur.smokeGenerationDistance = std::stof(sval); } catch (...) {}
                    }
                    continue;
                }
                if (inHighlight) {
                    std::string hval;
                    std::getline(iss, hval);
                    hval = StripQuotes(hval);
                    if (tok == "ParticleEmitter" && !hval.empty() && ToUpper(hval) != "NULL" && hval != "0") {
                        cur.highlightParticle = hval;
                    }
                    continue;
                }

                if (t.rfind("Components.Add(", 0) == 0 || t.rfind("Components.Remove(", 0) == 0) {
                    bool isAdd = (t.rfind("Components.Add(", 0) == 0);
                    size_t lp = t.find('(');
                    size_t rp = t.find(')', lp == std::string::npos ? 0 : lp);
                    if (lp != std::string::npos && rp != std::string::npos && rp > lp + 1) {
                        std::string cname = StripQuotes(t.substr(lp + 1, rp - lp - 1));
                        if (!cname.empty()) {
                            if (isAdd) cur.rawAddedCTCs.push_back(cname);
                            else cur.rawRemovedCTCs.push_back(cname);
                        }
                    }
                    continue;
                }
                if (t.rfind("Animation.StartGroup(", 0) == 0) {
                    size_t lp = t.find('(');
                    size_t rp = t.rfind(')');
                    if (lp != std::string::npos && rp != std::string::npos && rp > lp + 1) {
                        curAnimGroup = ToUpper(StripQuotes(t.substr(lp + 1, rp - lp - 1)));
                    }
                    continue;
                }
                if (t.rfind("Animation.EndGroup(", 0) == 0 || t == "Animation.EndGroup") {
                    curAnimGroup.clear();
                    continue;
                }
                if (t.rfind("Animation.Add(", 0) == 0 || t.rfind("Animation.AddCombat(", 0) == 0) {
                    const bool isCombatAnim = (t.rfind("Animation.AddCombat(", 0) == 0);
                    size_t lp = t.find('(');
                    size_t rp = t.rfind(')');
                    if (lp != std::string::npos && rp != std::string::npos && rp > lp + 1) {
                        std::string argsStr = t.substr(lp + 1, rp - lp - 1);
                        // Split top-level comma args (ignoring commas inside nested Flags(...))
                        std::vector<std::string> args;
                        int depth = 0;
                        size_t start = 0;
                        for (size_t ci = 0; ci <= argsStr.size(); ++ci) {
                            char ch = (ci < argsStr.size()) ? argsStr[ci] : ',';
                            if (ch == '(') ++depth;
                            else if (ch == ')') --depth;
                            else if (ch == ',' && depth == 0) {
                                args.push_back(StripQuotes(argsStr.substr(start, ci - start)));
                                start = ci + 1;
                            }
                        }
                        if (args.size() >= 2) {
                            std::string logical = args[0];
                            // In Fable .def files, args[1] is the bank symbol (e.g. CS_HERO_LISTEN02 or ANIM_HERO_...).
                            // Only search args[2..] if args[1] is empty/NULL/0 so flags like ANIMATION_FLAG_* are never mistaken for the anim symbol.
                            std::string animSym;
                            if (!args[1].empty() && ToUpper(args[1]) != "NULL" && args[1] != "0") {
                                animSym = args[1];
                            }
                            else {
                                for (size_t ai = 2; ai < args.size(); ++ai) {
                                    std::string u = ToUpper(args[ai]);
                                    if (u.rfind("ANIM", 0) == 0 && u.find("FLAG") == std::string::npos) { animSym = args[ai]; break; }
                                }
                            }
                            if (!logical.empty() && !animSym.empty()) {
                                cur.rawAddedAnims.push_back({ logical, animSym, curAnimGroup, isCombatAnim });
                            }
                        }
                    }
                    continue;
                }
                if (t.rfind("Animation.Remove(", 0) == 0) {
                    size_t lp = t.find('(');
                    size_t rp = t.find(')', lp == std::string::npos ? 0 : lp);
                    if (lp != std::string::npos && rp != std::string::npos && rp > lp + 1) {
                        std::string logical = StripQuotes(t.substr(lp + 1, rp - lp - 1));
                        if (!logical.empty()) cur.rawRemovedAnims.push_back({ logical, curAnimGroup });
                    }
                    continue;
                }

                if (t.rfind("RandomAppearanceMorph.AddBodyPart(", 0) == 0) {
                    size_t lp = t.find('(');
                    size_t rp = t.rfind(')');
                    if (lp != std::string::npos && rp != std::string::npos && rp > lp + 1) {
                        std::string argsStr = t.substr(lp + 1, rp - lp - 1);
                        std::vector<std::string> args;
                        std::stringstream argSS(argsStr);
                        std::string item;
                        while (std::getline(argSS, item, ',')) {
                            std::string clean = StripQuotes(item);
                            if (!clean.empty()) args.push_back(clean);
                        }
                        if (args.size() >= 3) {
                            std::string slot = ToUpper(args[0]);
                            std::vector<std::string>* targetVec = nullptr;
                            if (slot == "BODY_PART_HEAD") targetVec = &cur.bodyPartHeads;
                            else if (slot == "BODY_PART_TORSO") targetVec = &cur.bodyPartTorsos;
                            else if (slot == "BODY_PART_LEGS") targetVec = &cur.bodyPartLegs;
                            if (targetVec) {
                                for (size_t ai = 2; ai < args.size(); ++ai) {
                                    std::string up = ToUpper(args[ai]);
                                    if (!up.empty() && up != "NULL" && up != "0") {
                                        targetVec->push_back(args[ai]);
                                    }
                                }
                            }
                        }
                    }
                    continue;
                }

                std::string val;
                std::getline(iss, val);
                val = StripQuotes(val);
                if (val.empty()) continue;

                if (tok == "Graphic.BankIndex") {
                    if (ToUpper(val) != "NULL" && val != "0") {
                        cur.meshName = val;
                    }
                }
                else if (tok == "Graphic.Type") {
                    cur.graphicType = val;
                }
                else if (tok == "Graphic.RenderSizeX") {
                    try {
                        cur.renderSizeX = std::stof(val);
                        cur.hasRenderSizeX = true;
                    }
                    catch (...) {}
                }
                else if (tok == "HasWeatherMask") {
                    std::string val; std::getline(iss, val); val = ToLower(StripQuotes(val));
                    cur.hasWeatherMask = (val == "true" || val == "1");
                }
                else if (tok == "IsSelfIlluminating") {
                    std::string vl = ToLower(val);
                    cur.isSelfIlluminating = (vl == "true" || vl == "1");
                    cur.hasSelfIllum = true;
                }
                else if (tok == "IsLoadableGlobal") {
                    std::string vl = ToLower(val);
                    cur.isLoadableGlobal = (vl == "true" || vl == "1");
                    cur.hasIsLoadableGlobal = true;
                }
                else if (tok == "RenderFadeDistance") {
                    cur.fadeDistance = ParseFadeDistanceToken(val);
                    cur.hasFadeDistance = true;
                }
                else if (tok == "MaxWalkingSpeed") {
                    try { cur.maxWalkingSpeed = std::stof(val); cur.hasMaxWalkingSpeed = true; } catch (...) {}
                }
                else if (tok == "MaxRunningSpeed") {
                    try { cur.maxRunningSpeed = std::stof(val); cur.hasMaxRunningSpeed = true; } catch (...) {}
                }
                else if (tok == "MaxSlowWalkingSpeed") {
                    try { cur.maxSlowWalkingSpeed = std::stof(val); cur.hasMaxSlowWalkingSpeed = true; } catch (...) {}
                }
                else if (tok == "MaxJoggingSpeed") {
                    try { cur.maxJoggingSpeed = std::stof(val); cur.hasMaxJoggingSpeed = true; } catch (...) {}
                }
                else if (tok == "MinPathCost") {
                    try { cur.minPathCost = std::stof(val); cur.hasMinPathCost = true; } catch (...) {}
                }
                else if (tok == "MaxPathCost") {
                    try { cur.maxPathCost = std::stof(val); cur.hasMaxPathCost = true; } catch (...) {}
                }
                else if (tok == "Radius" && cur.defCategory == "CREATURE" && !cur.hasNavRadius) {
                    try {
                        float r = std::stof(val);
                        if (r > 0.05f && r < 5.0f) { cur.navRadius = r; cur.hasNavRadius = true; }
                    } catch (...) {}
                }
                else if (tok.rfind("Meshes[", 0) == 0 && tok.find("].Mesh") != std::string::npos) {
                    if (ToUpper(val) != "NULL" && val != "0") {
                        size_t idx = cur.extraMeshes.size();
                        size_t lb = tok.find('['), rb = tok.find(']');
                        if (lb != std::string::npos && rb != std::string::npos && rb > lb + 1) {
                            try { idx = static_cast<size_t>(std::stoul(tok.substr(lb + 1, rb - lb - 1))); } catch (...) {}
                        }
                        if (idx >= cur.extraMeshes.size()) {
                            cur.extraMeshes.resize(idx + 1);
                            cur.extraMeshFadeDistances.resize(idx + 1, 2000.0f);
                        }
                        cur.extraMeshes[idx] = val;
                    }
                }
                else if (tok.rfind("Meshes[", 0) == 0 && tok.find("].RenderFadeDistance") != std::string::npos) {
                    size_t lb = tok.find('['), rb = tok.find(']');
                    if (lb != std::string::npos && rb != std::string::npos && rb > lb + 1) {
                        try {
                            size_t idx = static_cast<size_t>(std::stoul(tok.substr(lb + 1, rb - lb - 1)));
                            if (idx >= cur.extraMeshFadeDistances.size()) {
                                cur.extraMeshes.resize(idx + 1);
                                cur.extraMeshFadeDistances.resize(idx + 1, 2000.0f);
                            }
                            cur.extraMeshFadeDistances[idx] = ParseFadeDistanceToken(val);
                        }
                        catch (...) {}
                    }
                }
            }
        }
    }

    void ResolveInheritance() {
        for (auto& kv : defs_) {
            ObjectGraphicDef& dst = kv.second;
            if (dst.parentName.empty()) continue;

            std::unordered_set<std::string> visited;
            visited.insert(kv.first);

            std::string curParent = ToUpper(dst.parentName);
            for (int depth = 0; depth < 32 && !curParent.empty(); ++depth) {
                if (!visited.insert(curParent).second) break;
                auto pit = defs_.find(curParent);
                if (pit == defs_.end()) break;

                const ObjectGraphicDef& src = pit->second;
                if (dst.meshName.empty() && !src.meshName.empty()) {
                    dst.meshName = src.meshName;
                }
                if (dst.graphicType.empty() && !src.graphicType.empty()) {
                    dst.graphicType = src.graphicType;
                }
                if (!dst.hasRenderSizeX && src.hasRenderSizeX) {
                    dst.renderSizeX = src.renderSizeX;
                    dst.hasRenderSizeX = true;
                }
                if (!dst.hasFadeDistance && src.hasFadeDistance) {
                    dst.fadeDistance = src.fadeDistance;
                    dst.hasFadeDistance = true;
                }
                if (!dst.hasSelfIllum && src.hasSelfIllum) {
                    dst.isSelfIlluminating = src.isSelfIlluminating;
                    dst.hasSelfIllum = true;
                }
                if (!dst.hasIsLoadableGlobal && src.hasIsLoadableGlobal) {
                    dst.isLoadableGlobal = src.isLoadableGlobal;
                    dst.hasIsLoadableGlobal = true;
                }
                if (dst.extraMeshes.empty() && !src.extraMeshes.empty()) {
                    dst.extraMeshes = src.extraMeshes;
                    dst.extraMeshFadeDistances = src.extraMeshFadeDistances;
                }
                if (dst.replaceableMeshes.empty() && !src.replaceableMeshes.empty()) {
                    dst.replaceableMeshes = src.replaceableMeshes;
                }
                if (dst.bodyPartHeads.empty() && !src.bodyPartHeads.empty()) {
                    dst.bodyPartHeads = src.bodyPartHeads;
                }
                if (dst.bodyPartTorsos.empty() && !src.bodyPartTorsos.empty()) {
                    dst.bodyPartTorsos = src.bodyPartTorsos;
                }
                if (dst.bodyPartLegs.empty() && !src.bodyPartLegs.empty()) {
                    dst.bodyPartLegs = src.bodyPartLegs;
                }
                if (dst.attachedParticles.empty() && !src.attachedParticles.empty()) {
                    dst.attachedParticles = src.attachedParticles;
                }
                if (dst.smokeGeneratorParticle.empty() && !src.smokeGeneratorParticle.empty()) {
                    dst.smokeGeneratorParticle = src.smokeGeneratorParticle;
                    dst.smokeGenerationDistance = src.smokeGenerationDistance;
                }
                if (dst.highlightParticle.empty() && !src.highlightParticle.empty()) {
                    dst.highlightParticle = src.highlightParticle;
                }
                if (!dst.hasWeatherMask && src.hasWeatherMask) {
                    dst.hasWeatherMask = true;
                }
                if (!dst.hasMaxWalkingSpeed && src.hasMaxWalkingSpeed) {
                    dst.maxWalkingSpeed = src.maxWalkingSpeed;
                    dst.hasMaxWalkingSpeed = true;
                }
                if (!dst.hasMaxJoggingSpeed && src.hasMaxJoggingSpeed) {
                    dst.maxJoggingSpeed = src.maxJoggingSpeed;
                    dst.hasMaxJoggingSpeed = true;
                }
                if (!dst.hasMaxRunningSpeed && src.hasMaxRunningSpeed) {
                    dst.maxRunningSpeed = src.maxRunningSpeed;
                    dst.hasMaxRunningSpeed = true;
                }
                if (!dst.hasMaxSlowWalkingSpeed && src.hasMaxSlowWalkingSpeed) {
                    dst.maxSlowWalkingSpeed = src.maxSlowWalkingSpeed;
                    dst.hasMaxSlowWalkingSpeed = true;
                }
                if (!dst.hasNavRadius && src.hasNavRadius) {
                    dst.navRadius = src.navRadius;
                    dst.hasNavRadius = true;
                }
                if (!dst.hasMinPathCost && src.hasMinPathCost) {
                    dst.minPathCost = src.minPathCost;
                    dst.hasMinPathCost = true;
                }
                if (!dst.hasMaxPathCost && src.hasMaxPathCost) {
                    dst.maxPathCost = src.maxPathCost;
                    dst.hasMaxPathCost = true;
                }
                if (src.hasLight) {
                    dst.hasLight = true;
                    auto inheritF = [&](uint32_t bit, auto& dstField, const auto& srcField) {
                        if (!(dst.lightFieldsSet & bit) && (src.lightFieldsSet & bit)) {
                            dstField = srcField;
                            dst.lightFieldsSet |= bit;
                        }
                    };
                    inheritF(ObjectGraphicDef::LF_IS_SPOT,       dst.isSpotLight,              src.isSpotLight);
                    inheritF(ObjectGraphicDef::LF_START_ACTIVE,  dst.lightStartActive,         src.lightStartActive);
                    inheritF(ObjectGraphicDef::LF_INVERTED,      dst.lightInverted,            src.lightInverted);
                    inheritF(ObjectGraphicDef::LF_COLOR_R,       dst.lightColor[0],            src.lightColor[0]);
                    inheritF(ObjectGraphicDef::LF_COLOR_G,       dst.lightColor[1],            src.lightColor[1]);
                    inheritF(ObjectGraphicDef::LF_COLOR_B,       dst.lightColor[2],            src.lightColor[2]);
                    inheritF(ObjectGraphicDef::LF_INNER_RADIUS,  dst.lightInnerRadius,         src.lightInnerRadius);
                    inheritF(ObjectGraphicDef::LF_OUTER_RADIUS,  dst.lightOuterRadius,         src.lightOuterRadius);
                    inheritF(ObjectGraphicDef::LF_FLICKER,       dst.lightFlicker,             src.lightFlicker);
                    inheritF(ObjectGraphicDef::LF_FLICKER_SPEED, dst.lightFlickerSpeed,        src.lightFlickerSpeed);
                    inheritF(ObjectGraphicDef::LF_SPOT_ANGLE,    dst.lightSpotAngle,           src.lightSpotAngle);
                    inheritF(ObjectGraphicDef::LF_SPOT_WIDTH,    dst.lightSpotWidth,           src.lightSpotWidth);
                    inheritF(ObjectGraphicDef::LF_DAYLIGHT_ATT,  dst.lightDaylightAttenuator,  src.lightDaylightAttenuator);
                    inheritF(ObjectGraphicDef::LF_FADE_IN_S,     dst.lightDaylightFadeInStart, src.lightDaylightFadeInStart);
                    inheritF(ObjectGraphicDef::LF_FADE_IN_E,     dst.lightDaylightFadeInEnd,   src.lightDaylightFadeInEnd);
                    inheritF(ObjectGraphicDef::LF_FADE_OUT_S,    dst.lightDaylightFadeOutStart,src.lightDaylightFadeOutStart);
                    inheritF(ObjectGraphicDef::LF_FADE_OUT_E,    dst.lightDaylightFadeOutEnd,  src.lightDaylightFadeOutEnd);
                    inheritF(ObjectGraphicDef::LF_SUNLIGHT_ATT,  dst.lightSunlightAttenuator,  src.lightSunlightAttenuator);
                }

                curParent = ToUpper(src.parentName);
            }

            // Root-to-leaf resolution for Components.Add/Remove (#23) and Animation.Add/Remove (#22)
            std::vector<const ObjectGraphicDef*> chain;
            {
                std::unordered_set<std::string> visChain;
                std::string curKey = kv.first;
                for (int d = 0; d < 32 && !curKey.empty(); ++d) {
                    if (!visChain.insert(curKey).second) break;
                    auto it = defs_.find(curKey);
                    if (it == defs_.end()) break;
                    chain.push_back(&it->second);
                    curKey = ToUpper(it->second.parentName);
                }
                std::reverse(chain.begin(), chain.end()); // root -> leaf
            }
            dst.defaultCTCs.clear();
            dst.animations.clear();
            for (const ObjectGraphicDef* node : chain) {
                for (const auto& rm : node->rawRemovedCTCs) {
                    dst.defaultCTCs.erase(std::remove(dst.defaultCTCs.begin(), dst.defaultCTCs.end(), rm), dst.defaultCTCs.end());
                }
                for (const auto& ad : node->rawAddedCTCs) {
                    if (std::find(dst.defaultCTCs.begin(), dst.defaultCTCs.end(), ad) == dst.defaultCTCs.end()) {
                        dst.defaultCTCs.push_back(ad);
                    }
                }
                for (const auto& rmA : node->rawRemovedAnims) {
                    std::string rmUp = ToUpper(rmA.logicalName);
                    dst.animations.erase(
                        std::remove_if(dst.animations.begin(), dst.animations.end(),
                            [&](const DefAnimEntry& e) {
                                if (ToUpper(e.logicalName) != rmUp) return false;
                                if (!rmA.group.empty() && e.group != rmA.group) return false;
                                return true;
                            }),
                        dst.animations.end());
                }
                for (const auto& adA : node->rawAddedAnims) {
                    std::string adUp = ToUpper(adA.logicalName);
                    bool replaced = false;
                    for (auto& ex : dst.animations) {
                        if (ToUpper(ex.logicalName) == adUp && ex.group == adA.group && ex.isCombat == adA.isCombat) {
                            ex.bankAnimName = adA.bankAnimName;
                            replaced = true;
                            break;
                        }
                    }
                    if (!replaced) dst.animations.push_back(adA);
                }
            }
        }
        // Also populate standalone defs without a parent
        for (auto& kv : defs_) {
            ObjectGraphicDef& dst = kv.second;
            if (!dst.parentName.empty()) continue;
            dst.defaultCTCs = dst.rawAddedCTCs;
            for (const auto& rm : dst.rawRemovedCTCs) {
                dst.defaultCTCs.erase(std::remove(dst.defaultCTCs.begin(), dst.defaultCTCs.end(), rm), dst.defaultCTCs.end());
            }
            dst.animations = dst.rawAddedAnims;
        }
    }

    void ApplyEditorMarkerFallbacksAndTags() {
        for (auto& kv : defs_) {
            ObjectGraphicDef& d = kv.second;
            const std::string& nameUp = kv.first;

            // Vanilla Fable editor fallback meshes for helper defs that don't inline Graphic.BankIndex
            if (d.meshName.empty()) {
                if (d.defCategory == "SWITCH") {
                    d.meshName = switchFallbackMesh_;
                }
                else if (d.defCategory == "MARKER" || nameUp.rfind("INTERNAL_MARKER", 0) == 0 || nameUp.rfind("TRACK_NODE", 0) == 0) {
                    d.meshName = "MESH_MARKER_ARROW";
                    if (!d.hasRenderSizeX && nameUp.rfind("TRACK_NODE", 0) == 0) {
                        d.renderSizeX = 0.5f;
                    }
                }
                else if (nameUp.rfind("PARTICLE_EMITTER", 0) == 0) {
                    d.meshName = "MESH_OBJECT_POINTER";
                    if (!d.hasRenderSizeX) d.renderSizeX = 0.3f;
                }
                else if (d.defCategory == "VILLAGE") {
                    d.meshName = "MESH_MARKER_VILLAGE";
                }
            }

            // Classify editor helper/marker visuals separately from in-game world props/buildings/creatures
            d.isEditorMarker =
                (d.defCategory == "MARKER" ||
                 d.defCategory == "SWITCH" ||
                 d.defCategory == "VILLAGE" ||
                 d.defCategory == "HOLY_SITE" ||
                 IsMarkerMeshName(d.meshName));
            d.isCreature = (!d.isEditorMarker && d.defCategory == "CREATURE");
        }
    }

    std::unordered_map<std::string, ObjectGraphicDef> defs_;
    std::string switchFallbackMesh_ = "MESH_MARKER_SWITCH";
    std::string loadedRoot_;
};

} // namespace WorldEditor
