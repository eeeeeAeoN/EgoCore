#pragma once
#include <directxmath.h>
#include <vector>
#include <string>
#include <map>
#include <unordered_set>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include "imgui.h"
#include "LandscapeRenderer.h"
#include "GizmoController.h"
#include "WorldAnimPlayer.h"
#include "SplineTool.h"

namespace WorldEditor {

enum class EThingSubMode : int {
    SelectAndPlace = 0, // Default: Select/Gizmo; Shift+Click places selected def (#19)
    TrackNodes = 1,
    SplinePlace = 2     // Place objects along a 3D curved spline with spacing & auto-rotation
};

// Matches all 9 vanilla FableWin EAttachModeType linking modes
enum class EThingAttachMode : int {
    OwnedBy = 0,               // CTCOwnedEntity -> OwnerUID
    WorksIn = 1,               // CTCVillageMember -> WorksInUID
    LivesIn = 2,               // CTCVillageMember -> LivesInUID
    Spouse = 3,                // CTCWife -> SpouseUID
    ParentChild = 4,           // ParentUID
    Village = 5,               // CTCVillageMember -> VillageUID
    ActivationReceptor = 6,    // CTCActivationTrigger -> ReceptorUID
    RegionEntranceToExit = 7,           // CTCDRegionExit -> EntranceConnectedToUID
    TrackNodeLink = 8,                  // CTCPreCalculatedNavigationRoute -> LinkedToUID1 / LinkedToUID2
    ScriptedHookToEntrance = 9,         // CTCActionUseScriptedHook -> EntranceConnectedToUID
    ScriptedHookSpawnTeleportMarker = 10, // Click terrain -> spawn global REGION_ENTRANCE_POINT & link CTCActionUseScriptedHook
    RegionExitSpawnEntrance = 11          // Click terrain -> spawn global REGION_ENTRANCE_POINT & link CTCDRegionExit
};

struct ViableAttachOption {
    EThingAttachMode mode;
    const char* buttonLabel;
    bool sourceIsOwnerOrContainer; // true when clicked target receives source's UID (e.g., Village -> attaches members)
};

inline const char* ThingAttachModeName(EThingAttachMode m) {
    switch (m) {
    case EThingAttachMode::OwnedBy:              return "Ownership (OwnerUID)";
    case EThingAttachMode::WorksIn:              return "Works In (WorksInUID)";
    case EThingAttachMode::LivesIn:              return "Lives In (LivesInUID)";
    case EThingAttachMode::Spouse:               return "Spouse (SpouseUID)";
    case EThingAttachMode::ParentChild:          return "Parent / Child (ParentUID)";
    case EThingAttachMode::Village:              return "Village Membership (VillageUID)";
    case EThingAttachMode::ActivationReceptor:   return "Trigger -> Receptor (ReceptorUID)";
    case EThingAttachMode::RegionEntranceToExit: return "Region Exit -> Entrance";
    case EThingAttachMode::TrackNodeLink:        return "Track Node Link (UID1/UID2)";
    case EThingAttachMode::ScriptedHookToEntrance: return "Scripted Hook -> Region Entrance";
    case EThingAttachMode::ScriptedHookSpawnTeleportMarker: return "Spawn & Link Global Teleport Marker";
    case EThingAttachMode::RegionExitSpawnEntrance: return "Spawn & Link Region Entrance";
    default:                                     return "?";
    }
}

class ThingEditor {
public:
    EThingSubMode subMode = EThingSubMode::SelectAndPlace;

    // Inline Contextual Linking / Attach Mode (matches FableWin CEditThingPropertyDialog #20)
    bool isAttaching = false;
    int attachSourceIdx = -1;
    EThingAttachMode attachMode = EThingAttachMode::Village;
    bool attachSourceIsContainer = false;
    std::string attachBannerLabel;

    // Registered Quests loaded from FinalAlbion.qst + GlobalQuests.qst (#18)
    std::vector<std::string> registeredQuests;
    bool questsLoaded = false;
    std::string questsLoadedRoot;
    char questAddFilter[128] = "";

    // On-screen helpers & tooltips (linked with WorldEditorUI's "Show On-Screen Tooltips & Helpers")
    bool showOnScreenTooltips = true;
    bool showSpotlightCones = true;
    bool showRadiusHelpers = true;

    // Create / Place New Thing options (Shift+Click to place while in SelectAndPlace #19)
    std::string placeCategory = "ALL";
    std::string placeDefType;
    std::string placeSection = "NULL";
    bool randomiseAngles = false;
    bool constantHeight = false;
    float placeHeight = 20.0f;
    float placeYawDeg = 0.0f;
    char defBrowserFilter[128] = "";

    // Track Nodes mode state (matching FableWin CTracksDialog)
    int trackSubTool = 0; // 0 = Place & Chain Nodes, 1 = Link / Unlink Existing Nodes
    char activeTrackName[128] = "Track_1";
    int lastTrackNodeIdx = -1;
    int linkFirstNodeIdx = -1;

    // 3D Object Spline Placement state
    WorldSplinePath objectSpline;
    float splineSpacing = 3.0f;        // Distance in meters between placed objects
    bool splineAutoRotate = true;      // Align object facing to spline tangent
    float splineAngleOffsetDeg = 0.0f; // Extra yaw offset in degrees
    bool splineAutoTilt = false;       // Auto-tilt placed objects to ground slope
    bool splineSnapDistance = false;   // Constrain next spline waypoint to exact splineSpacing distance
    float splineCurvatureBoost = 1.0f; // 1.0 = exact chord-join for fences; >1.0 amplifies corner turn angle (#18)

    // Computes curvature-adjusted yaw for sample i along a spline so fences/walls join cleanly on curves (#18)
    float ComputeCurvatureAwareYaw(const std::vector<SplineSample>& samples, size_t idx) const {
        if (samples.empty() || idx >= samples.size()) return 0.0f;
        float baseYaw = samples[idx].yawRad;
        if (samples.size() >= 2) {
            // Use chord direction to next sample (or from prev for last) so fence endpoints meet flush!
            size_t a = (idx + 1 < samples.size()) ? idx : (idx - 1);
            size_t b = (idx + 1 < samples.size()) ? (idx + 1) : idx;
            float dx = samples[b].pos.x - samples[a].pos.x;
            float dz = samples[b].pos.z - samples[a].pos.z;
            if (dx * dx + dz * dz > 1e-6f) {
                baseYaw = std::atan2(dx, dz);
            }
            // Curvature boost: measure local turn rate and scale relative angle change
            if (idx > 0 && idx + 1 < samples.size() && std::fabs(splineCurvatureBoost - 1.0f) > 0.01f) {
                float pYaw = std::atan2(samples[idx].pos.x - samples[idx - 1].pos.x, samples[idx].pos.z - samples[idx - 1].pos.z);
                float turn = baseYaw - pYaw;
                while (turn >  3.14159265f) turn -= 6.2831853f;
                while (turn < -3.14159265f) turn += 6.2831853f;
                baseYaw += turn * (splineCurvatureBoost - 1.0f) * 0.5f;
            }
        }
        return baseYaw;
    }

    // Display options
    bool showAllLinks = false;
    bool showAllTracks = true;

    // Animation playback
    WorldAnimPlayer animPlayer;
    char animFilter[128] = "";
    bool showAllBankAnims = false; // Default false: shows Selected Thing's Def (+ inherited) animations (#22)

    // Effect picker filter for CTCParticleEmitter (#24)
    char particleEffectFilter[128] = "";

    // Object picker filter for CTCContainerRewardHero
    char containerRewardFilter[128] = "";
    bool openContainerItemModal = false;
    int containerModalThingIdx = -1;
    int containerModalCtcIdx = -1;
    int containerModalItemIdx = -1; // -1 = add new item, >=0 = replace existing item

    // Teleporter / Region Entrance picker for CTCActionUseScriptedHook
    struct WorldEntranceInfo {
        uint64_t uid = 0;
        int mapId = -1;
        std::string mapName;
        std::string regionName;
        std::string scriptName;
        std::string displayLabel;
    };
    std::vector<WorldEntranceInfo> worldEntrances;
    std::string worldEntrancesLoadedWld;
    char hookEntranceFilter[128] = "";
    char exitEntranceFilter[128] = "";

    void EnsureWorldEntrancesLoaded(const WldWorld& world) {
        if (!world.loaded || world.filePath.empty()) return;
        if (worldEntrancesLoadedWld == world.filePath && !worldEntrances.empty()) return;
        worldEntrances.clear();
        worldEntrancesLoadedWld = world.filePath;

        std::unordered_map<int, std::pair<std::string, std::string>> mapIdToNames;
        for (const auto& m : world.maps) {
            std::string regName = "(No Region)";
            if (m.regionIndex >= 0 && m.regionIndex < static_cast<int>(world.regions.size())) {
                const auto& r = world.regions[m.regionIndex];
                regName = r.name.empty() ? ("Region #" + std::to_string(r.id)) : r.name;
            }
            mapIdToNames[m.id] = { m.shortName, regName };
        }

        fs::path gtgPath = fs::path(world.filePath);
        gtgPath.replace_extension(".gtg");
        std::ifstream f(gtgPath);
        if (!f.is_open()) return;

        std::string line;
        int curMapId = -1;
        bool inThing = false;
        uint64_t curUid = 0;
        std::string curDef, curScr;
        while (std::getline(f, line)) {
            std::string t = tng_detail::TrimLine(line);
            if (t.empty()) continue;
            if (t.rfind("NEWMAP ", 0) == 0) {
                curMapId = tng_detail::ParseIntVal(t.substr(7), -1);
                continue;
            }
            if (t.rfind("NewThing ", 0) == 0) {
                inThing = true;
                curUid = 0;
                curDef.clear();
                curScr.clear();
                continue;
            }
            if (t == "EndThing") {
                if (inThing && curUid != 0 && curDef == "REGION_ENTRANCE_POINT") {
                    WorldEntranceInfo info;
                    info.uid = curUid;
                    info.mapId = curMapId;
                    auto it = mapIdToNames.find(curMapId);
                    if (it != mapIdToNames.end()) {
                        info.mapName = it->second.first;
                        info.regionName = it->second.second;
                    }
                    else {
                        info.mapName = "Map #" + std::to_string(curMapId);
                        info.regionName = "(Unknown Region)";
                    }
                    info.scriptName = (curScr.empty() || curScr == "NULL") ? "" : curScr;
                    info.displayLabel = info.regionName + " / " + info.mapName;
                    if (!info.scriptName.empty()) info.displayLabel += " [" + info.scriptName + "]";
                    info.displayLabel += " (UID " + std::to_string(info.uid) + ")";
                    worldEntrances.push_back(std::move(info));
                }
                inThing = false;
                continue;
            }
            if (!inThing) continue;
            std::string k, v;
            tng_detail::SplitKeyVal(t, k, v);
            if (k == "UID") curUid = tng_detail::ParseUidVal(v);
            else if (k == "DefinitionType") curDef = tng_detail::Unquote(v);
            else if (k == "ScriptName") curScr = v;
        }
        std::sort(worldEntrances.begin(), worldEntrances.end(), [](const WorldEntranceInfo& a, const WorldEntranceInfo& b) {
            if (a.regionName != b.regionName) return a.regionName < b.regionName;
            if (a.mapName != b.mapName) return a.mapName < b.mapName;
            return a.uid < b.uid;
        });
    }

    // Camera Point Preview & Intuitive Spline Editor state
    struct SplineKeyCam {
        DirectX::XMFLOAT3 relPosFable = { 0.0f, 0.0f, 0.0f };
        DirectX::XMFLOAT3 lookDirFable = { 0.0f, 1.0f, 0.0f };
        float fovTurns = 0.2f;       // 0.2 * 360 = 72 deg (FableWin convention)
        float shuttleSpeed = 1.0f;
        float duration = 2.0f;
        float pauseTime = 0.0f;
        std::string eventName;
        float animSpeed = 0.0f;
        float rollAngle = 0.0f;
    };

    bool camPreviewActive = false;
    int camPreviewThingIdx = -1;
    bool camPreviewPlaying = false;
    float camPreviewTime = 0.0f;
    bool camPreviewLoop = true;
    int selectedSplineKeyIdx = 0;
    DirectX::XMFLOAT3 savedCamPos = { 0.0f, 0.0f, 0.0f };
    float savedCamYaw = 0.0f;
    float savedCamPitch = -0.45f;
    float savedCamFovDeg = 45.0f;
    float savedCamRollRad = 0.0f;

    static bool ParseC3DCoordF(const std::string& s, DirectX::XMFLOAT3& out) {
        size_t lp = s.find('(');
        size_t rp = s.find(')');
        if (lp == std::string::npos || rp == std::string::npos || rp <= lp + 1) return false;
        std::string inner = s.substr(lp + 1, rp - lp - 1);
        float x = 0.0f, y = 0.0f, z = 0.0f;
        if (sscanf_s(inner.c_str(), "%f,%f,%f", &x, &y, &z) == 3) {
            out = { x, y, z };
            return true;
        }
        return false;
    }

    static std::string FormatC3DCoordF(const DirectX::XMFLOAT3& v) {
        char buf[96];
        snprintf(buf, sizeof(buf), "C3DCoordF(%.6f,%.6f,%.6f)", v.x, v.y, v.z);
        return buf;
    }

    static std::string FormatFloatClean(float v) {
        char buf[64];
        snprintf(buf, sizeof(buf), "%.6f", v);
        std::string s(buf);
        size_t dot = s.find('.');
        if (dot != std::string::npos) {
            while (s.size() > dot + 2 && s.back() == '0') s.pop_back();
        }
        return s;
    }

    static DirectX::XMFLOAT3 FableToDX(const DirectX::XMFLOAT3& f) { return { f.x, f.z, f.y }; }
    static DirectX::XMFLOAT3 DXToFable(const DirectX::XMFLOAT3& d) { return { d.x, d.z, d.y }; }

    static DirectX::XMFLOAT3 RelFableToWorldDX(const DirectX::XMFLOAT3& thingWorldPosDX, const DirectX::XMFLOAT3& relFable) {
        return {
            thingWorldPosDX.x + relFable.x,
            thingWorldPosDX.y + relFable.z,
            thingWorldPosDX.z + relFable.y
        };
    }

    static DirectX::XMFLOAT3 WorldDeltaDXToRelFable(const DirectX::XMFLOAT3& worldPosDX, const DirectX::XMFLOAT3& thingWorldPosDX) {
        return {
            worldPosDX.x - thingWorldPosDX.x,
            worldPosDX.z - thingWorldPosDX.z,
            worldPosDX.y - thingWorldPosDX.y
        };
    }

    static DirectX::XMFLOAT3 NormalizeVec3(const DirectX::XMFLOAT3& v, const DirectX::XMFLOAT3& fallback = { 0.0f, 1.0f, 0.0f }) {
        float len = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
        if (len < 1e-5f) return fallback;
        return { v.x / len, v.y / len, v.z / len };
    }

    static DirectX::XMFLOAT3 GetEditorCamForwardDX(const LandscapeRenderer& renderer) {
        return NormalizeVec3({
            std::sin(renderer.camYaw) * std::cos(renderer.camPitch),
            std::sin(renderer.camPitch),
            std::cos(renderer.camYaw) * std::cos(renderer.camPitch)
        }, { 0.0f, 0.0f, 1.0f });
    }

    static void SetEditorCamFromWorldPoseDX(LandscapeRenderer& renderer, const DirectX::XMFLOAT3& posDX, const DirectX::XMFLOAT3& dirDX, float fovDeg = 45.0f, float rollRad = 0.0f) {
        DirectX::XMFLOAT3 d = NormalizeVec3(dirDX, { 0.0f, 0.0f, 1.0f });
        renderer.camPos = posDX;
        renderer.camYaw = std::atan2(d.x, d.z);
        renderer.camPitch = std::asin(std::clamp(d.y, -0.998f, 0.998f));
        renderer.camFovDeg = std::clamp(fovDeg, 15.0f, 120.0f);
        renderer.camRollRad = rollRad;
    }

    static bool HasCameraPointCtc(const TngThingRecord& rec) {
        return rec.FindCtc("CTCCameraPointFixedPoint") != nullptr ||
               rec.FindCtc("CTCCameraPointScripted") != nullptr ||
               rec.FindCtc("CTCCameraPointScriptedSpline") != nullptr;
    }

    static std::vector<SplineKeyCam> LoadSplineKeys(const TngCtcBlock& ctc) {
        int n = tng_detail::ParseIntVal(ctc.GetProp("NumKeyCameras"), 0);
        if (n < 0) n = 0;
        if (n > 256) n = 256;
        std::vector<SplineKeyCam> keys;
        keys.reserve(static_cast<size_t>(n));
        for (int i = 0; i < n; ++i) {
            std::string pfx = "KeyCameras[" + std::to_string(i) + "].";
            SplineKeyCam k;
            ParseC3DCoordF(ctc.GetProp(pfx + "Position"), k.relPosFable);
            if (!ParseC3DCoordF(ctc.GetProp(pfx + "LookDirection"), k.lookDirFable)) {
                k.lookDirFable = { 0.0f, 1.0f, 0.0f };
            }
            k.lookDirFable = NormalizeVec3(k.lookDirFable, { 0.0f, 1.0f, 0.0f });
            k.fovTurns = tng_detail::ParseFloatVal(ctc.GetProp(pfx + "FOV"), 0.2f);
            if (k.fovTurns > 2.0f) k.fovTurns /= 360.0f; // guard if stored in degrees
            k.shuttleSpeed = tng_detail::ParseFloatVal(ctc.GetProp(pfx + "ShuttleSpeed"), 1.0f);
            k.duration = tng_detail::ParseFloatVal(ctc.GetProp(pfx + "Duration"), 2.0f);
            k.pauseTime = tng_detail::ParseFloatVal(ctc.GetProp(pfx + "PauseTime"), 0.0f);
            k.eventName = tng_detail::Unquote(ctc.GetProp(pfx + "Event"));
            k.animSpeed = tng_detail::ParseFloatVal(ctc.GetProp(pfx + "AnimationSpeed"), 0.0f);
            k.rollAngle = tng_detail::ParseFloatVal(ctc.GetProp(pfx + "RollAngle"), 0.0f);
            keys.push_back(std::move(k));
        }
        return keys;
    }

