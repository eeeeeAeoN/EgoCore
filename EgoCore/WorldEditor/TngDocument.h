#pragma once
#include <string>
#include <vector>
#include <unordered_map>
#include <fstream>
#include <sstream>
#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cmath>
#include <directxmath.h>

namespace WorldEditor {

struct TngProp {
    std::string key;
    std::string value; // Raw value without trailing ';' (quotes preserved if originally quoted)
};

struct TngCtcBlock {
    std::string name; // e.g. "CTCVillageMember", "CTCOwnedEntity", "CTCDRegionExit"
    std::vector<TngProp> props;

    std::string GetProp(const std::string& key, const std::string& fallback = "") const {
        for (const auto& p : props) {
            if (p.key == key) return p.value;
        }
        return fallback;
    }

    void SetProp(const std::string& key, const std::string& val) {
        for (auto& p : props) {
            if (p.key == key) { p.value = val; return; }
        }
        props.push_back({ key, val });
    }

    bool RemoveProp(const std::string& key) {
        auto it = std::remove_if(props.begin(), props.end(), [&](const TngProp& p) { return p.key == key; });
        if (it == props.end()) return false;
        props.erase(it, props.end());
        return true;
    }
};

struct TngThingRecord {
    int mapIndex = 0;                 // Index into ObjectRenderer's loaded .tng files
    std::string sectionName = "NULL"; // XXXSectionStart <sectionName>;
    std::string category = "Object";  // NewThing <category>; (Object, Building, AICreature, Marker, Thing, Village, Holy Site...)

    int player = -1;
    uint64_t uid = 0;
    std::string defType;
    std::string scriptName = "NULL";
    std::string scriptData = "\"NULL\"";
    bool thingGamePersistent = false;
    bool thingLevelPersistent = false;
    bool hasHealth = false;
    float health = 1.0f;
    bool hasObjectScale = false;
    float objectScale = 1.0f;

    // Fable local map coords (X, Y, Z=up) & RHSet
    DirectX::XMFLOAT3 posFable = { 0.0f, 0.0f, 0.0f };
    DirectX::XMFLOAT3 fwdFable = { 0.0f, 1.0f, 0.0f };
    DirectX::XMFLOAT3 upFable  = { 0.0f, 0.0f, 1.0f };

    // All other top-level properties preserved losslessly in order
    std::vector<TngProp> extraProps;

    // All StartCTC<Name>; ... EndCTC<Name>; blocks
    std::vector<TngCtcBlock> ctcs;

    TngCtcBlock* FindCtc(const std::string& name) {
        for (auto& c : ctcs) if (c.name == name) return &c;
        return nullptr;
    }
    const TngCtcBlock* FindCtc(const std::string& name) const {
        for (const auto& c : ctcs) if (c.name == name) return &c;
        return nullptr;
    }
    TngCtcBlock& GetOrAddCtc(const std::string& name) {
        if (auto* c = FindCtc(name)) return *c;
        TngCtcBlock blk;
        blk.name = name;
        ctcs.push_back(std::move(blk));
        return ctcs.back();
    }
    bool RemoveCtc(const std::string& name) {
        auto it = std::remove_if(ctcs.begin(), ctcs.end(), [&](const TngCtcBlock& c) { return c.name == name; });
        if (it == ctcs.end()) return false;
        ctcs.erase(it, ctcs.end());
        return true;
    }