    static void SaveSplineKeys(TngCtcBlock& ctc, const std::vector<SplineKeyCam>& keys) {
        // Remove all existing NumKeyCameras and KeyCameras[*] entries cleanly
        ctc.props.erase(std::remove_if(ctc.props.begin(), ctc.props.end(), [](const auto& p) {
            return p.key == "NumKeyCameras" || p.key.rfind("KeyCameras[", 0) == 0;
        }), ctc.props.end());

        ctc.SetProp("NumKeyCameras", std::to_string(keys.size()));
        for (size_t i = 0; i < keys.size(); ++i) {
            const auto& k = keys[i];
            std::string pfx = "KeyCameras[" + std::to_string(i) + "].";
            ctc.SetProp(pfx + "Position", FormatC3DCoordF(k.relPosFable));
            ctc.SetProp(pfx + "LookDirection", FormatC3DCoordF(NormalizeVec3(k.lookDirFable)));
            ctc.SetProp(pfx + "FOV", FormatFloatClean(k.fovTurns));
            ctc.SetProp(pfx + "ShuttleSpeed", FormatFloatClean(k.shuttleSpeed));
            ctc.SetProp(pfx + "Duration", FormatFloatClean(k.duration));
            ctc.SetProp(pfx + "PauseTime", FormatFloatClean(k.pauseTime));
            ctc.SetProp(pfx + "Event", "\"" + k.eventName + "\"");
            ctc.SetProp(pfx + "AnimationSpeed", FormatFloatClean(k.animSpeed));
            ctc.SetProp(pfx + "RollAngle", FormatFloatClean(k.rollAngle));
        }
    }

    static float ComputeSplineTotalDuration(const std::vector<SplineKeyCam>& keys) {
        if (keys.size() < 2) return 0.0f;
        float total = 0.0f;
        for (size_t i = 0; i + 1 < keys.size(); ++i) {
            total += (std::max)(0.0f, keys[i].duration) + (std::max)(0.0f, keys[i].pauseTime);
        }
        total += (std::max)(0.0f, keys.back().pauseTime);
        return (std::max)(0.05f, total);
    }

    // Exact FableWin CCardinalSpline::GetSplinePosition (lib_spline.cpp:39-117)
    static DirectX::XMFLOAT3 EvalFableCardinalSplineVec3(
        const std::vector<DirectX::XMFLOAT3>& pts,
        float s,
        float tension)
    {
        int n = static_cast<int>(pts.size());
        if (n <= 0) return { 0.0f, 0.0f, 0.0f };
        if (n == 1 || s <= 0.0f) return pts.front();
        if (s >= 1.0f) return pts.back();

        float segCount = static_cast<float>(n - 1);
        int fromIdx = std::clamp(static_cast<int>(std::floor(segCount * s)), 0, n - 2);
        int toIdx = fromIdx + 1;
        float fromS = static_cast<float>(fromIdx) / segCount;
        float toS = static_cast<float>(toIdx) / segCount;
        float u = std::clamp((s - fromS) / (toS - fromS), 0.0f, 1.0f);

        const auto& fromPos = pts[fromIdx];
        const auto& toPos = pts[toIdx];
        const auto& prevPos = (fromIdx > 0) ? pts[fromIdx - 1] : fromPos;
        const auto& nextPos = (toIdx < n - 1) ? pts[toIdx + 1] : toPos;

        float u2 = u * u;
        float u3 = u2 * u;
        float wPosFrom = 2.0f * u3 - 3.0f * u2 + 1.0f;
        float wPosTo   = -2.0f * u3 + 3.0f * u2;
        float wTanFrom = u3 - 2.0f * u2 + u;
        float wTanTo   = u3 - u2;

        auto evalAxis = [&](float pPrev, float pFrom, float pTo, float pNext) -> float {
            float tFrom = (pTo - pPrev) * tension;
            float tTo   = (pNext - pFrom) * tension;
            return pFrom * wPosFrom + pTo * wPosTo + tFrom * wTanFrom + tTo * wTanTo;
        };
        return {
            evalAxis(prevPos.x, fromPos.x, toPos.x, nextPos.x),
            evalAxis(prevPos.y, fromPos.y, toPos.y, nextPos.y),
            evalAxis(prevPos.z, fromPos.z, toPos.z, nextPos.z)
        };
    }

    static DirectX::XMFLOAT3 CatmullRomVec3(
        const DirectX::XMFLOAT3& p0, const DirectX::XMFLOAT3& p1,
        const DirectX::XMFLOAT3& p2, const DirectX::XMFLOAT3& p3,
        float u, float tension = 0.5f)
    {
        float u2 = u * u;
        float u3 = u2 * u;
        float s = tension; // Exact Fable CCardinalSpline tangent multiplier (0.5f default)
        auto eval = [&](float v0, float v1, float v2, float v3) -> float {
            float m1 = s * (v2 - v0);
            float m2 = s * (v3 - v1);
            float h00 = 2.0f * u3 - 3.0f * u2 + 1.0f;
            float h10 = u3 - 2.0f * u2 + u;
            float h01 = -2.0f * u3 + 3.0f * u2;
            float h11 = u3 - u2;
            return h00 * v1 + h10 * m1 + h01 * v2 + h11 * m2;
        };
        return {
            eval(p0.x, p1.x, p2.x, p3.x),
            eval(p0.y, p1.y, p2.y, p3.y),
            eval(p0.z, p1.z, p2.z, p3.z)
        };
    }

    // Evaluates exact Fable CTCCameraPointScriptedSpline at global normalized spline index s in [0..1]
    static bool EvalSplineAtIndex(
        const DirectX::XMFLOAT3& thingWorldPosDX,
        const std::vector<SplineKeyCam>& allKeys,
        float index01,
        float timingTension,
        DirectX::XMFLOAT3& outPosDX,
        DirectX::XMFLOAT3& outDirDX,
        float& outFovDeg,
        float& outRollRad)
    {
        if (allKeys.empty()) return false;
        if (allKeys.size() == 1) {
            outPosDX = RelFableToWorldDX(thingWorldPosDX, allKeys[0].relPosFable);
            outDirDX = NormalizeVec3(FableToDX(allKeys[0].lookDirFable), { 0.0f, 0.0f, 1.0f });
            outFovDeg = std::clamp(allKeys[0].fovTurns * 360.0f, 15.0f, 120.0f);
            outRollRad = allKeys[0].rollAngle * 6.2831853f;
            return true;
        }
        int n = static_cast<int>(allKeys.size());
        std::vector<DirectX::XMFLOAT3> pts(n), looks(n), scalars(n), timings(n);
        float step = 1.0f / static_cast<float>(n - 1);
        for (int i = 0; i < n; ++i) {
            pts[i] = allKeys[i].relPosFable;
            looks[i] = allKeys[i].lookDirFable;
            scalars[i] = { allKeys[i].shuttleSpeed, allKeys[i].fovTurns, allKeys[i].rollAngle };
            timings[i] = { static_cast<float>(i) * step, allKeys[i].duration, 0.0f };
        }
        float limIdx = std::clamp(index01, 0.0f, 1.0f);
        DirectX::XMFLOAT3 timingV = EvalFableCardinalSplineVec3(timings, limIdx, timingTension);
        float smoothIdx = std::clamp(timingV.x, 0.0f, 1.0f);

        DirectX::XMFLOAT3 relF = EvalFableCardinalSplineVec3(pts, smoothIdx, 0.5f);
        DirectX::XMFLOAT3 dirF = EvalFableCardinalSplineVec3(looks, smoothIdx, 0.5f);
        DirectX::XMFLOAT3 scV  = EvalFableCardinalSplineVec3(scalars, smoothIdx, 0.5f);

        outPosDX = RelFableToWorldDX(thingWorldPosDX, relF);
        outDirDX = NormalizeVec3(FableToDX(dirF), { 0.0f, 0.0f, 1.0f });
        outFovDeg = std::clamp(scV.y * 360.0f, 15.0f, 120.0f);
        outRollRad = scV.z * 6.2831853f;
        return true;
    }

    static bool EvalSplineAtTime(
        const DirectX::XMFLOAT3& thingWorldPosDX,
        const std::vector<SplineKeyCam>& keys,
        float timeSec,
        DirectX::XMFLOAT3& outPosDX,
        DirectX::XMFLOAT3& outDirDX,
        float& outFovDeg,
        float& outRollRad,
        float timingTension = 0.8f,
        int startNode = 0,
        int endNode = -1,
        std::vector<std::string>* outTriggeredEvents = nullptr,
        float prevTimeSec = -1.0f)
    {
        if (keys.empty()) return false;
        int n = static_cast<int>(keys.size());
        int sIdx = std::clamp(startNode, 0, n - 1);
        int eIdx = (endNode < 0) ? (n - 1) : std::clamp(endNode, sIdx, n - 1);
        if (n == 1 || sIdx == eIdx) {
            if (outTriggeredEvents && prevTimeSec < 0.0f && !keys[sIdx].eventName.empty()) {
                outTriggeredEvents->push_back(keys[sIdx].eventName);
            }
            outPosDX = RelFableToWorldDX(thingWorldPosDX, keys[sIdx].relPosFable);
            outDirDX = NormalizeVec3(FableToDX(keys[sIdx].lookDirFable), { 0.0f, 0.0f, 1.0f });
            outFovDeg = std::clamp(keys[sIdx].fovTurns * 360.0f, 15.0f, 120.0f);
            outRollRad = keys[sIdx].rollAngle * 6.2831853f;
            return true;
        }

        // Map elapsed timeSec to global spline index [sIdx/(n-1) .. eIdx/(n-1)] honoring per-key PauseTime & Duration
        float accum = 0.0f;
        float globalIdx = static_cast<float>(eIdx) / static_cast<float>(n - 1);
        bool found = false;
        for (int i = sIdx; i < eIdx; ++i) {
            float pause = (std::max)(0.0f, keys[i].pauseTime);
            float dur = (std::max)(0.001f, keys[i].duration);
            // Fire keyframe i's Event when crossing accum
            if (outTriggeredEvents && !keys[i].eventName.empty()) {
                if (prevTimeSec < accum && timeSec >= accum) {
                    outTriggeredEvents->push_back(keys[i].eventName);
                }
            }
            if (timeSec <= accum + pause) {
                globalIdx = static_cast<float>(i) / static_cast<float>(n - 1);
                found = true;
                break;
            }
            if (timeSec <= accum + pause + dur) {
                float localU = std::clamp((timeSec - accum - pause) / dur, 0.0f, 1.0f);
                globalIdx = (static_cast<float>(i) + localU) / static_cast<float>(n - 1);
                found = true;
                break;
            }
            accum += pause + dur;
        }
        if (!found) {
            if (outTriggeredEvents && !keys[eIdx].eventName.empty()) {
                if (prevTimeSec < accum && timeSec >= accum) {
                    outTriggeredEvents->push_back(keys[eIdx].eventName);
                }
            }
            globalIdx = static_cast<float>(eIdx) / static_cast<float>(n - 1);
        }

        return EvalSplineAtIndex(thingWorldPosDX, keys, globalIdx, timingTension, outPosDX, outDirDX, outFovDeg, outRollRad);
    }

    // Converts Fable horizontal FOV (degrees, 4:3 baseline) to DirectX vertical FOV (degrees)
    // matching CEngineCamera::UpdateFromGameCamera (engine_camera.cpp:286-297)
    static float FableHorizFovToDXVertFov(float horizFovDeg, float aspectRatio) {
        float asp = (aspectRatio > 0.25f) ? aspectRatio : (4.0f / 3.0f);
        float hRad = std::clamp(horizFovDeg, 10.0f, 150.0f) * (3.14159265f / 180.0f);
        // Fable widescreen adjustment: horiz_fov = (0.75 - 1/aspect) * horiz_fov * 0.5 + horiz_fov
        float adjH = (0.75f - (1.0f / asp)) * (hRad * 0.5f) + hRad;
        adjH = std::clamp(adjH, 0.15f, 2.75f);
        float vRad = 2.0f * std::atan(std::tan(adjH * 0.5f) / asp);
        return std::clamp(vRad * (180.0f / 3.14159265f), 12.0f, 115.0f);
    }

    // Rotates a Fable-space vector around Z-up by the 2D XY yaw delta from axisFwd to useFwd
    // (matches CTCCameraPointDefinitionBase::TransformVector in tc_camera_point_definition_base.cpp:228-254)
    static DirectX::XMFLOAT3 RotateFableXY(const DirectX::XMFLOAT3& v, const DirectX::XMFLOAT3& axisFwd, const DirectX::XMFLOAT3& useFwd) {
        float al = std::sqrt(axisFwd.x * axisFwd.x + axisFwd.y * axisFwd.y);
        float ul = std::sqrt(useFwd.x * useFwd.x + useFwd.y * useFwd.y);
        if (al < 1e-4f || ul < 1e-4f) return v;
        float ax = axisFwd.x / al, ay = axisFwd.y / al;
        float ux = useFwd.x / ul, uy = useFwd.y / ul;
        float dot = std::clamp(ux * ax + uy * ay, -1.0f, 1.0f);
        float crossZ = ux * ay - uy * ax;
        float ang = std::acos(dot) * ((crossZ < 0.0f) ? -1.0f : 1.0f);
        float c = std::cos(ang), s = std::sin(ang);
        return { v.x * c - v.y * s, v.x * s + v.y * c, v.z };
    }

    static bool EvaluateCameraPointPose(
        const TngThingRecord& rec,
        const DirectX::XMFLOAT3& thingWorldPosDX,
        float timeSec,
        DirectX::XMFLOAT3& outPosDX,
        DirectX::XMFLOAT3& outDirDX,
        float& outFovDeg,
        float& outRollRad,
        float& outTotalDur,
        int startNode = 0,
        int endNode = -1,
        const DirectX::XMFLOAT3* baseOriginDX = nullptr,
        const DirectX::XMFLOAT3* baseFwdFable = nullptr,
        float aspectRatio = 16.0f / 9.0f,
        float fovOverrideDeg = -1.0f,
        std::vector<std::string>* outTriggeredEvents = nullptr,
        float prevTimeSec = -1.0f,
        const DirectX::XMFLOAT3* optScriptedLookAtDX = nullptr)
    {
        outFovDeg = FableHorizFovToDXVertFov(72.0f, aspectRatio);
        outRollRad = 0.0f;
        outTotalDur = 0.0f;

        auto applyRelativeTransform = [&](const TngCtcBlock& ctc, DirectX::XMFLOAT3& posDX, DirectX::XMFLOAT3& dirDX) {
            if (!baseOriginDX) return;
            bool useRelCoords = tng_detail::ParseBoolVal(ctc.GetProp("UsingRelativeCoords"));
            bool useRelOrient = tng_detail::ParseBoolVal(ctc.GetProp("UsingRelativeOrientation"));
            if (!useRelCoords && !useRelOrient) return;

            DirectX::XMFLOAT3 relF = {
                posDX.x - thingWorldPosDX.x,
                posDX.z - thingWorldPosDX.z,
                posDX.y - thingWorldPosDX.y
            };
            DirectX::XMFLOAT3 dirF = { dirDX.x, dirDX.z, dirDX.y };
            if (useRelOrient && baseFwdFable) {
                relF = RotateFableXY(relF, rec.fwdFable, *baseFwdFable);
                dirF = RotateFableXY(dirF, rec.fwdFable, *baseFwdFable);
            }
            if (useRelCoords) {
                posDX = RelFableToWorldDX(*baseOriginDX, relF);
            }
            if (useRelOrient && baseFwdFable) {
                dirDX = NormalizeVec3(FableToDX(dirF), { 0.0f, 0.0f, 1.0f });
            }
        };

        if (const auto* sp = rec.FindCtc("CTCCameraPointScriptedSpline")) {
            auto allKeys = LoadSplineKeys(*sp);
            float tension = std::clamp(tng_detail::ParseFloatVal(sp->GetProp("Tension"), 0.8f), 0.0001f, 3.0f);
            if (!allKeys.empty()) {
                int n = static_cast<int>(allKeys.size());
                int sIdx = std::clamp(startNode, 0, n - 1);
                int eIdx = (endNode < 0) ? (n - 1) : std::clamp(endNode, sIdx, n - 1);
                float sliceDur = 0.0f;
                for (int i = sIdx; i < eIdx; ++i) {
                    sliceDur += (std::max)(0.0f, allKeys[i].duration) + (std::max)(0.0f, allKeys[i].pauseTime);
                }
                if (eIdx > sIdx) sliceDur += (std::max)(0.0f, allKeys[eIdx].pauseTime);
                outTotalDur = sliceDur;

                float hFovDeg = 72.0f;
                if (EvalSplineAtTime(thingWorldPosDX, allKeys, timeSec, outPosDX, outDirDX, hFovDeg, outRollRad,
                                     tension, sIdx, eIdx, outTriggeredEvents, prevTimeSec)) {
                    applyRelativeTransform(*sp, outPosDX, outDirDX);
                    if (fovOverrideDeg > 1.0f && fovOverrideDeg < 180.0f) hFovDeg = fovOverrideDeg;
                    outFovDeg = FableHorizFovToDXVertFov(hFovDeg, aspectRatio);
                    return true;
                }
            }
            outPosDX = thingWorldPosDX;
            outDirDX = NormalizeVec3(FableToDX(rec.fwdFable), { 0.0f, 0.0f, 1.0f });
            applyRelativeTransform(*sp, outPosDX, outDirDX);
            return true;
        }
        if (const auto* sc = rec.FindCtc("CTCCameraPointScripted")) {
            DirectX::XMFLOAT3 spF = {
                tng_detail::ParseFloatVal(sc->GetProp("StartPos.X"), 0.0f),
                tng_detail::ParseFloatVal(sc->GetProp("StartPos.Y"), 0.0f),
                tng_detail::ParseFloatVal(sc->GetProp("StartPos.Z"), 0.0f)
            };
            DirectX::XMFLOAT3 epF = {
                tng_detail::ParseFloatVal(sc->GetProp("EndPos.X"), spF.x),
                tng_detail::ParseFloatVal(sc->GetProp("EndPos.Y"), spF.y),
                tng_detail::ParseFloatVal(sc->GetProp("EndPos.Z"), spF.z)
            };
            DirectX::XMFLOAT3 ldF = {
                tng_detail::ParseFloatVal(sc->GetProp("LookDirection.X"), 0.0f),
                tng_detail::ParseFloatVal(sc->GetProp("LookDirection.Y"), 1.0f),
                tng_detail::ParseFloatVal(sc->GetProp("LookDirection.Z"), 0.0f)
            };
            DirectX::XMFLOAT3 ldeF = {
                tng_detail::ParseFloatVal(sc->GetProp("LookDirectionEnd.X"), ldF.x),
                tng_detail::ParseFloatVal(sc->GetProp("LookDirectionEnd.Y"), ldF.y),
                tng_detail::ParseFloatVal(sc->GetProp("LookDirectionEnd.Z"), ldF.z)
            };
            float transT = (std::max)(0.0f, tng_detail::ParseFloatVal(sc->GetProp("TransitionTime"), 0.0f));
            outTotalDur = transT;
            float u = (transT > 0.001f) ? std::clamp(timeSec / transT, 0.0f, 1.0f) : 0.0f;
            DirectX::XMFLOAT3 relF = {
                spF.x + (epF.x - spF.x) * u,
                spF.y + (epF.y - spF.y) * u,
                spF.z + (epF.z - spF.z) * u
            };
            DirectX::XMFLOAT3 dF = {
                ldF.x + (ldeF.x - ldF.x) * u,
                ldF.y + (ldeF.y - ldF.y) * u,
                ldF.z + (ldeF.z - ldF.z) * u
            };
            outPosDX = RelFableToWorldDX(thingWorldPosDX, relF);
            outDirDX = NormalizeVec3(FableToDX(dF), { 0.0f, 0.0f, 1.0f });
            applyRelativeTransform(*sc, outPosDX, outDirDX);
            if (optScriptedLookAtDX) {
                outDirDX = NormalizeVec3({
                    optScriptedLookAtDX->x - outPosDX.x,
                    optScriptedLookAtDX->y - outPosDX.y,
                    optScriptedLookAtDX->z - outPosDX.z
                }, outDirDX);
            }
            float fov = (fovOverrideDeg > 1.0f && fovOverrideDeg < 180.0f) ? fovOverrideDeg : tng_detail::ParseFloatVal(sc->GetProp("FOV"), 72.0f);
            if (fov > 0.01f && fov <= 2.0f) fov *= 360.0f;
            outFovDeg = FableHorizFovToDXVertFov(fov, aspectRatio);
            return true;
        }
        if (const auto* fp = rec.FindCtc("CTCCameraPointFixedPoint")) {
            DirectX::XMFLOAT3 lvF = {
                tng_detail::ParseFloatVal(fp->GetProp("LookVector.X"), 0.0f),
                tng_detail::ParseFloatVal(fp->GetProp("LookVector.Y"), 1.0f),
                tng_detail::ParseFloatVal(fp->GetProp("LookVector.Z"), 0.0f)
            };
            outPosDX = thingWorldPosDX;
            outDirDX = NormalizeVec3(FableToDX(lvF), { 0.0f, 0.0f, 1.0f });
            applyRelativeTransform(*fp, outPosDX, outDirDX);
            float fov = (fovOverrideDeg > 1.0f && fovOverrideDeg < 180.0f) ? fovOverrideDeg : tng_detail::ParseFloatVal(fp->GetProp("FOV"), 72.0f);
            if (fov > 0.01f && fov <= 2.0f) fov *= 360.0f;
            outFovDeg = FableHorizFovToDXVertFov(fov, aspectRatio);
            return true;
        }
        return false;
    }

    void EnterCameraPreview(LandscapeRenderer& renderer, int thingIdx, bool startPlaying = false) {
        if (!camPreviewActive) {
            savedCamPos = renderer.camPos;
            savedCamYaw = renderer.camYaw;
            savedCamPitch = renderer.camPitch;
            savedCamFovDeg = renderer.camFovDeg;
            savedCamRollRad = renderer.camRollRad;
        }
        camPreviewActive = true;
        camPreviewThingIdx = thingIdx;
        camPreviewPlaying = startPlaying;
        if (startPlaying) camPreviewTime = 0.0f;
    }

    void ExitCameraPreview(LandscapeRenderer& renderer) {
        if (!camPreviewActive) return;
        renderer.camPos = savedCamPos;
        renderer.camYaw = savedCamYaw;
        renderer.camPitch = savedCamPitch;
        renderer.camFovDeg = savedCamFovDeg;
        renderer.camRollRad = savedCamRollRad;
        camPreviewActive = false;
        camPreviewThingIdx = -1;
        camPreviewPlaying = false;
    }

    void UpdateCameraPreview(float dt, int selectedIdx, LandscapeRenderer& renderer) {
        if (!camPreviewActive) return;
        const auto& recs = renderer.GetObjects().GetTngRecords();
        const auto& ths = renderer.GetObjects().GetThings();
        if (camPreviewThingIdx < 0 || camPreviewThingIdx >= static_cast<int>(recs.size()) ||
            camPreviewThingIdx >= static_cast<int>(ths.size()) ||
            camPreviewThingIdx != selectedIdx || !HasCameraPointCtc(recs[camPreviewThingIdx])) {
            ExitCameraPreview(renderer);
            return;
        }
        if (ImGui::IsKeyPressed(ImGuiKey_Escape)) {
            ExitCameraPreview(renderer);
            return;
        }
        const auto& rec = recs[camPreviewThingIdx];
        const auto& thingWorldDX = ths[camPreviewThingIdx].worldPos;
        DirectX::XMFLOAT3 pDX, dDX;
        float fovDeg = 45.0f, rollRad = 0.0f, totalDur = 0.0f;
        if (EvaluateCameraPointPose(rec, thingWorldDX, camPreviewTime, pDX, dDX, fovDeg, rollRad, totalDur)) {
            if (camPreviewPlaying && totalDur > 0.01f) {
                camPreviewTime += dt;
                if (camPreviewTime > totalDur) {
                    if (camPreviewLoop) camPreviewTime = std::fmod(camPreviewTime, totalDur);
                    else { camPreviewTime = totalDur; camPreviewPlaying = false; }
                }
                EvaluateCameraPointPose(rec, thingWorldDX, camPreviewTime, pDX, dDX, fovDeg, rollRad, totalDur);
            }
            SetEditorCamFromWorldPoseDX(renderer, pDX, dDX, fovDeg, rollRad);
        }
    }

    // Property / CTC editor scratch buffers
    int addCtcTemplateIdx = 0;
    char newPropKey[64] = "";
    char newPropVal[128] = "";
    std::string statusMsg;

    void StopAttaching() {
        isAttaching = false;
        attachSourceIdx = -1;
        attachBannerLabel.clear();
    }

    void StartAttaching(int sourceIdx, EThingAttachMode mode, bool sourceIsContainer, const char* label) {
        isAttaching = true;
        attachSourceIdx = sourceIdx;
        attachMode = mode;
        attachSourceIsContainer = sourceIsContainer;
        attachBannerLabel = label ? label : ThingAttachModeName(mode);
        statusMsg = "Attach mode: " + attachBannerLabel + " (click target in 3D, ESC to stop)";
    }

    // Parses registered quests from Data/Levels/FinalAlbion.qst & GlobalQuests.qst (#18)
    void EnsureRegisteredQuestsLoaded(const std::string& gameRoot) {
        if (gameRoot.empty()) return;
        if (questsLoaded && questsLoadedRoot == gameRoot) return;
        registeredQuests.clear();
        questsLoadedRoot = gameRoot;
        questsLoaded = true;

        namespace fs = std::filesystem;
        std::unordered_set<std::string> seen;
        auto parseQst = [&](const fs::path& p) {
            std::ifstream f(p);
            if (!f.is_open()) return;
            std::string line;
            while (std::getline(f, line)) {
                size_t c = line.find("//");
                if (c != std::string::npos) line.resize(c);
                size_t pos = line.find("AddQuest(");
                if (pos == std::string::npos) continue;
                // Skip AddTestQuest(...)
                if (pos > 0 && std::isalnum(static_cast<unsigned char>(line[pos - 1]))) continue;
                size_t q0 = line.find('"', pos + 9);
                if (q0 == std::string::npos) continue;
                size_t q1 = line.find('"', q0 + 1);
                if (q1 == std::string::npos || q1 <= q0 + 1) continue;
                std::string qname = line.substr(q0 + 1, q1 - q0 - 1);
                if (!qname.empty() && seen.insert(qname).second) {
                    registeredQuests.push_back(std::move(qname));
                }
            }
        };

        for (const char* sub : { "Data/Levels", "Resources/Data/Levels" }) {
            fs::path dir = fs::path(gameRoot) / sub;
            parseQst(dir / "FinalAlbion.qst");
            parseQst(dir / "GlobalQuests.qst");
        }
        std::sort(registeredQuests.begin(), registeredQuests.end());
    }

    // Exact vanilla FableWin GetViableAttachModesForThing (#20)
    static std::vector<ViableAttachOption> GetViableAttachModes(const TngThingRecord& rec, const ObjectGraphicDef* def) {
        std::vector<ViableAttachOption> out;
        auto up = [](std::string s) {
            std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
            return s;
        };
        std::string catUp = up(rec.category);
        std::string defUp = up(rec.defType);

        auto hasCtc = [&](const char* nm) {
            return rec.FindCtc(nm) != nullptr || (def && def->HasDefaultCTC(nm));
        };

        bool isVillage  = (catUp == "VILLAGE" || hasCtc("CTCVillage") || (def && def->defCategory == "VILLAGE"));
        bool isBuilding = (catUp == "BUILDING" || hasCtc("CTCBuyableHouse") || hasCtc("CTCShop") || (def && def->defCategory == "BUILDING"));
        bool isCreature = (catUp == "AICREATURE" || catUp == "CREATURE" || (def && def->isCreature));
        bool isExit     = (hasCtc("CTCDRegionExit") || defUp.find("REGION_EXIT") != std::string::npos);
        bool isTrack    = (hasCtc("CTCPreCalculatedNavigationRoute") || defUp.find("NAVIGATION_POINT") != std::string::npos || defUp.find("TRACK_NODE") != std::string::npos);
        bool isReceptor = hasCtc("CTCActivationReceptor");
        bool isTrigger  = hasCtc("CTCActivationTrigger");

        if (isVillage) {
            out.push_back({ EThingAttachMode::Village, "Attach things to village", true });
        }
        if (isBuilding) {
            out.push_back({ EThingAttachMode::WorksIn, "Attach people who work here", true });
            out.push_back({ EThingAttachMode::LivesIn, "Attach people who live here", true });
            out.push_back({ EThingAttachMode::OwnedBy, "Attach owned objects", true });
            out.push_back({ EThingAttachMode::Village, "Select parent village", false });
        }
        if (isCreature) {
            out.push_back({ EThingAttachMode::OwnedBy, "Attach objects owned by creature", true });
            out.push_back({ EThingAttachMode::Spouse, "Select creature's spouse", false });
            out.push_back({ EThingAttachMode::ParentChild, "Select creature's parent", false });
            out.push_back({ EThingAttachMode::Village, "Select creature's village", false });
            out.push_back({ EThingAttachMode::WorksIn, "Select building where creature works", false });
            out.push_back({ EThingAttachMode::LivesIn, "Select building where creature lives", false });
        }
        if (isReceptor) {
            out.push_back({ EThingAttachMode::ActivationReceptor, "Attach triggers to this receptor", true });
        }
        if (isTrigger) {
            out.push_back({ EThingAttachMode::ActivationReceptor, "Select receptor to trigger", false });
        }
        if (isExit) {
            out.push_back({ EThingAttachMode::RegionEntranceToExit, "Select region entrance to connect to", false });
        }
        if (isTrack) {
            out.push_back({ EThingAttachMode::TrackNodeLink, "Select track node to link route to", false });
        }
        if (!isVillage && !isBuilding && !isCreature && !isExit && !isTrack) {
            if (hasCtc("CTCOwnedEntity") || catUp == "OBJECT") {
                out.push_back({ EThingAttachMode::OwnedBy, "Select owner of this object", false });
            }
            if (hasCtc("CTCVillageMember") || catUp == "OBJECT" || catUp == "MARKER") {
                out.push_back({ EThingAttachMode::Village, "Select village", false });
            }
            out.push_back({ EThingAttachMode::ParentChild, "Select parent thing", false });
        }
        return out;
    }

    // Full Thing Undo/Redo (snapshots of modified/added/deleted TngThingRecords)
    void ClearHistory() {
        undoStack_.clear();
        redoStack_.clear();
        lastTrackNodeIdx = -1;
        linkFirstNodeIdx = -1;
        StopAttaching();
        statusMsg.clear();
        StopAndResetAnim(nullptr);
    }

    bool CanUndo(const ObjectRenderer& objs) const {
        return !undoStack_.empty() || objs.CanUndo();
    }
    bool CanRedo(const ObjectRenderer& objs) const {
        return !redoStack_.empty() || objs.CanRedo();
    }

    void PushSnapshotBeforeEdit(const ObjectRenderer& objs, const std::string& label) {
        ThingEditSnapshot snap;
        snap.label = label;
        snap.records = objs.GetTngRecords();
        undoStack_.push_back(std::move(snap));
        if (undoStack_.size() > 40) undoStack_.erase(undoStack_.begin());
        redoStack_.clear();
    }

    int Undo(ObjectRenderer& objs, int curSel) {
        if (!undoStack_.empty()) {
            ThingEditSnapshot cur;
            cur.label = undoStack_.back().label;
            cur.records = objs.GetTngRecords();
            redoStack_.push_back(std::move(cur));

            ThingEditSnapshot prev = std::move(undoStack_.back());
            undoStack_.pop_back();
            RestoreSnapshot(objs, prev.records);
            statusMsg = "Undid: " + prev.label;
            return (curSel < static_cast<int>(objs.GetTngRecords().size())) ? curSel : -1;
        }
        return objs.Undo();
    }

    int Redo(ObjectRenderer& objs, int curSel) {
        if (!redoStack_.empty()) {
            ThingEditSnapshot cur;
            cur.label = redoStack_.back().label;
            cur.records = objs.GetTngRecords();
            undoStack_.push_back(std::move(cur));

            ThingEditSnapshot next = std::move(redoStack_.back());
            redoStack_.pop_back();
            RestoreSnapshot(objs, next.records);
            statusMsg = "Redid: " + next.label;
            return (curSel < static_cast<int>(objs.GetTngRecords().size())) ? curSel : -1;
        }
        return objs.Redo();
    }

    void StopAndResetAnim(ObjectRenderer* objs) {
        animPlayer.Stop();
        if (objs && !animPlayer.targetMeshes.empty()) {
            objs->ResetAnimationOnMeshes(animPlayer.targetMeshes);
        }
        animPlayer.targetThingIdx = -1;
        animPlayer.targetMeshes.clear();
    }

    void UpdateAnimation(float dt, int selectedThingIdx, ObjectRenderer& objs) {
        if (selectedThingIdx != animPlayer.targetThingIdx) {
            if (!animPlayer.targetMeshes.empty()) {
                objs.ResetAnimationOnMeshes(animPlayer.targetMeshes);
            }
            animPlayer.Stop();
            animPlayer.targetThingIdx = selectedThingIdx;
            animPlayer.targetMeshes = (selectedThingIdx >= 0) ? objs.GetThingMeshNames(selectedThingIdx) : std::vector<std::string>{};
        }
        if (selectedThingIdx >= 0 && animPlayer.parser.Data.IsParsed) {
            if (animPlayer.Step(dt)) {
                objs.ApplyAnimationToThing(selectedThingIdx, animPlayer.parser.Data, animPlayer.activeAnimType, animPlayer.currentTime);
            }
        }
    }