    std::string GetExtraProp(const std::string& key, const std::string& fallback = "") const {
        for (const auto& p : extraProps) if (p.key == key) return p.value;
        return fallback;
    }
    void SetExtraProp(const std::string& key, const std::string& val) {
        for (auto& p : extraProps) {
            if (p.key == key) { p.value = val; return; }
        }
        extraProps.push_back({ key, val });
    }
    bool RemoveExtraProp(const std::string& key) {
        auto it = std::remove_if(extraProps.begin(), extraProps.end(), [&](const TngProp& p) { return p.key == key; });
        if (it == extraProps.end()) return false;
        extraProps.erase(it, extraProps.end());
        return true;
    }
};

struct LoadedTngFile {
    std::string tngPath;
    uint32_t mapUID = 0;
    float baseX = 0.0f;
    float baseZ = 0.0f;
    float stepX = 1.0f;
    float stepZ = 1.0f;
    int version = 2;
    std::vector<std::string> sectionOrder; // Preserves exact section ordering on save
    bool dirty = false;
};

// Matches retail Fable's thing_uid.hpp (GFCalcThingUID / GFGetMapUIDFromThingUID):
// In .tng files, a Thing's own UID uses map prefix 16777214 (0xFFFFFE = "same map").
// Cross-map references (e.g. EntranceConnectedToUID) MUST encode the target map's MapUID
// in bits [63:40]; otherwise CThingManager::RemapUIDForSerialisation remaps 0xFFFFFE
// to the *source* map's MapUID on load!
inline uint64_t CalcGlobalThingUID(uint32_t mapUID, uint64_t rawUid) {
    constexpr uint64_t kLocalMask = (1ULL << 40) - 1ULL;
    constexpr uint64_t kSameMapPrefix = 16777214ULL; // 0xFFFFFE
    uint64_t prefix = (rawUid >> 40) & 0xFFFFFFULL;
    if (prefix == kSameMapPrefix && mapUID != 0) {
        return (static_cast<uint64_t>(mapUID) << 40) | (rawUid & kLocalMask);
    }
    return rawUid;
}

struct CtcTemplateDef {
    const char* name;
    const char* description;
    std::vector<TngProp> defaultProps;
};

inline const std::vector<CtcTemplateDef>& GetKnownCtcTemplates() {
    static const std::vector<CtcTemplateDef> kTemplates = {
        { "CTCEditor", "Editor metadata marker", {} },
        { "CTCVillage", "Village root controller", { { "VillageDef", "\"VILLAGE_OAKVALE\"" } } },
        { "CTCVillageMember", "Links thing/NPC/building to a Village", { { "VillageUID", "0" } } },
        { "CTCOwnedEntity", "Ownership link (bed/chest/door -> owner)", { { "SwitchableNavigationTCAdded", "FALSE" }, { "VersionNumber", "1" }, { "OwnerUID", "0" } } },
        { "CTCBuyableHouse", "Buyable/rentable residential or shop building", {
            { "WifeLivingHere", "0" }, { "OwnedByPlayer", "FALSE" }, { "IsScripted", "FALSE" },
            { "Rented", "FALSE" }, { "DayNextRentIsDue", "2147483647" }, { "CurrentDressLevel", "0" },
            { "VirtualMoneyBags", "0" }, { "IsResidential", "TRUE" } } },
        { "CTCShop", "Shop inventory & trading properties", { { "ShopDef", "\"SHOP_GENERAL\"" } } },
        { "CTCSearchableContainer", "Searchable container (cupboard/barrel/desk)", { { "NumberOfTimesToSearch", "0" } } },
        { "CTCChest", "Treasure / silver-key chest", { { "ContainerContents[0]", "\"OBJECT_HEALTH_POTION\"" }, { "ChestOpen", "FALSE" }, { "NumberOfKeysNeeded", "0" } } },
        { "CTCDoor", "Door lock & open/close state", { { "Locked", "FALSE" }, { "Open", "FALSE" } } },
        { "CTCDRegionEntrance", "Region entrance spawn point", { { "Active", "TRUE" } } },
        { "CTCDRegionExit", "Region exit trigger linked to an entrance UID", {
            { "Active", "TRUE" }, { "Radius", "3.0" }, { "MessageRadius", "8.0" },
            { "ReversedOnMiniMap", "FALSE" }, { "HiddenOnMiniMap", "FALSE" }, { "EntranceConnectedToUID", "0" } } },
        { "CTCPreCalculatedNavigationRoute", "Track / patrol waypoint node", {
            { "LinkedToUID1", "0" }, { "LinkedToUID2", "0" }, { "Start", "TRUE" }, { "End", "TRUE" } } },
        { "CTCActionUseBed", "Usable bed action", { { "UseableByHero", "TRUE" }, { "OwnedByHero", "FALSE" } } },
        { "CTCActivationTrigger", "Switch/pressure plate trigger -> receptor", { { "ReceptorUID", "0" }, { "Active", "TRUE" } } },
        { "CTCActivationReceptor", "Receptor activated by a trigger", { { "Active", "FALSE" } } },
        { "CTCLight", "Point light source", {
            { "Active", "TRUE" }, { "Overridden", "TRUE" }, { "Colour", "4294967295" },
            { "InnerRadius", "1.0" }, { "OuterRadius", "8.0" }, { "Flicker", "0.0" }, { "Inverted", "FALSE" } } },
        { "CTCSpotLight", "Spotlight source", {
            { "Active", "TRUE" }, { "Overridden", "TRUE" }, { "Colour", "4294967295" },
            { "InnerRadius", "1.0" }, { "OuterRadius", "12.0" }, { "SpotAngle", "0.0" }, { "SpotWidth", "30.0" } } },
        { "CTCDParticleEmitter", "Attached particle effect emitter (driver)", { { "ParticleType", "\"FX_FIRE_SMALL\"" }, { "Active", "TRUE" } } },
        { "CTCParticleEmitter", "Particle effect emitter component", { { "ParticleType", "\"FX_FIRE_SMALL\"" }, { "Active", "TRUE" } } },
        { "CTCEnemy", "Combat / enemy AI state", { { "FriendsWithEverythingFlag", "FALSE" }, { "EnableFollowersEnemyProxy", "TRUE" }, { "FactionName", "\"\"" }, { "Killable", "TRUE" } } },
        { "CTCGuard", "Guard patrol & crime response", { { "GuardRadius", "15.0" } } },
        { "CTCTalk", "Dialogue / gossip component", { { "CanTalk", "TRUE" } } },
        { "CTCWife", "Spouse / marriage link", { { "SpouseUID", "0" } } },
        { "CTCDiggingSpot", "Spade digging spot", { { "ObjectToDigUp", "\"OBJECT_SILVER_KEY\"" }, { "Active", "TRUE" } } },
        { "CTCFishingSpot", "Fishing ripple spot", { { "ObjectToFishUp", "\"OBJECT_FISH\"" }, { "Active", "TRUE" } } },
        { "CTCTeleporter", "Cullis Gate / teleporter", { { "TeleportActive", "TRUE" }, { "TeleportActivated", "FALSE" } } },
        { "CTCDNavigationSeed", "Legacy nav flood seed", { { "Active", "TRUE" } } },
        { "CTCRandomAppearanceMorph", "Random creature body/morph seed", { { "Seed", "1" } } },
        { "CTCPhysicsStandard", "Standard object physics", { { "PositionX", "0.0" }, { "PositionY", "0.0" }, { "PositionZ", "0.0" } } },
        { "CTCPhysicsNavigator", "Creature navigator physics", { { "PositionX", "0.0" }, { "PositionY", "0.0" }, { "PositionZ", "0.0" } } },
        { "CTCShapeManager", "Polygonal area / shape manager", {} },
        { "CTCCameraPointFixedPoint", "Fixed camera point", { { "CutInto", "FALSE" }, { "CutOutOf", "FALSE" }, { "FOV", "72.0" }, { "TrackThing", "FALSE" } } },
        { "CTCCameraPointGeneralCase", "General camera point", { { "StringLength", "5.0" }, { "CageRadius", "2.0" }, { "HeightOffset", "2.0" }, { "AllowRightStickZoom", "TRUE" }, { "AllowRightStickRotation", "TRUE" }, { "AllowZTarget", "TRUE" }, { "AutoGoBehind", "TRUE" }, { "AutoGoBehindTime", "3.0" } } },
        { "CTCCameraPointScripted", "Scripted camera point", { { "CutInto", "FALSE" }, { "CutOutOf", "FALSE" }, { "FOV", "72.0" }, { "TransitionTime", "0.0" } } },
        { "CTCCameraPointScriptedSpline", "Scripted spline camera point", { { "CutInto", "FALSE" }, { "CutOutOf", "FALSE" }, { "FOV", "0.2" }, { "TimeToPlay", "1.0" }, { "Tension", "0.8" }, { "NumKeyCameras", "0" } } },
        { "CTCInfoDisplay", "Sign / info display text", { { "TextTag", "\"TEXT_SIGN\"" }, { "Active", "TRUE" } } },
        { "CTCExplodingObject", "Explosive barrel/object", { { "ExplosionRadius", "5.0" } } },
        { "CTCStockItem", "Shop stock item", { { "StockCount", "5" } } },
        { "CTCInventoryItem", "Pickup inventory item", {} },
        { "CTCObjectAugmentations", "Weapon/object augmentations", {} },
        { "CTCAIScratchpad", "AI scratchpad state", {} },
        { "CTCCreatureOpinionOfHero", "NPC opinion of Hero", { { "InteractedFlag", "FALSE" }, { "GreetedFlag", "FALSE" }, { "LastOpinionReactionFrame", "0" } } },
        { "CTCContainerRewardHero", "Hero reward container", {} },
        { "CTCActionUseScriptedHook", "Scripted use hook", { { "Usable", "TRUE" }, { "ReversedOnMiniMap", "FALSE" }, { "HiddenOnMiniMap", "FALSE" }, { "VersionNumber", "1" }, { "ForceConfirmation", "FALSE" }, { "TeleportToRegionEntrance", "FALSE" }, { "SoundName", "\"\"" }, { "AnimationName", "\"\"" }, { "ReplacementObject", "0" } } },
        { "CTCTargeted", "Targetable lock-on", { { "Targetable", "TRUE" } } }
    };
    return kTemplates;
}

namespace tng_detail {

inline std::string TrimLine(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return "";
    size_t b = s.find_last_not_of(" \t\r\n;");
    if (b == std::string::npos || b < a) return "";
    return s.substr(a, b - a + 1);
}

inline std::string Unquote(const std::string& s) {
    std::string t = TrimLine(s);
    if (t.size() >= 2 && t.front() == '"' && t.back() == '"') return t.substr(1, t.size() - 2);
    return t;
}

inline bool ParseBoolVal(const std::string& s) {
    std::string u = s;
    for (char& c : u) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return u == "TRUE" || u == "1";
}

inline uint64_t ParseUidVal(const std::string& s) {
    try { return std::stoull(TrimLine(s)); } catch (...) { return 0; }
}

inline float ParseFloatVal(const std::string& s, float fb = 0.0f) {
    try { return std::stof(TrimLine(s)); } catch (...) { return fb; }
}

inline int ParseIntVal(const std::string& s, int fb = 0) {
    try { return std::stoi(TrimLine(s)); } catch (...) { return fb; }
}

inline void SplitKeyVal(const std::string& line, std::string& outKey, std::string& outVal) {
    size_t sp = line.find_first_of(" \t");
    if (sp == std::string::npos) {
        outKey = line;
        outVal.clear();
        return;
    }
    outKey = line.substr(0, sp);
    size_t vs = line.find_first_not_of(" \t", sp);
    outVal = (vs == std::string::npos) ? "" : line.substr(vs);
}

} // namespace tng_detail

// Losslessly parses a Fable .tng file into TngThingRecord entries
inline bool ParseTngFileFull(
    const std::string& tngPath,
    int mapIndex,
    LoadedTngFile& outFileMeta,
    std::vector<TngThingRecord>& outRecords)
{
    std::ifstream f(tngPath);
    if (!f.is_open()) return false;

    outFileMeta.tngPath = tngPath;
    outFileMeta.version = 2;
    outFileMeta.sectionOrder.clear();
    outFileMeta.dirty = false;

    std::string line;
    std::string curSection = "NULL";
    bool inThing = false;
    TngThingRecord cur;
    TngCtcBlock* activeCtc = nullptr;

    auto ensureSection = [&](const std::string& sec) {
        if (std::find(outFileMeta.sectionOrder.begin(), outFileMeta.sectionOrder.end(), sec) == outFileMeta.sectionOrder.end()) {
            outFileMeta.sectionOrder.push_back(sec);
        }
    };

    while (std::getline(f, line)) {
        size_t cpos = line.find("//");
        if (cpos != std::string::npos) line.resize(cpos);
        std::string t = tng_detail::TrimLine(line);
        if (t.empty()) continue;

        std::string key, val;
        tng_detail::SplitKeyVal(t, key, val);

        if (key == "Version") {
            outFileMeta.version = tng_detail::ParseIntVal(val, 2);
            continue;
        }
        if (key == "XXXSectionStart") {
            curSection = val.empty() ? "NULL" : val;
            ensureSection(curSection);
            continue;
        }
        if (key == "XXXSectionEnd") {
            curSection = "NULL";
            continue;
        }
        if (key == "NewThing") {
            inThing = true;
            activeCtc = nullptr;
            cur = TngThingRecord{};
            cur.mapIndex = mapIndex;
            cur.sectionName = curSection;
            cur.category = val.empty() ? "Thing" : val;
            ensureSection(curSection);
            continue;
        }
        if (key == "EndThing") {
            if (inThing) {
                outRecords.push_back(std::move(cur));
            }
            inThing = false;
            activeCtc = nullptr;
            continue;
        }
        if (!inThing) continue;

        if (key.rfind("StartCTC", 0) == 0 && val.empty()) {
            TngCtcBlock blk;
            blk.name = key.substr(5); // strip "Start" -> "CTC..."
            cur.ctcs.push_back(std::move(blk));
            activeCtc = &cur.ctcs.back();
            continue;
        }
        if (key.rfind("EndCTC", 0) == 0 && val.empty()) {
            activeCtc = nullptr;
            continue;
        }

        if (activeCtc) {
            // Also extract position/rotation from CTCPhysics* into cur.posFable/fwdFable/upFable
            if (key == "PositionX") cur.posFable.x = tng_detail::ParseFloatVal(val);
            else if (key == "PositionY") cur.posFable.y = tng_detail::ParseFloatVal(val);
            else if (key == "PositionZ") cur.posFable.z = tng_detail::ParseFloatVal(val);
            else if (key == "RHSetForwardX") cur.fwdFable.x = tng_detail::ParseFloatVal(val);
            else if (key == "RHSetForwardY") cur.fwdFable.y = tng_detail::ParseFloatVal(val);
            else if (key == "RHSetForwardZ") cur.fwdFable.z = tng_detail::ParseFloatVal(val);
            else if (key == "RHSetUpX") cur.upFable.x = tng_detail::ParseFloatVal(val);
            else if (key == "RHSetUpY") cur.upFable.y = tng_detail::ParseFloatVal(val);
            else if (key == "RHSetUpZ") cur.upFable.z = tng_detail::ParseFloatVal(val);
            activeCtc->props.push_back({ key, val });
            continue;
        }

        // Top-level Thing properties
        if (key == "Player") cur.player = tng_detail::ParseIntVal(val, -1);
        else if (key == "UID") cur.uid = tng_detail::ParseUidVal(val);
        else if (key == "DefinitionType") cur.defType = tng_detail::Unquote(val);
        else if (key == "ScriptName") cur.scriptName = val.empty() ? "NULL" : val;
        else if (key == "ScriptData") cur.scriptData = val.empty() ? "\"NULL\"" : val;
        else if (key == "ThingGamePersistent") cur.thingGamePersistent = tng_detail::ParseBoolVal(val);
        else if (key == "ThingLevelPersistent") cur.thingLevelPersistent = tng_detail::ParseBoolVal(val);
        else if (key == "Health") { cur.hasHealth = true; cur.health = tng_detail::ParseFloatVal(val, 1.0f); }
        else if (key == "ObjectScale" || key == "Scale") { cur.hasObjectScale = true; cur.objectScale = tng_detail::ParseFloatVal(val, 1.0f); }
        else if (key == "PositionX") cur.posFable.x = tng_detail::ParseFloatVal(val);
        else if (key == "PositionY") cur.posFable.y = tng_detail::ParseFloatVal(val);
        else if (key == "PositionZ") cur.posFable.z = tng_detail::ParseFloatVal(val);
        else if (key == "RHSetForwardX") cur.fwdFable.x = tng_detail::ParseFloatVal(val);
        else if (key == "RHSetForwardY") cur.fwdFable.y = tng_detail::ParseFloatVal(val);
        else if (key == "RHSetForwardZ") cur.fwdFable.z = tng_detail::ParseFloatVal(val);
        else if (key == "RHSetUpX") cur.upFable.x = tng_detail::ParseFloatVal(val);
        else if (key == "RHSetUpY") cur.upFable.y = tng_detail::ParseFloatVal(val);
        else if (key == "RHSetUpZ") cur.upFable.z = tng_detail::ParseFloatVal(val);
        else {
            cur.extraProps.push_back({ key, val });
        }
    }

    if (outFileMeta.sectionOrder.empty()) outFileMeta.sectionOrder.push_back("NULL");
    return true;
}

inline void WriteTngThingRecordToStream(std::ostream& out, const TngThingRecord& r) {
    auto fmtFloat = [](float v) -> std::string {
        char buf[64];
        snprintf(buf, sizeof(buf), "%.6f", v);
        // Trim trailing zeros while keeping at least one decimal digit (e.g. 1.0)
        std::string s(buf);
        size_t dot = s.find('.');
        if (dot != std::string::npos) {
            while (s.size() > dot + 2 && s.back() == '0') s.pop_back();
        }
        return s;
    };

    out << "NewThing " << (r.category.empty() ? "Thing" : r.category) << ";\n";
    out << "Player " << r.player << ";\n";
    out << "UID " << r.uid << ";\n";
    out << "DefinitionType \"" << r.defType << "\";\n";
    out << "ScriptName " << (r.scriptName.empty() ? "NULL" : r.scriptName) << ";\n";
    {
        // Retail Fable's CThing::ConstructFromLevelScript requires ScriptData to be double-quoted
        // (parser.ReadAsSymbol() == "\""); unquoted values are silently ignored.
        std::string sdInner = tng_detail::Unquote(r.scriptData);
        if (sdInner.empty()) sdInner = "NULL";
        out << "ScriptData \"" << sdInner << "\";\n";
    }
    out << "ThingGamePersistent " << (r.thingGamePersistent ? "TRUE" : "FALSE") << ";\n";
    out << "ThingLevelPersistent " << (r.thingLevelPersistent ? "TRUE" : "FALSE") << ";\n";

    // Retail Fable's CThing::CreateSerialiseCreatableTCs() ONLY instantiates serialise-creatable
    // TCs (CTCActionUseScriptedHook, CTCWife, CTCOwnedEntity) if a top-level CreateTC "<Name>";
    // directive is present. Without it, Start<Name>; ... End<Name>; is silently ignored on load.
    auto isManagedSerialiseCreatableTC = [](const std::string& name) -> bool {
        return name == "CTCActionUseScriptedHook" || name == "CTCWife" || name == "CTCOwnedEntity";
    };
    for (const auto& c : r.ctcs) {
        if (!isManagedSerialiseCreatableTC(c.name)) continue;
        if (c.name == "CTCOwnedEntity") {
            std::string ownerUid = c.GetProp("OwnerUID", "0");
            if (ownerUid.empty() || ownerUid == "0") continue;
        }
        out << "CreateTC \"" << c.name << "\";\n";
    }

    bool hasPhysicsCtc = false;
    for (const auto& c : r.ctcs) {
        if (c.name == "CTCPhysicsStandard" || c.name == "CTCPhysicsNavigator" || c.name == "CTCPhysicsLight") {
            hasPhysicsCtc = true;
            break;
        }
    }

    if (!hasPhysicsCtc) {
        const char* physCtc = (r.category == "AICreature") ? "CTCPhysicsNavigator" : "CTCPhysicsStandard";
        out << "Start" << physCtc << ";\n";
        out << "PositionX " << fmtFloat(r.posFable.x) << ";\n";
        out << "PositionY " << fmtFloat(r.posFable.y) << ";\n";
        out << "PositionZ " << fmtFloat(r.posFable.z) << ";\n";
        out << "RHSetForwardX " << fmtFloat(r.fwdFable.x) << ";\n";
        out << "RHSetForwardY " << fmtFloat(r.fwdFable.y) << ";\n";
        out << "RHSetForwardZ " << fmtFloat(r.fwdFable.z) << ";\n";
        out << "RHSetUpX " << fmtFloat(r.upFable.x) << ";\n";
        out << "RHSetUpY " << fmtFloat(r.upFable.y) << ";\n";
        out << "RHSetUpZ " << fmtFloat(r.upFable.z) << ";\n";
        out << "End" << physCtc << ";\n";
    }

    for (const auto& c : r.ctcs) {
        out << "Start" << c.name << ";\n";
        bool isPhys = (c.name == "CTCPhysicsStandard" || c.name == "CTCPhysicsNavigator" || c.name == "CTCPhysicsLight");
        bool wrotePos = false, wroteRot = false;
        for (const auto& p : c.props) {
            if (isPhys && p.key == "PositionX") { out << "PositionX " << fmtFloat(r.posFable.x) << ";\n"; wrotePos = true; }
            else if (isPhys && p.key == "PositionY") { out << "PositionY " << fmtFloat(r.posFable.y) << ";\n"; }
            else if (isPhys && p.key == "PositionZ") { out << "PositionZ " << fmtFloat(r.posFable.z) << ";\n"; }
            else if (isPhys && p.key == "RHSetForwardX") { out << "RHSetForwardX " << fmtFloat(r.fwdFable.x) << ";\n"; wroteRot = true; }
            else if (isPhys && p.key == "RHSetForwardY") { out << "RHSetForwardY " << fmtFloat(r.fwdFable.y) << ";\n"; }
            else if (isPhys && p.key == "RHSetForwardZ") { out << "RHSetForwardZ " << fmtFloat(r.fwdFable.z) << ";\n"; }
            else if (isPhys && p.key == "RHSetUpX") { out << "RHSetUpX " << fmtFloat(r.upFable.x) << ";\n"; }
            else if (isPhys && p.key == "RHSetUpY") { out << "RHSetUpY " << fmtFloat(r.upFable.y) << ";\n"; }
            else if (isPhys && p.key == "RHSetUpZ") { out << "RHSetUpZ " << fmtFloat(r.upFable.z) << ";\n"; }
            else {
                if (p.value.empty()) out << p.key << ";\n";
                else out << p.key << " " << p.value << ";\n";
            }
        }
        if (isPhys && !wrotePos) {
            out << "PositionX " << fmtFloat(r.posFable.x) << ";\n";
            out << "PositionY " << fmtFloat(r.posFable.y) << ";\n";
            out << "PositionZ " << fmtFloat(r.posFable.z) << ";\n";
        }
        if (isPhys && !wroteRot) {
            out << "RHSetForwardX " << fmtFloat(r.fwdFable.x) << ";\n";
            out << "RHSetForwardY " << fmtFloat(r.fwdFable.y) << ";\n";
            out << "RHSetForwardZ " << fmtFloat(r.fwdFable.z) << ";\n";
            out << "RHSetUpX " << fmtFloat(r.upFable.x) << ";\n";
            out << "RHSetUpY " << fmtFloat(r.upFable.y) << ";\n";
            out << "RHSetUpZ " << fmtFloat(r.upFable.z) << ";\n";
        }
        out << "End" << c.name << ";\n";
    }

    for (const auto& ep : r.extraProps) {
        if (ep.key == "CreateTC" && isManagedSerialiseCreatableTC(tng_detail::Unquote(ep.value))) {
            continue;
        }
        if (ep.value.empty()) out << ep.key << ";\n";
        else out << ep.key << " " << ep.value << ";\n";
    }
    if (r.hasObjectScale) {
        out << "ObjectScale " << fmtFloat(r.objectScale) << ";\n";
    }
    if (r.hasHealth) {
        out << "Health " << fmtFloat(r.health) << ";\n";
    }
    out << "EndThing;\n\n";
}

// Writes all TngThingRecords belonging to mapIndex back to disk in exact retail Fable .tng format
inline bool SaveTngFileFull(
    const LoadedTngFile& fileMeta,
    int mapIndex,
    const std::vector<TngThingRecord>& allRecords,
    std::string& outError)
{
    if (fileMeta.tngPath.empty()) {
        outError = "Empty .tng path.";
        return false;
    }
    std::ofstream out(fileMeta.tngPath, std::ios::trunc);
    if (!out.is_open()) {
        outError = "Failed to open .tng for writing: " + fileMeta.tngPath;
        return false;
    }

    // Collect ordered section list (preserving existing order + any new sections)
    std::vector<std::string> sections = fileMeta.sectionOrder;
    for (const auto& r : allRecords) {
        if (r.mapIndex != mapIndex) continue;
        std::string sn = r.sectionName.empty() ? "NULL" : r.sectionName;
        if (std::find(sections.begin(), sections.end(), sn) == sections.end()) {
            sections.push_back(sn);
        }
    }
    if (sections.empty()) sections.push_back("NULL");

    out << "Version " << fileMeta.version << ";\n\n";

    for (const auto& sec : sections) {
        out << "XXXSectionStart " << sec << ";\n\n";
        for (const auto& r : allRecords) {
            if (r.mapIndex != mapIndex) continue;
            std::string sn = r.sectionName.empty() ? "NULL" : r.sectionName;
            if (sn != sec) continue;
            WriteTngThingRecordToStream(out, r);
        }
        out << "XXXSectionEnd;\n\n";
    }

    out.close();
    return true;
}

} // namespace WorldEditor