    // Determines exact retail NewThing category from ObjectGraphicDef (checking HOLY_SITE / THING BEFORE isEditorMarker!)
    static std::string InferCategoryFromDef(const ObjectGraphicDef* def) {
        if (!def) return "Object";
        if (def->defCategory == "HOLY_SITE") return "Holy Site";
        if (def->defCategory == "VILLAGE") return "Village";
        if (def->defCategory == "BUILDING") return "Building";
        if (def->isCreature || def->defCategory == "CREATURE") return "AICreature";
        if (def->defCategory == "THING") return "Thing";
        if (def->defCategory == "MARKER" || def->isEditorMarker) return "Marker";
        return "Object";
    }

    // Toggles a link between sourceIdx and targetIdx according to attachMode (exact vanilla semantics!)
    bool ToggleLinkBetweenThings(ObjectRenderer& objs, int sourceIdx, int targetIdx, EThingAttachMode mode) {
        auto& recs = objs.GetTngRecords();
        if (sourceIdx < 0 || sourceIdx >= static_cast<int>(recs.size())) return false;
        if (targetIdx < 0 || targetIdx >= static_cast<int>(recs.size()) || sourceIdx == targetIdx) return false;

        PushSnapshotBeforeEdit(objs, std::string("Link ") + ThingAttachModeName(mode));
        auto& src = recs[sourceIdx];
        auto& dst = recs[targetIdx];
        uint64_t dstUidVal = dst.uid;
        uint64_t srcUidVal = src.uid;
        if (src.mapIndex != dst.mapIndex) {
            const auto& files = objs.GetTngFiles();
            if (dst.mapIndex >= 0 && dst.mapIndex < static_cast<int>(files.size())) {
                dstUidVal = CalcGlobalThingUID(files[dst.mapIndex].mapUID, dst.uid);
            }
            if (src.mapIndex >= 0 && src.mapIndex < static_cast<int>(files.size())) {
                srcUidVal = CalcGlobalThingUID(files[src.mapIndex].mapUID, src.uid);
            }
        }
        std::string dstUidStr = std::to_string(dstUidVal);
        std::string srcUidStr = std::to_string(srcUidVal);

        auto toggleUidInCtc = [&](TngThingRecord& r, const std::string& ctcName, const std::string& propKey, const std::string& targetUid) -> bool {
            auto& blk = r.GetOrAddCtc(ctcName);
            if (blk.GetProp(propKey) == targetUid) {
                blk.SetProp(propKey, "0");
                return false; // unlinked
            }
            blk.SetProp(propKey, targetUid);
            return true; // linked
        };

        bool linked = false;
        switch (mode) {
        case EThingAttachMode::OwnedBy: {
            auto& blk = src.GetOrAddCtc("CTCOwnedEntity");
            if (blk.GetProp("VersionNumber").empty()) {
                blk.SetProp("SwitchableNavigationTCAdded", "FALSE");
                blk.SetProp("VersionNumber", "1");
            }
            linked = toggleUidInCtc(src, "CTCOwnedEntity", "OwnerUID", dstUidStr);
            break;
        }
        case EThingAttachMode::WorksIn:
            linked = toggleUidInCtc(src, "CTCVillageMember", "WorksInUID", dstUidStr);
            break;
        case EThingAttachMode::LivesIn:
            linked = toggleUidInCtc(src, "CTCVillageMember", "LivesInUID", dstUidStr);
            break;
        case EThingAttachMode::Spouse: {
            linked = toggleUidInCtc(src, "CTCWife", "SpouseUID", dstUidStr);
            dst.GetOrAddCtc("CTCWife").SetProp("SpouseUID", linked ? srcUidStr : "0");
            objs.MarkThingMapDirty(targetIdx);
            break;
        }
        case EThingAttachMode::ParentChild: {
            if (src.GetExtraProp("ParentUID") == dstUidStr) {
                src.RemoveExtraProp("ParentUID");
                linked = false;
            }
            else {
                src.SetExtraProp("ParentUID", dstUidStr);
                linked = true;
            }
            break;
        }
        case EThingAttachMode::Village:
            linked = toggleUidInCtc(src, "CTCVillageMember", "VillageUID", dstUidStr);
            break;
        case EThingAttachMode::ActivationReceptor:
            linked = toggleUidInCtc(src, "CTCActivationTrigger", "ReceptorUID", dstUidStr);
            break;
        case EThingAttachMode::RegionEntranceToExit: {
            auto& blk = src.GetOrAddCtc("CTCDRegionExit");
            if (blk.GetProp("Active").empty()) {
                blk.SetProp("Active", "TRUE");
                blk.SetProp("Radius", "3.0");
                blk.SetProp("MessageRadius", "8.0");
                blk.SetProp("ReversedOnMiniMap", "FALSE");
                blk.SetProp("HiddenOnMiniMap", "FALSE");
            }
            linked = toggleUidInCtc(src, "CTCDRegionExit", "EntranceConnectedToUID", dstUidStr);
            break;
        }
        case EThingAttachMode::ScriptedHookToEntrance: {
            auto& blk = src.GetOrAddCtc("CTCActionUseScriptedHook");
            if (blk.GetProp("Usable").empty()) blk.SetProp("Usable", "TRUE");
            blk.SetProp("VersionNumber", "1");
            linked = toggleUidInCtc(src, "CTCActionUseScriptedHook", "EntranceConnectedToUID", dstUidStr);
            if (linked) blk.SetProp("TeleportToRegionEntrance", "TRUE");
            break;
        }
        case EThingAttachMode::TrackNodeLink: {
            auto& sBlk = src.GetOrAddCtc("CTCPreCalculatedNavigationRoute");
            auto& dBlk = dst.GetOrAddCtc("CTCPreCalculatedNavigationRoute");
            std::string s1 = sBlk.GetProp("LinkedToUID1", "0");
            std::string s2 = sBlk.GetProp("LinkedToUID2", "0");
            std::string d1 = dBlk.GetProp("LinkedToUID1", "0");
            std::string d2 = dBlk.GetProp("LinkedToUID2", "0");
            if (s1 == dstUidStr || s2 == dstUidStr) {
                if (s1 == dstUidStr) sBlk.SetProp("LinkedToUID1", "0");
                if (s2 == dstUidStr) sBlk.SetProp("LinkedToUID2", "0");
                if (d1 == srcUidStr) dBlk.SetProp("LinkedToUID1", "0");
                if (d2 == srcUidStr) dBlk.SetProp("LinkedToUID2", "0");
                linked = false;
            }
            else {
                if (s2 == "0" || s2.empty()) sBlk.SetProp("LinkedToUID2", dstUidStr);
                else sBlk.SetProp("LinkedToUID1", dstUidStr);
                if (d1 == "0" || d1.empty()) dBlk.SetProp("LinkedToUID1", srcUidStr);
                else dBlk.SetProp("LinkedToUID2", srcUidStr);
                linked = true;
            }
            sBlk.SetProp("Start", (sBlk.GetProp("LinkedToUID1", "0") == "0") ? "TRUE" : "FALSE");
            sBlk.SetProp("End",   (sBlk.GetProp("LinkedToUID2", "0") == "0") ? "TRUE" : "FALSE");
            dBlk.SetProp("Start", (dBlk.GetProp("LinkedToUID1", "0") == "0") ? "TRUE" : "FALSE");
            dBlk.SetProp("End",   (dBlk.GetProp("LinkedToUID2", "0") == "0") ? "TRUE" : "FALSE");
            objs.MarkThingMapDirty(targetIdx);
            break;
        }
        }
        objs.MarkThingMapDirty(sourceIdx);
        statusMsg = std::string(linked ? "Linked: " : "Unlinked: ") + src.defType + " <-> " + dst.defType;
        return true;
    }

    // Spawns a new Track Node on terrain and chains it to lastTrackNodeIdx
    int PlaceAndChainTrackNode(LandscapeRenderer& renderer, const DirectX::XMFLOAT3& worldPos) {
        auto& objs = renderer.GetObjects();
        if (objs.GetTngFiles().empty()) {
            statusMsg = "Load a map with a .tng file first.";
            return -1;
        }
        PushSnapshotBeforeEdit(objs, "Place Track Node");
        int mapIdx = objs.FindMapIndexForWorldPos(worldPos.x, worldPos.z);
        const auto& fm = objs.GetTngFiles()[mapIdx];
        float sx = (std::fabs(fm.stepX) > 1e-5f) ? fm.stepX : 1.0f;
        float sz = (std::fabs(fm.stepZ) > 1e-5f) ? fm.stepZ : 1.0f;

        TngThingRecord rec;
        rec.mapIndex = mapIdx;
        rec.sectionName = placeSection.empty() ? "NULL" : placeSection;
        rec.category = "Marker";
        rec.player = -1;
        rec.uid = objs.GenerateUniqueThingUID();
        rec.defType = "MARKER_PRE_CALCULATED_NAVIGATION_POINT";
        rec.scriptName = (activeTrackName[0] != '\0') ? activeTrackName : "Track_1";
        rec.scriptData = "\"NULL\"";
        rec.posFable = { (worldPos.x - fm.baseX) / sx, (worldPos.z - fm.baseZ) / sz, worldPos.y };
        rec.fwdFable = { 0.0f, 1.0f, 0.0f };
        rec.upFable  = { 0.0f, 0.0f, 1.0f };

        auto& blk = rec.GetOrAddCtc("CTCPreCalculatedNavigationRoute");
        blk.SetProp("LinkedToUID1", "0");
        blk.SetProp("LinkedToUID2", "0");
        blk.SetProp("Start", "TRUE");
        blk.SetProp("End", "TRUE");

        int newIdx = objs.AddThingRecord(std::move(rec));
        if (newIdx >= 0 && lastTrackNodeIdx >= 0 && lastTrackNodeIdx < static_cast<int>(objs.GetTngRecords().size()) && lastTrackNodeIdx != newIdx) {
            auto& prevRec = objs.GetTngRecords()[lastTrackNodeIdx];
            auto& curRec  = objs.GetTngRecords()[newIdx];
            auto& pBlk = prevRec.GetOrAddCtc("CTCPreCalculatedNavigationRoute");
            auto& cBlk = curRec.GetOrAddCtc("CTCPreCalculatedNavigationRoute");
            pBlk.SetProp("LinkedToUID2", std::to_string(curRec.uid));
            pBlk.SetProp("End", "FALSE");
            cBlk.SetProp("LinkedToUID1", std::to_string(prevRec.uid));
            cBlk.SetProp("Start", "FALSE");
            objs.MarkThingMapDirty(lastTrackNodeIdx);
        }
        lastTrackNodeIdx = newIdx;
        statusMsg = "Placed track node #" + std::to_string(newIdx) + " on " + std::string(activeTrackName);
        return newIdx;
    }

    // Applies default CTCs from def->defaultCTCs + FableWin hardcoded class defaults (#23)
    static void PopulateDefaultCTCsForNewThing(TngThingRecord& rec, const ObjectGraphicDef* def) {
        auto addFromTemplate = [&](const std::string& ctcName) {
            auto& blk = rec.GetOrAddCtc(ctcName);
            for (const auto& tpl : GetKnownCtcTemplates()) {
                if (ctcName == tpl.name) {
                    for (const auto& dp : tpl.defaultProps) {
                        if (blk.GetProp(dp.key).empty()) blk.SetProp(dp.key, dp.value);
                    }
                    break;
                }
            }
        };

        // Always include physics CTC first so PositionX..RHSetUpZ serialize inside StartCTCPhysics* (required by Fable engine!)
        if (rec.category == "AICreature") {
            rec.GetOrAddCtc("CTCPhysicsNavigator");
        }
        else {
            rec.GetOrAddCtc("CTCPhysicsStandard");
        }

        // Always include CTCEditor (matching FableWin editor serialization, except Holy Site which omits it in retail)
        if (rec.category != "Holy Site") {
            addFromTemplate("CTCEditor");
        }

        // TNG-relevant CTCs declared via Components.Add in .tpl/.def (with full specialises inheritance!)
        static const std::unordered_set<std::string> kTngSerializableDefCTCs = {
            "CTCVillage", "CTCVillageMember", "CTCOwnedEntity", "CTCBuyableHouse", "CTCShop",
            "CTCSearchableContainer", "CTCChest", "CTCDoor", "CTCDRegionEntrance", "CTCDRegionExit",
            "CTCPreCalculatedNavigationRoute", "CTCActionUseBed", "CTCActivationTrigger",
            "CTCActivationReceptor", "CTCLight", "CTCSpotLight", "CTCDParticleEmitter",
            "CTCParticleEmitter", "CTCEnemy", "CTCGuard", "CTCTalk", "CTCWife",
            "CTCDiggingSpot", "CTCFishingSpot", "CTCTeleporter", "CTCDNavigationSeed",
            "CTCRandomAppearanceMorph", "CTCShapeManager", "CTCInfoDisplay",
            "CTCExplodingObject", "CTCStockItem"
        };

        if (def) {
            for (const auto& ctcName : def->defaultCTCs) {
                if (kTngSerializableDefCTCs.count(ctcName)) {
                    addFromTemplate(ctcName);
                }
            }
            if (def->hasLight) {
                std::string lName = def->isSpotLight ? "CTCSpotLight" : "CTCLight";
                addFromTemplate(lName);
                auto& lblk = rec.GetOrAddCtc(lName);
                char buf[32];
                snprintf(buf, sizeof(buf), "%.2f", def->lightInnerRadius); lblk.SetProp("InnerRadius", buf);
                snprintf(buf, sizeof(buf), "%.2f", def->lightOuterRadius); lblk.SetProp("OuterRadius", buf);
                snprintf(buf, sizeof(buf), "%.2f", def->lightFlicker);     lblk.SetProp("Flicker", buf);
                lblk.SetProp("Colour", FormatFableRGBColour(def->lightColor));
                if (def->isSpotLight) {
                    snprintf(buf, sizeof(buf), "%.3f", def->lightSpotAngle); lblk.SetProp("Angle", buf);
                    snprintf(buf, sizeof(buf), "%.2f", def->lightSpotWidth); lblk.SetProp("Width", buf);
                }
            }
        }

        // Hardcoded FableWin class/def defaults
        std::string defUp = rec.defType;
        std::transform(defUp.begin(), defUp.end(), defUp.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });

        if (rec.category == "AICreature") {
            auto& m = rec.GetOrAddCtc("CTCRandomAppearanceMorph");
            m.SetProp("Seed", std::to_string(1 + (std::rand() % 9999)));
            addFromTemplate("CTCVillageMember");
        }
        else if (rec.category == "Village") {
            addFromTemplate("CTCVillage");
        }
        else if (rec.category == "Building") {
            addFromTemplate("CTCVillageMember");
        }
        else if (defUp.find("PARTICLE_EMITTER") != std::string::npos) {
            addFromTemplate("CTCDParticleEmitter");
        }
        else if (defUp.find("REGION_EXIT") != std::string::npos) {
            addFromTemplate("CTCDRegionExit");
        }
        else if (defUp.find("REGION_ENTRANCE") != std::string::npos) {
            addFromTemplate("CTCDRegionEntrance");
        }
        else if (defUp.find("NAVIGATION_SEED") != std::string::npos) {
            addFromTemplate("CTCDNavigationSeed");
        }
        else if (defUp.find("CAMERA_POINT") != std::string::npos) {
            rec.GetOrAddCtc("CTCDCameraPoint");
            if (defUp.find("SPLINE") != std::string::npos) {
                auto& sp = rec.GetOrAddCtc("CTCCameraPointScriptedSpline");
                sp.SetProp("CutInto", "FALSE");
                sp.SetProp("CutOutOf", "FALSE");
                sp.SetProp("FOV", "0.2");
                sp.SetProp("TimeToPlay", "1.0");
                sp.SetProp("Tension", "0.8");
                sp.SetProp("NumKeyCameras", "0");
            }
            else if (defUp.find("SCRIPTED") != std::string::npos) {
                auto& sc = rec.GetOrAddCtc("CTCCameraPointScripted");
                sc.SetProp("CutInto", "FALSE");
                sc.SetProp("CutOutOf", "FALSE");
                sc.SetProp("FOV", "72.0");
                sc.SetProp("LookDirection.X", "0.0");
                sc.SetProp("LookDirection.Y", "1.0");
                sc.SetProp("LookDirection.Z", "0.0");
                sc.SetProp("LookDirectionEnd.X", "0.0");
                sc.SetProp("LookDirectionEnd.Y", "1.0");
                sc.SetProp("LookDirectionEnd.Z", "0.0");
                sc.SetProp("StartPos.X", "0.0");
                sc.SetProp("StartPos.Y", "0.0");
                sc.SetProp("StartPos.Z", "0.0");
                sc.SetProp("EndPos.X", "0.0");
                sc.SetProp("EndPos.Y", "0.0");
                sc.SetProp("EndPos.Z", "0.0");
                sc.SetProp("TransitionTime", "3.0");
            }
            else if (defUp.find("FIXED") != std::string::npos) {
                auto& fp = rec.GetOrAddCtc("CTCCameraPointFixedPoint");
                fp.SetProp("CutInto", "FALSE");
                fp.SetProp("CutOutOf", "FALSE");
                fp.SetProp("FOV", "72.0");
                fp.SetProp("TrackThing", "FALSE");
                fp.SetProp("LookVector.X", "0.0");
                fp.SetProp("LookVector.Y", "1.0");
                fp.SetProp("LookVector.Z", "0.0");
            }
            else {
                addFromTemplate("CTCCameraPointGeneralCase");
            }
        }
        else if (defUp.find("NAVIGATION_POINT") != std::string::npos || defUp.find("TRACK_NODE") != std::string::npos) {
            addFromTemplate("CTCPreCalculatedNavigationRoute");
        }
    }

    // Spawns a new Thing of placeDefType at worldPos with vanilla default CTCs (#23)
    int PlaceNewThingAt(LandscapeRenderer& renderer, const DirectX::XMFLOAT3& worldPos, const ObjectDefManager& objDefs) {
        auto& objs = renderer.GetObjects();
        if (objs.GetTngFiles().empty() || placeDefType.empty()) {
            statusMsg = placeDefType.empty() ? "Select a Definition to place first." : "No loaded .tng file.";
            return -1;
        }
        PushSnapshotBeforeEdit(objs, "Place " + placeDefType);
        int mapIdx = objs.FindMapIndexForWorldPos(worldPos.x, worldPos.z);
        const auto& fm = objs.GetTngFiles()[mapIdx];
        float sx = (std::fabs(fm.stepX) > 1e-5f) ? fm.stepX : 1.0f;
        float sz = (std::fabs(fm.stepZ) > 1e-5f) ? fm.stepZ : 1.0f;

        const ObjectGraphicDef* def = objDefs.Find(placeDefType);
        float yawRad = (randomiseAngles ? (static_cast<float>(std::rand() % 360)) : placeYawDeg) * 3.14159265f / 180.0f;
        float placeY = constantHeight ? placeHeight : worldPos.y;

        TngThingRecord rec;
        rec.mapIndex = mapIdx;
        rec.sectionName = placeSection.empty() ? "NULL" : placeSection;
        rec.category = InferCategoryFromDef(def);
        rec.player = (rec.category == "AICreature" || rec.category == "Holy Site") ? 4 : -1;
        rec.uid = objs.GenerateUniqueThingUID();
        rec.defType = placeDefType;
        rec.scriptName = "NULL";
        rec.scriptData = "\"NULL\"";
        rec.posFable = { (worldPos.x - fm.baseX) / sx, (worldPos.z - fm.baseZ) / sz, placeY };
        rec.fwdFable = { std::sin(yawRad), std::cos(yawRad), 0.0f };
        rec.upFable  = { 0.0f, 0.0f, 1.0f };
        rec.hasHealth = true;
        rec.health = (rec.category == "Holy Site") ? 100.0f : 1.0f;

        PopulateDefaultCTCsForNewThing(rec, def);

        int newIdx = objs.AddThingRecord(std::move(rec));
        statusMsg = "Placed " + placeDefType;
        return newIdx;
    }

    int FindExactTngMapIndex(const LandscapeRenderer& renderer, const ObjectRenderer& objs, float wx, float wz) const {
        const auto& tngFiles = objs.GetTngFiles();
        if (tngFiles.empty()) return -1;
        for (const auto& c : renderer.GetChunks()) {
            float minX = c.baseX;
            float maxX = c.baseX + (c.width - 1) * c.stepX;
            float minZ = c.baseZ;
            float maxZ = c.baseZ + (c.height - 1) * c.stepZ;
            if (wx >= minX - 0.5f && wx <= maxX + 0.5f && wz >= minZ - 0.5f && wz <= maxZ + 0.5f) {
                for (int mi = 0; mi < static_cast<int>(tngFiles.size()); ++mi) {
                    if (std::fabs(tngFiles[mi].baseX - c.baseX) < 0.5f &&
                        std::fabs(tngFiles[mi].baseZ - c.baseZ) < 0.5f) {
                        return mi;
                    }
                }
            }
        }
        return objs.FindMapIndexForWorldPos(wx, wz);
    }

    // Spawns a global REGION_ENTRANCE_POINT (IsLoadableGlobal TRUE) at worldPos on whichever loaded map
    // contains it, and links sourceThingIdx's CTCActionUseScriptedHook or CTCDRegionExit to its UID.
    int SpawnAndLinkGlobalMarkerAt(
        LandscapeRenderer& renderer,
        int sourceThingIdx,
        const DirectX::XMFLOAT3& worldPos,
        const ObjectDefManager& objDefs,
        bool isScriptedHook)
    {
        auto& objs = renderer.GetObjects();
        auto& recs = objs.GetTngRecords();
        if (sourceThingIdx < 0 || sourceThingIdx >= static_cast<int>(recs.size()) || objs.GetTngFiles().empty()) {
            statusMsg = "No loaded .tng file to spawn marker into.";
            return -1;
        }
        int dstMapIdx = FindExactTngMapIndex(renderer, objs, worldPos.x, worldPos.z);
        if (dstMapIdx < 0 || dstMapIdx >= static_cast<int>(objs.GetTngFiles().size())) {
            statusMsg = "Clicked coordinate is outside loaded maps.";
            return -1;
        }

        const std::string defName = objDefs.Find("REGION_ENTRANCE_POINT") ? "REGION_ENTRANCE_POINT" : "MARKER_GLOBAL";
        const ObjectGraphicDef* def = objDefs.Find(defName);

        PushSnapshotBeforeEdit(objs, isScriptedHook ? "Spawn & Link Teleport Marker" : "Spawn & Link Region Entrance");

        const auto& fm = objs.GetTngFiles()[dstMapIdx];
        float sx = (std::fabs(fm.stepX) > 1e-5f) ? fm.stepX : 1.0f;
        float sz = (std::fabs(fm.stepZ) > 1e-5f) ? fm.stepZ : 1.0f;

        TngThingRecord rec;
        rec.mapIndex = dstMapIdx;
        rec.sectionName = "NULL";
        rec.category = (defName == "REGION_ENTRANCE_POINT") ? "Thing" : InferCategoryFromDef(def);
        rec.player = 4;
        rec.uid = objs.GenerateUniqueThingUID();
        rec.defType = defName;
        rec.scriptName = "NULL";
        rec.scriptData = "\"NULL\"";
        rec.thingGamePersistent = false;
        rec.thingLevelPersistent = false;
        rec.posFable = { (worldPos.x - fm.baseX) / sx, (worldPos.z - fm.baseZ) / sz, worldPos.y };
        rec.fwdFable = { 0.0f, 1.0f, 0.0f };
        rec.upFable  = { 0.0f, 0.0f, 1.0f };
        rec.hasHealth = false;

        PopulateDefaultCTCsForNewThing(rec, def);

        int newIdx = objs.AddThingRecord(std::move(rec));
        if (newIdx < 0) return -1;

        auto& recsAfter = objs.GetTngRecords();
        auto& src = recsAfter[sourceThingIdx];
        const auto& dst = recsAfter[newIdx];
        const auto& files = objs.GetTngFiles();

        uint64_t targetUid = dst.uid;
        if (src.mapIndex != dst.mapIndex && dst.mapIndex >= 0 && dst.mapIndex < static_cast<int>(files.size())) {
            targetUid = CalcGlobalThingUID(files[dst.mapIndex].mapUID, dst.uid);
        }
        std::string uidStr = std::to_string(targetUid);

        if (isScriptedHook) {
            auto& blk = src.GetOrAddCtc("CTCActionUseScriptedHook");
            if (blk.GetProp("Usable").empty()) blk.SetProp("Usable", "TRUE");
            blk.SetProp("VersionNumber", "1");
            blk.SetProp("TeleportToRegionEntrance", "TRUE");
            blk.SetProp("EntranceConnectedToUID", uidStr);
        }
        else {
            auto& blk = src.GetOrAddCtc("CTCDRegionExit");
            if (blk.GetProp("Active").empty()) {
                blk.SetProp("Active", "TRUE");
                blk.SetProp("Radius", "3.0");
                blk.SetProp("MessageRadius", "8.0");
                blk.SetProp("ReversedOnMiniMap", "FALSE");
                blk.SetProp("HiddenOnMiniMap", "FALSE");
            }
            blk.SetProp("EntranceConnectedToUID", uidStr);
        }

        objs.MarkThingMapDirty(sourceThingIdx);
        objs.MarkThingMapDirty(newIdx);
        statusMsg = "Spawned global " + defName + " (UID " + uidStr + ") and linked.";
        return newIdx;
    }

    // Spawns placeDefType evenly along objectSpline with automatic tangent rotation + offset + optional auto-tilt
    int PlaceObjectsAlongSpline(LandscapeRenderer& renderer, const ObjectDefManager& objDefs) {
        auto& objs = renderer.GetObjects();
        if (objs.GetTngFiles().empty() || placeDefType.empty()) {
            statusMsg = placeDefType.empty() ? "Select a Definition to place first." : "No loaded .tng file.";
            return 0;
        }
        if (objectSpline.Count() < 2) {
            statusMsg = "Place at least 2 spline waypoints first.";
            return 0;
        }
        std::vector<SplineSample> samples;
        objectSpline.SampleUniform((std::max)(0.25f, splineSpacing), samples);
        if (samples.empty()) return 0;

        PushSnapshotBeforeEdit(objs, "Spline Place " + placeDefType);
        const ObjectGraphicDef* def = objDefs.Find(placeDefType);
        std::string cat = InferCategoryFromDef(def);
        int placedCount = 0;

        for (size_t si = 0; si < samples.size(); ++si) {
            const auto& sp = samples[si];
            DirectX::XMFLOAT3 pos = sp.pos;
            float gh = pos.y;
            if (renderer.SampleTerrainHeight(pos.x, pos.z, gh)) pos.y = gh;

            int mapIdx = objs.FindMapIndexForWorldPos(pos.x, pos.z);
            const auto& fm = objs.GetTngFiles()[mapIdx];
            float sx = (std::fabs(fm.stepX) > 1e-5f) ? fm.stepX : 1.0f;
            float sz = (std::fabs(fm.stepZ) > 1e-5f) ? fm.stepZ : 1.0f;

            float curveYaw = ComputeCurvatureAwareYaw(samples, si);
            float yawRad = (splineAutoRotate ? curveYaw : (placeYawDeg * 3.14159265f / 180.0f))
                         + splineAngleOffsetDeg * 3.14159265f / 180.0f;

            TngThingRecord rec;
            rec.mapIndex = mapIdx;
            rec.sectionName = placeSection.empty() ? "NULL" : placeSection;
            rec.category = cat;
            rec.player = (rec.category == "AICreature" || rec.category == "Holy Site") ? 4 : -1;
            rec.uid = objs.GenerateUniqueThingUID();
            rec.defType = placeDefType;
            rec.scriptName = "NULL";
            rec.scriptData = "\"NULL\"";
            rec.posFable = { (pos.x - fm.baseX) / sx, (pos.z - fm.baseZ) / sz, pos.y };
            rec.fwdFable = { std::sin(yawRad), std::cos(yawRad), 0.0f };
            rec.upFable  = { 0.0f, 0.0f, 1.0f };
            rec.hasHealth = true;
            rec.health = (rec.category == "Holy Site") ? 100.0f : 1.0f;
            PopulateDefaultCTCsForNewThing(rec, def);

            int idx = objs.AddThingRecord(std::move(rec));
            if (idx >= 0) {
                if (splineAutoTilt) {
                    GizmoController::AlignThingToGroundSlope(objs, idx, renderer);
                }
                ++placedCount;
            }
        }
        char msg[160];
        snprintf(msg, sizeof(msg), "Placed %d x %s along spline.", placedCount, placeDefType.c_str());
        statusMsg = msg;
        return placedCount;
    }

    // Main 3D viewport interaction & 3D link/track overlay rendering
    void UpdateAndDraw(
        LandscapeRenderer& renderer,
        GizmoController& gizmo,
        const ObjectDefManager& objDefs,
        ImDrawList* dl,
        const ImVec2& canvasPos,
        const ImVec2& canvasSize,
        bool isHovered)
    {
        auto& objs = renderer.GetObjects();
        ImGuiIO& io = ImGui::GetIO();

        // Keyboard shortcuts when in Thing Mode
        if (isHovered && !io.WantTextInput) {
            if (isAttaching && ImGui::IsKeyPressed(ImGuiKey_Escape)) {
                StopAttaching();
                statusMsg = "Exited attach mode.";
            }
            if (ImGui::IsKeyPressed(ImGuiKey_Delete) && gizmo.selectedThingIdx >= 0 &&
                gizmo.selectedThingIdx < static_cast<int>(objs.GetTngRecords().size())) {
                PushSnapshotBeforeEdit(objs, "Delete Thing");
                StopAndResetAnim(&objs);
                StopAttaching();
                objs.DeleteThing(gizmo.selectedThingIdx);
                gizmo.ClearSelection();
                statusMsg = "Deleted selected Thing.";
            }
            if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_D) && gizmo.selectedThingIdx >= 0 &&
                gizmo.selectedThingIdx < static_cast<int>(objs.GetTngRecords().size())) {
                PushSnapshotBeforeEdit(objs, "Duplicate Thing");
                int dupIdx = objs.DuplicateThing(gizmo.selectedThingIdx);
                if (dupIdx >= 0) {
                    gizmo.selectedThingIdx = dupIdx;
                    statusMsg = "Duplicated Thing.";
                }
            }
        }

        auto pickTerrain = [&](DirectX::XMFLOAT3& outHit) -> bool {
            DirectX::XMFLOAT3 ro, rd;
            if (!renderer.BuildPickRay(io.MousePos.x - canvasPos.x, io.MousePos.y - canvasPos.y, canvasSize.x, canvasSize.y, ro, rd)) return false;
            float hitT = 1e9f;
            if (renderer.RayIntersectTerrain(ro, rd, hitT)) {
                outHit = { ro.x + rd.x * hitT, ro.y + rd.y * hitT, ro.z + rd.z * hitT };
                return true;
            }
            return false;
        };

        auto pickThingUnderCursor = [&]() -> int {
            DirectX::XMFLOAT3 ro, rd;
            if (!renderer.BuildPickRay(io.MousePos.x - canvasPos.x, io.MousePos.y - canvasPos.y, canvasSize.x, canvasSize.y, ro, rd)) return -1;
            float terrainT = 1e9f;
            renderer.RayIntersectTerrain(ro, rd, terrainT);
            return objs.PickThing(ro, rd, renderer.showObjects, renderer.showCreatures, renderer.showMarkers, terrainT);
        };

        // Inline Contextual Attach Mode (FableWin CEditControlCentre attach mode #20)
        if (isAttaching) {
            if (attachSourceIdx < 0 || attachSourceIdx >= static_cast<int>(objs.GetThings().size())) {
                StopAttaching();
            }
            else {
                renderer.suppressRightDragLook = false;
                gizmo.selectedThingIdx = attachSourceIdx;
                const bool isSpawnMarkerMode =
                    (attachMode == EThingAttachMode::ScriptedHookSpawnTeleportMarker ||
                     attachMode == EThingAttachMode::RegionExitSpawnEntrance);

                if (isSpawnMarkerMode) {
                    const auto& srcTh = objs.GetThings()[attachSourceIdx];
                    DirectX::XMFLOAT3 hit = {};
                    bool hasHit = isHovered && pickTerrain(hit);
                    if (hasHit && constantHeight) hit.y = placeHeight;

                    ImVec2 s0;
                    bool hasS0 = renderer.ProjectWorldToScreen({ srcTh.worldPos.x, srcTh.worldPos.y + 0.8f, srcTh.worldPos.z },
                        canvasPos.x, canvasPos.y, canvasSize.x, canvasSize.y, s0.x, s0.y);

                    if (hasHit) {
                        ImVec2 sHit;
                        if (renderer.ProjectWorldToScreen(hit, canvasPos.x, canvasPos.y, canvasSize.x, canvasSize.y, sHit.x, sHit.y)) {
                            if (hasS0) dl->AddLine(s0, sHit, IM_COL32(75, 235, 255, 235), 2.5f);
                            dl->AddCircle(sHit, 11.0f, IM_COL32(75, 235, 255, 255), 24, 2.4f);
                            dl->AddCircleFilled(sHit, 3.8f, IM_COL32(95, 250, 170, 255));
                            char pbuf[160];
                            snprintf(pbuf, sizeof(pbuf), "Click to Spawn & Link Global Marker (%.1f, %.1f, %.1f)",
                                hit.x, hit.z, hit.y);
                            dl->AddText(ImVec2(sHit.x + 13.0f, sHit.y - 16.0f), IM_COL32(15, 15, 18, 230), pbuf);
                            dl->AddText(ImVec2(sHit.x + 12.0f, sHit.y - 17.0f), IM_COL32(115, 245, 255, 255), pbuf);
                        }
                    }

                    char bbuf[240];
                    snprintf(bbuf, sizeof(bbuf), "SPAWN & LINK: %s  |  Click terrain anywhere in loaded maps  (ESC to cancel)", attachBannerLabel.c_str());
                    ImVec2 bsz = ImGui::CalcTextSize(bbuf);
                    ImVec2 bMin(canvasPos.x + (canvasSize.x - bsz.x) * 0.5f - 10.0f, canvasPos.y + 42.0f);
                    ImVec2 bMax(bMin.x + bsz.x + 20.0f, bMin.y + bsz.y + 10.0f);
                    dl->AddRectFilled(bMin, bMax, IM_COL32(16, 48, 68, 230), 5.0f);
                    dl->AddRect(bMin, bMax, IM_COL32(85, 225, 255, 230), 5.0f, 0, 1.5f);
                    dl->AddText(ImVec2(bMin.x + 10.0f, bMin.y + 5.0f), IM_COL32(225, 248, 255, 255), bbuf);

                    if (hasHit && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
                        bool isHook = (attachMode == EThingAttachMode::ScriptedHookSpawnTeleportMarker);
                        int spawnedIdx = SpawnAndLinkGlobalMarkerAt(renderer, attachSourceIdx, hit, objDefs, isHook);
                        if (spawnedIdx >= 0) {
                            StopAttaching();
                        }
                    }
                }
                else {
                    int hoveredThing = isHovered ? pickThingUnderCursor() : -1;
                    const auto& srcTh = objs.GetThings()[attachSourceIdx];
                    ImVec2 s0;
                    if (renderer.ProjectWorldToScreen({ srcTh.worldPos.x, srcTh.worldPos.y + 0.8f, srcTh.worldPos.z },
                            canvasPos.x, canvasPos.y, canvasSize.x, canvasSize.y, s0.x, s0.y)) {
                        ImVec2 s1 = io.MousePos;
                        ImU32 lineCol = IM_COL32(80, 175, 255, 240);
                        if (hoveredThing >= 0 && hoveredThing != attachSourceIdx) {
                            const auto& hTh = objs.GetThings()[hoveredThing];
                            renderer.ProjectWorldToScreen({ hTh.worldPos.x, hTh.worldPos.y + 0.8f, hTh.worldPos.z },
                                canvasPos.x, canvasPos.y, canvasSize.x, canvasSize.y, s1.x, s1.y);
                            lineCol = IM_COL32(95, 245, 150, 255);
                            dl->AddCircle(s1, 12.0f, lineCol, 20, 2.6f);
                        }
                        dl->AddLine(s0, s1, lineCol, 2.5f);
                    }

                    // Prominent top banner showing active attach mode
                    char bbuf[220];
                    snprintf(bbuf, sizeof(bbuf), "LINKING: %s  |  Click target Things in 3D to toggle  (ESC to stop)", attachBannerLabel.c_str());
                    ImVec2 bsz = ImGui::CalcTextSize(bbuf);
                    ImVec2 bMin(canvasPos.x + (canvasSize.x - bsz.x) * 0.5f - 10.0f, canvasPos.y + 42.0f);
                    ImVec2 bMax(bMin.x + bsz.x + 20.0f, bMin.y + bsz.y + 10.0f);
                    dl->AddRectFilled(bMin, bMax, IM_COL32(20, 42, 72, 225), 5.0f);
                    dl->AddRect(bMin, bMax, IM_COL32(95, 185, 255, 220), 5.0f, 0, 1.5f);
                    dl->AddText(ImVec2(bMin.x + 10.0f, bMin.y + 5.0f), IM_COL32(225, 240, 255, 255), bbuf);

                    if (isHovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && hoveredThing >= 0 && hoveredThing != attachSourceIdx) {
                        int linkSrc = attachSourceIsContainer ? hoveredThing : attachSourceIdx;
                        int linkDst = attachSourceIsContainer ? attachSourceIdx : hoveredThing;
                        ToggleLinkBetweenThings(objs, linkSrc, linkDst, attachMode);
                        if (attachMode == EThingAttachMode::RegionEntranceToExit ||
                            attachMode == EThingAttachMode::ScriptedHookToEntrance) {
                            StopAttaching();
                        }
                    }
                }
            }
        }
        else if (subMode == EThingSubMode::SelectAndPlace) {
            // Hold C + Click to duplicate selected Thing at cursor terrain position (#10)
            bool cDupPreview = isHovered && !io.WantTextInput && !io.KeyCtrl && !io.KeyAlt &&
                               ImGui::IsKeyDown(ImGuiKey_C) && !gizmo.IsDragging() &&
                               gizmo.selectedThingIdx >= 0 && gizmo.selectedThingIdx < static_cast<int>(objs.GetTngRecords().size());
            // Merged Select & Place (#19): Shift + Left Click places selected def; normal clicks always select/gizmo!
            bool shiftPlacePreview = !cDupPreview && isHovered && io.KeyShift && !placeDefType.empty() && !gizmo.IsDragging();
            if (cDupPreview) {
                renderer.suppressRightDragLook = false;
                DirectX::XMFLOAT3 hit = {};
                if (pickTerrain(hit)) {
                    if (constantHeight) hit.y = placeHeight;
                    ImVec2 sPos;
                    if (renderer.ProjectWorldToScreen(hit, canvasPos.x, canvasPos.y, canvasSize.x, canvasSize.y, sPos.x, sPos.y)) {
                        dl->AddCircle(sPos, 10.0f, IM_COL32(95, 240, 155, 245), 24, 2.2f);
                        dl->AddCircleFilled(sPos, 3.5f, IM_COL32(95, 240, 155, 255));
                        char pbuf[160];
                        snprintf(pbuf, sizeof(pbuf), "C+Click Duplicate: %s",
                            objs.GetTngRecords()[gizmo.selectedThingIdx].defType.c_str());
                        dl->AddText(ImVec2(sPos.x + 12.0f, sPos.y - 16.0f), IM_COL32(15, 15, 18, 230), pbuf);
                        dl->AddText(ImVec2(sPos.x + 11.0f, sPos.y - 17.0f), IM_COL32(115, 245, 170, 255), pbuf);
                    }
                    if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
                        PushSnapshotBeforeEdit(objs, "Duplicate Thing");
                        int ni = objs.DuplicateThingAt(gizmo.selectedThingIdx, hit);
                        if (ni >= 0) {
                            gizmo.selectedThingIdx = ni;
                            if (gizmo.autoTiltToGround) {
                                GizmoController::AlignThingToGroundSlope(objs, ni, renderer);
                            }
                        }
                    }
                }
            }
            else if (shiftPlacePreview) {
                renderer.suppressRightDragLook = false;
                DirectX::XMFLOAT3 hit = {};
                if (pickTerrain(hit)) {
                    if (constantHeight) hit.y = placeHeight;
                    ImVec2 sPos;
                    if (renderer.ProjectWorldToScreen(hit, canvasPos.x, canvasPos.y, canvasSize.x, canvasSize.y, sPos.x, sPos.y)) {
                        dl->AddCircle(sPos, 10.0f, IM_COL32(250, 210, 85, 245), 24, 2.2f);
                        dl->AddCircleFilled(sPos, 3.5f, IM_COL32(250, 210, 85, 255));
                        char pbuf[160];
                        snprintf(pbuf, sizeof(pbuf), "Shift+Click Place: %s (%.1f, %.1f, %.1f)",
                            placeDefType.c_str(), hit.x, hit.z, hit.y);
                        dl->AddText(ImVec2(sPos.x + 12.0f, sPos.y - 16.0f), IM_COL32(15, 15, 18, 230), pbuf);
                        dl->AddText(ImVec2(sPos.x + 11.0f, sPos.y - 17.0f), IM_COL32(250, 215, 95, 255), pbuf);
                    }
                    if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
                        int ni = PlaceNewThingAt(renderer, hit, objDefs);
                        if (ni >= 0) {
                            gizmo.selectedThingIdx = ni;
                            if (gizmo.autoTiltToGround) {
                                GizmoController::AlignThingToGroundSlope(objs, ni, renderer);
                            }
                        }
                    }
                }
            }
            else {
                gizmo.UpdateAndDraw(renderer, dl, canvasPos, canvasSize, isHovered);
            }
        }
        else if (subMode == EThingSubMode::SplinePlace) {
            renderer.suppressRightDragLook = false;
            objectSpline.UpdateAndDraw(renderer, dl, canvasPos, canvasSize, isHovered,
                IM_COL32(235, 110, 145, 245), 0.0f, splineSpacing, splineAngleOffsetDeg,
                splineSnapDistance ? splineSpacing : 0.0f);
        }
        else if (subMode == EThingSubMode::TrackNodes) {
            renderer.suppressRightDragLook = false;
            if (trackSubTool == 0) {
                // Place & Chain Track Nodes
                DirectX::XMFLOAT3 hit = {};
                if (isHovered && pickTerrain(hit)) {
                    ImVec2 sPos;
                    if (renderer.ProjectWorldToScreen({ hit.x, hit.y + 0.25f, hit.z }, canvasPos.x, canvasPos.y, canvasSize.x, canvasSize.y, sPos.x, sPos.y)) {
                        dl->AddCircle(sPos, 9.0f, IM_COL32(255, 230, 80, 250), 20, 2.4f);
                        if (lastTrackNodeIdx >= 0 && lastTrackNodeIdx < static_cast<int>(objs.GetThings().size())) {
                            const auto& prevTh = objs.GetThings()[lastTrackNodeIdx];
                            ImVec2 pScr;
                            if (renderer.ProjectWorldToScreen({ prevTh.worldPos.x, prevTh.worldPos.y + 0.6f, prevTh.worldPos.z },
                                    canvasPos.x, canvasPos.y, canvasSize.x, canvasSize.y, pScr.x, pScr.y)) {
                                dl->AddLine(pScr, sPos, IM_COL32(255, 230, 80, 200), 2.2f);
                            }
                        }
                        dl->AddText(ImVec2(sPos.x + 11.0f, sPos.y - 14.0f), IM_COL32(255, 235, 95, 255), "Click: Add Track Node");
                    }
                    if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
                        int ni = PlaceAndChainTrackNode(renderer, hit);
                        if (ni >= 0) gizmo.selectedThingIdx = ni;
                    }
                }
            }
            else {
                // Link / Unlink Existing Track Nodes
                int hov = isHovered ? pickThingUnderCursor() : -1;
                if (linkFirstNodeIdx >= 0 && linkFirstNodeIdx < static_cast<int>(objs.GetThings().size())) {
                    const auto& n0 = objs.GetThings()[linkFirstNodeIdx];
                    ImVec2 s0;
                    if (renderer.ProjectWorldToScreen({ n0.worldPos.x, n0.worldPos.y + 0.6f, n0.worldPos.z },
                            canvasPos.x, canvasPos.y, canvasSize.x, canvasSize.y, s0.x, s0.y)) {
                        dl->AddLine(s0, io.MousePos, IM_COL32(255, 230, 80, 235), 2.5f);
                    }
                }
                if (isHovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && hov >= 0) {
                    if (linkFirstNodeIdx < 0) {
                        linkFirstNodeIdx = hov;
                        gizmo.selectedThingIdx = hov;
                        statusMsg = "Track Node A selected — click Node B to link/unlink.";
                    }
                    else if (linkFirstNodeIdx != hov) {
                        ToggleLinkBetweenThings(objs, linkFirstNodeIdx, hov, EThingAttachMode::TrackNodeLink);
                        linkFirstNodeIdx = -1;
                    }
                }
            }
        }

        // --- DRAW 3D LINK LINES & TRACK SPLINES ---
        Draw3DLinksAndTracks(renderer, gizmo.selectedThingIdx, dl, canvasPos, canvasSize);
    }

    // Draws near-plane-clipped 3D spotlight cones & wireframe radius spheres (linked to showOnScreenTooltips)
    void Draw3DHelpers(
        const LandscapeRenderer& renderer,
        int selectedIdx,
        ImDrawList* dl,
        const ImVec2& canvasPos,
        const ImVec2& canvasSize) const
    {
        if (!showOnScreenTooltips || (!showSpotlightCones && !showRadiusHelpers)) return;
        const auto& objs = renderer.GetObjects();
        const auto& recs = objs.GetTngRecords();
        const auto& ths = objs.GetThings();
        if (recs.empty() || recs.size() != ths.size() || canvasSize.x < 16.0f || canvasSize.y < 16.0f) return;

        DirectX::XMMATRIX vp = DirectX::XMMatrixMultiply(renderer.GetLastView(), renderer.GetLastProj());
        constexpr float kNearW = 0.08f;

        auto projectClippedPoint = [&](const DirectX::XMFLOAT4& clip, ImVec2& out) -> bool {
            if (clip.w < kNearW) return false;
            float invW = 1.0f / clip.w;
            float ndcX = clip.x * invW;
            float ndcY = clip.y * invW;
            out.x = canvasPos.x + (ndcX * 0.5f + 0.5f) * canvasSize.x;
            out.y = canvasPos.y + (0.5f - ndcY * 0.5f) * canvasSize.y;
            return true;
        };

        auto toClip = [&](const DirectX::XMFLOAT3& p) -> DirectX::XMFLOAT4 {
            DirectX::XMVECTOR c = DirectX::XMVector4Transform(DirectX::XMVectorSet(p.x, p.y, p.z, 1.0f), vp);
            DirectX::XMFLOAT4 out;
            DirectX::XMStoreFloat4(&out, c);
            return out;
        };

        auto drawLine3D = [&](const DirectX::XMFLOAT3& a, const DirectX::XMFLOAT3& b, ImU32 col, float thick = 1.4f) {
            DirectX::XMFLOAT4 ca = toClip(a);
            DirectX::XMFLOAT4 cb = toClip(b);
            if (ca.w < kNearW && cb.w < kNearW) return;
            if (ca.w < kNearW) {
                float t = (kNearW - ca.w) / (cb.w - ca.w);
                ca = { ca.x + (cb.x - ca.x) * t, ca.y + (cb.y - ca.y) * t, ca.z + (cb.z - ca.z) * t, kNearW };
            }
            else if (cb.w < kNearW) {
                float t = (kNearW - cb.w) / (ca.w - cb.w);
                cb = { cb.x + (ca.x - cb.x) * t, cb.y + (ca.y - cb.y) * t, cb.z + (ca.z - cb.z) * t, kNearW };
            }
            ImVec2 sa, sb;
            if (projectClippedPoint(ca, sa) && projectClippedPoint(cb, sb)) {
                dl->AddLine(sa, sb, col, thick);
            }
        };

        auto drawLabel3D = [&](const DirectX::XMFLOAT3& p, const char* text, ImU32 col) {
            if (!text || !text[0]) return;
            DirectX::XMFLOAT4 cp = toClip(p);
            ImVec2 sp;
            if (!projectClippedPoint(cp, sp)) return;
            dl->AddText(ImVec2(sp.x + 6.0f, sp.y - 7.0f), IM_COL32(10, 12, 16, 225), text);
            dl->AddText(ImVec2(sp.x + 5.0f, sp.y - 8.0f), col, text);
        };

        auto drawWireCircle3D = [&](const DirectX::XMFLOAT3& center, const DirectX::XMFLOAT3& axisU, const DirectX::XMFLOAT3& axisV, float r, ImU32 col, float thick, int segs) {
            if (r < 0.02f || segs < 8) return;
            const float step = 6.28318530718f / static_cast<float>(segs);
            DirectX::XMFLOAT3 prev = { center.x + axisU.x * r, center.y + axisU.y * r, center.z + axisU.z * r };
            for (int s = 1; s <= segs; ++s) {
                float ang = step * static_cast<float>(s);
                float ca = std::cos(ang), sa = std::sin(ang);
                DirectX::XMFLOAT3 cur = {
                    center.x + (axisU.x * ca + axisV.x * sa) * r,
                    center.y + (axisU.y * ca + axisV.y * sa) * r,
                    center.z + (axisU.z * ca + axisV.z * sa) * r
                };
                drawLine3D(prev, cur, col, thick);
                prev = cur;
            }
        };

        auto drawWireSphere3D = [&](const DirectX::XMFLOAT3& center, float radius, ImU32 col, const char* label, bool isSelected, bool compact = false) {
            if (radius < 0.05f) return;
            const int segs = isSelected ? 40 : (compact ? 24 : 32);
            const float thick = isSelected ? 1.8f : 1.15f;
            // XZ equator (horizontal), XY vertical, YZ vertical
            drawWireCircle3D(center, { 1.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 1.0f }, radius, col, thick, segs);
            if (!compact) {
                ImU32 vertCol = (col & 0x00FFFFFF) | (static_cast<ImU32>(((col >> 24) & 0xFF) * 0.65f) << 24);
                drawWireCircle3D(center, { 1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f }, radius, vertCol, thick * 0.85f, segs);
                drawWireCircle3D(center, { 0.0f, 0.0f, 1.0f }, { 0.0f, 1.0f, 0.0f }, radius, vertCol, thick * 0.85f, segs);
            }
            if (label && label[0]) {
                drawLabel3D({ center.x, center.y + (compact ? 0.4f : radius), center.z }, label, col);
            }
        };

        auto drawSpotCone3D = [&](const ObjectRenderer::SceneThing& th, bool isSelected) {
            const auto& L = th.light;
            float height = L.outerRadius;
            float radius = L.spotWidth * 0.5f;
            if (height < 0.05f || radius < 0.05f) return;

            DirectX::XMFLOAT3 dir = NormalizeVec3(ComputeFableSpotDirectionDX(th.fwd, L.spotAngle), { 0.0f, -1.0f, 0.0f });
            // Orthonormal basis matching CTCSpotLight::EditorDrawPreparePrimitivesForRendering (tc_spot_light.cpp:114-130)
            DirectX::XMFLOAT3 ref = (std::fabs(dir.y) > 0.94f) ? DirectX::XMFLOAT3{ 1.0f, 0.0f, 0.0f } : DirectX::XMFLOAT3{ 0.0f, 1.0f, 0.0f };
            DirectX::XMFLOAT3 right = NormalizeVec3({
                ref.y * dir.z - ref.z * dir.y,
                ref.z * dir.x - ref.x * dir.z,
                ref.x * dir.y - ref.y * dir.x
            }, { 1.0f, 0.0f, 0.0f });
            DirectX::XMFLOAT3 up = NormalizeVec3({
                dir.y * right.z - dir.z * right.y,
                dir.z * right.x - dir.x * right.z,
                dir.x * right.y - dir.y * right.x
            }, { 0.0f, 1.0f, 0.0f });

            // Brighten dark light colours so the cone remains legible
            float cr = std::clamp(L.color[0], 0.0f, 1.0f);
            float cg = std::clamp(L.color[1], 0.0f, 1.0f);
            float cb = std::clamp(L.color[2], 0.0f, 1.0f);
            float maxC = (std::max)({ cr, cg, cb });
            if (maxC < 0.35f) {
                cr = 1.0f; cg = 0.88f; cb = 0.48f;
            }
            else if (maxC < 0.9f) {
                float s = 0.9f / maxC;
                cr = (std::min)(1.0f, cr * s);
                cg = (std::min)(1.0f, cg * s);
                cb = (std::min)(1.0f, cb * s);
            }
            int ri = static_cast<int>(cr * 255.0f);
            int gi = static_cast<int>(cg * 255.0f);
            int bi = static_cast<int>(cb * 255.0f);
            ImU32 lineCol = IM_COL32(ri, gi, bi, isSelected ? 245 : 150);
            ImU32 fillCol = IM_COL32(ri, gi, bi, isSelected ? 42 : 20);
            ImU32 axisCol = IM_COL32(ri, gi, bi, isSelected ? 220 : 120);

            const DirectX::XMFLOAT3& apex = th.worldPos;
            constexpr int kSegs = 28;
            const float intersectionScale = height / std::sqrt(radius * radius + height * height);
            DirectX::XMFLOAT3 capPts[kSegs];
            for (int i = 0; i < kSegs; ++i) {
                float ang = (6.28318530718f * static_cast<float>(i)) / static_cast<float>(kSegs);
                float ca = std::cos(ang), sa = std::sin(ang);
                DirectX::XMFLOAT3 baseEdge = {
                    dir.x * height + (right.x * ca + up.x * sa) * radius,
                    dir.y * height + (right.y * ca + up.y * sa) * radius,
                    dir.z * height + (right.z * ca + up.z * sa) * radius
                };
                capPts[i] = {
                    apex.x + baseEdge.x * intersectionScale,
                    apex.y + baseEdge.y * intersectionScale,
                    apex.z + baseEdge.z * intersectionScale
                };
            }

            // Translucent cone side triangles (only when all 3 verts are in front of near plane)
            ImVec2 sApex;
            if (projectClippedPoint(toClip(apex), sApex)) {
                for (int i = 0; i < kSegs; ++i) {
                    int n = (i + 1) % kSegs;
                    ImVec2 s0, s1;
                    if (projectClippedPoint(toClip(capPts[i]), s0) &&
                        projectClippedPoint(toClip(capPts[n]), s1)) {
                        dl->AddTriangleFilled(sApex, s0, s1, fillCol);
                    }
                }
            }

            // Wireframe base rim & cone ribs
            const float thick = isSelected ? 1.85f : 1.15f;
            for (int i = 0; i < kSegs; ++i) {
                int n = (i + 1) % kSegs;
                drawLine3D(capPts[i], capPts[n], lineCol, thick);
                if (i % (isSelected ? 4 : 7) == 0) {
                    drawLine3D(apex, capPts[i], lineCol, thick * 0.9f);
                }
            }

            // Inner radius ring along cone when innerRadius is set
            if (isSelected && L.innerRadius > 0.05f && L.innerRadius < height) {
                float irScale = (L.innerRadius / height) * intersectionScale;
                ImU32 inCol = IM_COL32(255, 245, 190, 185);
                for (int i = 0; i < kSegs; ++i) {
                    int n = (i + 1) % kSegs;
                    DirectX::XMFLOAT3 p0 = {
                        apex.x + (capPts[i].x - apex.x) * (irScale / intersectionScale),
                        apex.y + (capPts[i].y - apex.y) * (irScale / intersectionScale),
                        apex.z + (capPts[i].z - apex.z) * (irScale / intersectionScale)
                    };
                    DirectX::XMFLOAT3 p1 = {
                        apex.x + (capPts[n].x - apex.x) * (irScale / intersectionScale),
                        apex.y + (capPts[n].y - apex.y) * (irScale / intersectionScale),
                        apex.z + (capPts[n].z - apex.z) * (irScale / intersectionScale)
                    };
                    drawLine3D(p0, p1, inCol, 1.1f);
                }
            }

            // Center beam axis + exact terrain intersection ring so user sees where the spotlight ends up
            DirectX::XMFLOAT3 endPt = { apex.x + dir.x * height, apex.y + dir.y * height, apex.z + dir.z * height };
            float hitT = 0.0f;
            if (renderer.RayIntersectTerrain(apex, dir, hitT) && hitT > 0.05f && hitT <= height) {
                DirectX::XMFLOAT3 hitPt = { apex.x + dir.x * hitT, apex.y + dir.y * hitT, apex.z + dir.z * hitT };
                drawLine3D(apex, hitPt, axisCol, isSelected ? 1.8f : 1.1f);
                float hitR = radius * (hitT / height);
                ImU32 hitCol = IM_COL32(ri, gi, bi, isSelected ? 255 : 175);
                drawWireCircle3D(hitPt, { 1.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 1.0f }, (std::max)(0.25f, hitR), hitCol, isSelected ? 2.0f : 1.2f, 28);
                // Small center crosshair on hit spot
                drawLine3D({ hitPt.x - 0.35f, hitPt.y, hitPt.z }, { hitPt.x + 0.35f, hitPt.y, hitPt.z }, hitCol, 1.5f);
                drawLine3D({ hitPt.x, hitPt.y, hitPt.z - 0.35f }, { hitPt.x, hitPt.y, hitPt.z + 0.35f }, hitCol, 1.5f);
                if (isSelected) {
                    char lbuf[64];
                    snprintf(lbuf, sizeof(lbuf), "Spot %.1fm (hit %.1fm, W %.1fm)", height, hitT, L.spotWidth);
                    drawLabel3D(hitPt, lbuf, hitCol);
                }
            }
            else {
                drawLine3D(apex, endPt, axisCol, isSelected ? 1.6f : 1.0f);
                if (isSelected) {
                    char lbuf[64];
                    snprintf(lbuf, sizeof(lbuf), "Spot %.1fm (W %.1fm)", height, L.spotWidth);
                    drawLabel3D(endPt, lbuf, lineCol);
                }
            }
        };

        auto drawThingRadiuses = [&](int idx, bool isSelected, bool compact) {
            const auto& r = recs[idx];
            const auto& th = ths[idx];
            const DirectX::XMFLOAT3& pos = th.worldPos;
            char lbl[64];
            bool drewSpecific = false;

            auto trySphere = [&](const CtcTemplateDef* /*unused*/, const TngCtcBlock& blk, const char* key, ImU32 col, const char* tag) {
                std::string vs = blk.GetProp(key);
                if (vs.empty()) return;
                float rv = tng_detail::ParseFloatVal(vs, 0.0f);
                if (rv < 0.05f || rv > 500.0f) return;
                drewSpecific = true;
                if (isSelected) snprintf(lbl, sizeof(lbl), "%s %.1fm", tag, rv);
                else lbl[0] = '\0';
                drawWireSphere3D(pos, rv, col, lbl, isSelected, compact);
            };

            if (const auto* re = r.FindCtc("CTCDRegionExit")) {
                trySphere(nullptr, *re, "Radius", IM_COL32(220, 105, 255, isSelected ? 245 : 135), "Exit");
                if (!compact) trySphere(nullptr, *re, "MessageRadius", IM_COL32(145, 165, 255, isSelected ? 200 : 95), "Msg");
            }
            if (!compact) {
                if (th.light.hasLight && !th.light.isSpot && isSelected) {
                    drewSpecific = true;
                    snprintf(lbl, sizeof(lbl), "Inner %.1fm", th.light.innerRadius);
                    drawWireSphere3D(pos, th.light.innerRadius, IM_COL32(255, 232, 130, 235), lbl, true, false);
                    snprintf(lbl, sizeof(lbl), "Outer %.1fm", th.light.outerRadius);
                    drawWireSphere3D(pos, th.light.outerRadius, IM_COL32(255, 180, 75, 180), lbl, true, false);
                }
                if (const auto* ex = r.FindCtc("CTCExplodingObject")) {
                    trySphere(nullptr, *ex, "Radius", IM_COL32(255, 105, 55, 240), "Explosion");
                    trySphere(nullptr, *ex, "ExplosionRadius", IM_COL32(255, 105, 55, 240), "Explosion");
                    trySphere(nullptr, *ex, "TriggerRadius", IM_COL32(255, 220, 75, 215), "Trigger");
                }
                if (const auto* cg = r.FindCtc("CTCCreatureGenerator")) {
                    trySphere(nullptr, *cg, "GenerationRadius", IM_COL32(85, 235, 120, 235), "Spawn");
                    trySphere(nullptr, *cg, "SelfTriggerRadius", IM_COL32(130, 245, 210, 200), "Trigger");
                }
                if (const auto* si = r.FindCtc("CTCStealableItemLocation")) {
                    trySphere(nullptr, *si, "RadiusToBeWithin", IM_COL32(85, 225, 255, 235), "Within");
                    trySphere(nullptr, *si, "RadiusToTakeItemsBackTo", IM_COL32(95, 145, 255, 205), "Return");
                }
                if (const auto* hd = r.FindCtc("CTCHeroCentreDoorMarker")) {
                    trySphere(nullptr, *hd, "Radius", IM_COL32(110, 215, 255, 235), "Door");
                }
                if (const auto* ba = r.FindCtc("CTCBoastingArea")) {
                    trySphere(nullptr, *ba, "Radius", IM_COL32(248, 206, 85, 235), "Boast");
                }
                if (const auto* id = r.FindCtc("CTCInfoDisplay")) {
                    trySphere(nullptr, *id, "Radius", IM_COL32(245, 235, 185, 230), "Info");
                }
                if (const auto* gd = r.FindCtc("CTCGuard")) {
                    trySphere(nullptr, *gd, "GuardRadius", IM_COL32(120, 185, 255, 225), "Guard");
                }
                if (const auto* cp = r.FindCtc("CTCCameraPointGeneralCase")) {
                    trySphere(nullptr, *cp, "CageRadius", IM_COL32(245, 195, 85, 215), "Cage");
                }
                // Generic fallback for any other *Radius property on the selected Thing
                if (isSelected && !drewSpecific) {
                    for (const auto& ctc : r.ctcs) {
                        for (const auto& p : ctc.props) {
                            if (p.key.find("Radius") == std::string::npos) continue;
                            float rv = tng_detail::ParseFloatVal(p.value, 0.0f);
                            if (rv < 0.05f || rv > 500.0f) continue;
                            snprintf(lbl, sizeof(lbl), "%s %.1fm", p.key.c_str(), rv);
                            drawWireSphere3D(pos, rv, IM_COL32(130, 225, 255, 220), lbl, true, false);
                        }
                    }
                }
            }
        };

        const auto& cam = renderer.camPos;
        for (int i = 0; i < static_cast<int>(recs.size()); ++i) {
            bool isSel = (i == selectedIdx);
            const auto& th = ths[i];
            float dx = th.worldPos.x - cam.x;
            float dy = th.worldPos.y - cam.y;
            float dz = th.worldPos.z - cam.z;
            float distSq = dx * dx + dy * dy + dz * dz;

            if (showSpotlightCones && th.light.hasLight && th.light.isSpot) {
                if (isSel || distSq <= 150.0f * 150.0f) {
                    drawSpotCone3D(th, isSel);
                }
            }

            if (showRadiusHelpers) {
                if (isSel) {
                    drawThingRadiuses(i, true, false);
                }
                else if (distSq <= 85.0f * 85.0f && recs[i].FindCtc("CTCDRegionExit") != nullptr) {
                    drawThingRadiuses(i, false, true);
                }
            }
        }
    }

    float ComputeConnectedTrackLength(const ObjectRenderer& objs, int startNodeIdx, int& outNodeCount) const {
        outNodeCount = 0;
        const auto& recs = objs.GetTngRecords();
        const auto& ths = objs.GetThings();
        if (startNodeIdx < 0 || startNodeIdx >= static_cast<int>(recs.size())) return 0.0f;

        std::unordered_set<int> visited;
        std::vector<int> stack = { startNodeIdx };
        visited.insert(startNodeIdx);
        float totalLen = 0.0f;
        std::unordered_set<uint64_t> seenEdges;

        while (!stack.empty()) {
            int cur = stack.back();
            stack.pop_back();
            ++outNodeCount;
            const auto* blk = recs[cur].FindCtc("CTCPreCalculatedNavigationRoute");
            if (!blk) continue;
            for (const char* k : { "LinkedToUID1", "LinkedToUID2" }) {
                uint64_t u = tng_detail::ParseUidVal(blk->GetProp(k));
                int nb = objs.FindThingIndexByUID(u);
                if (nb < 0 || nb >= static_cast<int>(ths.size())) continue;
                int a = (std::min)(cur, nb), b = (std::max)(cur, nb);
                uint64_t ek = (static_cast<uint64_t>(a) << 32) | static_cast<uint32_t>(b);
                if (seenEdges.insert(ek).second) {
                    const auto& pA = ths[a].worldPos;
                    const auto& pB = ths[b].worldPos;
                    totalLen += std::sqrt((pB.x - pA.x) * (pB.x - pA.x) + (pB.y - pA.y) * (pB.y - pA.y) + (pB.z - pA.z) * (pB.z - pA.z));
                }
                if (visited.insert(nb).second) stack.push_back(nb);
            }
        }
        return totalLen;
    }

private:
    struct ThingEditSnapshot {
        std::string label;
        std::vector<TngThingRecord> records;
    };
    std::vector<ThingEditSnapshot> undoStack_;
    std::vector<ThingEditSnapshot> redoStack_;

    void RestoreSnapshot(ObjectRenderer& objs, const std::vector<TngThingRecord>& snapRecs) {
        StopAndResetAnim(&objs);
        objs.GetTngRecords() = snapRecs;
        auto& ths = objs.GetThings();
        ths.resize(snapRecs.size());
        for (size_t i = 0; i < snapRecs.size(); ++i) {
            objs.SyncThingFromRecord(static_cast<int>(i));
        }
        objs.RebuildDrawGroupsFromThings();
    }

    void Draw3DLinksAndTracks(
        const LandscapeRenderer& renderer,
        int selectedIdx,
        ImDrawList* dl,
        const ImVec2& canvasPos,
        const ImVec2& canvasSize) const
    {
        const auto& objs = renderer.GetObjects();
        const auto& recs = objs.GetTngRecords();
        const auto& ths = objs.GetThings();
        if (recs.empty() || recs.size() != ths.size()) return;

        auto drawArrow = [&](int idxA, int idxB, ImU32 col, const char* tag, float thick = 2.2f) {
            if (idxA < 0 || idxB < 0 || idxA >= static_cast<int>(ths.size()) || idxB >= static_cast<int>(ths.size())) return;
            const auto& pA = ths[idxA].worldPos;
            const auto& pB = ths[idxB].worldPos;
            ImVec2 sA, sB;
            if (!renderer.ProjectWorldToScreen({ pA.x, pA.y + 0.9f, pA.z }, canvasPos.x, canvasPos.y, canvasSize.x, canvasSize.y, sA.x, sA.y)) return;
            if (!renderer.ProjectWorldToScreen({ pB.x, pB.y + 0.9f, pB.z }, canvasPos.x, canvasPos.y, canvasSize.x, canvasSize.y, sB.x, sB.y)) return;
            dl->AddLine(sA, sB, col, thick);
            float dx = sB.x - sA.x, dy = sB.y - sA.y;
            float len = std::sqrt(dx * dx + dy * dy);
            if (len > 14.0f) {
                float ux = dx / len, uy = dy / len;
                ImVec2 tip(sA.x + dx * 0.55f, sA.y + dy * 0.55f);
                ImVec2 lft(tip.x - ux * 9.0f - uy * 5.0f, tip.y - uy * 9.0f + ux * 5.0f);
                ImVec2 rgt(tip.x - ux * 9.0f + uy * 5.0f, tip.y - uy * 9.0f - ux * 5.0f);
                dl->AddTriangleFilled(tip, lft, rgt, col);
                if (tag && tag[0]) {
                    dl->AddText(ImVec2(tip.x + 6.0f, tip.y - 12.0f), IM_COL32(12, 12, 16, 220), tag);
                    dl->AddText(ImVec2(tip.x + 5.0f, tip.y - 13.0f), col, tag);
                }
            }
        };

        std::unordered_set<uint64_t> drawnTrackEdges;
        for (int i = 0; i < static_cast<int>(recs.size()); ++i) {
            const auto& r = recs[i];
            bool isSel = (i == selectedIdx);
            // Draw Thing relationship links ONLY while actively in linking mode (isAttaching)
            bool drawThingLinks = isAttaching && (i == attachSourceIdx || isSel);

            // Draw Track Node chains ONLY when in Tracks sub-mode
            if (subMode == EThingSubMode::TrackNodes && showAllTracks) {
                if (const auto* tb = r.FindCtc("CTCPreCalculatedNavigationRoute")) {
                    ImVec2 sNode;
                    if (renderer.ProjectWorldToScreen({ ths[i].worldPos.x, ths[i].worldPos.y + 0.9f, ths[i].worldPos.z },
                            canvasPos.x, canvasPos.y, canvasSize.x, canvasSize.y, sNode.x, sNode.y)) {
                        bool isStart = tng_detail::ParseBoolVal(tb->GetProp("Start"));
                        bool isEnd   = tng_detail::ParseBoolVal(tb->GetProp("End"));
                        ImU32 nCol = isSel ? IM_COL32(255, 255, 255, 255)
                                   : (isStart ? IM_COL32(95, 245, 130, 245)
                                   : (isEnd ? IM_COL32(255, 110, 95, 245) : IM_COL32(255, 225, 75, 235)));
                        dl->AddCircleFilled(sNode, isSel ? 5.5f : 4.0f, nCol);
                    }
                    uint64_t u2 = tng_detail::ParseUidVal(tb->GetProp("LinkedToUID2"));
                    int nb2 = objs.FindThingIndexByUID(u2);
                    if (nb2 >= 0) {
                        uint64_t ek = (static_cast<uint64_t>((std::min)(i, nb2)) << 32) | static_cast<uint32_t>((std::max)(i, nb2));
                        if (drawnTrackEdges.insert(ek).second) {
                            drawArrow(i, nb2, IM_COL32(255, 225, 75, 230), isSel ? r.scriptName.c_str() : "", isSel ? 3.0f : 2.0f);
                        }
                    }
                    uint64_t u1 = tng_detail::ParseUidVal(tb->GetProp("LinkedToUID1"));
                    int nb1 = objs.FindThingIndexByUID(u1);
                    if (nb1 >= 0) {
                        uint64_t ek = (static_cast<uint64_t>((std::min)(i, nb1)) << 32) | static_cast<uint32_t>((std::max)(i, nb1));
                        if (drawnTrackEdges.insert(ek).second) {
                            drawArrow(nb1, i, IM_COL32(255, 225, 75, 230), "", 2.0f);
                        }
                    }
                }
            }

            if (!drawThingLinks) continue;

            if (const auto* c = r.FindCtc("CTCOwnedEntity")) {
                int t = objs.FindThingIndexByUID(tng_detail::ParseUidVal(c->GetProp("OwnerUID")));
                if (t >= 0) drawArrow(i, t, IM_COL32(245, 200, 75, 240), "Owner");
            }
            if (const auto* c = r.FindCtc("CTCVillageMember")) {
                int v = objs.FindThingIndexByUID(tng_detail::ParseUidVal(c->GetProp("VillageUID")));
                if (v >= 0) drawArrow(i, v, IM_COL32(85, 230, 125, 230), "Village");
                int l = objs.FindThingIndexByUID(tng_detail::ParseUidVal(c->GetProp("LivesInUID")));
                if (l >= 0) drawArrow(i, l, IM_COL32(75, 215, 245, 235), "LivesIn");
                int w = objs.FindThingIndexByUID(tng_detail::ParseUidVal(c->GetProp("WorksInUID")));
                if (w >= 0) drawArrow(i, w, IM_COL32(95, 165, 255, 235), "WorksIn");
            }
            if (const auto* c = r.FindCtc("CTCWife")) {
                int s = objs.FindThingIndexByUID(tng_detail::ParseUidVal(c->GetProp("SpouseUID")));
                if (s >= 0) drawArrow(i, s, IM_COL32(255, 130, 195, 240), "Spouse");
            }
            if (const auto* c = r.FindCtc("CTCActivationTrigger")) {
                int t = objs.FindThingIndexByUID(tng_detail::ParseUidVal(c->GetProp("ReceptorUID")));
                if (t >= 0) drawArrow(i, t, IM_COL32(255, 160, 55, 245), "Trigger");
            }
            if (const auto* c = r.FindCtc("CTCDRegionExit")) {
                int e = objs.FindThingIndexByUID(tng_detail::ParseUidVal(c->GetProp("EntranceConnectedToUID")));
                if (e >= 0) drawArrow(i, e, IM_COL32(215, 110, 255, 245), "Exit->Entrance");
            }
            if (const auto* c = r.FindCtc("CTCActionUseScriptedHook")) {
                int e = objs.FindThingIndexByUID(tng_detail::ParseUidVal(c->GetProp("EntranceConnectedToUID")));
                if (e >= 0) drawArrow(i, e, IM_COL32(110, 235, 255, 245), "Teleport->Entrance");
            }
            uint64_t pUid = tng_detail::ParseUidVal(r.GetExtraProp("ParentUID"));
            if (pUid != 0) {
                int p = objs.FindThingIndexByUID(pUid);
                if (p >= 0) drawArrow(i, p, IM_COL32(185, 155, 255, 240), "Parent");
            }
        }

        // Highlight incoming links pointing TO attachSourceIdx/selectedIdx ONLY while in linking mode
        int linkFocusIdx = isAttaching ? attachSourceIdx : -1;
        if (linkFocusIdx >= 0 && linkFocusIdx < static_cast<int>(recs.size())) {
            uint64_t selUid = recs[linkFocusIdx].uid;
            if (selUid != 0) {
                for (int i = 0; i < static_cast<int>(recs.size()); ++i) {
                    if (i == linkFocusIdx) continue;
                    const auto& r = recs[i];
                    if (const auto* c = r.FindCtc("CTCOwnedEntity")) {
                        if (tng_detail::ParseUidVal(c->GetProp("OwnerUID")) == selUid)
                            drawArrow(i, linkFocusIdx, IM_COL32(245, 200, 75, 210), "");
                    }
                    if (const auto* c = r.FindCtc("CTCVillageMember")) {
                        if (tng_detail::ParseUidVal(c->GetProp("VillageUID")) == selUid)
                            drawArrow(i, linkFocusIdx, IM_COL32(85, 230, 125, 185), "");
                        if (tng_detail::ParseUidVal(c->GetProp("LivesInUID")) == selUid)
                            drawArrow(i, linkFocusIdx, IM_COL32(75, 215, 245, 210), "");
                        if (tng_detail::ParseUidVal(c->GetProp("WorksInUID")) == selUid)
                            drawArrow(i, linkFocusIdx, IM_COL32(95, 165, 255, 210), "");
                    }
                    if (const auto* c = r.FindCtc("CTCDRegionExit")) {
                        if (tng_detail::ParseUidVal(c->GetProp("EntranceConnectedToUID")) == selUid)
                            drawArrow(i, linkFocusIdx, IM_COL32(215, 110, 255, 230), "Exit");
                    }
                    if (tng_detail::ParseUidVal(r.GetExtraProp("ParentUID")) == selUid) {
                        drawArrow(i, linkFocusIdx, IM_COL32(185, 155, 255, 215), "");
                    }
                }
            }
        }

        // --- CAMERA POINT 3D VISUALIZATION & CINEMATIC PREVIEW OVERLAY ---
        if (camPreviewActive && camPreviewThingIdx >= 0 && camPreviewThingIdx < static_cast<int>(recs.size())) {
            const auto& crec = recs[camPreviewThingIdx];
            // Subtle cinematic viewfinder brackets
            ImU32 frameCol = IM_COL32(242, 200, 90, 200);
            float pad = 16.0f, arm = 26.0f;
            float x0 = canvasPos.x + pad, y0 = canvasPos.y + pad;
            float x1 = canvasPos.x + canvasSize.x - pad, y1 = canvasPos.y + canvasSize.y - pad;
            dl->AddLine(ImVec2(x0, y0), ImVec2(x0 + arm, y0), frameCol, 2.0f);
            dl->AddLine(ImVec2(x0, y0), ImVec2(x0, y0 + arm), frameCol, 2.0f);
            dl->AddLine(ImVec2(x1, y0), ImVec2(x1 - arm, y0), frameCol, 2.0f);
            dl->AddLine(ImVec2(x1, y0), ImVec2(x1, y0 + arm), frameCol, 2.0f);
            dl->AddLine(ImVec2(x0, y1), ImVec2(x0 + arm, y1), frameCol, 2.0f);
            dl->AddLine(ImVec2(x0, y1), ImVec2(x0, y1 - arm), frameCol, 2.0f);
            dl->AddLine(ImVec2(x1, y1), ImVec2(x1 - arm, y1), frameCol, 2.0f);
            dl->AddLine(ImVec2(x1, y1), ImVec2(x1, y1 - arm), frameCol, 2.0f);

            char banner[256];
            const char* cname = (!crec.scriptName.empty() && crec.scriptName != "NULL") ? crec.scriptName.c_str() : crec.defType.c_str();
            snprintf(banner, sizeof(banner), "CAMERA PREVIEW: %s  (FOV %.0f deg)  |  Press ESC to Exit", cname, renderer.camFovDeg);
            ImVec2 bsz = ImGui::CalcTextSize(banner);
            ImVec2 bMin(canvasPos.x + (canvasSize.x - bsz.x) * 0.5f - 12.0f, canvasPos.y + 12.0f);
            ImVec2 bMax(bMin.x + bsz.x + 24.0f, bMin.y + bsz.y + 10.0f);
            dl->AddRectFilled(bMin, bMax, IM_COL32(18, 22, 30, 225), 6.0f);
            dl->AddRect(bMin, bMax, IM_COL32(242, 200, 90, 220), 6.0f, 0, 1.5f);
            dl->AddText(ImVec2(bMin.x + 12.0f, bMin.y + 5.0f), IM_COL32(250, 220, 120, 255), banner);
        }
        else if (selectedIdx >= 0 && selectedIdx < static_cast<int>(recs.size()) && HasCameraPointCtc(recs[selectedIdx])) {
            const auto& crec = recs[selectedIdx];
            auto drawFrustum = [&](const DirectX::XMFLOAT3& originDX, const DirectX::XMFLOAT3& dirDX, float len, ImU32 col, const char* label) {
                DirectX::XMFLOAT3 f = NormalizeVec3(dirDX, { 0.0f, 0.0f, 1.0f });
                DirectX::XMFLOAT3 upRef = (std::fabs(f.y) > 0.95f) ? DirectX::XMFLOAT3{ 1.0f, 0.0f, 0.0f } : DirectX::XMFLOAT3{ 0.0f, 1.0f, 0.0f };
                // right = normalize(cross(upRef, f))
                DirectX::XMFLOAT3 r = NormalizeVec3({
                    upRef.y * f.z - upRef.z * f.y,
                    upRef.z * f.x - upRef.x * f.z,
                    upRef.x * f.y - upRef.y * f.x
                }, { 1.0f, 0.0f, 0.0f });
                DirectX::XMFLOAT3 u = {
                    f.y * r.z - f.z * r.y,
                    f.z * r.x - f.x * r.z,
                    f.x * r.y - f.y * r.x
                };
                float hw = len * 0.45f, hh = len * 0.30f;
                DirectX::XMFLOAT3 c = { originDX.x + f.x * len, originDX.y + f.y * len, originDX.z + f.z * len };
                DirectX::XMFLOAT3 corners[4] = {
                    { c.x - r.x * hw + u.x * hh, c.y - r.y * hw + u.y * hh, c.z - r.z * hw + u.z * hh },
                    { c.x + r.x * hw + u.x * hh, c.y + r.y * hw + u.y * hh, c.z + r.z * hw + u.z * hh },
                    { c.x + r.x * hw - u.x * hh, c.y + r.y * hw - u.y * hh, c.z + r.z * hw - u.z * hh },
                    { c.x - r.x * hw - u.x * hh, c.y - r.y * hw - u.y * hh, c.z - r.z * hw - u.z * hh }
                };
                ImVec2 sO, sC[4];
                bool okO = renderer.ProjectWorldToScreen(originDX, canvasPos.x, canvasPos.y, canvasSize.x, canvasSize.y, sO.x, sO.y);
                bool okC[4];
                for (int k = 0; k < 4; ++k) okC[k] = renderer.ProjectWorldToScreen(corners[k], canvasPos.x, canvasPos.y, canvasSize.x, canvasSize.y, sC[k].x, sC[k].y);
                if (okO) {
                    dl->AddCircleFilled(sO, 5.0f, col);
                    if (label && label[0]) {
                        dl->AddText(ImVec2(sO.x + 8.0f, sO.y - 8.0f), IM_COL32(10, 12, 16, 220), label);
                        dl->AddText(ImVec2(sO.x + 7.0f, sO.y - 9.0f), col, label);
                    }
                    for (int k = 0; k < 4; ++k) {
                        if (okC[k]) dl->AddLine(sO, sC[k], col, 1.8f);
                    }
                }
                for (int k = 0; k < 4; ++k) {
                    int n = (k + 1) & 3;
                    if (okC[k] && okC[n]) dl->AddLine(sC[k], sC[n], col, 1.8f);
                }
            };

            const auto& thingWorldDX = ths[selectedIdx].worldPos;
            if (const auto* fp = crec.FindCtc("CTCCameraPointFixedPoint")) {
                DirectX::XMFLOAT3 pDX, dDX; float fov, roll, dur;
                if (EvaluateCameraPointPose(crec, thingWorldDX, 0.0f, pDX, dDX, fov, roll, dur)) {
                    drawFrustum(pDX, dDX, 3.0f, IM_COL32(250, 210, 85, 245), "Fixed Cam");
                }
            }
            else if (const auto* sc = crec.FindCtc("CTCCameraPointScripted")) {
                DirectX::XMFLOAT3 pStart, dStart, pEnd, dEnd; float fov, roll, dur;
                EvaluateCameraPointPose(crec, thingWorldDX, 0.0f, pStart, dStart, fov, roll, dur);
                EvaluateCameraPointPose(crec, thingWorldDX, dur > 0.01f ? dur : 1.0f, pEnd, dEnd, fov, roll, dur);
                drawFrustum(pStart, dStart, 2.5f, IM_COL32(95, 240, 140, 245), "Start");
                if (dur > 0.01f) {
                    drawFrustum(pEnd, dEnd, 2.5f, IM_COL32(255, 165, 75, 245), "End");
                    ImVec2 s0, s1;
                    if (renderer.ProjectWorldToScreen(pStart, canvasPos.x, canvasPos.y, canvasSize.x, canvasSize.y, s0.x, s0.y) &&
                        renderer.ProjectWorldToScreen(pEnd, canvasPos.x, canvasPos.y, canvasSize.x, canvasSize.y, s1.x, s1.y)) {
                        dl->AddLine(s0, s1, IM_COL32(245, 210, 90, 220), 2.2f);
                    }
                }
            }
            else if (const auto* sp = crec.FindCtc("CTCCameraPointScriptedSpline")) {
                auto keys = LoadSplineKeys(*sp);
                float totalDur = ComputeSplineTotalDuration(keys);
                // Smooth Catmull-Rom curve
                if (keys.size() >= 2 && totalDur > 0.01f) {
                    const int steps = static_cast<int>(keys.size()) * 16;
                    ImVec2 prevS;
                    bool prevOk = false;
                    for (int s = 0; s <= steps; ++s) {
                        float t = (static_cast<float>(s) / static_cast<float>(steps)) * totalDur;
                        DirectX::XMFLOAT3 pDX, dDX; float fov, roll;
                        if (EvalSplineAtTime(thingWorldDX, keys, t, pDX, dDX, fov, roll)) {
                            ImVec2 curS;
                            bool ok = renderer.ProjectWorldToScreen(pDX, canvasPos.x, canvasPos.y, canvasSize.x, canvasSize.y, curS.x, curS.y);
                            if (ok && prevOk) dl->AddLine(prevS, curS, IM_COL32(245, 200, 65, 235), 2.6f);
                            prevS = curS;
                            prevOk = ok;
                        }
                    }
                }
                // Keyframe frustums + ground drop lines
                for (int ki = 0; ki < static_cast<int>(keys.size()); ++ki) {
                    DirectX::XMFLOAT3 pDX = RelFableToWorldDX(thingWorldDX, keys[ki].relPosFable);
                    DirectX::XMFLOAT3 dDX = NormalizeVec3(FableToDX(keys[ki].lookDirFable));
                    bool isKeySel = (ki == selectedSplineKeyIdx);
                    ImU32 kCol = isKeySel ? IM_COL32(255, 85, 85, 255) : IM_COL32(85, 215, 255, 230);
                    char klbl[16];
                    snprintf(klbl, sizeof(klbl), "#%d", ki);
                    drawFrustum(pDX, dDX, isKeySel ? 2.4f : 1.7f, kCol, klbl);
                    float gy = 0.0f;
                    if (renderer.SampleTerrainHeight(pDX.x, pDX.z, gy)) {
                        ImVec2 sTop, sBot;
                        if (renderer.ProjectWorldToScreen(pDX, canvasPos.x, canvasPos.y, canvasSize.x, canvasSize.y, sTop.x, sTop.y) &&
                            renderer.ProjectWorldToScreen({ pDX.x, gy, pDX.z }, canvasPos.x, canvasPos.y, canvasSize.x, canvasSize.y, sBot.x, sBot.y)) {
                            dl->AddLine(sTop, sBot, IM_COL32(180, 185, 200, 110), 1.0f);
                        }
                    }
                }
            }
        }
    }
};

} // namespace WorldEditor
