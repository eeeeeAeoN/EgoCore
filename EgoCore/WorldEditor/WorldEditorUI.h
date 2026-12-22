#pragma once
#include "WldParser.h"
#include "TerrainAssets.h"
#include "EnvironmentSystem.h"
#include "SkyRenderer.h"
#include "LandscapeRenderer.h"
#include "GizmoController.h"
#include "HeightmapEditor.h"
#include "EngineThemeEditor.h"
#include "WaterEditor.h"
#include "SurveyEditor.h"
#include "ThingEditor.h"
#include "LightingModeUI.h"
#include "FloraBuilderUI.h"
#include "CutsceneModeUI.h"
#include "../Utilities/ConfigBackend.h"
#include "../Utilities/FileDialogs.h"
#include "../Meshes/MeshRenderer.h"
#include "egostb/stb_compiler.hpp"
#include "imgui.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

extern int g_VSyncInterval;
extern ImTextureID g_SaveTexture;
extern ImTextureID g_DeleteTexture;
extern ImTextureID g_CopyTexture;
extern ImTextureID g_LoopTexture;
extern ImFont* g_TitleFont;
extern ImTextureID g_AddTexture;
extern ImTextureID g_ResizeTexture;
extern ImTextureID g_CompileTexture;
extern ImTextureID g_SettingsTexture;
extern ImTextureID g_WorldModeTexture;
extern ImTextureID g_HeightModeTexture;
extern ImTextureID g_WaterModeTexture;
extern ImTextureID g_EngineThemeModeTexture;
extern ImTextureID g_SurveyModeTexture;
extern ImTextureID g_ThingModeTexture;
extern ImTextureID g_LightingModeTexture;
extern ImTextureID g_FloraModeTexture;
extern ImTextureID g_CutsceneModeTexture;
extern ImTextureID g_LoadTexture;
extern ImTextureID g_UnloadTexture;
extern ImTextureID g_UndoTexture;
extern ImTextureID g_RedoTexture;

namespace WorldEditor {

// Vanilla limits (edit_world.cpp: CEditWorldMap(area 0,0,8192,8192, granularity 1<<5);
// edit_input_process_map_placement.cpp: new map drag <= 512; map.cpp: WorldSize <= 512)
constexpr int kWorldMapSize = 8192;   // world is 8192 x 8192 m
constexpr int kMapGranularity = 32;   // maps snap to a 32 m grid (256 x 256 cells)
constexpr int kMaxMapSize = 512;      // one map: at most 512 x 512 m

enum class EViewMode {
    World2D,
    Landscape3D
};

enum class EEditorMode {
    World = 0,
    Height = 1,
    Water = 2,
    EngineTheme = 3,
    Survey = 4,
    Thing = 5,
    Lighting = 6,
    Cutscene = 7
};

enum class EMap2DTool {
    None = 0,
    MoveMap = 1,
    DuplicateMap = 2,
    ResizeMap = 3,
    PickRegionContains = 4,
    PickRegionSees = 5
};

struct WorldEditorState {
    WldWorld world;
    TerrainAssets assets;
    EnvironmentSystem envSys;
    SkyRenderer skyRenderer;
    LandscapeRenderer renderer3D;
    GizmoController gizmo;
    HeightmapEditor heightEditor;
    EngineThemeEditor themeEditor;
    WaterEditor waterEditor;
    SurveyEditor surveyEditor;
    ThingEditor thingEditor;
    LightingModeUIState lightingUI;
    LandscapeRenderer floraPreviewRenderer;
    FloraBuilderState floraBuilder;
    CutsceneLibrary cutsceneLib;
    CutscenePlayer cutscenePlayer;
    CutsceneModeUIState cutsceneUI;
    float cutsceneLeftWidth = 540.0f;
    bool onlyShowActiveSeesMaps = false;
    bool showOnScreenTooltips = true;
    // Measure Distance Tool (#7)
    bool measureToolActive = false;
    bool measureHasA = false;
    bool measureHasB = false;
    DirectX::XMFLOAT3 measureA = {};
    DirectX::XMFLOAT3 measureB = {};
    ImVec2 measure2DA = {};
    ImVec2 measure2DB = {};
    std::string heightSaveStatus;
    std::string themeReplaceStatus;
    EEditorMode activeMode = EEditorMode::World;
    std::string lastError;
    std::vector<std::string> discoveredWlds;
    bool initialized = false;

    EViewMode viewMode = EViewMode::World2D;

    // Environment & Sky controls
    int envThemeIdx = 0;
    bool manualEnvOverride = false;
    bool regionSpotlightShadowMode = false;
    float timeOfDay = 12.0f;
    float timeOfDaySpeed = 0.125f; // 4x slower default (0.125 hr/s)
    bool animateTime = false;
    bool showSkybox = true;
    float editorFovDeg = 45.0f;
    int suppressViewportPickFrames = 0;

    // 2D camera (world units)
    // (world limits live at namespace scope: kWorldMapSize / kMapGranularity / kMaxMapSize)
    float camX = 0.0f;
    float camY = 0.0f;
    float zoom = 0.15f; // pixels per world unit
    bool needsFit = true;

    // Selection & hover
    int selectedMapIdx = -1;
    std::unordered_set<int> selectedMapIndices;
    int selectedRegionIdx = -1;
    int hoveredMapIdx = -1;
    bool isBoxSelectingMaps = false;
    ImVec2 boxSelectStartScreen = {};
    ImVec2 boxSelectEndScreen = {};
    std::string batchTransformStatus;

    // Remember last 3D load so changing shading mode can rebuild vertex colors
    bool loaded3DWasRegion = false;
    int loaded3DIndex = -1;
    std::string loaded3DStandaloneLev;

    // Multi-map Lock-to-Edit session (swaps .stb backdrop slots for live .lev + .tng)
    std::vector<int> loadedEditMapIndices;
    std::unordered_set<int> loadedEditMapSet;
    bool keepSeesMapsAsStb = true;
    int hoveredStbMapIdx = -1;
    bool pendingAddToSession = false;
    bool pendingFrameCamera = true;

    // 2D Display options (vanilla 2-color Proximity TRUE/FALSE, optional 2D Relief)
    bool showGrid = true;
    bool showLabels = true;
    bool showSeesLinks = true;
    bool showRegionOutlines = true;
    int colorMode = 0; // 0 = Vanilla (LoadedOnPlayerProximity TRUE/FALSE), 1 = 2D Relief
    int gridStep = 256;

    // Toggleable & resizable side panels (persisted in g_AppConfig)
    bool showLeftPanel = false;
    bool showRightPanel = false;
    float leftPanelWidth = 295.0f;
    float rightPanelWidth = 315.0f;
    bool showCompass = true;
    bool showFpsCounter = true;
    float mapCreateHintTimer = 0.0f;
    int activeWorldLeftTab = 0; // 0 = Regions, 1 = Maps

    // Bank-Editor-style Gold Modals (Graphics Settings & Keybindings)
    bool openGraphicsSettingsModal = false;
    bool openKeybindingsModal = false;
    ShortcutKey* listeningForRebind = nullptr;

    // Copy modal options
    bool openCopyModal = false;
    int copyTargetMapIdx = -1;
    bool copyThings = true;
    bool copyHeightmap = true;
    bool copyPlaceRelatively = true;
    float copyRelativeBottom = 0.0f;
    float copyHeightOffset = 0.0f; // Vertical offset applied to copied map terrain + things (#2)
    bool copyThemes = true;

    // Smooth environment crossfade state (#9)
    EvaluatedEnvironment blendedEnv = {};
    EvaluatedEnvironment envFadeStart = {};
    bool hasBlendedEnv = false;
    int lastEnvTargetIdx = -1;
    float envFadeTimer = 0.0f;
    float envFadeDuration = 0.0f;

    // Last-frame 3D viewport hover state for pre-render zero-lag camera update (#14)
    bool was3DViewportHovered = false;

    // Transform modal state (Resize / Rotate / Flip)
    bool openTransformModal = false;
    int transformTargetMapIdx = -1;
    std::string transformStatus;

    // Confirmation modals (Delete & Unload with unsaved changes)
    bool openDeleteConfirmModal = false;
    bool deleteConfirmIsRegion = false;
    int deleteConfirmIdx = -1;

    bool openUnloadConfirmModal = false;
    bool unloadConfirmIsRegion = false;
    int unloadConfirmIdx = -1;

    // Map rename edit buffer
    int renameEditingMapIdx = -1;
    char renameMapBuf[128] = {};
    std::string renameError;

    // Right Inspector focus: Map properties OR Region properties
    enum class EInspectorMode { None, Map, Region };
    EInspectorMode inspectorMode = EInspectorMode::None;

    // 2D map square right-click context menu state
    int contextMenuMapIdx = -1;
    bool open2DMapContextMenu = false;
    ImVec2 rmbDownPos = ImVec2(0, 0);

    // Unused legacy fields kept minimal
    int openRegionTabIdx = -1;
    bool focusRegionTabNextFrame = false;

    // World Mode: Undo/Redo & Smart Dirty Tracking
    std::vector<WldWorld> worldUndoStack;
    std::vector<WldWorld> worldRedoStack;
    bool wldDirty = false;
    bool stbRecompileNeeded = false;
    std::string smartSaveStatus;

    // Async STB Recompilation state (Incremental Patch vs Full World Recompile)
    std::atomic<bool> stbCompiling{ false };
    std::atomic<bool> stbCancelRequested{ false };
    std::atomic<float> stbProgress{ 0.0f };
    std::mutex stbStatusMutex;
    std::string stbProgressText;
    std::string stbModeLabel;
    std::string stbSavePrefix;
    std::chrono::steady_clock::time_point stbCompileStart;
    std::thread stbWorkerThread;
    bool stbCompileFinishedPending = false;
    egostb::CompileResult stbLastResult;

    // 2D Direct Drag-to-Create & Move/Duplicate Ghost Tool state
    bool isDraggingNewMap = false;
    int dragStartX = 0;
    int dragStartY = 0;
    int dragEndX = 0;
    int dragEndY = 0;
    EMap2DTool map2DTool = EMap2DTool::None;
    int map2DToolTargetIdx = -1;

    // 2D Edge-Drag Resize state (#3)
    int resizingEdgeMapIdx = -1;
    int resizingEdgeMask = 0; // bit 0=W, 1=E, 2=S, 3=N
    int resizePreviewX0 = 0;
    int resizePreviewY0 = 0;
    int resizePreviewX1 = 0;
    int resizePreviewY1 = 0;

    // Search filters for Region Properties & Engine Theme pickers
    char regionDefFilter[128] = "";
    char addMapFilter[128] = "";
    char paintThemeFilter[128] = "";
    char replaceThemeFilter[128] = "";
    char surveyAtmosFilter[128] = "";
    char surveySoundFilter[128] = "";
    char thingListFilter[128] = "";
    int sceneCatFilterIdx = 0;    // 0=ALL, 1=Object, 2=AICreature, 3=Building, 4=Marker, 5=Village, 6=Holy Site, 7=Thing
    int sceneScriptFilterIdx = 0; // 0=All, 1=Has ScriptName, 2=NULL / No ScriptName

    // Standalone 3D Thing Mesh Preview window (double-click in Things tab #9)
    bool showThingMeshPreview = false;
    std::string previewThingDefName;
    std::string previewThingMeshName;
    std::string previewThingError;
    bool previewThingWireframe = false;
    MeshRenderer thingPreviewRenderer;

    // Missing-def pre-flight warning modal state
    enum class EPendingLoadKind { None, SingleMap, Region, StandaloneLev };
    EPendingLoadKind pendingLoadKind = EPendingLoadKind::None;
    int pendingLoadIndex = -1;
    bool pendingSwitchTo3D = true;
    std::string pendingStandaloneLev;
    std::vector<std::string> pendingMissingThemes;
    std::vector<std::string> pendingMissingDefs;
    bool openMissingDefsModal = false;

    // Sidebar filter
    char searchBuf[128] = "";
};

inline WorldEditorState g_State;

inline ImU32 GetRegionColor(int regionIndex, int alpha = 150) {
    if (regionIndex < 0) return IM_COL32(110, 110, 120, alpha);
    float h = std::fmod(regionIndex * 0.61803398875f, 1.0f);
    float s = 0.55f;
    float v = 0.72f;
    float r = 0, g = 0, b = 0;
    ImGui::ColorConvertHSVtoRGB(h, s, v, r, g, b);
    return IM_COL32(static_cast<int>(r * 255.0f), static_cast<int>(g * 255.0f), static_cast<int>(b * 255.0f), alpha);
}

inline void DiscoverWorldFiles() {
    g_State.discoveredWlds.clear();
    if (g_AppConfig.GameRootPath.empty()) return;

    fs::path levelsDir = fs::path(g_AppConfig.GameRootPath) / "Data" / "Levels";
    if (!fs::exists(levelsDir) || !fs::is_directory(levelsDir)) return;

    std::error_code ec;
    for (const auto& entry : fs::directory_iterator(levelsDir, ec)) {
        if (entry.is_regular_file()) {
            std::string ext = detail::ToLowerCopy(entry.path().extension().string());
            if (ext == ".wld") {
                g_State.discoveredWlds.push_back(entry.path().string());
            }
        }
    }
    std::sort(g_State.discoveredWlds.begin(), g_State.discoveredWlds.end());
}

inline void OpenWorldFile(const std::string& path) {
    g_State.selectedMapIdx = -1;
    g_State.selectedRegionIdx = -1;
    g_State.hoveredMapIdx = -1;
    g_State.hoveredStbMapIdx = -1;
    g_State.openRegionTabIdx = -1;
    g_State.map2DTool = EMap2DTool::None;
    g_State.map2DToolTargetIdx = -1;
    g_State.resizingEdgeMapIdx = -1;
    g_State.resizingEdgeMask = 0;
    g_State.manualEnvOverride = false;
    g_State.worldUndoStack.clear();
    g_State.worldRedoStack.clear();
    g_State.themeEditor.ClearHistory();
    g_State.waterEditor.ClearHistory();
    g_State.waterEditor.ClearRiverPath();
    g_State.surveyEditor.ClearHistory();
    g_State.thingEditor.ClearHistory();
    g_State.themeReplaceStatus.clear();
    g_State.wldDirty = false;
    g_State.stbRecompileNeeded = false;
    g_State.smartSaveStatus.clear();
    g_State.loadedEditMapIndices.clear();
    g_State.loadedEditMapSet.clear();
    g_State.loaded3DStandaloneLev.clear();
    g_State.renderer3D.ClearChunks();
    if (LoadWldFile(path, g_State.world, g_State.lastError)) {
        g_State.needsFit = true;
        g_State.renderer3D.OpenStbForWld(path, g_State.world);
        if (g_State.renderer3D.HasStbWorld()) {
            g_State.renderer3D.FrameBounds();
        }
    }
    else {
        g_State.renderer3D.CloseStb();
    }
}

inline bool CreateNewWorldFile(const std::string& rawSavePath, std::string& outErr) {
    if (rawSavePath.empty()) return false;
    fs::path wldPath(rawSavePath);
    if (detail::ToLowerCopy(wldPath.extension().string()) != ".wld") {
        wldPath.replace_extension(".wld");
    }

    std::error_code ec;
    if (wldPath.has_parent_path()) {
        fs::create_directories(wldPath.parent_path(), ec);
        if (ec) {
            outErr = "Failed to create directory: " + ec.message();
            return false;
        }
    }

    // Create companion level subfolder (e.g. Data\Levels\<WorldName>\)
    fs::path worldSubDir = wldPath.parent_path() / wldPath.stem();
    fs::create_directories(worldSubDir, ec);

    // Write valid empty .wld file
    WldWorld newWorld;
    newWorld.filePath = wldPath.string();
    newWorld.levelsBaseDir = wldPath.parent_path().string();
    newWorld.mapUIDCount = 1;
    newWorld.thingManagerUIDCount = 1;
    newWorld.loaded = true;
    if (!SaveWldFile(newWorld, outErr)) {
        return false;
    }

    // Automatically create companion .gtg (Global Things) file next to .wld
    fs::path gtgPath = wldPath;
    gtgPath.replace_extension(".gtg");
    {
        std::ofstream gtgOut(gtgPath, std::ios::binary | std::ios::trunc);
        if (!gtgOut.is_open()) {
            outErr = "Created .wld, but failed to create .gtg: " + gtgPath.string();
            return false;
        }
    }

    DiscoverWorldFiles();
    OpenWorldFile(wldPath.string());
    g_State.viewMode = EViewMode::World2D;
    g_State.activeMode = EEditorMode::World;
    g_State.camX = static_cast<float>(kWorldMapSize) * 0.5f;
    g_State.camY = static_cast<float>(kWorldMapSize) * 0.5f;
    g_State.zoom = 0.12f;
    g_State.needsFit = false;
    g_State.smartSaveStatus = "Created new world: " + wldPath.filename().string() + " (+ " + gtgPath.filename().string() + ")";
    return true;
}

inline void ApplyEnvironmentThemeForRegionIndex(int regIdx) {
    if (regIdx >= 0 && regIdx < static_cast<int>(g_State.world.regions.size())) {
        const std::string& rdef = g_State.world.regions[regIdx].regionDef;
        g_State.envThemeIdx = g_State.envSys.FindThemeIndexForRegionDef(rdef);
        g_State.regionSpotlightShadowMode = g_State.envSys.GetSpotlightShadowModeForRegionDef(rdef);
    }
    else {
        g_State.envThemeIdx = g_State.envSys.FindThemeIndexForRegionDef("");
        g_State.regionSpotlightShadowMode = false;
    }
    if (g_State.envThemeIdx < 0) g_State.envThemeIdx = 0;
}

// Rule #4: Revert to ENVIRONMENT_THEME1 when outside any region's coordinates or when no region/map is loaded
inline void UpdateAutoEnvironmentTheme() {
    const bool inCutscene = (g_State.activeMode == EEditorMode::Cutscene && g_State.cutscenePlayer.IsActive());
    if (g_State.manualEnvOverride && !inCutscene) return;
    if (g_State.loadedEditMapIndices.empty() && g_State.loaded3DStandaloneLev.empty()) {
        ApplyEnvironmentThemeForRegionIndex(-1);
        return;
    }
    float cx = g_State.renderer3D.camPos.x;
    float cy = g_State.renderer3D.camPos.z;
    int foundReg = -1;
    if (g_State.world.loaded) {
        for (const auto& m : g_State.world.maps) {
            if (cx >= static_cast<float>(m.mapX) && cx <= static_cast<float>(m.mapX + m.sizeX) &&
                cy >= static_cast<float>(m.mapY) && cy <= static_cast<float>(m.mapY + m.sizeY)) {
                if (m.regionIndex >= 0 && m.regionIndex < static_cast<int>(g_State.world.regions.size())) {
                    foundReg = m.regionIndex;
                    break;
                }
            }
        }
    }
    ApplyEnvironmentThemeForRegionIndex(foundReg);

    // Override with .lev painted per-tile AtmosTheme at camera position (caves, interiors, undertrees)
    for (const auto& chunk : g_State.renderer3D.GetChunks()) {
        if (!chunk.lev || chunk.lev->gameCells.empty() || chunk.lev->atmosThemePalette.empty()) continue;
        float sx = (std::fabs(chunk.stepX) > 1e-4f) ? chunk.stepX : 1.0f;
        float sz = (std::fabs(chunk.stepZ) > 1e-4f) ? chunk.stepZ : 1.0f;
        int lx = static_cast<int>(std::floor((cx - chunk.baseX) / sx));
        int lz = static_cast<int>(std::floor((cy - chunk.baseZ) / sz));
        if (lx >= 0 && lz >= 0 && lx < chunk.lev->width && lz < chunk.lev->height) {
            int gx = std::clamp(lx / 4, 0, (std::max)(0, chunk.lev->gameMapWidth - 1));
            int gz = std::clamp(lz / 4, 0, (std::max)(0, chunk.lev->gameMapHeight - 1));
            size_t gi = static_cast<size_t>(gz) * static_cast<size_t>(chunk.lev->gameMapWidth) + static_cast<size_t>(gx);
            if (gi < chunk.lev->gameCells.size()) {
                const auto& gc = chunk.lev->gameCells[gi];
                int w0 = gc.atmosBlends[0];
                int w1 = gc.atmosBlends[1];
                int w2 = (std::max)(0, 255 - w0 - w1);
                uint8_t dom = gc.atmosThemes[0];
                int bestW = w0;
                if (w1 > bestW) { bestW = w1; dom = gc.atmosThemes[1]; }
                if (w2 > bestW) { bestW = w2; dom = gc.atmosThemes[2]; }
                if (bestW > 0 && dom < chunk.lev->atmosThemePalette.size()) {
                    const std::string& themeName = chunk.lev->atmosThemePalette[dom].name;
                    if (!themeName.empty()) {
                        int idx = g_State.envSys.FindThemeIndexExact(themeName);
                        if (idx >= 0) {
                            g_State.envThemeIdx = idx;
                        }
                    }
                }
            }
            break;
        }
    }
}

inline void ValidateMapsForMissingDefs(
    const std::vector<const WldMapEntry*>& ptrs,
    std::vector<std::string>& outMissingThemes,
    std::vector<std::string>& outMissingDefs)
{
    outMissingThemes.clear();
    outMissingDefs.clear();
    std::unordered_set<std::string> seenThemes;
    std::unordered_set<std::string> seenDefs;

    auto& tm = egostb::ThemeManager::instance();
    const auto& objDefs = g_State.assets.objectDefs;

    for (const auto* m : ptrs) {
        if (!m) continue;
        if (m->levExistsOnDisk && !m->resolvedLevPath.empty() && g_State.assets.themesLoaded) {
            try {
                egostb::LevData lev = egostb::LevReader::loadFromFile(m->resolvedLevPath);
                for (const auto& slot : lev.themePalette) {
                    if (slot.used == 0 || slot.name.empty()) continue;
                    if (!tm.getTheme(slot.name)) {
                        if (seenThemes.insert(slot.name).second) {
                            outMissingThemes.push_back(slot.name);
                        }
                    }
                }
            }
            catch (...) {}
        }
        if (m->tngExistsOnDisk && !m->resolvedTngPath.empty() && objDefs.loaded) {
            std::ifstream f(m->resolvedTngPath);
            std::string line;
            while (std::getline(f, line)) {
                size_t cpos = line.find("//");
                if (cpos != std::string::npos) line.resize(cpos);
                size_t a = line.find_first_not_of(" \t\r\n");
                if (a == std::string::npos) continue;
                if (line.compare(a, 14, "DefinitionType") == 0) {
                    std::string rest = line.substr(a + 14);
                    size_t b = rest.find_first_not_of(" \t");
                    if (b == std::string::npos) continue;
                    rest = rest.substr(b);
                    size_t e = rest.find_last_not_of(" \t\r\n;");
                    if (e != std::string::npos) rest.resize(e + 1);
                    if (rest.size() >= 2 && rest.front() == '"' && rest.back() == '"') {
                        rest = rest.substr(1, rest.size() - 2);
                    }
                    if (!rest.empty() && !objDefs.Find(rest)) {
                        if (seenDefs.insert(rest).second) {
                            outMissingDefs.push_back(rest);
                        }
                    }
                }
            }
        }
    }
    std::sort(outMissingThemes.begin(), outMissingThemes.end());
    std::sort(outMissingDefs.begin(), outMissingDefs.end());
}

inline void FlyToMapIn3D(int mapIdx) {
    if (mapIdx < 0 || mapIdx >= static_cast<int>(g_State.world.maps.size())) return;
    const auto& m = g_State.world.maps[mapIdx];
    float minX = static_cast<float>(m.mapX);
    float minZ = static_cast<float>(m.mapY);
    float maxX = static_cast<float>(m.mapX + m.sizeX);
    float maxZ = static_cast<float>(m.mapY + m.sizeY);
    float minY = 0.0f, maxY = 60.0f;
    for (const auto& sm : g_State.renderer3D.GetStbWorld().GetMaps()) {
        if (sm.wldMapIndex == mapIdx) {
            minY = sm.bmin.y;
            maxY = sm.bmax.y;
            break;
        }
    }
    g_State.renderer3D.FrameBox(minX, minY, minZ, maxX, maxY, maxZ);
}

inline void RefreshStbVisibilityFilter() {
    if (!g_State.onlyShowActiveSeesMaps) {
        g_State.renderer3D.GetStbWorld().SetAllowedMapsFilter(false, {});
        return;
    }
    std::unordered_set<int> allowedSees;
    for (int mIdx : g_State.loadedEditMapSet) {
        if (mIdx < 0 || mIdx >= static_cast<int>(g_State.world.maps.size())) continue;
        int rIdx = g_State.world.maps[mIdx].regionIndex;
        if (rIdx >= 0 && rIdx < static_cast<int>(g_State.world.regions.size())) {
            for (int sIdx : g_State.world.regions[rIdx].seesMapIndices) {
                allowedSees.insert(sIdx);
            }
        }
    }
    g_State.renderer3D.GetStbWorld().SetAllowedMapsFilter(true, allowedSees);
}

inline void SyncEditSessionToRenderer(bool frameCamera) {
    g_State.gizmo.ClearSelection();
    g_State.heightEditor.ClearHistory();
    g_State.themeEditor.ClearHistory();
    g_State.waterEditor.ClearHistory();
    g_State.waterEditor.ClearRiverPath();
    g_State.surveyEditor.ClearHistory();
    g_State.thingEditor.ClearHistory();
    g_State.heightSaveStatus.clear();
    g_State.themeReplaceStatus.clear();

    if (g_State.loadedEditMapIndices.empty()) {
        g_State.renderer3D.ClearChunks();
        g_State.renderer3D.GetStbWorld().ClearSuppressedMaps();
        if (!g_State.manualEnvOverride) ApplyEnvironmentThemeForRegionIndex(-1);
        return;
    }

    g_State.assets.EnsureGameAssetsLoaded(g_AppConfig.GameRootPath);
    std::vector<const WldMapEntry*> ptrs;
    ptrs.reserve(g_State.loadedEditMapIndices.size());
    for (int idx : g_State.loadedEditMapIndices) {
        if (idx >= 0 && idx < static_cast<int>(g_State.world.maps.size())) {
            ptrs.push_back(&g_State.world.maps[idx]);
        }
    }
    if (ptrs.empty()) {
        g_State.renderer3D.ClearChunks();
        g_State.renderer3D.GetStbWorld().ClearSuppressedMaps();
        RefreshStbVisibilityFilter();
        return;
    }

    std::string label;
    if (ptrs.size() == 1) {
        label = ptrs[0]->shortName;
    }
    else {
        label = std::to_string(ptrs.size()) + " locked maps (" + ptrs[0]->shortName + ", ...)";
    }

    g_State.loaded3DStandaloneLev.clear();
    g_State.renderer3D.LoadMaps(ptrs, label, &g_State.assets, !frameCamera);
    g_State.renderer3D.GetStbWorld().SetSuppressedMaps(g_State.loadedEditMapSet, g_State.world);
    RefreshStbVisibilityFilter();
    g_State.cutsceneUI.validationDirty = true;
}

inline void UnloadEditMap(int mapIdx, bool forceDirty = false) {
    if (!g_State.loadedEditMapSet.count(mapIdx)) return;
    if (!forceDirty && mapIdx >= 0 && mapIdx < static_cast<int>(g_State.world.maps.size())) {
        const auto& m = g_State.world.maps[mapIdx];
        if (g_State.renderer3D.IsMapDirty(m.mapX, m.mapY)) return;
    }
    g_State.loadedEditMapSet.erase(mapIdx);
    g_State.loadedEditMapIndices.erase(
        std::remove(g_State.loadedEditMapIndices.begin(), g_State.loadedEditMapIndices.end(), mapIdx),
        g_State.loadedEditMapIndices.end());
    SyncEditSessionToRenderer(false);
}

inline void UnloadAllCleanEditMaps() {
    std::vector<int> remaining;
    std::unordered_set<int> remainingSet;
    for (int idx : g_State.loadedEditMapIndices) {
        if (idx >= 0 && idx < static_cast<int>(g_State.world.maps.size())) {
            const auto& m = g_State.world.maps[idx];
            if (g_State.renderer3D.IsMapDirty(m.mapX, m.mapY)) {
                remaining.push_back(idx);
                remainingSet.insert(idx);
            }
        }
    }
    if (remaining.size() == g_State.loadedEditMapIndices.size()) return;
    g_State.loadedEditMapIndices = std::move(remaining);
    g_State.loadedEditMapSet = std::move(remainingSet);
    SyncEditSessionToRenderer(false);
}

inline void ExecuteLoadMapIn3D(int mapIdx, bool switchTo3D, bool addToSession = false, bool frameCamera = true) {
    if (mapIdx < 0 || mapIdx >= static_cast<int>(g_State.world.maps.size())) return;
    g_State.assets.EnsureGameAssetsLoaded(g_AppConfig.GameRootPath);
    if (!addToSession) {
        // Retain any maps with unsaved in-memory changes so they are never silently lost
        std::vector<int> kept;
        std::unordered_set<int> keptSet;
        for (int idx : g_State.loadedEditMapIndices) {
            if (idx >= 0 && idx < static_cast<int>(g_State.world.maps.size())) {
                const auto& m = g_State.world.maps[idx];
                if (g_State.renderer3D.IsMapDirty(m.mapX, m.mapY)) {
                    kept.push_back(idx);
                    keptSet.insert(idx);
                }
            }
        }
        g_State.loadedEditMapIndices = std::move(kept);
        g_State.loadedEditMapSet = std::move(keptSet);
    }
    if (g_State.loadedEditMapSet.insert(mapIdx).second) {
        g_State.loadedEditMapIndices.push_back(mapIdx);
    }
    g_State.loaded3DWasRegion = false;
    g_State.loaded3DIndex = mapIdx;
    ApplyEnvironmentThemeForRegionIndex(g_State.world.maps[mapIdx].regionIndex);
    SyncEditSessionToRenderer(frameCamera);
    if (switchTo3D) g_State.viewMode = EViewMode::Landscape3D;
}

inline void LoadMapIn3D(int mapIdx, bool switchTo3D = true, bool skipValidation = false, bool addToSession = false, bool frameCamera = true) {
    if (mapIdx < 0 || mapIdx >= static_cast<int>(g_State.world.maps.size())) return;
    g_State.assets.EnsureGameAssetsLoaded(g_AppConfig.GameRootPath);
    if (!skipValidation) {
        std::vector<const WldMapEntry*> ptrs = { &g_State.world.maps[mapIdx] };
        ValidateMapsForMissingDefs(ptrs, g_State.pendingMissingThemes, g_State.pendingMissingDefs);
        if (!g_State.pendingMissingThemes.empty() || !g_State.pendingMissingDefs.empty()) {
            g_State.pendingLoadKind = WorldEditorState::EPendingLoadKind::SingleMap;
            g_State.pendingLoadIndex = mapIdx;
            g_State.pendingSwitchTo3D = switchTo3D;
            g_State.pendingAddToSession = addToSession;
            g_State.pendingFrameCamera = frameCamera;
            g_State.openMissingDefsModal = true;
            return;
        }
    }
    ExecuteLoadMapIn3D(mapIdx, switchTo3D, addToSession, frameCamera);
}

inline std::vector<int> CollectRegionMapIndices(const WldRegionEntry& reg, bool includeSees) {
    std::vector<int> out;
    std::unordered_set<int> added;
    auto pushIdx = [&](int idx) {
        if (idx >= 0 && idx < static_cast<int>(g_State.world.maps.size()) && added.insert(idx).second) {
            out.push_back(idx);
        }
    };
    for (int idx : reg.containsMapIndices) pushIdx(idx);
    if (includeSees) {
        for (int idx : reg.seesMapIndices) pushIdx(idx);
    }
    return out;
}

inline void ExecuteLoadRegionIn3D(int regIdx, bool switchTo3D, bool addToSession = false, bool frameCamera = true) {
    if (regIdx < 0 || regIdx >= static_cast<int>(g_State.world.regions.size())) return;
    g_State.assets.EnsureGameAssetsLoaded(g_AppConfig.GameRootPath);
    const auto& reg = g_State.world.regions[regIdx];
    bool includeSees = !g_State.keepSeesMapsAsStb;
    auto indices = CollectRegionMapIndices(reg, includeSees);
    if (!addToSession) {
        // Retain any maps with unsaved in-memory changes so they are never silently lost
        std::vector<int> kept;
        std::unordered_set<int> keptSet;
        for (int idx : g_State.loadedEditMapIndices) {
            if (idx >= 0 && idx < static_cast<int>(g_State.world.maps.size())) {
                const auto& m = g_State.world.maps[idx];
                if (g_State.renderer3D.IsMapDirty(m.mapX, m.mapY)) {
                    kept.push_back(idx);
                    keptSet.insert(idx);
                }
            }
        }
        g_State.loadedEditMapIndices = std::move(kept);
        g_State.loadedEditMapSet = std::move(keptSet);
    }
    for (int idx : indices) {
        if (g_State.loadedEditMapSet.insert(idx).second) {
            g_State.loadedEditMapIndices.push_back(idx);
        }
    }
    g_State.loaded3DWasRegion = true;
    g_State.loaded3DIndex = regIdx;
    ApplyEnvironmentThemeForRegionIndex(regIdx);
    SyncEditSessionToRenderer(frameCamera);
    if (switchTo3D) g_State.viewMode = EViewMode::Landscape3D;
}

inline void LoadRegionIn3D(int regIdx, bool switchTo3D = true, bool skipValidation = false, bool addToSession = false, bool frameCamera = true) {
    if (regIdx < 0 || regIdx >= static_cast<int>(g_State.world.regions.size())) return;
    g_State.assets.EnsureGameAssetsLoaded(g_AppConfig.GameRootPath);
    if (!skipValidation) {
        bool includeSees = !g_State.keepSeesMapsAsStb;
        auto indices = CollectRegionMapIndices(g_State.world.regions[regIdx], includeSees);
        std::vector<const WldMapEntry*> ptrs;
        for (int idx : indices) ptrs.push_back(&g_State.world.maps[idx]);
        ValidateMapsForMissingDefs(ptrs, g_State.pendingMissingThemes, g_State.pendingMissingDefs);
        if (!g_State.pendingMissingThemes.empty() || !g_State.pendingMissingDefs.empty()) {
            g_State.pendingLoadKind = WorldEditorState::EPendingLoadKind::Region;
            g_State.pendingLoadIndex = regIdx;
            g_State.pendingSwitchTo3D = switchTo3D;
            g_State.pendingAddToSession = addToSession;
            g_State.pendingFrameCamera = frameCamera;
            g_State.openMissingDefsModal = true;
            return;
        }
    }
    ExecuteLoadRegionIn3D(regIdx, switchTo3D, addToSession, frameCamera);
}

// Rule #6: Loading a map that belongs to a region loads the ENTIRE region (ContainsMap only)
inline void LoadMapOrParentRegion(int mapIdx, bool addToSession = true, bool switchTo3D = false, bool frameCamera = false) {
    if (mapIdx < 0 || mapIdx >= static_cast<int>(g_State.world.maps.size())) return;
    int regIdx = g_State.world.maps[mapIdx].regionIndex;
    if (regIdx >= 0 && regIdx < static_cast<int>(g_State.world.regions.size())) {
        LoadRegionIn3D(regIdx, switchTo3D, false, addToSession, frameCamera);
    }
    else {
        LoadMapIn3D(mapIdx, switchTo3D, false, addToSession, frameCamera);
    }
}

inline void UnloadMapOrParentRegion(int mapIdx, bool forceDirty = false) {
    if (mapIdx < 0 || mapIdx >= static_cast<int>(g_State.world.maps.size())) return;
    int regIdx = g_State.world.maps[mapIdx].regionIndex;
    if (regIdx >= 0 && regIdx < static_cast<int>(g_State.world.regions.size())) {
        auto copyIdx = g_State.world.regions[regIdx].containsMapIndices;
        for (int mi : copyIdx) UnloadEditMap(mi, forceDirty);
    }
    else {
        UnloadEditMap(mapIdx, forceDirty);
    }
}

inline WldMapEntry MakeStandaloneDummyEntry(const std::string& levPath) {
    WldMapEntry dummy;
    dummy.shortName = detail::ExtractShortName(levPath);
    dummy.levelName = levPath;
    dummy.resolvedLevPath = levPath;
    dummy.levExistsOnDisk = fs::exists(levPath);
    fs::path tngP = fs::path(levPath).replace_extension(".tng");
    if (fs::exists(tngP)) {
        dummy.resolvedTngPath = tngP.string();
        dummy.tngExistsOnDisk = true;
    }
    int sx = 256, sy = 256;
    if (detail::ReadLevDimensions(levPath, sx, sy)) {
        dummy.sizeX = sx;
        dummy.sizeY = sy;
        dummy.sizeFromLev = true;
    }
    return dummy;
}

inline void ExecuteLoadStandaloneLevIn3D(const std::string& levPath) {
    g_State.assets.EnsureGameAssetsLoaded(g_AppConfig.GameRootPath);
    g_State.gizmo.ClearSelection();
    g_State.heightEditor.ClearHistory();
    g_State.themeEditor.ClearHistory();
    g_State.waterEditor.ClearHistory();
    g_State.waterEditor.ClearRiverPath();
    g_State.surveyEditor.ClearHistory();
    g_State.thingEditor.ClearHistory();
    g_State.heightSaveStatus.clear();
    g_State.themeReplaceStatus.clear();
    WldMapEntry dummy = MakeStandaloneDummyEntry(levPath);
    g_State.loaded3DWasRegion = false;
    g_State.loaded3DIndex = -1;
    g_State.loaded3DStandaloneLev = levPath;
    g_State.manualEnvOverride = false;
    ApplyEnvironmentThemeForRegionIndex(-1);
    g_State.renderer3D.LoadSingleMap(dummy, &g_State.assets);
    g_State.viewMode = EViewMode::Landscape3D;
}

inline void LoadStandaloneLevIn3D(const std::string& levPath, bool skipValidation = false) {
    g_State.assets.EnsureGameAssetsLoaded(g_AppConfig.GameRootPath);
    if (!skipValidation) {
        WldMapEntry dummy = MakeStandaloneDummyEntry(levPath);
        std::vector<const WldMapEntry*> ptrs = { &dummy };
        ValidateMapsForMissingDefs(ptrs, g_State.pendingMissingThemes, g_State.pendingMissingDefs);
        if (!g_State.pendingMissingThemes.empty() || !g_State.pendingMissingDefs.empty()) {
            g_State.pendingLoadKind = WorldEditorState::EPendingLoadKind::StandaloneLev;
            g_State.pendingStandaloneLev = levPath;
            g_State.pendingSwitchTo3D = true;
            g_State.openMissingDefsModal = true;
            return;
        }
    }
    ExecuteLoadStandaloneLevIn3D(levPath);
}

inline void RebuildCurrent3DShading() {
    if (!g_State.loaded3DStandaloneLev.empty()) {
        LoadStandaloneLevIn3D(g_State.loaded3DStandaloneLev, true);
    }
    else if (!g_State.loadedEditMapIndices.empty()) {
        SyncEditSessionToRenderer(false);
    }
}

// Writes a valid vanilla-format flat .lev using INVALID_THEME_STANDIN + empty .tng
inline bool WriteNewFlatLevAndTng(const std::string& levPath, int sizeX, int sizeY, std::string& outErr) {
    std::ofstream f(levPath, std::ios::binary | std::ios::trunc);
    if (!f.is_open()) {
        outErr = "Failed to create .lev file: " + levPath;
        return false;
    }

    auto writeU8  = [&](uint8_t v)  { f.write(reinterpret_cast<const char*>(&v), 1); };
    auto writeI8  = [&](int8_t v)   { f.write(reinterpret_cast<const char*>(&v), 1); };
    auto writeU32 = [&](uint32_t v) { f.write(reinterpret_cast<const char*>(&v), 4); };
    auto writeI32 = [&](int32_t v)  { f.write(reinterpret_cast<const char*>(&v), 4); };
    auto writeU64 = [&](uint64_t v) { f.write(reinterpret_cast<const char*>(&v), 8); };
    auto writeF32 = [&](float v)    { f.write(reinterpret_cast<const char*>(&v), 4); };

    // CFileFormatLevel (25 bytes, offset 0)
    writeU32(25);
    writeU8(4);
    writeI32(25); // MapDataOffset
    writeI32(0);  // ThingDataOffset
    writeI32(0);  // BrushDataOffset
    writeI32(0);  // NavigationDataOffset
    writeI32(0);  // NavigationSectionsOffset

    // CFileFormatMapHeader (67618 bytes, offset 25..67642) — SerialiseVersionNumber MUST be 9 (CFileFormatMapHeader)
    writeU32(67618);
    writeU8(9);
    writeU64(1); // ThingUIDCount
    writeU32(static_cast<uint32_t>(sizeX));
    writeU32(static_cast<uint32_t>(sizeY));
    writeU8(1); // UsingExtraMapCells

    // LargeThemePalette: 256 * 132 bytes (slot 1 = INVALID_THEME_STANDIN)
    std::vector<uint8_t> palBuf(256 * 132, 0);
    const char* invTheme = "INVALID_THEME_STANDIN";
    std::memcpy(palBuf.data() + 132, invTheme, std::strlen(invTheme));
    uint32_t usedOne = 1;
    std::memcpy(palBuf.data() + 132 + 128, &usedOne, 4);
    f.write(reinterpret_cast<const char*>(palBuf.data()), palBuf.size());

    writeU32(3); // VersionNumber
    writeU32(1); // NoSoundThemeEntries (slot 0 = implicit NULL, 0 strings follow)

    // AtmosThemePalette: 256 * 132 bytes (empty)
    std::vector<uint8_t> zeroPal(256 * 132, 0);
    f.write(reinterpret_cast<const char*>(zeroPal.data()), zeroPal.size());

    writeU32(0); // StaticMapChecksum (offset 67639)

    // HeightMap cells: (sizeX + 1) * (sizeY + 1) cells of 21 bytes
    size_t hmCount = static_cast<size_t>(sizeX + 1) * (sizeY + 1);
    for (size_t i = 0; i < hmCount; ++i) {
        writeU32(21);
        writeU8(7);    // version
        writeF32(0.0f);// flat height
        writeU8(0);    // texBlendAlpha
        writeU8(1); writeU8(0); writeU8(0); // themes[3] = INVALID_THEME_STANDIN
        writeU8(255); writeU8(0);           // blends[2]
        writeU8(1);    // passable
        writeU8(1);    // cameraPassable
        writeI8(0);    // soundLayer
        writeI8(0);    // minimapZone
        writeU8(0);    // shorePoint
        writeU8(0);    // navPreferred
    }

    // GameMap cells: (sizeX / 4) * (sizeY / 4) cells of 11 bytes — CBaseSerialise<CFileFormatGameMapCell, 1>
    size_t gmCount = static_cast<size_t>(sizeX / 4) * (sizeY / 4);
    for (size_t i = 0; i < gmCount; ++i) {
        writeU32(11);
        writeU8(1);
        writeU8(0); writeU8(0); writeU8(0);
        writeU8(0); writeU8(0);
        writeI8(0);
    }
    f.close();

    // Also create a clean empty .tng beside the .lev
    fs::path tngPath = fs::path(levPath).replace_extension(".tng");
    if (!fs::exists(tngPath)) {
        std::ofstream tf(tngPath);
        if (tf.is_open()) {
            tf << "Version 2;\n\nXXXSectionStart NULL;\nXXXSectionEnd;\n";
        }
    }
    return true;
}

inline void PushWorldUndo() {
    if (!g_State.world.loaded) return;
    if (g_State.worldUndoStack.size() >= 64) {
        g_State.worldUndoStack.erase(g_State.worldUndoStack.begin());
    }
    g_State.worldUndoStack.push_back(g_State.world);
    g_State.worldRedoStack.clear();
}

inline void ClampWorldSelections() {
    if (g_State.selectedMapIdx >= static_cast<int>(g_State.world.maps.size())) g_State.selectedMapIdx = -1;
    if (g_State.selectedRegionIdx >= static_cast<int>(g_State.world.regions.size())) g_State.selectedRegionIdx = -1;
    if (g_State.openRegionTabIdx >= static_cast<int>(g_State.world.regions.size())) g_State.openRegionTabIdx = -1;
    // Prune any out-of-range locked edit map indices
    std::vector<int> validLocked;
    std::unordered_set<int> validSet;
    for (int idx : g_State.loadedEditMapIndices) {
        if (idx >= 0 && idx < static_cast<int>(g_State.world.maps.size()) && validSet.insert(idx).second) {
            validLocked.push_back(idx);
        }
    }
    g_State.loadedEditMapIndices = std::move(validLocked);
    g_State.loadedEditMapSet = std::move(validSet);
}

inline bool UndoWorld() {
    if (g_State.worldUndoStack.empty()) return false;
    g_State.worldRedoStack.push_back(g_State.world);
    g_State.world = std::move(g_State.worldUndoStack.back());
    g_State.worldUndoStack.pop_back();
    RebuildWorldLinks(g_State.world);
    ClampWorldSelections();
    g_State.wldDirty = true;
    if (!g_State.loadedEditMapIndices.empty()) SyncEditSessionToRenderer(false);
    return true;
}

inline bool RedoWorld() {
    if (g_State.worldRedoStack.empty()) return false;
    g_State.worldUndoStack.push_back(g_State.world);
    g_State.world = std::move(g_State.worldRedoStack.back());
    g_State.worldRedoStack.pop_back();
    RebuildWorldLinks(g_State.world);
    ClampWorldSelections();
    g_State.wldDirty = true;
    if (!g_State.loadedEditMapIndices.empty()) SyncEditSessionToRenderer(false);
    return true;
}

inline bool DoesBoxOverlapExistingMap(int x0, int y0, int x1, int y1, int ignoreMapIdx = -1) {
    for (int i = 0; i < static_cast<int>(g_State.world.maps.size()); ++i) {
        if (i == ignoreMapIdx) continue;
        const auto& m = g_State.world.maps[i];
        int mx0 = m.mapX;
        int my0 = m.mapY;
        int mx1 = m.mapX + m.sizeX;
        int my1 = m.mapY + m.sizeY;
        if (x0 < mx1 && x1 > mx0 && y0 < my1 && y1 > my0) {
            return true;
        }
    }
    return false;
}

inline int CreateNewRegion() {
    if (!g_State.world.loaded) return -1;
    PushWorldUndo();
    int nextId = 1;
    for (const auto& r : g_State.world.regions) nextId = (std::max)(nextId, r.id + 1);
    WldRegionEntry reg;
    reg.id = nextId;
    reg.name = "NewRegion_" + std::to_string(nextId);
    g_State.world.regions.push_back(std::move(reg));
    int newIdx = static_cast<int>(g_State.world.regions.size()) - 1;
    g_State.selectedRegionIdx = newIdx;
    g_State.selectedMapIdx = -1;
    g_State.inspectorMode = WorldEditorState::EInspectorMode::Region;
    g_State.wldDirty = true;
    return newIdx;
}

inline int DuplicateRegion(int regIdx) {
    if (regIdx < 0 || regIdx >= static_cast<int>(g_State.world.regions.size())) return -1;
    PushWorldUndo();
    int nextId = 1;
    for (const auto& r : g_State.world.regions) nextId = (std::max)(nextId, r.id + 1);
    WldRegionEntry copy = g_State.world.regions[regIdx];
    copy.id = nextId;
    copy.name += "_Copy";
    copy.containsMapNames.clear(); // A map can only belong to one region's Contains list
    copy.containsMapIndices.clear();
    g_State.world.regions.push_back(std::move(copy));
    int newIdx = static_cast<int>(g_State.world.regions.size()) - 1;
    RebuildWorldLinks(g_State.world);
    g_State.selectedRegionIdx = newIdx;
    g_State.selectedMapIdx = -1;
    g_State.inspectorMode = WorldEditorState::EInspectorMode::Region;
    g_State.wldDirty = true;
    return newIdx;
}

inline void DeleteRegion(int regIdx) {
    if (regIdx < 0 || regIdx >= static_cast<int>(g_State.world.regions.size())) return;
    PushWorldUndo();
    g_State.world.regions.erase(g_State.world.regions.begin() + regIdx);
    RebuildWorldLinks(g_State.world);
    if (g_State.selectedRegionIdx == regIdx) g_State.selectedRegionIdx = -1;
    else if (g_State.selectedRegionIdx > regIdx) g_State.selectedRegionIdx--;
    if (g_State.openRegionTabIdx == regIdx) g_State.openRegionTabIdx = -1;
    else if (g_State.openRegionTabIdx > regIdx) g_State.openRegionTabIdx--;
    g_State.wldDirty = true;
}

inline void AddMapToRegionContains(int regIdx, int mapIdx) {
    if (regIdx < 0 || regIdx >= static_cast<int>(g_State.world.regions.size())) return;
    if (mapIdx < 0 || mapIdx >= static_cast<int>(g_State.world.maps.size())) return;
    PushWorldUndo();
    const std::string& mName = g_State.world.maps[mapIdx].levelName;
    std::string mLow = detail::NormalizeRelPath(mName);
    // Remove from any other region's Contains list first
    for (auto& r : g_State.world.regions) {
        r.containsMapNames.erase(
            std::remove_if(r.containsMapNames.begin(), r.containsMapNames.end(),
                [&](const std::string& s) { return detail::NormalizeRelPath(s) == mLow; }),
            r.containsMapNames.end());
    }
    g_State.world.regions[regIdx].containsMapNames.push_back(mName);
    RebuildWorldLinks(g_State.world);
    g_State.wldDirty = true;
}

inline void RemoveMapFromRegionContains(int regIdx, int mapIdx) {
    if (regIdx < 0 || regIdx >= static_cast<int>(g_State.world.regions.size())) return;
    if (mapIdx < 0 || mapIdx >= static_cast<int>(g_State.world.maps.size())) return;
    PushWorldUndo();
    std::string mLow = detail::NormalizeRelPath(g_State.world.maps[mapIdx].levelName);
    std::string sLow = detail::ToLowerCopy(g_State.world.maps[mapIdx].shortName);
    auto& vec = g_State.world.regions[regIdx].containsMapNames;
    vec.erase(
        std::remove_if(vec.begin(), vec.end(),
            [&](const std::string& s) {
                return detail::NormalizeRelPath(s) == mLow ||
                       detail::ToLowerCopy(detail::ExtractShortName(s)) == sLow;
            }),
        vec.end());
    RebuildWorldLinks(g_State.world);
    g_State.wldDirty = true;
}

inline void AddMapToRegionSees(int regIdx, int mapIdx) {
    if (regIdx < 0 || regIdx >= static_cast<int>(g_State.world.regions.size())) return;
    if (mapIdx < 0 || mapIdx >= static_cast<int>(g_State.world.maps.size())) return;
    const auto& curIdxList = g_State.world.regions[regIdx].seesMapIndices;
    if (std::find(curIdxList.begin(), curIdxList.end(), mapIdx) != curIdxList.end()) return;
    PushWorldUndo();
    g_State.world.regions[regIdx].seesMapNames.push_back(g_State.world.maps[mapIdx].levelName);
    RebuildWorldLinks(g_State.world);
    g_State.wldDirty = true;
}

inline void RemoveMapFromRegionSees(int regIdx, int mapIdx) {
    if (regIdx < 0 || regIdx >= static_cast<int>(g_State.world.regions.size())) return;
    if (mapIdx < 0 || mapIdx >= static_cast<int>(g_State.world.maps.size())) return;
    PushWorldUndo();
    std::string mLow = detail::NormalizeRelPath(g_State.world.maps[mapIdx].levelName);
    std::string sLow = detail::ToLowerCopy(g_State.world.maps[mapIdx].shortName);
    auto& vec = g_State.world.regions[regIdx].seesMapNames;
    vec.erase(
        std::remove_if(vec.begin(), vec.end(),
            [&](const std::string& s) {
                return detail::NormalizeRelPath(s) == mLow ||
                       detail::ToLowerCopy(detail::ExtractShortName(s)) == sLow;
            }),
        vec.end());
    RebuildWorldLinks(g_State.world);
    g_State.wldDirty = true;
}

inline bool MoveMapInWorld(int mapIdx, int newX, int newY) {
    if (mapIdx < 0 || mapIdx >= static_cast<int>(g_State.world.maps.size())) return false;
    auto& m = g_State.world.maps[mapIdx];
    if (newX < 0 || newY < 0 || newX + m.sizeX > kWorldMapSize || newY + m.sizeY > kWorldMapSize) return false;
    if (DoesBoxOverlapExistingMap(newX, newY, newX + m.sizeX, newY + m.sizeY, mapIdx)) return false;
    if (m.mapX == newX && m.mapY == newY) return true;

    PushWorldUndo();
    int oldX = m.mapX, oldY = m.mapY;
    m.mapX = newX;
    m.mapY = newY;
    RebuildWorldLinks(g_State.world);
    g_State.wldDirty = true;
    g_State.stbRecompileNeeded = true;
    // Suppress old STB footprint and keep moved map live in memory until recompiled
    if (g_State.renderer3D.HasStbWorld()) {
        g_State.renderer3D.GetStbWorld().SuppressStbCoordUntilRecompile(oldX, oldY);
        if (m.levExistsOnDisk && g_State.loadedEditMapSet.insert(mapIdx).second) {
            g_State.loadedEditMapIndices.push_back(mapIdx);
        }
        if (!g_State.loadedEditMapIndices.empty()) SyncEditSessionToRenderer(false);
    }
    return true;
}

inline void ClearMultiMapSelection() {
    g_State.selectedMapIndices.clear();
    g_State.selectedMapIdx = -1;
    g_State.batchTransformStatus.clear();
}

inline bool IsMapInSelection(int mapIdx) {
    if (mapIdx < 0 || mapIdx >= static_cast<int>(g_State.world.maps.size())) return false;
    if (!g_State.selectedMapIndices.empty()) return g_State.selectedMapIndices.count(mapIdx) > 0;
    return g_State.selectedMapIdx == mapIdx;
}

inline std::vector<int> GetSelectedMapList() {
    std::vector<int> out;
    int maxN = static_cast<int>(g_State.world.maps.size());
    if (!g_State.selectedMapIndices.empty()) {
        for (int idx : g_State.selectedMapIndices) {
            if (idx >= 0 && idx < maxN) out.push_back(idx);
        }
        std::sort(out.begin(), out.end());
    }
    else if (g_State.selectedMapIdx >= 0 && g_State.selectedMapIdx < maxN) {
        out.push_back(g_State.selectedMapIdx);
    }
    return out;
}

inline bool DoesBatchOverlapOthers(
    const std::vector<std::array<int, 4>>& boxes,
    const std::unordered_set<int>& ignoreSet)
{
    for (const auto& b : boxes) {
        if (b[0] < 0 || b[1] < 0 || b[2] > kWorldMapSize || b[3] > kWorldMapSize) return true;
        for (int i = 0; i < static_cast<int>(g_State.world.maps.size()); ++i) {
            if (ignoreSet.count(i)) continue;
            const auto& om = g_State.world.maps[i];
            if (b[0] < om.mapX + om.sizeX && b[2] > om.mapX &&
                b[1] < om.mapY + om.sizeY && b[3] > om.mapY) {
                return true;
            }
        }
    }
    return false;
}

inline bool MoveMapsBatchInWorld(const std::vector<int>& mapIndices, int deltaX, int deltaY) {
    if (mapIndices.empty()) return false;
    if (deltaX == 0 && deltaY == 0) return true;
    std::unordered_set<int> ignoreSet(mapIndices.begin(), mapIndices.end());
    std::vector<std::array<int, 4>> dstBoxes;
    dstBoxes.reserve(mapIndices.size());
    for (int idx : mapIndices) {
        if (idx < 0 || idx >= static_cast<int>(g_State.world.maps.size())) return false;
        const auto& m = g_State.world.maps[idx];
        int nx = m.mapX + deltaX;
        int ny = m.mapY + deltaY;
        dstBoxes.push_back({ nx, ny, nx + m.sizeX, ny + m.sizeY });
    }
    if (DoesBatchOverlapOthers(dstBoxes, ignoreSet)) return false;

    PushWorldUndo();
    bool anyAlreadyLoaded = false;
    for (int idx : mapIndices) {
        auto& m = g_State.world.maps[idx];
        int oldX = m.mapX, oldY = m.mapY;
        m.mapX += deltaX;
        m.mapY += deltaY;
        if (g_State.renderer3D.HasStbWorld()) {
            g_State.renderer3D.GetStbWorld().SuppressStbCoordUntilRecompile(oldX, oldY);
        }
        if (g_State.loadedEditMapSet.count(idx)) anyAlreadyLoaded = true;
    }
    RebuildWorldLinks(g_State.world);
    g_State.wldDirty = true;
    g_State.stbRecompileNeeded = true;
    if (anyAlreadyLoaded) {
        SyncEditSessionToRenderer(false);
    }
    return true;
}

inline bool RotateMapsBatchInWorld(const std::vector<int>& mapIndices, int op, std::string& outErr) {
    if (mapIndices.empty()) { outErr = "No maps selected."; return false; }
    if (op < 0 || op > 2) { outErr = "Unsupported batch rotate op."; return false; }

    int minX = INT_MAX, minY = INT_MAX, maxX = INT_MIN, maxY = INT_MIN;
    std::unordered_set<int> ignoreSet;
    for (int idx : mapIndices) {
        if (idx < 0 || idx >= static_cast<int>(g_State.world.maps.size())) return false;
        const auto& m = g_State.world.maps[idx];
        minX = (std::min)(minX, m.mapX);
        minY = (std::min)(minY, m.mapY);
        maxX = (std::max)(maxX, m.mapX + m.sizeX);
        maxY = (std::max)(maxY, m.mapY + m.sizeY);
        ignoreSet.insert(idx);
    }
    int boxW = maxX - minX;
    int boxH = maxY - minY;
    bool swapWH = (op == 0 || op == 1);

    struct BatchDst { int idx, oldX, oldY, oldW, oldH, newX, newY, newW, newH; };
    std::vector<BatchDst> plan;
    std::vector<std::array<int, 4>> dstBoxes;
    plan.reserve(mapIndices.size());
    dstBoxes.reserve(mapIndices.size());

    for (int idx : mapIndices) {
        const auto& m = g_State.world.maps[idx];
        int rx = m.mapX - minX;
        int ry = m.mapY - minY;
        int nw = swapWH ? m.sizeY : m.sizeX;
        int nh = swapWH ? m.sizeX : m.sizeY;
        int nx = m.mapX, ny = m.mapY;
        if (op == 0) { // 90 deg CW
            nx = minX + ry;
            ny = minY + (boxW - rx - m.sizeX);
        }
        else if (op == 1) { // 90 deg CCW
            nx = minX + (boxH - ry - m.sizeY);
            ny = minY + rx;
        }
        else { // 180 deg
            nx = minX + (boxW - rx - m.sizeX);
            ny = minY + (boxH - ry - m.sizeY);
        }
        if (nx < 0 || ny < 0 || nx + nw > kWorldMapSize || ny + nh > kWorldMapSize) {
            outErr = "Rotated group exceeds world bounds (move away from edge first).";
            return false;
        }
        plan.push_back({ idx, m.mapX, m.mapY, m.sizeX, m.sizeY, nx, ny, nw, nh });
        dstBoxes.push_back({ nx, ny, nx + nw, ny + nh });
    }
    if (DoesBatchOverlapOthers(dstBoxes, ignoreSet)) {
        outErr = "Rotated group overlaps a non-selected map.";
        return false;
    }

    // Flush any dirty loaded .lev/.tng files before transforming on disk
    bool anyLoaded = false;
    for (int idx : mapIndices) if (g_State.loadedEditMapSet.count(idx)) { anyLoaded = true; break; }
    if (anyLoaded && g_State.renderer3D.HasAnyDirtyLev()) {
        int saved = 0;
        g_State.renderer3D.SaveDirtyLevFiles(saved, outErr);
    }
    if (anyLoaded && g_State.renderer3D.GetObjects().HasDirtyTng()) {
        int savedTng = 0;
        g_State.renderer3D.GetObjects().SaveDirtyTngFiles(savedTng, outErr);
    }

    // Transform each map's .lev & .tng on disk
    for (auto& d : plan) {
        auto& m = g_State.world.maps[d.idx];
        if (m.levExistsOnDisk && !m.resolvedLevPath.empty()) {
            int outW = 0, outH = 0;
            if (!TransformLevFileOnDisk(m.resolvedLevPath, op, outW, outH, outErr)) return false;
            d.newW = outW;
            d.newH = outH;
        }
        if (m.tngExistsOnDisk && !m.resolvedTngPath.empty()) {
            TransformTngFileOnDisk(m.resolvedTngPath, d.oldW, d.oldH, op);
        }
    }

    PushWorldUndo();
    for (const auto& d : plan) {
        auto& m = g_State.world.maps[d.idx];
        m.mapX = d.newX;
        m.mapY = d.newY;
        m.sizeX = d.newW;
        m.sizeY = d.newH;
        if (g_State.renderer3D.HasStbWorld()) {
            g_State.renderer3D.GetStbWorld().SuppressStbCoordUntilRecompile(d.oldX, d.oldY);
        }
    }
    RebuildWorldLinks(g_State.world);
    g_State.wldDirty = true;
    g_State.stbRecompileNeeded = true;
    if (anyLoaded) {
        SyncEditSessionToRenderer(false);
    }
    return true;
}

inline bool DuplicateMapAtPos(int srcMapIdx, int newX, int newY, const std::string& rawSavePath, std::string& outErr) {
    if (srcMapIdx < 0 || srcMapIdx >= static_cast<int>(g_State.world.maps.size()) || rawSavePath.empty()) return false;
    const auto src = g_State.world.maps[srcMapIdx];
    if (newX < 0 || newY < 0 || newX + src.sizeX > kWorldMapSize || newY + src.sizeY > kWorldMapSize) {
        outErr = "Target position out of world bounds.";
        return false;
    }
    if (DoesBoxOverlapExistingMap(newX, newY, newX + src.sizeX, newY + src.sizeY)) {
        outErr = "Target position overlaps an existing map.";
        return false;
    }

    fs::path dstLev(rawSavePath);
    if (detail::ToLowerCopy(dstLev.extension().string()) != ".lev") dstLev.replace_extension(".lev");
    fs::path dstTng = dstLev;
    dstTng.replace_extension(".tng");

    std::error_code ec;
    if (src.levExistsOnDisk && !src.resolvedLevPath.empty()) {
        fs::copy_file(src.resolvedLevPath, dstLev, fs::copy_options::overwrite_existing, ec);
        if (ec) {
            outErr = "Failed to copy .lev file: " + ec.message();
            return false;
        }
    }
    else {
        if (!WriteNewFlatLevAndTng(dstLev.string(), src.sizeX, src.sizeY, outErr)) return false;
    }
    if (src.tngExistsOnDisk && !src.resolvedTngPath.empty()) {
        if (g_State.copyThings) {
            fs::copy_file(src.resolvedTngPath, dstTng, fs::copy_options::overwrite_existing, ec);
        }
        else {
            std::ofstream tf(dstTng, std::ios::trunc);
            if (tf.is_open()) tf << "Version 2;\n";
        }
    }
    float appliedDz = 0.0f;
    if (fs::exists(dstLev)) {
        if (!ApplyCopyOptionsToLevOnDisk(dstLev.string(), g_State.copyHeightmap, g_State.copyPlaceRelatively, g_State.copyRelativeBottom, g_State.copyHeightOffset, g_State.copyThemes, appliedDz, outErr)) {
            return false;
        }
    }
    if (g_State.copyThings && fs::exists(dstTng) && std::fabs(appliedDz) > 1e-5f) {
        ApplyHeightOffsetToTngOnDisk(dstTng.string(), appliedDz);
    }

    PushWorldUndo();
    int nextId = 1;
    int maxUID = g_State.world.mapUIDCount;
    for (const auto& m : g_State.world.maps) {
        nextId = (std::max)(nextId, m.id + 1);
        maxUID = (std::max)(maxUID, m.mapUID + 1);
    }
    g_State.world.mapUIDCount = maxUID + 1;

    std::string relLevelName = dstLev.string();
    if (!g_State.world.levelsBaseDir.empty()) {
        fs::path rel = fs::relative(dstLev, fs::path(g_State.world.levelsBaseDir), ec);
        if (!ec && !rel.empty() && rel.string().rfind("..", 0) != 0) {
            relLevelName = rel.string();
            std::replace(relLevelName.begin(), relLevelName.end(), '/', '\\');
        }
    }
    std::string shortName = detail::ExtractShortName(dstLev.string());

    WldMapEntry entry = src;
    entry.id = nextId;
    entry.mapUID = maxUID;
    entry.mapX = newX;
    entry.mapY = newY;
    entry.levelName = relLevelName;
    entry.shortName = shortName;
    entry.levelScriptName = shortName;
    entry.resolvedLevPath = dstLev.string();
    entry.levExistsOnDisk = fs::exists(dstLev);
    entry.resolvedTngPath = dstTng.string();
    entry.tngExistsOnDisk = fs::exists(dstTng);
    entry.regionIndex = -1;

    g_State.world.maps.push_back(entry);
    int newIdx = static_cast<int>(g_State.world.maps.size()) - 1;
    RebuildWorldLinks(g_State.world);
    g_State.selectedMapIdx = newIdx;
    g_State.selectedRegionIdx = -1;
    g_State.wldDirty = true;
    g_State.stbRecompileNeeded = true;
    if (g_State.renderer3D.HasStbWorld() && entry.levExistsOnDisk) {
        if (g_State.loadedEditMapSet.insert(newIdx).second) g_State.loadedEditMapIndices.push_back(newIdx);
        SyncEditSessionToRenderer(false);
    }
    return true;
}

inline bool ResizeMapBoundsInWorld(int mapIdx, int newX0, int newY0, int newX1, int newY1, std::string& outErr) {
    if (mapIdx < 0 || mapIdx >= static_cast<int>(g_State.world.maps.size())) return false;
    auto& m = g_State.world.maps[mapIdx];
    int newW = newX1 - newX0;
    int newH = newY1 - newY0;
    if (newW < kMapGranularity || newH < kMapGranularity || newW > kMaxMapSize || newH > kMaxMapSize) {
        outErr = "Dimensions must be between 32 and 512 (multiple of 32).";
        return false;
    }
    if (newX0 < 0 || newY0 < 0 || newX1 > kWorldMapSize || newY1 > kWorldMapSize) {
        outErr = "Resized map exceeds world boundary (8192m).";
        return false;
    }
    if (DoesBoxOverlapExistingMap(newX0, newY0, newX1, newY1, mapIdx)) {
        outErr = "Resized map overlaps an adjacent map.";
        return false;
    }
    if (newX0 == m.mapX && newY0 == m.mapY && newW == m.sizeX && newH == m.sizeY) {
        return true;
    }

    int oldX = m.mapX;
    int oldY = m.mapY;
    int offsetX = newX0 - oldX;
    int offsetY = newY0 - oldY;

    if (m.levExistsOnDisk && !m.resolvedLevPath.empty()) {
        if (!ResizeLevFileOnDisk(m.resolvedLevPath, newW, newH, outErr, offsetX, offsetY)) return false;
    }
    PushWorldUndo();
    m.mapX = newX0;
    m.mapY = newY0;
    m.sizeX = newW;
    m.sizeY = newH;
    m.sizeFromLev = true;
    RebuildWorldLinks(g_State.world);
    g_State.wldDirty = true;
    g_State.stbRecompileNeeded = true;
    if (g_State.renderer3D.HasStbWorld()) {
        g_State.renderer3D.GetStbWorld().SuppressStbCoordUntilRecompile(oldX, oldY);
        if (m.levExistsOnDisk && g_State.loadedEditMapSet.insert(mapIdx).second) {
            g_State.loadedEditMapIndices.push_back(mapIdx);
        }
        SyncEditSessionToRenderer(false);
    }
    return true;
}

inline void DeleteMapInWorld(int mapIdx) {
    if (mapIdx < 0 || mapIdx >= static_cast<int>(g_State.world.maps.size())) return;
    PushWorldUndo();
    const auto removed = g_State.world.maps[mapIdx];
    std::string mLow = detail::NormalizeRelPath(removed.levelName);
    std::string sLow = detail::ToLowerCopy(removed.shortName);
    for (auto& r : g_State.world.regions) {
        auto pred = [&](const std::string& s) {
            return detail::NormalizeRelPath(s) == mLow ||
                   detail::ToLowerCopy(detail::ExtractShortName(s)) == sLow;
        };
        r.containsMapNames.erase(std::remove_if(r.containsMapNames.begin(), r.containsMapNames.end(), pred), r.containsMapNames.end());
        r.seesMapNames.erase(std::remove_if(r.seesMapNames.begin(), r.seesMapNames.end(), pred), r.seesMapNames.end());
    }
    if (g_State.renderer3D.HasStbWorld()) {
        g_State.renderer3D.GetStbWorld().SuppressStbCoordUntilRecompile(removed.mapX, removed.mapY);
    }
    g_State.world.maps.erase(g_State.world.maps.begin() + mapIdx);

    // Shift locked edit map indices after erasure
    std::vector<int> shifted;
    std::unordered_set<int> shiftedSet;
    for (int idx : g_State.loadedEditMapIndices) {
        if (idx == mapIdx) continue;
        int ni = (idx > mapIdx) ? (idx - 1) : idx;
        if (shiftedSet.insert(ni).second) shifted.push_back(ni);
    }
    g_State.loadedEditMapIndices = std::move(shifted);
    g_State.loadedEditMapSet = std::move(shiftedSet);

    RebuildWorldLinks(g_State.world);
    if (g_State.selectedMapIdx == mapIdx) g_State.selectedMapIdx = -1;
    else if (g_State.selectedMapIdx > mapIdx) g_State.selectedMapIdx--;
    g_State.wldDirty = true;
    g_State.stbRecompileNeeded = true;
    SyncEditSessionToRenderer(false);
}

inline bool IsAnythingDirty() {
    return g_State.wldDirty || g_State.renderer3D.HasAnyDirtyLev() ||
           g_State.renderer3D.GetObjects().HasDirtyTng() || g_State.stbRecompileNeeded ||
           g_State.envSys.envDefDirty || g_State.envSys.lutDirty ||
           g_State.floraBuilder.IsDirty() || g_State.cutsceneUI.scriptDirty;
}

inline bool NeedsStbRecompile() {
    return g_State.stbRecompileNeeded || g_State.renderer3D.HasDirtyTerrain();
}

inline void StartAsyncStbCompile(bool incremental, const std::vector<std::string>& dirtyMapNames, const std::string& savePrefix) {
    if (g_State.stbCompiling.load() || !g_State.world.loaded || g_State.world.filePath.empty()) return;
    if (g_State.stbWorkerThread.joinable()) g_State.stbWorkerThread.join();

    fs::path wldP(g_State.world.filePath);
    std::string wldStem = wldP.stem().string();
    fs::path outStbPath = wldP.parent_path() / (wldStem + "_RT.stb");

    // Fall back to Full Recompile automatically if no existing _RT.stb exists or no dirty map names were provided
    bool canIncremental = incremental && !dirtyMapNames.empty() && fs::exists(outStbPath);

    // Close open STB file handle so compiler can overwrite _RT.stb cleanly on Windows
    g_State.renderer3D.CloseStb();

    g_State.stbCancelRequested.store(false);
    g_State.stbProgress.store(0.0f);
    g_State.stbCompileFinishedPending = false;
    g_State.stbLastResult = egostb::CompileResult{};
    g_State.stbSavePrefix = savePrefix;
    g_State.stbCompileStart = std::chrono::steady_clock::now();
    {
        std::lock_guard<std::mutex> lk(g_State.stbStatusMutex);
        if (canIncremental) {
            g_State.stbModeLabel = "Incremental STB Patch (" + std::to_string(dirtyMapNames.size()) + " modified map" + (dirtyMapNames.size() == 1 ? "" : "s") + ")";
        }
        else {
            g_State.stbModeLabel = "Full World STB Recompile";
        }
        g_State.stbProgressText = "Preparing Static Terrain Bank compiler...";
    }

    egostb::CompilerConfig cfg;
    cfg.fableRoot = g_AppConfig.GameRootPath;
    cfg.wldName = wldP.filename().string();
    cfg.outputPath = outStbPath.string();
    cfg.retailMode = true;
    cfg.verbose = false;
    cfg.outputIsm = true;
    cfg.incrementalPatch = canIncremental;
    cfg.dirtyMapNames = dirtyMapNames;
    cfg.cancelToken = &g_State.stbCancelRequested;
    cfg.progressCallback = [](float p, const std::string& status) {
        g_State.stbProgress.store(std::clamp(p, 0.0f, 1.0f));
        std::lock_guard<std::mutex> lk(g_State.stbStatusMutex);
        g_State.stbProgressText = status;
    };

    g_State.stbCompiling.store(true);
    g_State.stbWorkerThread = std::thread([cfg]() mutable {
        egostb::CompileResult res = egostb::StbCompiler::compileWorld(cfg);
        {
            std::lock_guard<std::mutex> lk(g_State.stbStatusMutex);
            g_State.stbLastResult = std::move(res);
            g_State.stbCompileFinishedPending = true;
        }
        g_State.stbCompiling.store(false);
    });
}

inline void PollAsyncStbCompile() {
    bool finished = false;
    egostb::CompileResult res;
    {
        std::lock_guard<std::mutex> lk(g_State.stbStatusMutex);
        if (g_State.stbCompileFinishedPending && !g_State.stbCompiling.load()) {
            finished = true;
            res = g_State.stbLastResult;
            g_State.stbCompileFinishedPending = false;
        }
    }
    if (!finished) return;
    if (g_State.stbWorkerThread.joinable()) g_State.stbWorkerThread.join();

    // Reload freshly compiled STB backdrop and re-suppress any currently locked maps
    if (g_State.world.loaded && !g_State.world.filePath.empty()) {
        g_State.renderer3D.OpenStbForWld(g_State.world.filePath, g_State.world);
        if (!g_State.loadedEditMapSet.empty()) {
            g_State.renderer3D.GetStbWorld().SetSuppressedMaps(g_State.loadedEditMapSet, g_State.world);
        }
    }

    char buf[256];
    if (res.success) {
        g_State.stbRecompileNeeded = false;
        if (res.usedIncremental) {
            snprintf(buf, sizeof(buf), "STB patched (%d rebuilt, %d reused in %.1fs)",
                res.mapsCompiled, res.mapsReused, res.durationSeconds);
        }
        else {
            snprintf(buf, sizeof(buf), "STB compiled (%d maps in %.1fs)",
                res.mapsCompiled, res.durationSeconds);
        }
        g_State.smartSaveStatus = g_State.stbSavePrefix.empty() ? std::string(buf) : (g_State.stbSavePrefix + " | " + buf);
    }
    else if (g_State.stbCancelRequested.load()) {
        g_State.stbRecompileNeeded = true;
        g_State.smartSaveStatus = g_State.stbSavePrefix.empty() ? "STB compile cancelled" : (g_State.stbSavePrefix + " | STB compile cancelled");
    }
    else {
        g_State.stbRecompileNeeded = true;
        g_State.smartSaveStatus = "STB compile failed: " + res.errorMessage;
    }
}

// Compiles all IsLoadableGlobal Things across all LoadedOnPlayerProximity maps into <world>.gtg
// matching FableWin's CWorldMap::CompileLoadableGlobalThingsToSingleFile.
inline bool CompileWorldGtgFile(
    const WldWorld& world,
    const ObjectDefManager& objDefs,
    int& outGlobalCount,
    std::string& outError)
{
    outGlobalCount = 0;
    if (!world.loaded || world.filePath.empty()) {
        outError = "No world loaded.";
        return false;
    }
    if (!objDefs.loaded) {
        outError = "Object definitions not loaded.";
        return false;
    }

    fs::path gtgPath = fs::path(world.filePath);
    gtgPath.replace_extension(".gtg");

    std::ofstream out(gtgPath, std::ios::trunc);
    if (!out.is_open()) {
        outError = "Failed to open .gtg for writing: " + gtgPath.string();
        return false;
    }

    // Sort map indices ascending by map.id to match FableWin's CWorldMap::Maps[1..N] order
    std::vector<size_t> mapOrder(world.maps.size());
    for (size_t i = 0; i < world.maps.size(); ++i) mapOrder[i] = i;
    std::sort(mapOrder.begin(), mapOrder.end(), [&](size_t a, size_t b) {
        return world.maps[a].id < world.maps[b].id;
    });

    for (size_t idx : mapOrder) {
        const auto& m = world.maps[idx];
        if (!m.loadedOnPlayerProximity) continue;

        LoadedTngFile meta;
        std::vector<TngThingRecord> records;
        if (!m.resolvedTngPath.empty() && fs::exists(m.resolvedTngPath)) {
            ParseTngFileFull(m.resolvedTngPath, m.id, meta, records);
        }

        // Filter to definitions with IsLoadableGlobal TRUE (inherited via specialises)
        std::vector<const TngThingRecord*> globals;
        for (const auto& r : records) {
            const ObjectGraphicDef* def = objDefs.Find(r.defType);
            if (def && def->isLoadableGlobal) {
                globals.push_back(&r);
            }
        }

        out << "NEWMAP " << m.id << "\n";
        out << "Version " << meta.version << ";\n\n";

        if (!globals.empty()) {
            std::vector<std::string> sections = meta.sectionOrder;
            for (const auto* r : globals) {
                std::string sn = r->sectionName.empty() ? "NULL" : r->sectionName;
                if (std::find(sections.begin(), sections.end(), sn) == sections.end()) {
                    sections.push_back(sn);
                }
            }
            for (const auto& sec : sections) {
                bool anyInSec = false;
                for (const auto* r : globals) {
                    std::string sn = r->sectionName.empty() ? "NULL" : r->sectionName;
                    if (sn == sec) { anyInSec = true; break; }
                }
                if (!anyInSec) continue;

                out << "XXXSectionStart " << sec << ";\n\n";
                for (const auto* r : globals) {
                    std::string sn = r->sectionName.empty() ? "NULL" : r->sectionName;
                    if (sn != sec) continue;
                    WriteTngThingRecordToStream(out, *r);
                    ++outGlobalCount;
                }
                out << "XXXSectionEnd;\n\n";
            }
        }

        out << "ENDMAP\n\n";
    }

    out.close();
    return true;
}

inline void PerformSmartSave() {
    if (g_State.stbCompiling.load()) return;

    std::vector<std::string> parts;
    std::string err;
    bool forceFullStb = g_State.stbRecompileNeeded;
    bool needGtgCompile = false;

    // Collect exact dirty terrain/theme/water map names BEFORE SaveDirtyLevFiles clears chunk dirty flags
    std::vector<std::string> dirtyTerrainMaps;
    std::unordered_set<std::string> dirtySeen;
    for (const auto& c : g_State.renderer3D.GetChunks()) {
        if (!c.heightsDirty && !c.themesDirty) continue;
        // Match chunk back to its WldMapEntry (also detect IsSea maps -> trigger full STB rebuild)
        bool matchedWld = false;
        for (const auto& wm : g_State.world.maps) {
            if (wm.mapX == c.mapX && wm.mapY == c.mapY) {
                matchedWld = true;
                if (wm.isSea) forceFullStb = true;
                if (!wm.shortName.empty() && dirtySeen.insert(wm.shortName).second) {
                    dirtyTerrainMaps.push_back(wm.shortName);
                }
                break;
            }
        }
        if (!matchedWld && !c.levPath.empty()) {
            std::string stem = fs::path(c.levPath).stem().string();
            if (!stem.empty() && dirtySeen.insert(stem).second) {
                dirtyTerrainMaps.push_back(stem);
            }
        }
    }

    bool hadTerrainVisualChange = forceFullStb || !dirtyTerrainMaps.empty();

    if (g_State.envSys.envDefDirty) {
        if (g_State.envSys.SaveEnvironmentDef()) parts.push_back("environment.def saved");
    }
    if (g_State.envSys.lutDirty) {
        if (g_State.envSys.SaveLookupTGA()) parts.push_back("lighting_colours.tga saved");
    }

    if (g_State.wldDirty && g_State.world.loaded) {
        if (SaveWldFile(g_State.world, err)) {
            g_State.wldDirty = false;
            g_State.worldUndoStack.clear();
            g_State.worldRedoStack.clear();
            parts.push_back(".wld saved");
            needGtgCompile = true;
        }
        else {
            g_State.smartSaveStatus = "Save failed: " + err;
            return;
        }
    }
    if (g_State.renderer3D.HasAnyDirtyLev()) {
        int saved = 0;
        if (g_State.renderer3D.SaveDirtyLevFiles(saved, err)) {
            g_State.heightEditor.ClearHistory();
            g_State.themeEditor.ClearHistory();
            g_State.waterEditor.ClearHistory();
            g_State.surveyEditor.ClearHistory();
            parts.push_back(std::to_string(saved) + " .lev saved");
        }
        else {
            g_State.smartSaveStatus = "Save .lev failed: " + err;
            return;
        }
    }
    if (g_State.renderer3D.GetObjects().HasDirtyTng()) {
        int savedTng = 0;
        if (g_State.renderer3D.GetObjects().SaveDirtyTngFiles(savedTng, err)) {
            g_State.thingEditor.ClearHistory();
            parts.push_back(std::to_string(savedTng) + " .tng saved");
            needGtgCompile = true;
        }
        else {
            g_State.smartSaveStatus = "Save .tng failed: " + err;
            return;
        }
    }

    if (needGtgCompile && g_State.world.loaded && g_State.assets.objectDefs.loaded) {
        int globalCount = 0;
        std::string gtgErr;
        if (CompileWorldGtgFile(g_State.world, g_State.assets.objectDefs, globalCount, gtgErr)) {
            parts.push_back(std::to_string(globalCount) + " global things -> .gtg");
        }
        else {
            parts.push_back(".gtg failed: " + gtgErr);
        }
    }

    if (g_State.floraBuilder.IsDirty()) {
        std::string fbMsg;
        if (flora_def_io::SaveDirtyFloraBuilderDefs(g_State.floraBuilder, g_AppConfig.GameRootPath, fbMsg)) {
            parts.push_back(fbMsg);
            g_State.floraBuilder.statusMsg = fbMsg;
        }
    }
    if (g_State.cutsceneUI.scriptDirty && g_State.cutsceneUI.selectedEntryIdx >= 0 &&
        g_State.cutsceneUI.selectedEntryIdx < static_cast<int>(g_State.cutsceneLib.entries.size())) {
        auto& ce = g_State.cutsceneLib.entries[g_State.cutsceneUI.selectedEntryIdx];
        ce.rawDefText = g_State.cutsceneUI.editorBuffer;
        std::string csErr;
        if (g_State.cutsceneLib.SaveEntryToDisk(ce, csErr)) {
            g_State.cutsceneUI.scriptDirty = false;
            g_State.cutsceneUI.statusMsg = "Saved " + ce.name + " -> " + ce.sourceFileName;
            parts.push_back("Saved cutscene " + ce.name);
        }
        else {
            g_State.cutsceneUI.statusMsg = "Save failed: " + csErr;
        }
    }

    std::string prefix;
    for (size_t i = 0; i < parts.size(); ++i) {
        if (i > 0) prefix += " | ";
        prefix += parts[i];
    }

    if (hadTerrainVisualChange && g_State.world.loaded) {
        bool useIncremental = !forceFullStb && !dirtyTerrainMaps.empty();
        g_State.smartSaveStatus = prefix.empty() ? "Compiling STB..." : (prefix + " | Compiling STB...");
        StartAsyncStbCompile(useIncremental, dirtyTerrainMaps, prefix);
        return;
    }

    if (prefix.empty()) {
        g_State.smartSaveStatus = "Nothing to save.";
    }
    else {
        g_State.smartSaveStatus = prefix;
    }
}

inline bool CreateNewMapInWorld(int mapX, int mapY, int sizeX, int sizeY, const std::string& rawSavePath, std::string& outErr) {
    if (rawSavePath.empty()) return false;
    fs::path levPath(rawSavePath);
    if (detail::ToLowerCopy(levPath.extension().string()) != ".lev") {
        levPath.replace_extension(".lev");
    }

    if (!WriteNewFlatLevAndTng(levPath.string(), sizeX, sizeY, outErr)) {
        return false;
    }

    PushWorldUndo();

    int nextId = 1;
    int maxUID = g_State.world.mapUIDCount;
    for (const auto& m : g_State.world.maps) {
        nextId = (std::max)(nextId, m.id + 1);
        maxUID = (std::max)(maxUID, m.mapUID + 1);
    }
    int newUID = maxUID;
    g_State.world.mapUIDCount = newUID + 1;

    // Compute relative LevelName for .wld if inside levelsBaseDir
    std::string relLevelName = levPath.string();
    if (!g_State.world.levelsBaseDir.empty()) {
        std::error_code ec;
        fs::path rel = fs::relative(levPath, fs::path(g_State.world.levelsBaseDir), ec);
        if (!ec && !rel.empty() && rel.string().rfind("..", 0) != 0) {
            relLevelName = rel.string();
            std::replace(relLevelName.begin(), relLevelName.end(), '/', '\\');
        }
    }
    std::string shortName = detail::ExtractShortName(levPath.string());

    WldMapEntry entry;
    entry.id = nextId;
    entry.mapUID = newUID;
    entry.mapX = mapX;
    entry.mapY = mapY;
    entry.sizeX = sizeX;
    entry.sizeY = sizeY;
    entry.sizeFromLev = true;
    entry.levExistsOnDisk = true;
    entry.levelName = relLevelName;
    entry.shortName = shortName;
    entry.levelScriptName = shortName;
    entry.resolvedLevPath = levPath.string();
    fs::path tngP = levPath;
    tngP.replace_extension(".tng");
    entry.resolvedTngPath = tngP.string();
    entry.tngExistsOnDisk = fs::exists(tngP);
    entry.regionIndex = -1;

    g_State.world.maps.push_back(entry);
    int newIdx = static_cast<int>(g_State.world.maps.size()) - 1;
    RebuildWorldLinks(g_State.world);
    g_State.selectedMapIdx = newIdx;
    g_State.selectedRegionIdx = -1;
    g_State.wldDirty = true;
    g_State.stbRecompileNeeded = true;
    if (g_State.renderer3D.HasStbWorld()) {
        if (g_State.loadedEditMapSet.insert(newIdx).second) g_State.loadedEditMapIndices.push_back(newIdx);
        SyncEditSessionToRenderer(false);
    }
    return true;
}

inline void SaveWorldEditorSettingsToConfig() {
    g_AppConfig.WorldEditorLeftPanelOpen = g_State.showLeftPanel;
    g_AppConfig.WorldEditorRightPanelOpen = g_State.showRightPanel;
    g_AppConfig.WorldEditorLeftPanelWidth = g_State.leftPanelWidth;
    g_AppConfig.WorldEditorRightPanelWidth = g_State.rightPanelWidth;
    g_AppConfig.WorldEditorShowCompass = g_State.showCompass;
    g_AppConfig.WorldEditorKeepSeesMapsAsStb = g_State.keepSeesMapsAsStb;
    g_AppConfig.WorldEditorVSyncInterval = g_VSyncInterval;
    g_AppConfig.WorldEditorMsaaSamples = g_State.renderer3D.msaaSamples;
    g_AppConfig.WorldEditorShadowResolution = g_State.renderer3D.shadowResolution;
    g_AppConfig.WorldEditorShadowDistanceMult = g_State.renderer3D.shadowDistanceMult;
    g_AppConfig.WorldEditorFrustumCulling = g_State.renderer3D.enableFrustumCulling;
    g_AppConfig.WorldEditorMeshLOD = g_State.renderer3D.enableMeshLOD;
    g_AppConfig.WorldEditorTerrainLOD = g_State.renderer3D.enableTerrainLOD;
    g_AppConfig.WorldEditorLodDistanceScale = g_State.renderer3D.lodDistanceScale;
    g_AppConfig.WorldEditorFloraDistanceScale = g_State.renderer3D.floraDistanceScale;
    g_AppConfig.WorldEditorParticleRadius = g_State.renderer3D.particleRadius;
    g_AppConfig.WorldEditorFlySpeed = g_State.renderer3D.moveSpeed;
    g_AppConfig.WorldEditorFovDeg = g_State.editorFovDeg;
    g_AppConfig.WorldEditorAutoDayNight = g_State.animateTime;
    g_AppConfig.WorldEditorTimeOfDay = g_State.timeOfDay;
    g_AppConfig.WorldEditorTimeOfDaySpeed = g_State.timeOfDaySpeed;
    g_AppConfig.WorldEditorSurveyOpacity = g_State.renderer3D.overlayIntensity;
    g_AppConfig.WorldEditorShowGrid = g_State.showGrid;
    g_AppConfig.WorldEditorShowLabels = g_State.showLabels;
    g_AppConfig.WorldEditorShowRegionOutlines = g_State.showRegionOutlines;
    g_AppConfig.WorldEditorColorMode2D = g_State.colorMode;
    g_AppConfig.WorldEditorShowStbBackdrop = g_State.renderer3D.showStbBackdrop;
    g_AppConfig.WorldEditorShowSkybox = g_State.showSkybox;
    g_AppConfig.WorldEditorShowWater = g_State.renderer3D.showWater;
    g_AppConfig.WorldEditorShowFlora = g_State.renderer3D.showFlora;
    g_AppConfig.WorldEditorShowObjects = g_State.renderer3D.showObjects;
    g_AppConfig.WorldEditorShowCreatures = g_State.renderer3D.showCreatures;
    g_AppConfig.WorldEditorShowMarkers = g_State.renderer3D.showMarkers;
    g_AppConfig.WorldEditorShowParticles = g_State.renderer3D.showParticles;
    g_AppConfig.WorldEditorShowLights = g_State.renderer3D.showLights;
    g_AppConfig.WorldEditorShowShadows = g_State.renderer3D.showShadows;
    g_AppConfig.WorldEditorShowBloom = g_State.renderer3D.showBloom;
    g_AppConfig.WorldEditorShowWeather = g_State.renderer3D.showWeather;
    g_AppConfig.WorldEditorShowFog = g_State.renderer3D.showFog;
    g_AppConfig.WorldEditorShowSunFlare = g_State.renderer3D.showSunFlare;
    g_AppConfig.WorldEditorTerrainBgFadeStart = g_State.renderer3D.terrainBgFadeStart;
    g_AppConfig.WorldEditorOnlyShowActiveSeesMaps = g_State.onlyShowActiveSeesMaps;
    g_AppConfig.WorldEditorShowOnScreenTooltips = g_State.showOnScreenTooltips;
    g_AppConfig.WorldEditorShowWireframe = g_State.renderer3D.showWireframe;
    g_AppConfig.WorldEditorShowFpsCounter = g_State.showFpsCounter;
    g_AppConfig.WorldEditorNavMode = g_State.renderer3D.navMode;
    g_AppConfig.WorldEditorFlatMovement = g_State.renderer3D.flatMovement;
    g_AppConfig.WorldEditorInvertMouseY = g_State.renderer3D.invertMouseY;
    g_AppConfig.WorldEditorRmbWheelSpeed = g_State.renderer3D.rmbWheelSpeed;
    g_AppConfig.WorldEditorMouseSensitivity = g_State.renderer3D.mouseSensitivity;
    SaveConfig();
}

inline void LoadWorldEditorSettingsFromConfig() {
    g_State.showLeftPanel = g_AppConfig.WorldEditorLeftPanelOpen;
    g_State.showRightPanel = false; // Always start with right inspector minimized
    g_State.leftPanelWidth = std::clamp(g_AppConfig.WorldEditorLeftPanelWidth, 200.0f, 520.0f);
    g_State.rightPanelWidth = std::clamp(g_AppConfig.WorldEditorRightPanelWidth, 220.0f, 560.0f);
    g_State.showCompass = g_AppConfig.WorldEditorShowCompass;
    g_State.showFpsCounter = g_AppConfig.WorldEditorShowFpsCounter;
    g_State.keepSeesMapsAsStb = g_AppConfig.WorldEditorKeepSeesMapsAsStb;
    g_VSyncInterval = std::clamp(g_AppConfig.WorldEditorVSyncInterval, 0, 4);
    g_State.renderer3D.msaaSamples = g_AppConfig.WorldEditorMsaaSamples;
    g_State.renderer3D.shadowResolution = g_AppConfig.WorldEditorShadowResolution;
    g_State.renderer3D.shadowDistanceMult = g_AppConfig.WorldEditorShadowDistanceMult;
    g_State.renderer3D.enableFrustumCulling = g_AppConfig.WorldEditorFrustumCulling;
    g_State.renderer3D.enableMeshLOD = g_AppConfig.WorldEditorMeshLOD;
    g_State.renderer3D.enableTerrainLOD = g_AppConfig.WorldEditorTerrainLOD;
    g_State.renderer3D.lodDistanceScale = g_AppConfig.WorldEditorLodDistanceScale;
    g_State.renderer3D.floraDistanceScale = g_AppConfig.WorldEditorFloraDistanceScale;
    g_State.renderer3D.particleRadius = g_AppConfig.WorldEditorParticleRadius;
    g_State.renderer3D.moveSpeed = g_AppConfig.WorldEditorFlySpeed;
    g_State.renderer3D.navMode = std::clamp(g_AppConfig.WorldEditorNavMode, 0, 2);
    g_State.renderer3D.flatMovement = g_AppConfig.WorldEditorFlatMovement;
    g_State.renderer3D.invertMouseY = g_AppConfig.WorldEditorInvertMouseY;
    g_State.renderer3D.rmbWheelSpeed = g_AppConfig.WorldEditorRmbWheelSpeed;
    g_State.renderer3D.mouseSensitivity = std::clamp(g_AppConfig.WorldEditorMouseSensitivity, 0.25f, 3.0f);
    g_State.editorFovDeg = g_AppConfig.WorldEditorFovDeg;
    g_State.animateTime = g_AppConfig.WorldEditorAutoDayNight;
    g_State.timeOfDay = g_AppConfig.WorldEditorTimeOfDay;
    g_State.timeOfDaySpeed = g_AppConfig.WorldEditorTimeOfDaySpeed;
    g_State.renderer3D.overlayIntensity = g_AppConfig.WorldEditorSurveyOpacity;
    g_State.showGrid = g_AppConfig.WorldEditorShowGrid;
    g_State.showLabels = g_AppConfig.WorldEditorShowLabels;
    g_State.showRegionOutlines = g_AppConfig.WorldEditorShowRegionOutlines;
    g_State.colorMode = g_AppConfig.WorldEditorColorMode2D;
    g_State.renderer3D.showStbBackdrop = g_AppConfig.WorldEditorShowStbBackdrop;
    g_State.showSkybox = g_AppConfig.WorldEditorShowSkybox;
    g_State.renderer3D.showWater = g_AppConfig.WorldEditorShowWater;
    g_State.renderer3D.showFlora = g_AppConfig.WorldEditorShowFlora;
    g_State.renderer3D.showObjects = g_AppConfig.WorldEditorShowObjects;
    g_State.renderer3D.showCreatures = g_AppConfig.WorldEditorShowCreatures;
    g_State.renderer3D.showMarkers = g_AppConfig.WorldEditorShowMarkers;
    g_State.renderer3D.showParticles = g_AppConfig.WorldEditorShowParticles;
    g_State.renderer3D.showLights = g_AppConfig.WorldEditorShowLights;
    g_State.renderer3D.showShadows = g_AppConfig.WorldEditorShowShadows;
    g_State.renderer3D.showBloom = g_AppConfig.WorldEditorShowBloom;
    g_State.renderer3D.showWeather = g_AppConfig.WorldEditorShowWeather;
    g_State.renderer3D.showFog = g_AppConfig.WorldEditorShowFog;
    g_State.renderer3D.showSunFlare = g_AppConfig.WorldEditorShowSunFlare;
    g_State.renderer3D.terrainBgFadeStart = g_AppConfig.WorldEditorTerrainBgFadeStart;
    g_State.onlyShowActiveSeesMaps = g_AppConfig.WorldEditorOnlyShowActiveSeesMaps;
    g_State.showOnScreenTooltips = g_AppConfig.WorldEditorShowOnScreenTooltips;
    g_State.renderer3D.showWireframe = g_AppConfig.WorldEditorShowWireframe;
    g_State.renderer3D.wireframeOnly = false;
    RefreshStbVisibilityFilter();
}

// Full teardown when quitting to Frontend so any Bank Editor changes are freshly reloaded next time (#10)
inline void ShutdownWorldEditor() {
    if (g_State.stbWorkerThread.joinable()) {
        g_State.stbCancelRequested.store(true);
        g_State.stbWorkerThread.join();
    }
    g_State.stbCompiling.store(false);
    g_State.stbCancelRequested.store(false);
    g_State.stbCompileFinishedPending = false;

    // Unbind any D3D11 shader resources before releasing COM objects so the GPU context never retains stale SRVs
    if (g_pd3dDeviceContext) {
        ID3D11ShaderResourceView* nullSrvs[16] = {};
        g_pd3dDeviceContext->PSSetShaderResources(0, 16, nullSrvs);
    }

    g_State.thingPreviewRenderer.Release();
    g_State.showThingMeshPreview = false;
    g_State.previewThingDefName.clear();
    g_State.previewThingMeshName.clear();
    g_State.previewThingError.clear();

    g_State.floraPreviewRenderer.Shutdown();
    g_State.floraBuilder = FloraBuilderState{};
    g_State.cutscenePlayer.Stop(g_State.renderer3D, g_State.timeOfDay, g_State.envThemeIdx);
    g_State.cutsceneLib.Clear();
    g_State.cutsceneUI.Reset();
    g_State.measureToolActive = false;
    g_State.measureHasA = g_State.measureHasB = false;

    g_State.renderer3D.Shutdown();
    g_State.skyRenderer.Shutdown();
    g_State.assets.Shutdown();
    g_State.envSys.Clear();
    egostb::BankResolver::instance().clear();

    g_State.world = WldWorld{};
    g_State.loadedEditMapIndices.clear();
    g_State.loadedEditMapSet.clear();
    g_State.selectedMapIndices.clear();
    g_State.worldUndoStack.clear();
    g_State.worldRedoStack.clear();
    g_State.discoveredWlds.clear();
    g_State.selectedMapIdx = -1;
    g_State.selectedRegionIdx = -1;
    g_State.hoveredMapIdx = -1;
    g_State.hoveredStbMapIdx = -1;
    g_State.was3DViewportHovered = false;
    g_State.gizmo.selectedThingIdx = -1;
    g_State.map2DTool = EMap2DTool::None;
    g_State.map2DToolTargetIdx = -1;
    g_State.inspectorMode = WorldEditorState::EInspectorMode::None;
    g_State.viewMode = EViewMode::World2D;
    g_State.activeMode = EEditorMode::World;
    g_State.wldDirty = false;
    g_State.stbRecompileNeeded = false;
    g_State.hasBlendedEnv = false;
    g_State.lastEnvTargetIdx = -1;
    g_State.needsFit = true;
    g_State.openGraphicsSettingsModal = false;
    g_State.openKeybindingsModal = false;
    g_State.listeningForRebind = nullptr;
    g_State.initialized = false;
}

// Opens the standalone 3D Mesh Preview window for a Thing definition (on double-click #9)
inline void OpenThingMeshPreview(const std::string& defName) {
    g_State.previewThingDefName = defName;
    g_State.previewThingMeshName.clear();
    g_State.previewThingError.clear();
    g_State.showThingMeshPreview = true;

    g_State.assets.EnsureGameAssetsLoaded(g_AppConfig.GameRootPath);
    std::string meshName;
    if (const auto* def = g_State.assets.objectDefs.Find(defName)) {
        if (!def->meshName.empty()) {
            meshName = def->meshName;
        }
        else if (!def->extraMeshes.empty()) {
            meshName = def->extraMeshes[0];
        }
        else if (!def->bodyPartTorsos.empty()) {
            meshName = def->bodyPartTorsos[0];
        }
        else if (!def->bodyPartHeads.empty()) {
            meshName = def->bodyPartHeads[0];
        }
    }
    if (meshName.empty()) meshName = defName;
    g_State.previewThingMeshName = meshName;

    std::vector<uint8_t> raw;
    uint32_t entryType = 0;
    bool ok = false;
    if (!meshName.empty() && meshName[0] == '#') {
        try {
            uint32_t id = static_cast<uint32_t>(std::stoul(meshName.substr(1)));
            ok = egostb::BankResolver::instance().getRawMeshDataLOD(id, 0, raw, entryType);
        } catch (...) {}
    }
    else {
        ok = egostb::BankResolver::instance().getRawMeshDataLOD(meshName, 0, raw, entryType);
    }

    if (!ok || raw.empty()) {
        g_State.previewThingError = "Mesh '" + meshName + "' not found in graphics.big.";
        return;
    }

    C3DMeshContent parsed;
    if (!parsed.Parse(raw, static_cast<int>(entryType)) || !parsed.IsParsed) {
        g_State.previewThingError = "Failed to parse mesh '" + meshName + "'.";
        return;
    }

    if (!g_pd3dDevice) {
        g_State.previewThingError = "D3D11 device unavailable.";
        return;
    }

    g_State.thingPreviewRenderer.Initialize(g_pd3dDevice);
    std::vector<MeshRenderer::RenderMaterial> mats;
    mats.reserve(parsed.Materials.size());
    for (const auto& pm : parsed.Materials) {
        MeshRenderer::RenderMaterial rm;
        if (pm.DiffuseMapID > 0) {
            rm.Diffuse = g_State.assets.GetOrCreateStandaloneTextureSRVById(static_cast<uint32_t>(pm.DiffuseMapID));
        }
        if (pm.BumpMapID > 0) {
            rm.Bump = g_State.assets.GetOrCreateStandaloneTextureSRVById(static_cast<uint32_t>(pm.BumpMapID));
        }
        if (pm.ReflectionMapID > 0) {
            rm.Specular = g_State.assets.GetOrCreateStandaloneTextureSRVById(static_cast<uint32_t>(pm.ReflectionMapID));
        }
        rm.SelfIllumination = (pm.SelfIllumination > 0) ? (static_cast<float>(pm.SelfIllumination) / 255.0f) : 0.0f;
        mats.push_back(rm);
    }
    g_State.thingPreviewRenderer.SetMaterials(mats);
    g_State.thingPreviewRenderer.UploadMesh(g_pd3dDevice, parsed, true);
}

inline void CloseFloraBuilderMode() {
    g_State.floraPreviewRenderer.Shutdown();
    g_State.floraBuilder = FloraBuilderState{};
    g_State.cutscenePlayer.Stop(g_State.renderer3D, g_State.timeOfDay, g_State.envThemeIdx);
    g_State.cutsceneLib.Clear();
    g_State.cutsceneUI.Reset();
    g_State.showRightPanel = false;
}

inline void EnsureInitialized() {
    if (g_State.initialized) return;
    g_State.initialized = true;
    g_State.assets.EnsureGameAssetsLoaded(g_AppConfig.GameRootPath);
    g_State.envSys.LoadFromGameRoot(g_AppConfig.GameRootPath);
    g_State.envThemeIdx = g_State.envSys.FindThemeIndex("ENVIRONMENT_THEME1");
    if (g_State.envThemeIdx < 0) g_State.envThemeIdx = 0;
    DiscoverWorldFiles();

    if (!g_State.discoveredWlds.empty()) {
        std::string pick = g_State.discoveredWlds[0];
        for (const auto& p : g_State.discoveredWlds) {
            if (detail::ToLowerCopy(fs::path(p).filename().string()) == "finalalbion.wld") {
                pick = p;
                break;
            }
        }
        OpenWorldFile(pick);
    }
    LoadWorldEditorSettingsFromConfig();
}

// Background-safe asset preload invoked by the BankExplorer World Editor Loading Modal (#1)
inline void PreloadWorldEditorAssets(std::function<void(const std::string&)> setStatus) {
    if (setStatus) setStatus("Loading terrain themes, texture & mesh banks...");
    g_State.assets.EnsureGameAssetsLoaded(g_AppConfig.GameRootPath);
    if (setStatus) setStatus("Loading sky & environment definitions...");
    g_State.envSys.LoadFromGameRoot(g_AppConfig.GameRootPath);
    g_State.envThemeIdx = g_State.envSys.FindThemeIndex("ENVIRONMENT_THEME1");
    if (g_State.envThemeIdx < 0) g_State.envThemeIdx = 0;
    if (setStatus) setStatus("Discovering world (.wld) files...");
    DiscoverWorldFiles();
}

// Renames a map's .lev/.tng filename stem and updates all Region ContainsMap / SeesMap references (#6)
inline bool RenameMapInWorld(int mapIdx, const std::string& rawNewName, std::string& outErr) {
    if (mapIdx < 0 || mapIdx >= static_cast<int>(g_State.world.maps.size())) return false;
    std::string newStem = rawNewName;
    while (!newStem.empty() && (newStem.front() == ' ' || newStem.front() == '\t')) newStem.erase(newStem.begin());
    while (!newStem.empty() && (newStem.back() == ' ' || newStem.back() == '\t')) newStem.pop_back();
    if (newStem.size() > 4 && detail::ToLowerCopy(newStem.substr(newStem.size() - 4)) == ".lev") {
        newStem.resize(newStem.size() - 4);
    }
    if (newStem.empty() || newStem.find_first_of("\\/:*?\"<>|") != std::string::npos) {
        outErr = "Invalid level name.";
        return false;
    }

    auto& m = g_State.world.maps[mapIdx];
    if (m.shortName == newStem) return true;

    std::string oldLevelName = m.levelName;
    std::string oldShort = m.shortName;
    std::string oldLow = detail::NormalizeRelPath(oldLevelName);
    std::string oldShortLow = detail::ToLowerCopy(oldShort);

    // Build new relative levelName preserving directory prefix
    fs::path oldRelPath(oldLevelName);
    fs::path newRelPath = oldRelPath.has_parent_path() ? (oldRelPath.parent_path() / (newStem + ".lev")) : fs::path(newStem + ".lev");
    std::string newLevelName = newRelPath.string();
    std::replace(newLevelName.begin(), newLevelName.end(), '/', '\\');

    // Rename .lev and .tng on disk if present
    std::error_code ec;
    if (!m.resolvedLevPath.empty() && fs::exists(m.resolvedLevPath)) {
        fs::path oldDiskLev(m.resolvedLevPath);
        fs::path newDiskLev = oldDiskLev.parent_path() / (newStem + ".lev");
        if (detail::ToLowerCopy(oldDiskLev.string()) != detail::ToLowerCopy(newDiskLev.string()) && fs::exists(newDiskLev)) {
            outErr = "A .lev with that name already exists on disk.";
            return false;
        }
        fs::rename(oldDiskLev, newDiskLev, ec);
        if (ec) { outErr = "Failed to rename .lev: " + ec.message(); return false; }
        m.resolvedLevPath = newDiskLev.string();
        if (!m.resolvedTngPath.empty() && fs::exists(m.resolvedTngPath)) {
            fs::path oldDiskTng(m.resolvedTngPath);
            fs::path newDiskTng = oldDiskTng.parent_path() / (newStem + ".tng");
            fs::rename(oldDiskTng, newDiskTng, ec);
            if (!ec) m.resolvedTngPath = newDiskTng.string();
        }
    }

    PushWorldUndo();
    m.levelName = newLevelName;
    m.shortName = newStem;

    // Update every region's ContainsMap and SeesMap references
    for (auto& r : g_State.world.regions) {
        auto updateVec = [&](std::vector<std::string>& vec) {
            for (auto& s : vec) {
                if (detail::NormalizeRelPath(s) == oldLow ||
                    detail::ToLowerCopy(detail::ExtractShortName(s)) == oldShortLow) {
                    s = newLevelName;
                }
            }
        };
        updateVec(r.containsMapNames);
        updateVec(r.seesMapNames);
    }

    RebuildWorldLinks(g_State.world);
    g_State.wldDirty = true;
    g_State.stbRecompileNeeded = true;
    if (g_State.loadedEditMapSet.count(mapIdx)) {
        SyncEditSessionToRenderer(false);
    }
    return true;
}

// Rotates or flips a map (.lev heightmap/themes/gameCells + .tng Things) (#6 Transform)
inline bool TransformMapInWorld(int mapIdx, int op, std::string& outErr) {
    if (mapIdx < 0 || mapIdx >= static_cast<int>(g_State.world.maps.size())) return false;
    auto& m = g_State.world.maps[mapIdx];
    bool swapWH = (op == 0 || op == 1);
    int newW = swapWH ? m.sizeY : m.sizeX;
    int newH = swapWH ? m.sizeX : m.sizeY;
    if (swapWH && newW != m.sizeX) {
        if (m.mapX + newW > kWorldMapSize || m.mapY + newH > kWorldMapSize) {
            outErr = "Rotated map exceeds world bounds.";
            return false;
        }
        if (DoesBoxOverlapExistingMap(m.mapX, m.mapY, m.mapX + newW, m.mapY + newH, mapIdx)) {
            outErr = "Rotated map overlaps an adjacent map.";
            return false;
        }
    }
    // If map is currently loaded and dirty, save first so disk matches memory
    if (g_State.loadedEditMapSet.count(mapIdx) && g_State.renderer3D.HasAnyDirtyLev()) {
        int saved = 0;
        g_State.renderer3D.SaveDirtyLevFiles(saved, outErr);
    }
    if (g_State.loadedEditMapSet.count(mapIdx) && g_State.renderer3D.GetObjects().HasDirtyTng()) {
        int savedTng = 0;
        g_State.renderer3D.GetObjects().SaveDirtyTngFiles(savedTng, outErr);
    }

    int oldW = m.sizeX, oldH = m.sizeY;
    if (m.levExistsOnDisk && !m.resolvedLevPath.empty()) {
        int outW = 0, outH = 0;
        if (!TransformLevFileOnDisk(m.resolvedLevPath, op, outW, outH, outErr)) return false;
        newW = outW;
        newH = outH;
    }
    if (m.tngExistsOnDisk && !m.resolvedTngPath.empty()) {
        TransformTngFileOnDisk(m.resolvedTngPath, oldW, oldH, op);
    }

    PushWorldUndo();
    m.sizeX = newW;
    m.sizeY = newH;
    RebuildWorldLinks(g_State.world);
    g_State.wldDirty = true;
    g_State.stbRecompileNeeded = true;
    if (g_State.renderer3D.HasStbWorld()) {
        g_State.renderer3D.GetStbWorld().SuppressStbCoordUntilRecompile(m.mapX, m.mapY);
        if (m.levExistsOnDisk && g_State.loadedEditMapSet.insert(mapIdx).second) {
            g_State.loadedEditMapIndices.push_back(mapIdx);
        }
        SyncEditSessionToRenderer(false);
    }
    return true;
}

inline bool IsRegionAnyDirty(int rIdx) {
    if (rIdx < 0 || rIdx >= static_cast<int>(g_State.world.regions.size())) return false;
    const auto& reg = g_State.world.regions[rIdx];
    for (int cmIdx : reg.containsMapIndices) {
        if (cmIdx >= 0 && cmIdx < static_cast<int>(g_State.world.maps.size()) && g_State.loadedEditMapSet.count(cmIdx)) {
            const auto& cm = g_State.world.maps[cmIdx];
            if (g_State.renderer3D.IsMapDirty(cm.mapX, cm.mapY)) return true;
        }
    }
    if (g_State.renderer3D.GetObjects().HasDirtyTng()) return true;
    return false;
}

inline void RequestUnloadMapOrRegion(bool isRegion, int idx) {
    bool dirty = false;
    if (isRegion) {
        dirty = IsRegionAnyDirty(idx);
    }
    else if (idx >= 0 && idx < static_cast<int>(g_State.world.maps.size())) {
        const auto& m = g_State.world.maps[idx];
        dirty = (m.regionIndex >= 0) ? IsRegionAnyDirty(m.regionIndex)
            : (g_State.renderer3D.IsMapDirty(m.mapX, m.mapY) || g_State.renderer3D.GetObjects().HasDirtyTng());
    }
    if (dirty) {
        g_State.openUnloadConfirmModal = true;
        g_State.unloadConfirmIsRegion = isRegion;
        g_State.unloadConfirmIdx = idx;
    }
    else {
        if (isRegion && idx >= 0 && idx < static_cast<int>(g_State.world.regions.size())) {
            auto copyIdx = g_State.world.regions[idx].containsMapIndices;
            for (int mi : copyIdx) UnloadEditMap(mi);
        }
        else if (!isRegion) {
            UnloadMapOrParentRegion(idx);
        }
    }
}

inline void FitCameraToBounds(int minX, int minY, int maxX, int maxY, ImVec2 canvasSize) {
    float bw = static_cast<float>((std::max)(1, maxX - minX));
    float bh = static_cast<float>((std::max)(1, maxY - minY));
    g_State.camX = minX + bw * 0.5f;
    g_State.camY = minY + bh * 0.5f;
    float zx = (canvasSize.x * 0.88f) / bw;
    float zy = (canvasSize.y * 0.88f) / bh;
    g_State.zoom = std::clamp((std::min)(zx, zy), 0.01f, 8.0f);
    g_State.needsFit = false;
}

inline void FocusOnMap(int mapIdx, ImVec2 canvasSize) {
    if (mapIdx < 0 || mapIdx >= static_cast<int>(g_State.world.maps.size())) return;
    const auto& m = g_State.world.maps[mapIdx];
    FitCameraToBounds(m.mapX - 64, m.mapY - 64, m.mapX + m.sizeX + 64, m.mapY + m.sizeY + 64, canvasSize);
}

inline void FocusOnRegion(int regIdx, ImVec2 canvasSize) {
    if (regIdx < 0 || regIdx >= static_cast<int>(g_State.world.regions.size())) return;
    const auto& r = g_State.world.regions[regIdx];
    if (r.containsMapIndices.empty()) return;
    int minX = 10000000, minY = 10000000, maxX = -10000000, maxY = -10000000;
    for (int idx : r.containsMapIndices) {
        const auto& m = g_State.world.maps[idx];
        minX = (std::min)(minX, m.mapX);
        minY = (std::min)(minY, m.mapY);
        maxX = (std::max)(maxX, m.mapX + m.sizeX);
        maxY = (std::max)(maxY, m.mapY + m.sizeY);
    }
    FitCameraToBounds(minX - 64, minY - 64, maxX + 64, maxY + 64, canvasSize);
}

// Renders directly inside main.cpp's root "Main" window (matching BankExplorer's layout & gray/gold theme)
inline void DrawWorldEditorWindow(std::function<void()> onBackToHub) {
    EnsureInitialized();
    PollAsyncStbCompile();

    // --- Unified EgoCore Gray & Gold Theme (shared directly from BankExplorer.h) ---
    PushEgoCoreTheme();

    static ImVec2 lastCanvasSize(800, 600);
    bool quitToFrontendRequested = false;
    ImGuiIO& globalIO = ImGui::GetIO();

    // Global keyboard shortcuts (when not typing in a text input or rebinding / inside a modal)
    const bool allowGlobalShortcuts = !globalIO.WantTextInput && !g_State.listeningForRebind && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId);
    if (allowGlobalShortcuts) {
        if (g_Keybinds.ToggleLeftPanel.IsPressed()) {
            g_State.showLeftPanel = !g_State.showLeftPanel;
            g_AppConfig.WorldEditorLeftPanelOpen = g_State.showLeftPanel;
            g_State.suppressViewportPickFrames = 2;
            SaveConfig();
        }
        if (g_Keybinds.ToggleRightPanel.IsPressed()) {
            g_State.showRightPanel = !g_State.showRightPanel;
            g_AppConfig.WorldEditorRightPanelOpen = g_State.showRightPanel;
            g_State.suppressViewportPickFrames = 2;
            SaveConfig();
        }
        // Modes 1..8 hotkeys (rebindable via g_WEKeybinds)
        {
            EEditorMode prevMode = g_State.activeMode;
            if (g_WEKeybinds.ModeWorld.IsPressed()) g_State.activeMode = EEditorMode::World;
            else if (g_WEKeybinds.ModeHeight.IsPressed()) g_State.activeMode = EEditorMode::Height;
            else if (g_WEKeybinds.ModeWater.IsPressed()) g_State.activeMode = EEditorMode::Water;
            else if (g_WEKeybinds.ModeTheme.IsPressed()) g_State.activeMode = EEditorMode::EngineTheme;
            else if (g_WEKeybinds.ModeSurvey.IsPressed()) g_State.activeMode = EEditorMode::Survey;
            else if (g_WEKeybinds.ModeThing.IsPressed()) g_State.activeMode = EEditorMode::Thing;
            else if (g_WEKeybinds.ModeLighting.IsPressed()) {
                g_State.activeMode = EEditorMode::Lighting;
                g_State.lightingUI.selectedThemeIdx = g_State.envThemeIdx;
                g_State.showLeftPanel = true;
                g_State.showRightPanel = true;
            }
            else if (g_WEKeybinds.ModeCutscene.IsPressed()) {
                g_State.activeMode = EEditorMode::Cutscene;
                g_State.showLeftPanel = true;
                g_State.showRightPanel = false;
                g_State.viewMode = EViewMode::Landscape3D;
                g_State.cutsceneUI.validationDirty = true;
            }
            if (g_State.activeMode != prevMode) {
                if (prevMode == EEditorMode::Cutscene && g_State.cutscenePlayer.IsActive()) {
                    g_State.cutscenePlayer.Stop(g_State.renderer3D, g_State.timeOfDay, g_State.envThemeIdx);
                }
                if (g_State.activeMode == EEditorMode::Survey) {
                    g_State.renderer3D.SetOverlayMode(SurveyLayerToOverlay(g_State.surveyEditor.activeLayer), g_AppConfig.GameRootPath);
                }
                else if (prevMode == EEditorMode::Survey) {
                    g_State.renderer3D.SetOverlayMode(EOverlayMode::None, g_AppConfig.GameRootPath);
                }
            }
        }
        // Measure Distance Tool hotkey (rebindable, default M)
        if (g_WEKeybinds.MeasureTool.IsPressed()) {
            g_State.measureToolActive = !g_State.measureToolActive;
            g_State.measureHasA = false;
            g_State.measureHasB = false;
        }
        // Quick View / Display Toggle Shortcuts
        if (g_WEKeybinds.ToggleWireframe.IsPressed()) {
            g_State.renderer3D.showWireframe = !g_State.renderer3D.showWireframe;
            SaveWorldEditorSettingsToConfig();
        }
        if (g_WEKeybinds.ToggleCompass.IsPressed()) {
            g_State.showCompass = !g_State.showCompass;
            SaveWorldEditorSettingsToConfig();
        }
        if (g_WEKeybinds.ToggleFpsCounter.IsPressed()) {
            g_State.showFpsCounter = !g_State.showFpsCounter;
            SaveWorldEditorSettingsToConfig();
        }
        if (g_WEKeybinds.ToggleMarkers.IsPressed()) {
            g_State.renderer3D.showMarkers = !g_State.renderer3D.showMarkers;
            SaveWorldEditorSettingsToConfig();
        }
        if (g_WEKeybinds.ToggleDayNight.IsPressed()) {
            g_State.animateTime = !g_State.animateTime;
            SaveWorldEditorSettingsToConfig();
        }
        // Frame Selection / Fit Camera (default F)
        if (g_WEKeybinds.FrameSelection.IsPressed()) {
            if (g_State.viewMode == EViewMode::World2D) {
                if (g_State.selectedMapIdx >= 0) FocusOnMap(g_State.selectedMapIdx, lastCanvasSize);
                else if (g_State.selectedRegionIdx >= 0) FocusOnRegion(g_State.selectedRegionIdx, lastCanvasSize);
                else g_State.needsFit = true;
            }
            else {
                const auto& recsRef = g_State.renderer3D.GetObjects().GetTngRecords();
                if (g_State.activeMode == EEditorMode::Thing &&
                    g_State.gizmo.selectedThingIdx >= 0 &&
                    g_State.gizmo.selectedThingIdx < static_cast<int>(recsRef.size())) {
                    const auto& p = recsRef[g_State.gizmo.selectedThingIdx].posFable;
                    g_State.renderer3D.FrameBox(p.x - 8.0f, p.z - 4.0f, p.y - 8.0f, p.x + 8.0f, p.z + 10.0f, p.y + 8.0f);
                }
                else if (g_State.selectedMapIdx >= 0 && g_State.selectedMapIdx < static_cast<int>(g_State.world.maps.size())) {
                    const auto& m = g_State.world.maps[g_State.selectedMapIdx];
                    float minY = 0.0f, maxY = 48.0f;
                    for (const auto& c : g_State.renderer3D.GetChunks()) {
                        if (c.mapX == m.mapX && c.mapY == m.mapY) { minY = c.bmin.y; maxY = c.bmax.y; break; }
                    }
                    g_State.renderer3D.FrameBox(static_cast<float>(m.mapX), minY, static_cast<float>(m.mapY),
                        static_cast<float>(m.mapX + m.sizeX), maxY, static_cast<float>(m.mapY + m.sizeY));
                }
                else if (g_State.selectedRegionIdx >= 0 && g_State.selectedRegionIdx < static_cast<int>(g_State.world.regions.size())) {
                    const auto& r = g_State.world.regions[g_State.selectedRegionIdx];
                    if (!r.containsMapIndices.empty()) {
                        float mnX = 1e9f, mnZ = 1e9f, mxX = -1e9f, mxZ = -1e9f;
                        for (int mi : r.containsMapIndices) {
                            if (mi < 0 || mi >= static_cast<int>(g_State.world.maps.size())) continue;
                            const auto& m = g_State.world.maps[mi];
                            mnX = (std::min)(mnX, static_cast<float>(m.mapX));
                            mnZ = (std::min)(mnZ, static_cast<float>(m.mapY));
                            mxX = (std::max)(mxX, static_cast<float>(m.mapX + m.sizeX));
                            mxZ = (std::max)(mxZ, static_cast<float>(m.mapY + m.sizeY));
                        }
                        if (mnX < mxX) g_State.renderer3D.FrameBox(mnX, 0.0f, mnZ, mxX, 48.0f, mxZ);
                    }
                }
                else if (g_State.renderer3D.HasGeometry()) {
                    g_State.renderer3D.FrameBox(g_State.renderer3D.boundsMinX, g_State.renderer3D.boundsMinY, g_State.renderer3D.boundsMinZ,
                        g_State.renderer3D.boundsMaxX, g_State.renderer3D.boundsMaxY, g_State.renderer3D.boundsMaxZ);
                }
            }
        }
        if (g_WEKeybinds.Save.IsPressed()) PerformSmartSave();
        if (ImGui::IsKeyPressed(ImGuiKey_Escape)) {
            g_State.map2DTool = EMap2DTool::None;
            g_State.map2DToolTargetIdx = -1;
            g_State.isDraggingNewMap = false;
            g_State.resizingEdgeMapIdx = -1;
            g_State.resizingEdgeMask = 0;
            g_State.measureToolActive = false;
            g_State.measureHasA = false;
            g_State.measureHasB = false;
        }
        if (g_WEKeybinds.Undo.IsPressed()) {
            if (g_State.activeMode == EEditorMode::World) UndoWorld();
            else if (g_State.activeMode == EEditorMode::Height) g_State.heightEditor.Undo(g_State.renderer3D);
            else if (g_State.activeMode == EEditorMode::Water) g_State.waterEditor.Undo(g_State.renderer3D);
            else if (g_State.activeMode == EEditorMode::EngineTheme) g_State.themeEditor.Undo(g_State.renderer3D);
            else if (g_State.activeMode == EEditorMode::Survey) g_State.surveyEditor.Undo(g_State.renderer3D);
            else if (g_State.activeMode == EEditorMode::Thing) {
                int rIdx = g_State.thingEditor.Undo(g_State.renderer3D.GetObjects(), g_State.gizmo.selectedThingIdx);
                if (rIdx >= -1) g_State.gizmo.selectedThingIdx = rIdx;
            }
            else if (g_State.activeMode == EEditorMode::Lighting) {
                g_State.envSys.Undo();
            }
        }
        // Redo (rebindable, default Ctrl+Shift+Z, plus Ctrl+Y fallback when ToggleRightPanel isn't bound to Ctrl+Y)
        if (g_WEKeybinds.Redo.IsPressed() ||
            (globalIO.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_Y) && !g_Keybinds.ToggleRightPanel.IsPressed())) {
            if (g_State.activeMode == EEditorMode::World) RedoWorld();
            else if (g_State.activeMode == EEditorMode::Height) g_State.heightEditor.Redo(g_State.renderer3D);
            else if (g_State.activeMode == EEditorMode::Water) g_State.waterEditor.Redo(g_State.renderer3D);
            else if (g_State.activeMode == EEditorMode::EngineTheme) g_State.themeEditor.Redo(g_State.renderer3D);
            else if (g_State.activeMode == EEditorMode::Survey) g_State.surveyEditor.Redo(g_State.renderer3D);
            else if (g_State.activeMode == EEditorMode::Thing) {
                int rIdx = g_State.thingEditor.Redo(g_State.renderer3D.GetObjects(), g_State.gizmo.selectedThingIdx);
                if (rIdx >= -1) g_State.gizmo.selectedThingIdx = rIdx;
            }
            else if (g_State.activeMode == EEditorMode::Lighting) {
                g_State.envSys.Redo();
            }
        }
        if (g_State.activeMode == EEditorMode::World && g_WEKeybinds.DeleteSelected.IsPressed()) {
            if (g_State.selectedMapIdx >= 0 && g_State.viewMode == EViewMode::World2D) {
                g_State.openDeleteConfirmModal = true;
                g_State.deleteConfirmIsRegion = false;
                g_State.deleteConfirmIdx = g_State.selectedMapIdx;
            }
            else if (g_State.selectedRegionIdx >= 0 && g_State.selectedMapIdx < 0) {
                g_State.openDeleteConfirmModal = true;
                g_State.deleteConfirmIsRegion = true;
                g_State.deleteConfirmIdx = g_State.selectedRegionIdx;
            }
        }
    }

    auto switchTo2DMode = [&]() {
        if (g_State.viewMode == EViewMode::Landscape3D) {
            // Rule #7: Sync 3D (X, Z) look-center -> 2D (X, Y) coordinates
            float tx = g_State.renderer3D.camPos.x;
            float tz = g_State.renderer3D.camPos.z;
            DirectX::XMFLOAT3 fwd = {
                std::sin(g_State.renderer3D.camYaw) * std::cos(g_State.renderer3D.camPitch),
                std::sin(g_State.renderer3D.camPitch),
                std::cos(g_State.renderer3D.camYaw) * std::cos(g_State.renderer3D.camPitch)
            };
            float hitT = 0.0f;
            if (g_State.renderer3D.RayIntersectTerrain(g_State.renderer3D.camPos, fwd, hitT) && hitT > 0.1f && hitT < 1200.0f) {
                tx = g_State.renderer3D.camPos.x + fwd.x * hitT;
                tz = g_State.renderer3D.camPos.z + fwd.z * hitT;
            }
            else if (fwd.y < -0.05f) {
                float planeY = 20.0f;
                float t = std::clamp((planeY - g_State.renderer3D.camPos.y) / fwd.y, 0.0f, 600.0f);
                tx = g_State.renderer3D.camPos.x + fwd.x * t;
                tz = g_State.renderer3D.camPos.z + fwd.z * t;
            }
            g_State.camX = tx;
            g_State.camY = tz;
            g_State.needsFit = false;
        }
        g_State.viewMode = EViewMode::World2D;
    };

    auto switchTo3DMode = [&]() {
        bool was2D = (g_State.viewMode == EViewMode::World2D);
        g_State.viewMode = EViewMode::Landscape3D;
        g_State.map2DTool = EMap2DTool::None;
        g_State.map2DToolTargetIdx = -1;
        g_State.resizingEdgeMapIdx = -1;
        g_State.resizingEdgeMask = 0;

        if (!g_State.renderer3D.HasGeometry() && g_State.world.loaded && !g_State.renderer3D.HasStbWorld()) {
            if (g_State.selectedMapIdx >= 0) LoadMapIn3D(g_State.selectedMapIdx, false, false, false, false);
            else if (g_State.selectedRegionIdx >= 0) LoadRegionIn3D(g_State.selectedRegionIdx, false, false, false, false);
            else {
                for (int i = 0; i < static_cast<int>(g_State.world.maps.size()); ++i) {
                    if (g_State.world.maps[i].levExistsOnDisk && !g_State.world.maps[i].isSea) {
                        g_State.selectedMapIdx = i;
                        g_State.selectedRegionIdx = g_State.world.maps[i].regionIndex;
                        LoadMapIn3D(i, false, false, false, false);
                        break;
                    }
                }
            }
        }
        if (g_State.world.loaded && g_State.renderer3D.HasStbWorld()) {
            g_State.assets.EnsureGameAssetsLoaded(g_AppConfig.GameRootPath);
        }

        // Rule #7: Sync 2D (camX, camY) -> 3D (X, Z) coordinates seamlessly
        if (was2D && g_State.world.loaded && !g_State.needsFit) {
            float tx = g_State.camX;
            float tz = g_State.camY;
            float ty = 20.0f;
            if (!g_State.renderer3D.SampleTerrainHeight(tx, tz, ty)) {
                for (const auto& sm : g_State.renderer3D.GetStbWorld().GetMaps()) {
                    if (tx >= sm.bmin.x && tx <= sm.bmax.x && tz >= sm.bmin.z && tz <= sm.bmax.z) {
                        ty = (sm.bmin.y + sm.bmax.y) * 0.5f;
                        break;
                    }
                }
            }
            float hOff = std::clamp(90.0f / (std::max)(0.25f, g_State.zoom * 2.0f), 45.0f, 340.0f);
            g_State.renderer3D.camPos = { tx, ty + hOff, tz - hOff };
            g_State.renderer3D.camYaw = 0.0f;
            g_State.renderer3D.camPitch = -0.785398f; // -45 deg: looks straight at (tx, ty, tz)
        }
    };

    // Toggle between 2D World Map and 3D Landscape (rebindable, default Ctrl+Q)
    if (allowGlobalShortcuts && g_WEKeybinds.Toggle2D3D.IsPressed()) {
        if (g_State.viewMode == EViewMode::World2D) switchTo3DMode();
        else switchTo2DMode();
    }

    struct ModeButtonDef {
        EEditorMode mode;
        const char* name;
        const char* desc;
        ImTextureID* tex;
        ImVec4 accent;
    };
    static ModeButtonDef kModes[8] = {
        { EEditorMode::World,       "World Mode",        "World map, regions, visibility, lock/load maps (2D & 3D)",       &g_WorldModeTexture,       ImVec4(0.93f, 0.75f, 0.30f, 1.0f) },
        { EEditorMode::Height,      "Height Mode",       "Terrain heightmap sculpting, erosion, terrace, spline, noise & fractal", &g_HeightModeTexture, ImVec4(0.92f, 0.50f, 0.28f, 1.0f) },
        { EEditorMode::Water,       "Water Mode",        "Lakes, seas, rivers, remove water & water surface sculpting",     &g_WaterModeTexture,       ImVec4(0.28f, 0.68f, 0.94f, 1.0f) },
        { EEditorMode::EngineTheme, "Theme Mode",        "Paint, blend, spline, replace terrain themes & local detail flora", &g_EngineThemeModeTexture, ImVec4(0.36f, 0.80f, 0.45f, 1.0f) },
        { EEditorMode::Survey,      "Survey Mode",       "Environment, sound, passability, nav generator, reflections & minimap", &g_SurveyModeTexture, ImVec4(0.70f, 0.46f, 0.92f, 1.0f) },
        { EEditorMode::Thing,       "Thing Mode",        "Create, spline-place, magnet-snap, inspect CTCs, link, tracks & animate", &g_ThingModeTexture, ImVec4(0.92f, 0.38f, 0.50f, 1.0f) },
        { EEditorMode::Lighting,    "Lighting Mode",     "Edit environment.def, LUT colours, sky/clouds, fog, shadows & bloom", &g_LightingModeTexture, ImVec4(0.98f, 0.86f, 0.38f, 1.0f) },
        { EEditorMode::Cutscene,    "Cutscene Mode",     "Edit & play CCutsceneDef scripts in split-screen with timeline & cameras", &g_CutsceneModeTexture, ImVec4(0.35f, 0.88f, 0.88f, 1.0f) },
    };

    auto setHoverTip = [](const char* tip) {
        if (tip && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
            ImGui::BeginTooltip();
            ImGui::PushTextWrapPos(ImGui::GetFontSize() * 26.0f);
            ImGui::TextUnformatted(tip);
            ImGui::PopTextWrapPos();
            ImGui::EndTooltip();
        }
    };

    // --- TOP BAR: Left (File / Settings / View / About) | Center (8 Colored Mode Icons) | Right (Undo/Redo + Smart Save) ---
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.13f, 0.13f, 0.16f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.85f, 0.70f, 0.30f, 0.32f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8.0f, 5.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 6.0f);

    const float topBarH = 44.0f;
    if (ImGui::BeginChild("##WE_TopBar", ImVec2(0, topBarH), true, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
        const float barW = ImGui::GetWindowWidth();
        const float itemH = 30.0f;
        const float padY = (topBarH - itemH) * 0.5f;

        auto drawMenuTrigger = [&](const char* label, const char* popupId) {
            ImGui::SetCursorPosY(padY + 2.0f);
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.18f, 0.18f, 0.22f, 1.00f));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.35f, 0.30f, 0.20f, 1.00f));
            ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.45f, 0.38f, 0.20f, 1.00f));
            if (ImGui::Button(label, ImVec2(0.0f, itemH - 4.0f))) {
                ImGui::OpenPopup(popupId);
            }
            ImGui::PopStyleColor(3);
            ImGui::SameLine(0.0f, 4.0f);
        };

        auto beginThemedMenuPopup = [](const char* popupId) -> bool {
            ImGui::PushStyleColor(ImGuiCol_PopupBg, ImVec4(0.09f, 0.10f, 0.13f, 0.98f));
            ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.85f, 0.70f, 0.30f, 0.45f));
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12.0f, 10.0f));
            ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, 8.0f);
            bool open = ImGui::BeginPopup(popupId);
            if (!open) {
                ImGui::PopStyleVar(2);
                ImGui::PopStyleColor(2);
            }
            return open;
        };
        auto endThemedMenuPopup = []() {
            ImGui::EndPopup();
            ImGui::PopStyleVar(2);
            ImGui::PopStyleColor(2);
        };

        // 1. LEFT: File / Settings / View / About
        drawMenuTrigger("File", "##WE_FilePopup");
        if (beginThemedMenuPopup("##WE_FilePopup")) {
            if (ImGui::MenuItem("Return to Main Menu")) {
                quitToFrontendRequested = true;
            }
            setHoverTip("Save editor settings, unload World Editor resources, and return to the EgoCore Hub.");
            ImGui::Separator();
            if (ImGui::MenuItem("Create New World (.wld)...")) {
                std::string initDir;
                if (!g_AppConfig.GameRootPath.empty()) {
                    fs::path levelsDir = fs::path(g_AppConfig.GameRootPath) / "Data" / "Levels";
                    if (fs::exists(levelsDir)) initDir = levelsDir.string();
                }
                std::string chosen = SaveFileDialog(
                    "Fable World Files (*.wld)\0*.wld\0All Files (*.*)\0*.*\0",
                    initDir.empty() ? nullptr : initDir.c_str(),
                    "wld");
                if (!chosen.empty()) {
                    std::string err;
                    if (!CreateNewWorldFile(chosen, err)) {
                        g_State.lastError = err;
                    }
                }
            }
            setHoverTip("Create a brand-new .wld world file along with its companion .gtg global things file and level folder.");
            if (ImGui::MenuItem("Open World (.wld)...")) {
                std::string chosen = OpenFileDialog("Fable World Files\0*.wld\0All Files\0*.*\0");
                if (!chosen.empty()) OpenWorldFile(chosen);
            }
            setHoverTip("Open a Fable .wld world definition file.");
            if (ImGui::MenuItem("Open Single Level (.lev) in 3D...")) {
                std::string chosen = OpenFileDialog("Fable Level Files\0*.lev\0All Files\0*.*\0");
                if (!chosen.empty()) LoadStandaloneLevIn3D(chosen);
            }
            setHoverTip("Load an individual .lev terrain file directly into the 3D viewport.");
            ImGui::Separator();
            ImGui::BeginDisabled(!g_State.world.loaded || g_State.stbCompiling.load());
            if (ImGui::MenuItem("Recompile STB (Full World)")) {
                StartAsyncStbCompile(false, {}, "");
            }
            ImGui::EndDisabled();
            setHoverTip("Rebuild the full Static Terrain Bank (.stb) archive for the currently loaded world.");
            if (ImGui::MenuItem("Decompile WAD (.WAD)...")) {
                std::string path = OpenFileDialog("WAD Files\0*.wad\0All Files\0*.*\0");
                if (!path.empty()) WADBackend::StartManualUnpack(path);
            }
            setHoverTip("Extract all packed .lev and .tng level files from a Fable .WAD archive.");
            if (ImGui::MenuItem("Compile WAD (.WAD)...")) {
                WADBackend::OpenCompileWadModal(g_AppConfig.GameRootPath, g_State.world.filePath);
            }
            setHoverTip("Pack all .lev and .tng files referenced by a .wld world into a retail-compatible Fable .WAD archive.");
            ImGui::Separator();
            if (ImGui::MenuItem("Refresh Game Worlds")) {
                DiscoverWorldFiles();
            }
            setHoverTip("Rescan Data/Levels for available .wld world files.");
            if (!g_State.discoveredWlds.empty()) {
                ImGui::Separator();
                for (const auto& p : g_State.discoveredWlds) {
                    std::string fname = fs::path(p).filename().string();
                    bool isCurrent = (p == g_State.world.filePath);
                    if (ImGui::MenuItem(fname.c_str(), nullptr, isCurrent)) {
                        OpenWorldFile(p);
                    }
                }
            }
            endThemedMenuPopup();
        }

        drawMenuTrigger("Settings", "##WE_SettingsPopup");
        if (beginThemedMenuPopup("##WE_SettingsPopup")) {
            bool optChanged = false;
            if (ImGui::MenuItem("Graphics Settings...")) {
                g_State.openGraphicsSettingsModal = true;
            }
            setHoverTip("Open the Graphics Settings modal to adjust Low/Medium/High presets, VSync, MSAA, shadows, LODs, render distances, and FOV.");
            if (ImGui::MenuItem("Keybindings & Controls...")) {
                g_State.openKeybindingsModal = true;
            }
            setHoverTip("Configure World Editor keyboard shortcuts, rebind 3D movement keys, and choose your 3D camera navigation style.");

            ImGui::Separator();
            ImGui::TextColored(ImVec4(0.95f, 0.82f, 0.45f, 1.0f), "World & Streaming");
            optChanged |= ImGui::Checkbox("Keep SeesMaps as STB Backdrop", &g_State.keepSeesMapsAsStb);
            setHoverTip("Renders neighbouring SeesMap regions using the lightweight Static Terrain Bank instead of loading full editable .lev/.tng geometry.");
            if (ImGui::Checkbox("Show STB World Backdrop", &g_State.renderer3D.showStbBackdrop)) {
                g_State.onlyShowActiveSeesMaps = false;
                RefreshStbVisibilityFilter();
                optChanged = true;
            }
            setHoverTip("Toggles rendering of the compiled Static Terrain Bank (.stb) distant world backdrop (active SeesMaps and loaded maps) in 3D view.");

            ImGui::Separator();
            ImGui::TextColored(ImVec4(0.95f, 0.82f, 0.45f, 1.0f), "Day / Night Cycle");
            optChanged |= ImGui::Checkbox("Auto Day/Night Cycle", &g_State.animateTime);
            setHoverTip("Automatically advances the world clock through the 24-hour lighting and sky cycle.");
            {
                int hrs = static_cast<int>(g_State.timeOfDay) % 24;
                int mins = static_cast<int>((g_State.timeOfDay - std::floor(g_State.timeOfDay)) * 60.0f);
                char timeFmt[32];
                snprintf(timeFmt, sizeof(timeFmt), "%02d:%02d", hrs, mins);
                ImGui::SetNextItemWidth(170.0f);
                if (ImGui::SliderFloat("Time of Day", &g_State.timeOfDay, 0.0f, 23.99f, timeFmt)) optChanged = true;
                setHoverTip("Scrubs the current world time of day (00:00 to 23:59) to preview sun, moon, fog, and LUT lighting.");
                ImGui::SetNextItemWidth(170.0f);
                if (ImGui::SliderFloat("Cycle Speed", &g_State.timeOfDaySpeed, 0.01f, 2.0f, "%.2f hr/s")) optChanged = true;
                setHoverTip("Speed at which time advances when Auto Day/Night Cycle is enabled (in-game hours per real second).");
            }

            ImGui::Separator();
            ImGui::TextColored(ImVec4(0.95f, 0.82f, 0.45f, 1.0f), "Survey Overlay");
            ImGui::SetNextItemWidth(170.0f);
            if (ImGui::SliderFloat("Survey Opacity", &g_State.renderer3D.overlayIntensity, 0.25f, 3.0f, "%.2fx")) optChanged = true;
            setHoverTip("Controls the brightness/opacity multiplier of terrain survey overlays (Environment, Sound, Passability, Navigation) in Survey Mode.");

            ImGui::Separator();
            ImGui::TextColored(ImVec4(0.95f, 0.82f, 0.45f, 1.0f), "Camera");
            ImGui::SetNextItemWidth(170.0f);
            if (ImGui::SliderFloat("3D Fly Speed", &g_State.renderer3D.moveSpeed, 10.0f, 300.0f, "%.0f m/s")) optChanged = true;
            setHoverTip("Base 3D camera movement speed (meters per second). Hold Shift for 3x faster or Ctrl for 0.25x precision movement.");
            ImGui::SetNextItemWidth(170.0f);
            if (ImGui::SliderFloat("Camera FOV", &g_State.editorFovDeg, 25.0f, 100.0f, "%.0f deg")) optChanged = true;
            setHoverTip("Vertical field of view angle in degrees for the 3D viewport camera (default: 45 deg).");

            if (optChanged) SaveWorldEditorSettingsToConfig();
            endThemedMenuPopup();
        }

        drawMenuTrigger("View", "##WE_ViewPopup");
        if (beginThemedMenuPopup("##WE_ViewPopup")) {
            bool viewChanged = false;
            std::string toggle2d3dStr = g_WEKeybinds.Toggle2D3D.ToString();
            if (ImGui::MenuItem("2D World Map", toggle2d3dStr.c_str(), g_State.viewMode == EViewMode::World2D)) {
                switchTo2DMode();
            }
            setHoverTip("Switch to the top-down 2D World Map overview for organizing regions, map bounds, and SeesMap links.");
            if (ImGui::MenuItem("3D Landscape", toggle2d3dStr.c_str(), g_State.viewMode == EViewMode::Landscape3D)) {
                switchTo3DMode();
            }
            setHoverTip("Switch to the interactive 3D Landscape viewport for terrain, lighting, flora, thing, and cutscene editing.");

            ImGui::Separator();
            if (ImGui::Checkbox(("Mode Panel (Left) [" + g_Keybinds.ToggleLeftPanel.ToString() + "]").c_str(), &g_State.showLeftPanel)) {
                g_State.suppressViewportPickFrames = 2;
                viewChanged = true;
            }
            setHoverTip("Show or hide the left-hand mode tool panel.");
            if (ImGui::Checkbox(("Inspector Panel (Right) [" + g_Keybinds.ToggleRightPanel.ToString() + "]").c_str(), &g_State.showRightPanel)) {
                g_State.suppressViewportPickFrames = 2;
                viewChanged = true;
            }
            setHoverTip("Show or hide the right-hand properties inspector panel.");

            ImGui::Separator();
            if (ImGui::Checkbox(("Measure Distance Tool [" + g_WEKeybinds.MeasureTool.ToString() + "]").c_str(), &g_State.measureToolActive)) {
                g_State.measureHasA = false;
                g_State.measureHasB = false;
            }
            setHoverTip("Activate the point-to-point distance ruler. Left-click points A and B in 2D or 3D to measure distance in meters.");
            viewChanged |= ImGui::Checkbox(("Show 3D Compass [" + g_WEKeybinds.ToggleCompass.ToString() + "]").c_str(), &g_State.showCompass);
            setHoverTip("Toggle the cardinal direction (N/E/S/W) heading compass in the top-right corner of the 3D viewport.");
            viewChanged |= ImGui::Checkbox(("Wireframe Overlay [" + g_WEKeybinds.ToggleWireframe.ToString() + "]").c_str(), &g_State.renderer3D.showWireframe);
            setHoverTip("Draw terrain triangle wireframe lines on top of shaded 3D geometry.");
            viewChanged |= ImGui::Checkbox(("Show FPS Counter [" + g_WEKeybinds.ToggleFpsCounter.ToString() + "]").c_str(), &g_State.showFpsCounter);
            setHoverTip("Toggle the top-left FPS, frame time, MSAA, and STB patch counter HUD in the 3D viewport.");

            ImGui::Separator();
            if (ImGui::BeginMenu("Display")) {
                viewChanged |= ImGui::Checkbox("Show On-Screen Tooltips & Helpers", &g_State.showOnScreenTooltips);
                setHoverTip("Show contextual brush/tool hint banners, spotlight cones, and marker radius spheres inside the 3D viewport.");
                ImGui::BeginDisabled(!g_State.showOnScreenTooltips);
                ImGui::Checkbox("  Spotlight Cones", &g_State.thingEditor.showSpotlightCones);
                setHoverTip("Show 3D spotlight cone guides and terrain hit rings for CTCSpotLight objects.");
                ImGui::Checkbox("  Radius Spheres (Exits, Lights, Triggers)", &g_State.thingEditor.showRadiusHelpers);
                setHoverTip("Show 3D wireframe radius spheres for selected Things (region exits, lights, explosions, generators, guards, etc.) and nearby region exits.");
                ImGui::EndDisabled();
                ImGui::Separator();

                if (g_State.viewMode == EViewMode::World2D) {
                    ImGui::TextColored(ImVec4(0.95f, 0.82f, 0.45f, 1.0f), "2D Map Display");
                    viewChanged |= ImGui::Checkbox("Granularity Grid", &g_State.showGrid);
                    setHoverTip("Display the 2D world coordinate grid lines.");
                    viewChanged |= ImGui::Checkbox("Map Labels", &g_State.showLabels);
                    setHoverTip("Draw map name labels over each map rectangle in 2D view.");
                    viewChanged |= ImGui::Checkbox("Highlight Selected Region", &g_State.showRegionOutlines);
                    setHoverTip("Highlight all maps belonging to the currently selected region and its SeesMap connections.");
                    ImGui::Separator();
                    viewChanged |= ImGui::RadioButton("Vanilla (Proximity TRUE/FALSE)", &g_State.colorMode, 0);
                    setHoverTip("Color 2D maps by their LoadedOnPlayerProximity flag (classic FableWin style).");
                    viewChanged |= ImGui::RadioButton("2D Relief (FableWin)", &g_State.colorMode, 1);
                    setHoverTip("Render top-down shaded heightmap relief previews inside each 2D map cell.");
                    ImGui::Separator();
                    if (ImGui::MenuItem("Fit World to View")) g_State.needsFit = true;
                    setHoverTip("Center and zoom the 2D camera to fit all maps in the loaded world.");
                }
                else {
                    ImGui::TextColored(ImVec4(0.95f, 0.82f, 0.45f, 1.0f), "3D Scene Layers");
                    viewChanged |= ImGui::Checkbox("Show Skybox", &g_State.showSkybox);
                    setHoverTip("Toggle sky dome, sun/moon discs, stars, and moving cloud layers.");
                    viewChanged |= ImGui::Checkbox("Show Water", &g_State.renderer3D.showWater);
                    setHoverTip("Toggle lakes, rivers, and sea water surfaces.");
                    viewChanged |= ImGui::Checkbox(("Show Flora [" + g_WEKeybinds.ToggleFlora.ToString() + "]").c_str(), &g_State.renderer3D.showFlora);
                    setHoverTip("Toggle procedural local detail grass, plants, and ground clutter.");
                    viewChanged |= ImGui::Checkbox("Show Objects", &g_State.renderer3D.showObjects);
                    setHoverTip("Toggle static buildings, props, trees, and world objects from .tng files.");
                    viewChanged |= ImGui::Checkbox("Show Creatures", &g_State.renderer3D.showCreatures);
                    setHoverTip("Toggle NPC, creature, and hero entity meshes from .tng files.");
                    viewChanged |= ImGui::Checkbox(("Show Markers & Helpers [" + g_WEKeybinds.ToggleMarkers.ToString() + "]").c_str(), &g_State.renderer3D.showMarkers);
                    setHoverTip("Toggle invisible editor markers, spawn points, triggers, and helper icons.");
                    viewChanged |= ImGui::Checkbox("Show Particles", &g_State.renderer3D.showParticles);
                    setHoverTip("Toggle real-time particle emitters (fire, smoke, waterfalls, ambient effects).");
                    viewChanged |= ImGui::Checkbox("Show Dynamic Lights", &g_State.renderer3D.showLights);
                    setHoverTip("Toggle point and spot lights placed in the level.");
                    viewChanged |= ImGui::Checkbox("Show Shadows", &g_State.renderer3D.showShadows);
                    setHoverTip("Toggle directional sun/moon shadow map projection.");
                    viewChanged |= ImGui::Checkbox("Show Bloom / Glow", &g_State.renderer3D.showBloom);
                    setHoverTip("Toggle Fable's screen-space threshold bloom and glow post-process.");
                    ImGui::Checkbox("Show Heat Haze / Displacement", &g_State.renderer3D.showScreenDisplacement);
                    setHoverTip("Toggle screen-space refraction / heat haze distortion effects.");
                    viewChanged |= ImGui::Checkbox("Show Weather", &g_State.renderer3D.showWeather);
                    setHoverTip("Toggle rain, snow, mist, and lightning flashes driven by the active environment.");
                    viewChanged |= ImGui::Checkbox("Show Fog", &g_State.renderer3D.showFog);
                    setHoverTip("Toggle distance atmospheric fog defined by the active environment theme.");
                    viewChanged |= ImGui::Checkbox("Show Sun Flare", &g_State.renderer3D.showSunFlare);
                    setHoverTip("Toggle sun lens flare and glare overlay when facing the sun.");
                    ImGui::Separator();
                    ImGui::TextColored(ImVec4(0.95f, 0.82f, 0.45f, 1.0f), "Screen Overlay");
                    if (ImGui::BeginMenu("Screen Colour Filter")) {
                        auto& cf = g_State.renderer3D.screenColourFilter;
                        if (ImGui::MenuItem("Off (Default)")) { cf = ScreenColourFilterSettings{}; }
                        setHoverTip("Disable the screen colour filter overlay.");
                        if (ImGui::MenuItem("Darkwood / Desaturated")) {
                            cf.alpha = 0.65f; cf.saturation = 0.35f; cf.contrast = 0.20f; cf.brightness = -0.05f;
                            cf.tint[0] = 0.85f; cf.tint[1] = 0.92f; cf.tint[2] = 1.0f;
                        }
                        if (ImGui::MenuItem("Golden Dream")) {
                            cf.alpha = 0.55f; cf.saturation = 0.80f; cf.contrast = 0.15f; cf.brightness = 0.06f;
                            cf.tint[0] = 1.0f; cf.tint[1] = 0.90f; cf.tint[2] = 0.68f;
                        }
                        if (ImGui::MenuItem("Sepia Memory")) {
                            cf.alpha = 0.85f; cf.saturation = 0.12f; cf.contrast = 0.12f; cf.brightness = 0.02f;
                            cf.tint[0] = 1.0f; cf.tint[1] = 0.86f; cf.tint[2] = 0.65f;
                        }
                        ImGui::Separator();
                        ImGui::SetNextItemWidth(160.0f); ImGui::SliderFloat("Alpha##cf", &cf.alpha, 0.0f, 1.0f, "%.2f");
                        setHoverTip("Overall blend strength of the Fable runtime colour filter (used by spells & cutscenes).");
                        ImGui::SetNextItemWidth(160.0f); ImGui::SliderFloat("Saturation##cf", &cf.saturation, 0.0f, 1.0f, "%.2f");
                        ImGui::SetNextItemWidth(160.0f); ImGui::SliderFloat("Contrast##cf", &cf.contrast, -1.0f, 1.0f, "%.2f");
                        ImGui::SetNextItemWidth(160.0f); ImGui::SliderFloat("Brightness##cf", &cf.brightness, -0.5f, 0.5f, "%.2f");
                        ImGui::SetNextItemWidth(160.0f); ImGui::ColorEdit3("Tint##cf", cf.tint);
                        ImGui::EndMenu();
                    }
                    setHoverTip("Preview Fable's runtime CEngineColourFilterSettings post-process overlay (driven in-game by spells and cutscenes, not region/environment defs).");
                }
                ImGui::EndMenu();
            }

            if (viewChanged) SaveWorldEditorSettingsToConfig();
            endThemedMenuPopup();
        }

        // About trigger (opens Bank Editor's About EgoCore Gold Modal)
        {
            ImGui::SetCursorPosY(padY + 2.0f);
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.18f, 0.18f, 0.22f, 1.00f));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.35f, 0.30f, 0.20f, 1.00f));
            ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.45f, 0.38f, 0.20f, 1.00f));
            if (ImGui::Button("About", ImVec2(0.0f, itemH - 4.0f))) {
                g_ShowAboutPopup = true;
            }
            ImGui::PopStyleColor(3);
            setHoverTip("View EgoCore version, credits, and project resource links.");
            ImGui::SameLine(0.0f, 4.0f);
        }

        float leftEndX = ImGui::GetCursorPosX() + 12.0f;

        // 2. CENTER: 8 Colored Mode Icon Buttons
        const float iconBtnSize = 32.0f;
        const float iconGap = 6.0f;
        const float centerBlockW = 8.0f * iconBtnSize + 7.0f * iconGap;
        float centerStartX = (std::max)(leftEndX, (barW - centerBlockW) * 0.5f);

        ImDrawList* barDL = ImGui::GetWindowDrawList();
        for (int mi = 0; mi < 8; ++mi) {
            const auto& md = kModes[mi];
            bool active = (g_State.activeMode == md.mode);
            ImGui::SetCursorPos(ImVec2(centerStartX + mi * (iconBtnSize + iconGap), (topBarH - iconBtnSize) * 0.5f));
            ImVec2 btnScreenPos = ImGui::GetCursorScreenPos();

            ImVec4 bgCol = active
                ? ImVec4(md.accent.x * 0.30f, md.accent.y * 0.30f, md.accent.z * 0.30f, 1.00f)
                : ImVec4(0.17f, 0.17f, 0.21f, 0.95f);
            ImVec4 hovCol = ImVec4(md.accent.x * 0.42f, md.accent.y * 0.42f, md.accent.z * 0.42f, 1.00f);
            ImVec4 actCol = ImVec4(md.accent.x * 0.55f, md.accent.y * 0.55f, md.accent.z * 0.55f, 1.00f);
            ImVec4 bdrCol = active
                ? ImVec4(md.accent.x, md.accent.y, md.accent.z, 0.95f)
                : ImVec4(md.accent.x, md.accent.y, md.accent.z, 0.35f);

            ImGui::PushID(mi);
            ImGui::PushStyleColor(ImGuiCol_Button, bgCol);
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, hovCol);
            ImGui::PushStyleColor(ImGuiCol_ButtonActive, actCol);
            ImGui::PushStyleColor(ImGuiCol_Border, bdrCol);
            ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, active ? 1.8f : 1.0f);
            ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 6.0f);

            bool clicked = false;
            ImTextureID tex = md.tex ? *md.tex : (ImTextureID)0;
            if (tex) {
                ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(4.0f, 4.0f));
                ImVec4 tint = active
                    ? ImVec4(1.0f, 1.0f, 1.0f, 1.0f)
                    : ImVec4(0.65f + md.accent.x * 0.35f, 0.65f + md.accent.y * 0.35f, 0.65f + md.accent.z * 0.35f, 0.92f);
                clicked = ImGui::ImageButton("##modeIcon", tex, ImVec2(iconBtnSize - 8.0f, iconBtnSize - 8.0f),
                    ImVec2(0, 0), ImVec2(1, 1), ImVec4(0, 0, 0, 0), tint);
                ImGui::PopStyleVar();
            }
            else {
                char shortLbl[4] = { md.name[0], '\0', '\0', '\0' };
                clicked = ImGui::Button(shortLbl, ImVec2(iconBtnSize, iconBtnSize));
            }

            if (active) {
                // Crisp colored accent underline for active mode
                ImU32 accU32 = ImGui::ColorConvertFloat4ToU32(md.accent);
                barDL->AddRectFilled(
                    ImVec2(btnScreenPos.x + 5.0f, btnScreenPos.y + iconBtnSize - 2.5f),
                    ImVec2(btnScreenPos.x + iconBtnSize - 5.0f, btnScreenPos.y + iconBtnSize),
                    accU32, 1.5f);
            }

            if (ImGui::IsItemHovered()) {
                ImGui::BeginTooltip();
                ImGui::TextColored(md.accent, "%s", md.name);
                ImGui::TextDisabled("%s", md.desc);
                ImGui::EndTooltip();
            }

            ImGui::PopStyleVar(2);
            ImGui::PopStyleColor(4);
            ImGui::PopID();

            if (clicked) {
                EEditorMode prevMode = g_State.activeMode;
                g_State.activeMode = md.mode;
                g_State.showLeftPanel = true; // Expand mode panel when clicking any mode icon
                g_State.map2DTool = EMap2DTool::None;
                g_State.map2DToolTargetIdx = -1;
                if (md.mode == EEditorMode::Survey) {
                    g_State.renderer3D.SetOverlayMode(SurveyLayerToOverlay(g_State.surveyEditor.activeLayer), g_AppConfig.GameRootPath);
                }
                else if (prevMode == EEditorMode::Survey) {
                    g_State.renderer3D.SetOverlayMode(EOverlayMode::None, g_AppConfig.GameRootPath);
                }
                if (md.mode == EEditorMode::Lighting) {
                    g_State.lightingUI.selectedThemeIdx = g_State.envThemeIdx;
                    g_State.showRightPanel = true;
                }
                if (prevMode == EEditorMode::Cutscene && md.mode != EEditorMode::Cutscene && g_State.cutscenePlayer.IsActive()) {
                    g_State.cutscenePlayer.Stop(g_State.renderer3D, g_State.timeOfDay, g_State.envThemeIdx);
                }
                if (md.mode == EEditorMode::Cutscene) {
                    g_State.showLeftPanel = true;
                    g_State.showRightPanel = false;
                    g_State.viewMode = EViewMode::Landscape3D;
                    g_State.cutsceneUI.validationDirty = true;
                }
            }
        }

        // 3. RIGHT: Context Undo/Redo + Smart Save (Recompile indicator)
        bool canUndo = false, canRedo = false;
        if (g_State.activeMode == EEditorMode::World) {
            canUndo = !g_State.worldUndoStack.empty();
            canRedo = !g_State.worldRedoStack.empty();
        }
        else if (g_State.activeMode == EEditorMode::Height) {
            canUndo = g_State.heightEditor.CanUndo();
            canRedo = g_State.heightEditor.CanRedo();
        }
        else if (g_State.activeMode == EEditorMode::Water) {
            canUndo = g_State.waterEditor.CanUndo();
            canRedo = g_State.waterEditor.CanRedo();
        }
        else if (g_State.activeMode == EEditorMode::EngineTheme) {
            canUndo = g_State.themeEditor.CanUndo();
            canRedo = g_State.themeEditor.CanRedo();
        }
        else if (g_State.activeMode == EEditorMode::Survey) {
            canUndo = g_State.surveyEditor.CanUndo();
            canRedo = g_State.surveyEditor.CanRedo();
        }
        else if (g_State.activeMode == EEditorMode::Thing) {
            canUndo = g_State.thingEditor.CanUndo(g_State.renderer3D.GetObjects());
            canRedo = g_State.thingEditor.CanRedo(g_State.renderer3D.GetObjects());
        }
        else if (g_State.activeMode == EEditorMode::Lighting) {
            canUndo = g_State.envSys.CanUndo();
            canRedo = g_State.envSys.CanRedo();
        }

        const bool dirty = IsAnythingDirty();
        const bool needStb = NeedsStbRecompile();
        const float actionBtnW = 30.0f;
        const float actionBtnH = itemH - 2.0f;
        float rightBlockW = actionBtnW * 3.0f + 4.0f + 8.0f + 4.0f;
        float rightStartX = (std::max)(centerStartX + centerBlockW + 12.0f, barW - rightBlockW - 8.0f);

        auto doUndo = [&]() {
            if (g_State.activeMode == EEditorMode::World) UndoWorld();
            else if (g_State.activeMode == EEditorMode::Height) g_State.heightEditor.Undo(g_State.renderer3D);
            else if (g_State.activeMode == EEditorMode::Water) g_State.waterEditor.Undo(g_State.renderer3D);
            else if (g_State.activeMode == EEditorMode::EngineTheme) g_State.themeEditor.Undo(g_State.renderer3D);
            else if (g_State.activeMode == EEditorMode::Survey) g_State.surveyEditor.Undo(g_State.renderer3D);
            else if (g_State.activeMode == EEditorMode::Thing) {
                g_State.gizmo.selectedThingIdx = g_State.thingEditor.Undo(g_State.renderer3D.GetObjects(), g_State.gizmo.selectedThingIdx);
            }
            else if (g_State.activeMode == EEditorMode::Lighting) {
                g_State.envSys.Undo();
            }
        };
        auto doRedo = [&]() {
            if (g_State.activeMode == EEditorMode::World) RedoWorld();
            else if (g_State.activeMode == EEditorMode::Height) g_State.heightEditor.Redo(g_State.renderer3D);
            else if (g_State.activeMode == EEditorMode::Water) g_State.waterEditor.Redo(g_State.renderer3D);
            else if (g_State.activeMode == EEditorMode::EngineTheme) g_State.themeEditor.Redo(g_State.renderer3D);
            else if (g_State.activeMode == EEditorMode::Survey) g_State.surveyEditor.Redo(g_State.renderer3D);
            else if (g_State.activeMode == EEditorMode::Thing) {
                g_State.gizmo.selectedThingIdx = g_State.thingEditor.Redo(g_State.renderer3D.GetObjects(), g_State.gizmo.selectedThingIdx);
            }
            else if (g_State.activeMode == EEditorMode::Lighting) {
                g_State.envSys.Redo();
            }
        };

        ImGui::SetCursorPos(ImVec2(rightStartX, (topBarH - actionBtnH) * 0.5f));
        ImGui::BeginDisabled(!canUndo);
        {
            ImVec2 p0 = ImGui::GetCursorScreenPos();
            if (ImGui::Button("##WE_UndoBtn", ImVec2(actionBtnW, actionBtnH))) doUndo();
            if (g_UndoTexture) {
                barDL->AddImage(g_UndoTexture, ImVec2(p0.x + 5.0f, p0.y + 4.0f), ImVec2(p0.x + actionBtnW - 5.0f, p0.y + actionBtnH - 4.0f),
                    ImVec2(0, 0), ImVec2(1, 1), canUndo ? IM_COL32(240, 215, 130, 255) : IM_COL32(130, 130, 140, 140));
            }
            else {
                const char* uTxt = "U";
                ImVec2 ts = ImGui::CalcTextSize(uTxt);
                barDL->AddText(ImVec2(p0.x + (actionBtnW - ts.x) * 0.5f, p0.y + (actionBtnH - ts.y) * 0.5f),
                    canUndo ? IM_COL32(240, 215, 130, 255) : IM_COL32(130, 130, 140, 140), uTxt);
            }
        }
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("Undo (Ctrl+Z)");

        ImGui::SameLine(0.0f, 4.0f);
        ImGui::SetCursorPosY((topBarH - actionBtnH) * 0.5f);
        ImGui::BeginDisabled(!canRedo);
        {
            ImVec2 p0 = ImGui::GetCursorScreenPos();
            if (ImGui::Button("##WE_RedoBtn", ImVec2(actionBtnW, actionBtnH))) doRedo();
            if (g_RedoTexture) {
                barDL->AddImage(g_RedoTexture, ImVec2(p0.x + 5.0f, p0.y + 4.0f), ImVec2(p0.x + actionBtnW - 5.0f, p0.y + actionBtnH - 4.0f),
                    ImVec2(0, 0), ImVec2(1, 1), canRedo ? IM_COL32(240, 215, 130, 255) : IM_COL32(130, 130, 140, 140));
            }
            else {
                const char* rTxt = "R";
                ImVec2 ts = ImGui::CalcTextSize(rTxt);
                barDL->AddText(ImVec2(p0.x + (actionBtnW - ts.x) * 0.5f, p0.y + (actionBtnH - ts.y) * 0.5f),
                    canRedo ? IM_COL32(240, 215, 130, 255) : IM_COL32(130, 130, 140, 140), rTxt);
            }
        }
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("Redo (Ctrl+Shift+Z)");

        ImGui::SameLine(0.0f, 8.0f);
        ImGui::SetCursorPosY((topBarH - actionBtnH) * 0.5f);
        {
            // Main Save button glows with Save icon when dirty, and glows with Compile icon when STB recompile is needed (#9)
            float pulse = (dirty || needStb) ? (0.55f + 0.45f * std::sin(static_cast<float>(ImGui::GetTime()) * 4.2f)) : 0.0f;
            ImVec4 sBg = needStb ? ImVec4(0.55f + 0.30f * pulse, 0.38f + 0.22f * pulse, 0.12f, 1.0f)
                       : (dirty ? ImVec4(0.45f + 0.25f * pulse, 0.36f + 0.18f * pulse, 0.14f, 1.0f) : ImVec4(0.18f, 0.18f, 0.22f, 1.0f));
            ImVec4 sHov = needStb ? ImVec4(0.88f, 0.66f, 0.22f, 1.0f)
                        : (dirty ? ImVec4(0.75f, 0.60f, 0.24f, 1.0f) : ImVec4(0.28f, 0.25f, 0.20f, 1.0f));

            ImGui::PushStyleColor(ImGuiCol_Button, sBg);
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, sHov);

            ImVec2 p0 = ImGui::GetCursorScreenPos();
            ImVec2 p1 = ImVec2(p0.x + actionBtnW, p0.y + actionBtnH);
            if (dirty || needStb) {
                int alphaOuter = static_cast<int>(65 + 95 * pulse);
                int alphaInner = static_cast<int>(140 + 115 * pulse);
                barDL->AddRect(ImVec2(p0.x - 3.0f, p0.y - 3.0f), ImVec2(p1.x + 3.0f, p1.y + 3.0f),
                    IM_COL32(255, 205, 65, alphaOuter), 7.0f, 0, 3.0f);
                barDL->AddRect(ImVec2(p0.x - 1.0f, p0.y - 1.0f), ImVec2(p1.x + 1.0f, p1.y + 1.0f),
                    IM_COL32(255, 225, 105, alphaInner), 5.0f, 0, 1.8f);
            }
            if (ImGui::Button("##WE_SmartSaveBtn", ImVec2(actionBtnW, actionBtnH))) {
                PerformSmartSave();
            }
            ImTextureID activeSaveIcon = needStb ? (g_CompileTexture ? g_CompileTexture : g_SaveTexture) : g_SaveTexture;
            if (activeSaveIcon) {
                ImU32 tint = (dirty || needStb) ? IM_COL32(255, 245, 200, 255) : IM_COL32(210, 195, 140, 220);
                barDL->AddImage(activeSaveIcon, ImVec2(p0.x + 5.0f, p0.y + 4.0f), ImVec2(p1.x - 5.0f, p1.y - 4.0f),
                    ImVec2(0, 0), ImVec2(1, 1), tint);
            }
            else {
                const char* sTxt = "S";
                ImVec2 ts = ImGui::CalcTextSize(sTxt);
                barDL->AddText(ImVec2(p0.x + (actionBtnW - ts.x) * 0.5f, p0.y + (actionBtnH - ts.y) * 0.5f),
                    IM_COL32(255, 230, 130, 255), sTxt);
            }
            ImGui::PopStyleColor(2);

            if (ImGui::IsItemHovered()) {
                ImGui::BeginTooltip();
                ImGui::TextColored(ImVec4(0.95f, 0.82f, 0.45f, 1.0f), needStb ? "Save & Recompile STB (Ctrl+S)" : (dirty ? "Save Changes (Ctrl+S)" : "Save (Ctrl+S)"));
                ImGui::Text(".wld world/regions: %s", g_State.wldDirty ? "MODIFIED" : "clean");
                ImGui::Text(".lev terrain/themes: %s", g_State.renderer3D.HasDirtyTerrain() ? "MODIFIED" : "clean");
                ImGui::Text(".lev survey/nav: %s", g_State.renderer3D.HasDirtySurveyOrNav() ? "MODIFIED (no STB recompile)" : "clean");
                ImGui::Text(".tng things: %s", g_State.renderer3D.GetObjects().HasDirtyTng() ? "MODIFIED (no STB recompile)" : "clean");
                ImGui::Text("environment.def / LUT: %s", (g_State.envSys.envDefDirty || g_State.envSys.lutDirty) ? "MODIFIED (no STB recompile)" : "clean");
                ImGui::Text("STB recompile needed: %s", needStb ? "YES (terrain/map layout changed)" : "NO");
                if (!g_State.smartSaveStatus.empty()) {
                    ImGui::Separator();
                    ImGui::TextDisabled("Last: %s", g_State.smartSaveStatus.c_str());
                }
                ImGui::EndTooltip();
            }
        }
    }
    ImGui::EndChild();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(2);

    // Early exit BEFORE submitting any WorldEditor GPU SRVs (3D viewport / 2D relief / mesh preview) to ImGui's draw list!
    // Prevents D3D11 use-after-free crash when switching from 3D mode directly back to the Main Menu.
    if (quitToFrontendRequested) {
        PopEgoCoreTheme();
        SaveWorldEditorSettingsToConfig();
        ShutdownWorldEditor();
        if (onBackToHub) onBackToHub();
        return;
    }

    ImGui::Spacing();

    // --- BODY LAYOUT: Left Mode Panel (collapsible & resizable) | Center Viewport | Right Inspector (collapsible & resizable) ---
    const float panelGap = 6.0f;
    ImVec2 avail = ImGui::GetContentRegionAvail();
    float bodyHeight = (std::max)(120.0f, avail.y - 2.0f);
    g_State.leftPanelWidth = std::clamp(g_State.leftPanelWidth, 200.0f, (std::min)(520.0f, avail.x * 0.42f));
    g_State.rightPanelWidth = std::clamp(g_State.rightPanelWidth, 220.0f, (std::min)(560.0f, avail.x * 0.42f));
    // Auto-collapse Right Inspector whenever nothing is selected or mode has no inspector content (#16)
    bool hasRightContent = false;
    if (g_State.activeMode == EEditorMode::World) {
        hasRightContent = (g_State.inspectorMode == WorldEditorState::EInspectorMode::Region &&
                           g_State.selectedRegionIdx >= 0 &&
                           g_State.selectedRegionIdx < static_cast<int>(g_State.world.regions.size())) ||
                          (g_State.inspectorMode == WorldEditorState::EInspectorMode::Map &&
                           g_State.selectedMapIdx >= 0 &&
                           g_State.selectedMapIdx < static_cast<int>(g_State.world.maps.size()));
    }
    else if (g_State.activeMode == EEditorMode::Thing && g_State.viewMode == EViewMode::Landscape3D) {
        const auto& recsRef = g_State.renderer3D.GetObjects().GetTngRecords();
        hasRightContent = (g_State.gizmo.selectedThingIdx >= 0 &&
                           g_State.gizmo.selectedThingIdx < static_cast<int>(recsRef.size()));
    }
    else if (g_State.activeMode == EEditorMode::Lighting) {
        hasRightContent = !g_State.envSys.themes.empty();
    }
    else if (g_State.activeMode == EEditorMode::EngineTheme && g_State.floraBuilder.active) {
        hasRightContent = !g_State.floraBuilder.selectedGenName.empty();
    }
    const bool showRightNow = g_State.showRightPanel && hasRightContent;

    const bool isCutsceneSplit = (g_State.activeMode == EEditorMode::Cutscene);
    const float desiredLeftW = isCutsceneSplit
        ? std::clamp(g_State.cutsceneLeftWidth, 320.0f, (std::max)(360.0f, avail.x * 0.65f))
        : g_State.leftPanelWidth;
    const float leftWidth = g_State.showLeftPanel ? desiredLeftW : 0.0f;
    const float rightWidth = showRightNow ? g_State.rightPanelWidth : 0.0f;
    int gaps = (g_State.showLeftPanel ? 1 : 0) + (showRightNow ? 1 : 0);
    float centerWidth = (std::max)(220.0f, avail.x - leftWidth - rightWidth - panelGap * static_cast<float>(gaps));

    // --- LEFT PANE (Active Mode Parameters & Options) ---
    if (g_State.showLeftPanel) {
    if (ImGui::BeginChild("##WE_Left", ImVec2(leftWidth, bodyHeight), true)) {
        const auto& curModeDef = kModes[static_cast<int>(g_State.activeMode)];
        if (g_TitleFont) ImGui::PushFont(g_TitleFont);
        ImGui::TextColored(curModeDef.accent, "%s", curModeDef.name);
        if (g_TitleFont) ImGui::PopFont();
        // '?' Info Modal button vertically centered beside the Cutscene Mode title
        if (g_State.activeMode == EEditorMode::Cutscene) {
            float titleTopY = ImGui::GetItemRectMin().y;
            float titleH = ImGui::GetItemRectSize().y;
            float nextRowY = ImGui::GetCursorPosY();
            float btnSz = 20.0f;
            float winScreenY = ImGui::GetWindowPos().y - ImGui::GetScrollY();
            ImGui::SameLine(0.0f, 8.0f);
            ImGui::SetCursorPosY((titleTopY - winScreenY) + (titleH - btnSz) * 0.5f);
            ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, btnSz * 0.5f);
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(0.0f, 0.0f));
            if (ImGui::Button("?##CS_ExpInfo", ImVec2(btnSz, btnSz))) {
                g_State.cutsceneUI.openExperimentalInfoModal = true;
            }
            ImGui::PopStyleVar(2);
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("About Cutscene Mode (Experimental)");
            ImGui::SetCursorPosY(nextRowY);
        }
        // Flora Builder Sub-Mode Icon-Only Toggle Button on the right side of the Theme Mode title (#10)
        if (g_State.activeMode == EEditorMode::EngineTheme) {
            bool fbActive = g_State.floraBuilder.active;
            float btnW = 32.0f;
            float rightX = ImGui::GetWindowContentRegionMax().x - btnW;
            ImGui::SameLine();
            if (ImGui::GetCursorPosX() < rightX) ImGui::SetCursorPosX(rightX);
            ImGui::PushStyleColor(ImGuiCol_Button, fbActive ? ImVec4(0.24f, 0.56f, 0.30f, 1.0f) : ImVec4(0.18f, 0.22f, 0.20f, 0.95f));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, fbActive ? ImVec4(0.30f, 0.68f, 0.38f, 1.0f) : ImVec4(0.26f, 0.36f, 0.28f, 1.0f));
            ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.38f, 0.82f, 0.48f, fbActive ? 1.0f : 0.45f));
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(4.0f, 4.0f));
            bool clickedFB = false;
            if (g_FloraModeTexture) {
                clickedFB = ImGui::ImageButton("##WE_FloraBuilderBtn", g_FloraModeTexture, ImVec2(22, 22));
            }
            else {
                clickedFB = ImGui::Button("F##WE_FloraBuilderBtn", ImVec2(30, 30));
            }
            ImGui::PopStyleVar();
            ImGui::PopStyleColor(3);
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("%s", fbActive ? "Close Flora Builder Mode" : "Flora Builder Mode");
            }
            if (clickedFB) {
                if (fbActive) {
                    if (g_State.floraBuilder.IsDirty()) {
                        g_State.floraBuilder.openUnsavedCloseModal = true;
                    }
                    else {
                        CloseFloraBuilderMode();
                    }
                }
                else {
                    g_State.floraBuilder.active = true;
                    g_State.viewMode = EViewMode::Landscape3D;
                    if (g_State.floraBuilder.selectedThemeName.empty() && !g_State.themeEditor.paintTheme.empty()) {
                        g_State.floraBuilder.selectedThemeName = g_State.themeEditor.paintTheme;
                    }
                    g_State.floraBuilder.needsPreviewRebuild = true;
                }
            }
        }
        ImGui::Separator();

        if (g_State.activeMode == EEditorMode::World) {
            if (g_State.mapCreateHintTimer > 0.0f) {
                g_State.mapCreateHintTimer = (std::max)(0.0f, g_State.mapCreateHintTimer - ImGui::GetIO().DeltaTime);
            }
            // Direct 2 tabs (Regions | Maps) + '+' icon button cleanly right-aligned on the tab header (#1)
            ImVec2 tabBarOrigin = ImGui::GetCursorScreenPos();
            float tabBarRight = ImGui::GetWindowPos().x + ImGui::GetWindowContentRegionMax().x;
            if (ImGui::BeginTabBar("##WE_WorldLeftTabs")) {
                if (ImGui::BeginTabItem("Regions")) {
                    g_State.activeWorldLeftTab = 0;
                    ImGui::SetNextItemWidth(-1.0f);
                    ImGui::InputTextWithHint("##WE_SearchReg", "Filter regions...", g_State.searchBuf, sizeof(g_State.searchBuf));
                    std::string filterLower = detail::ToLowerCopy(g_State.searchBuf);
                    ImGui::Spacing();

                    int regionToDelete = -1;
                    int regionToDuplicate = -1;
                    int regionToLoad = -1;
                    int regionToUnload = -1;

                    if (ImGui::BeginChild("##WE_RegionList", ImVec2(0, 0), false)) {
                        for (int r = 0; r < static_cast<int>(g_State.world.regions.size()); ++r) {
                            const auto& reg = g_State.world.regions[r];
                            std::string label = reg.name.empty() ? ("Region #" + std::to_string(reg.id)) : reg.name;
                            if (!filterLower.empty() && detail::ToLowerCopy(label).find(filterLower) == std::string::npos)
                                continue;

                            bool anyLoaded = false;
                            for (int cmIdx : reg.containsMapIndices) {
                                if (g_State.loadedEditMapSet.count(cmIdx)) { anyLoaded = true; break; }
                            }

                            char itemText[256];
                            if (anyLoaded) {
                                snprintf(itemText, sizeof(itemText), "%s (%zu) [LOADED]##reg_%d", label.c_str(), reg.containsMapIndices.size(), r);
                            }
                            else {
                                snprintf(itemText, sizeof(itemText), "%s (%zu)##reg_%d", label.c_str(), reg.containsMapIndices.size(), r);
                            }
                            bool selected = (g_State.selectedRegionIdx == r && g_State.inspectorMode == WorldEditorState::EInspectorMode::Region);
                            if (anyLoaded) ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.45f, 0.92f, 0.62f, 1.0f));
                            if (ImGui::Selectable(itemText, selected)) {
                                g_State.selectedRegionIdx = r;
                                g_State.selectedMapIdx = -1;
                                g_State.inspectorMode = WorldEditorState::EInspectorMode::Region;
                            }
                            if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
                                g_State.selectedRegionIdx = r;
                                g_State.selectedMapIdx = -1;
                                g_State.inspectorMode = WorldEditorState::EInspectorMode::Region;
                                g_State.showRightPanel = true;
                                g_AppConfig.WorldEditorRightPanelOpen = true;
                                SaveConfig();
                            }
                            if (anyLoaded) ImGui::PopStyleColor();

                            if (ImGui::BeginPopupContextItem()) {
                                g_State.selectedRegionIdx = r;
                                g_State.selectedMapIdx = -1;
                                g_State.inspectorMode = WorldEditorState::EInspectorMode::Region;
                                if (ImGui::MenuItem("Load Region (ContainsMap)")) regionToLoad = r;
                                if (anyLoaded && ImGui::MenuItem("Unload Region")) regionToUnload = r;
                                ImGui::Separator();
                                if (ImGui::MenuItem("Duplicate Region")) regionToDuplicate = r;
                                if (ImGui::MenuItem("Delete Region", "Del")) regionToDelete = r;
                                ImGui::EndPopup();
                            }
                        }
                    }
                    ImGui::EndChild();

                    if (regionToLoad >= 0) LoadRegionIn3D(regionToLoad, false, false, true, false);
                    if (regionToUnload >= 0) RequestUnloadMapOrRegion(true, regionToUnload);
                    if (regionToDuplicate >= 0) DuplicateRegion(regionToDuplicate);
                    if (regionToDelete >= 0) {
                        g_State.openDeleteConfirmModal = true;
                        g_State.deleteConfirmIsRegion = true;
                        g_State.deleteConfirmIdx = regionToDelete;
                    }

                    ImGui::EndTabItem();
                }

                if (ImGui::BeginTabItem("Maps")) {
                    g_State.activeWorldLeftTab = 1;
                    ImGui::SetNextItemWidth(-1.0f);
                    ImGui::InputTextWithHint("##WE_SearchMap", "Filter maps...", g_State.searchBuf, sizeof(g_State.searchBuf));
                    std::string filterLower = detail::ToLowerCopy(g_State.searchBuf);

                    if (g_State.mapCreateHintTimer > 0.0f) {
                        ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.28f, 0.22f, 0.08f, 0.92f));
                        if (ImGui::BeginChild("##WE_MapAddHint", ImVec2(0, 44.0f), true)) {
                            ImGui::TextColored(ImVec4(0.98f, 0.85f, 0.42f, 1.0f), "Drag and drop on empty space in the 2D World View to create a new map.");
                        }
                        ImGui::EndChild();
                        ImGui::PopStyleColor();
                    }

                    int mapToDelete = -1;
                    int mapToLoad = -1;
                    int mapToUnload = -1;
                    if (ImGui::BeginChild("##WE_MapList", ImVec2(0, 0), false)) {
                        for (int i = 0; i < static_cast<int>(g_State.world.maps.size()); ++i) {
                            const auto& m = g_State.world.maps[i];
                            if (!filterLower.empty() &&
                                detail::ToLowerCopy(m.shortName).find(filterLower) == std::string::npos &&
                                detail::ToLowerCopy(m.levelName).find(filterLower) == std::string::npos)
                                continue;

                            bool isLocked = g_State.loadedEditMapSet.count(i) > 0;
                            bool isDirty = isLocked && g_State.renderer3D.IsMapDirty(m.mapX, m.mapY);
                            char itemText[256];
                            // Rule #9: No map index prefix on the list
                            if (isLocked) {
                                snprintf(itemText, sizeof(itemText), "%s %s##map_%d", m.shortName.c_str(), isDirty ? "[LOADED*]" : "[LOADED]", i);
                            }
                            else {
                                snprintf(itemText, sizeof(itemText), "%s##map_%d", m.shortName.c_str(), i);
                            }
                            bool selected = (g_State.selectedMapIdx == i && g_State.inspectorMode == WorldEditorState::EInspectorMode::Map);
                            if (isLocked) ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.45f, 0.92f, 0.62f, 1.0f));
                            if (ImGui::Selectable(itemText, selected)) {
                                g_State.selectedMapIdx = i;
                                g_State.selectedRegionIdx = -1;
                                g_State.inspectorMode = WorldEditorState::EInspectorMode::Map;
                            }
                            if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
                                g_State.selectedMapIdx = i;
                                g_State.selectedRegionIdx = -1;
                                g_State.inspectorMode = WorldEditorState::EInspectorMode::Map;
                                g_State.showRightPanel = true;
                                g_AppConfig.WorldEditorRightPanelOpen = true;
                                SaveConfig();
                            }
                            if (isLocked) ImGui::PopStyleColor();

                            if (ImGui::BeginPopupContextItem()) {
                                g_State.selectedMapIdx = i;
                                g_State.selectedRegionIdx = -1;
                                g_State.inspectorMode = WorldEditorState::EInspectorMode::Map;
                                if (!isLocked && ImGui::MenuItem(m.regionIndex >= 0 ? "Load (Entire Region)" : "Load Map")) mapToLoad = i;
                                if (isLocked && ImGui::MenuItem("Unload")) mapToUnload = i;
                                ImGui::Separator();
                                if (ImGui::MenuItem("Move")) {
                                    switchTo2DMode();
                                    g_State.map2DTool = EMap2DTool::MoveMap;
                                    g_State.map2DToolTargetIdx = i;
                                }
                                if (ImGui::MenuItem("Copy...")) {
                                    g_State.openCopyModal = true;
                                    g_State.copyTargetMapIdx = i;
                                }
                                if (ImGui::MenuItem("Transform...")) {
                                    g_State.openTransformModal = true;
                                    g_State.transformTargetMapIdx = i;
                                    g_State.transformStatus.clear();
                                }
                                if (ImGui::MenuItem("Delete", "Del")) mapToDelete = i;
                                ImGui::EndPopup();
                            }
                        }
                    }
                    ImGui::EndChild();
                    if (mapToLoad >= 0) LoadMapOrParentRegion(mapToLoad, true, false, false);
                    if (mapToUnload >= 0) RequestUnloadMapOrRegion(false, mapToUnload);
                    if (mapToDelete >= 0) {
                        g_State.openDeleteConfirmModal = true;
                        g_State.deleteConfirmIsRegion = false;
                        g_State.deleteConfirmIdx = mapToDelete;
                    }
                    ImGui::EndTabItem();
                }
                ImGui::EndTabBar();
            }
            // Render '+' icon button cleanly on the right side of the Regions | Maps tab bar (#1)
            {
                const float btnW = 20.0f;
                const float btnH = 19.0f;
                ImGui::SetCursorScreenPos(ImVec2(tabBarRight - btnW - 1.0f, tabBarOrigin.y));
                bool onMapsTab = (g_State.activeWorldLeftTab == 1);
                ImGui::BeginDisabled(onMapsTab);
                ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(3.0f, 2.0f));
                ImGui::PushStyleColor(ImGuiCol_Button, onMapsTab ? ImVec4(0.24f, 0.24f, 0.27f, 0.65f) : ImVec4(0.55f, 0.44f, 0.20f, 0.95f));
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.72f, 0.58f, 0.26f, 1.0f));
                bool addClicked = g_AddTexture
                    ? ImGui::ImageButton("##WE_TabAddBtn", g_AddTexture, ImVec2(13.0f, 13.0f))
                    : ImGui::Button("+##WE_TabAddBtn", ImVec2(btnW, btnH));
                ImGui::PopStyleColor(2);
                ImGui::PopStyleVar();
                ImGui::EndDisabled();
                if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                    if (onMapsTab) {
                        ImGui::SetTooltip("Drag and drop on empty space in the 2D World View to create a new map.");
                    }
                    else {
                        ImGui::SetTooltip("Create New Region");
                    }
                }
                if (addClicked && !onMapsTab) {
                    CreateNewRegion();
                }
            }
        }
        else if (g_State.activeMode == EEditorMode::Height) {
            auto& he = g_State.heightEditor;
            const auto& liveChunks = g_State.renderer3D.GetChunks();
            if (liveChunks.empty()) {
                ImGui::TextColored(ImVec4(1.0f, 0.78f, 0.32f, 1.0f), "No live map loaded.");
                ImGui::TextWrapped("Double-click a map in World Mode (or load a region) to edit terrain heights.");
                ImGui::Separator();
            }

            if (ImGui::BeginTabBar("##HeightSubTabs")) {
                // ---- TAB 1: SCULPT ----
                if (ImGui::BeginTabItem("Sculpt")) {
                    char sizeLbl[64];
                    snprintf(sizeLbl, sizeof(sizeLbl), "%.2f m", he.GetBrushRadius());
                    ImGui::SliderFloat("Brush Size", &he.brushSizeExp, -2.0f, 6.0f, sizeLbl);
                    static const char* kBrushShapes[] = {
                        "Circle", "Square", "Diamond", "Semicircle", "Triangle", "Ellipse",
                        "Noise (Scatter)", "Noise (Holes)", "Noise (Veins)"
                    };
                    int hShape = static_cast<int>(he.brushShape);
                    if (ImGui::Combo("Brush Shape", &hShape, kBrushShapes, 9)) {
                        he.brushShape = static_cast<EBrushShape>(hShape);
                    }
                    ImGui::SliderFloat("Speed", &he.speedSlider, 0.0f, 1.0f, "%.2f");
                    ImGui::Checkbox("Spray Can (Hold to Paint)", &he.sprayCan);

                    ImGui::Spacing();
                    int toolInt = static_cast<int>(he.tool);
                    if (ImGui::RadioButton("Paint Height", &toolInt, static_cast<int>(EHeightTool::PaintHeight))) he.tool = EHeightTool::PaintHeight;
                    if (he.tool == EHeightTool::PaintHeight) {
                        ImGui::Indent(14.0f);
                        ImGui::DragFloat("Altitude (m)", &he.paintHeight, 0.25f, 0.0f, 2048.0f, "%.2f m");
                        ImGui::Unindent(14.0f);
                    }
                    if (ImGui::RadioButton("Change Height", &toolInt, static_cast<int>(EHeightTool::ChangeHeight))) he.tool = EHeightTool::ChangeHeight;
                    if (he.tool == EHeightTool::ChangeHeight) {
                        ImGui::Indent(14.0f);
                        ImGui::DragFloat("Delta (m)", &he.changeHeight, 0.25f, -2048.0f, 2048.0f, "%+.2f m");
                        ImGui::Unindent(14.0f);
                    }
                    if (ImGui::RadioButton("Smooth (Smear)", &toolInt, static_cast<int>(EHeightTool::Smooth))) he.tool = EHeightTool::Smooth;
                    if (he.tool == EHeightTool::Smooth) {
                        ImGui::Indent(14.0f);
                        ImGui::SliderFloat("Spikyness", &he.smearSlopeThreshold, 0.0f, 1.0f, "%.2f");
                        ImGui::SliderFloat("Smoothness", &he.smearSmoothness, 0.0f, 1.0f, "%.2f");
                        ImGui::Unindent(14.0f);
                    }
                    if (ImGui::RadioButton("Draw Paths", &toolInt, static_cast<int>(EHeightTool::DrawPaths))) he.tool = EHeightTool::DrawPaths;
                    if (he.tool == EHeightTool::DrawPaths) {
                        ImGui::Indent(14.0f);
                        ImGui::TextDisabled("Left-drag Start -> End to grade a ramp.");
                        ImGui::Unindent(14.0f);
                    }
                    if (ImGui::RadioButton("Noise", &toolInt, static_cast<int>(EHeightTool::Noise))) he.tool = EHeightTool::Noise;
                    if (he.tool == EHeightTool::Noise) {
                        ImGui::Indent(14.0f);
                        ImGui::SliderFloat("Noise Magnifier", &he.noiseMagnifier, 1.0f, 50.0f, "%.1f");
                        ImGui::Unindent(14.0f);
                    }
                    if (ImGui::RadioButton("Erosion (Thermal/Hydraulic)", &toolInt, static_cast<int>(EHeightTool::Erosion))) he.tool = EHeightTool::Erosion;
                    if (he.tool == EHeightTool::Erosion) {
                        ImGui::Indent(14.0f);
                        ImGui::SliderFloat("Talus Slope", &he.erosionTalus, 0.1f, 2.5f, "%.2f");
                        ImGui::SliderFloat("Strength", &he.erosionStrength, 0.05f, 1.0f, "%.2f");
                        ImGui::SliderFloat("Thermal <-> Hydraulic", &he.erosionHydraulic, 0.0f, 1.0f, "%.2f");
                        ImGui::Unindent(14.0f);
                    }
                    if (ImGui::RadioButton("Terrace (Steps)", &toolInt, static_cast<int>(EHeightTool::Terrace))) he.tool = EHeightTool::Terrace;
                    if (he.tool == EHeightTool::Terrace) {
                        ImGui::Indent(14.0f);
                        ImGui::SliderFloat("Step Height", &he.terraceStepHeight, 0.5f, 12.0f, "%.2f m");
                        ImGui::SliderFloat("Sharpness", &he.terraceSharpness, 0.1f, 1.0f, "%.2f");
                        ImGui::Unindent(14.0f);
                    }
                    if (ImGui::RadioButton("Flatten (Level to Click)", &toolInt, static_cast<int>(EHeightTool::Flatten))) he.tool = EHeightTool::Flatten;
                    if (he.tool == EHeightTool::Flatten) {
                        ImGui::Indent(14.0f);
                        ImGui::TextDisabled("Click & drag to level terrain to click height.");
                        ImGui::Unindent(14.0f);
                    }
                    if (ImGui::RadioButton("Pinch / Sharpen Ridge", &toolInt, static_cast<int>(EHeightTool::Pinch))) he.tool = EHeightTool::Pinch;
                    if (he.tool == EHeightTool::Pinch) {
                        ImGui::Indent(14.0f);
                        ImGui::SliderFloat("Pinch Strength", &he.pinchStrength, 0.1f, 1.0f, "%.2f");
                        ImGui::Checkbox("Invert (Inflate)", &he.pinchInvert);
                        ImGui::Unindent(14.0f);
                    }
                    if (ImGui::RadioButton("Height Spline (Curved Road)", &toolInt, static_cast<int>(EHeightTool::Spline))) he.tool = EHeightTool::Spline;
                    if (he.tool == EHeightTool::Spline) {
                        ImGui::Indent(14.0f);
                        ImGui::SliderFloat("Road Half-Width", &he.splineWidth, 0.5f, 16.0f, "%.1f m");
                        ImGui::SliderFloat("Bank Falloff", &he.splineFalloff, 0.0f, 16.0f, "%.1f m");
                        ImGui::Checkbox("Smooth Linear Grade", &he.splineSmoothGrades);
                        ImGui::TextDisabled("Points: %d (Click add, Drag move, RClick del)", he.heightSpline.Count());
                        ImGui::BeginDisabled(he.heightSpline.Count() < 2);
                        if (ImGui::Button("Apply Height Spline", ImVec2(-1.0f, 0.0f))) {
                            he.ApplyHeightSpline(g_State.renderer3D);
                        }
                        ImGui::EndDisabled();
                        if (ImGui::Button("Clear Spline##HSplClr", ImVec2(-1.0f, 0.0f))) {
                            he.heightSpline.Clear();
                        }
                        ImGui::Unindent(14.0f);
                    }
                    ImGui::Separator();
                    ImGui::TextDisabled("Ctrl+Click: Pick Height | +/-: Nudge");
                    ImGui::TextDisabled("Shift: Lock Spot | [/]: Size | Ctrl+Z/Y: Undo");
                    ImGui::EndTabItem();
                }

                // ---- TAB 2: FRACTAL (Vanilla CEditFractal + CFractalDialog) ----
                if (ImGui::BeginTabItem("Fractal")) {
                    auto& fr = he.fractal;
                    bool paramChanged = false;

                    if (!fr.GetPreviewSRV()) {
                        he.UpdateFractalPreview(g_State.renderer3D);
                    }

                    // Live 2D colored height preview (FableWin 7-stop HeightColours)
                    if (fr.GetPreviewSRV()) {
                        float prevSz = (std::min)(ImGui::GetContentRegionAvail().x, 192.0f);
                        float padX = (ImGui::GetContentRegionAvail().x - prevSz) * 0.5f;
                        if (padX > 0.0f) ImGui::SetCursorPosX(ImGui::GetCursorPosX() + padX);
                        ImGui::Image((ImTextureID)fr.GetPreviewSRV(), ImVec2(prevSz, prevSz));
                    }

                    // Target map selector
                    if (he.fractalTargetChunk >= static_cast<int>(liveChunks.size())) he.fractalTargetChunk = -1;
                    const char* fracTargetLbl = (he.fractalTargetChunk < 0)
                        ? "All Loaded Maps"
                        : liveChunks[he.fractalTargetChunk].name.c_str();
                    ImGui::SetNextItemWidth(-1.0f);
                    if (ImGui::BeginCombo("##FracTarget", fracTargetLbl)) {
                        if (ImGui::Selectable("All Loaded Maps", he.fractalTargetChunk < 0)) {
                            he.fractalTargetChunk = -1;
                            paramChanged = true;
                        }
                        for (int ci = 0; ci < static_cast<int>(liveChunks.size()); ++ci) {
                            if (ImGui::Selectable(liveChunks[ci].name.c_str(), he.fractalTargetChunk == ci)) {
                                he.fractalTargetChunk = ci;
                                paramChanged = true;
                            }
                        }
                        ImGui::EndCombo();
                    }

                    // Fractal algorithm (BBBLibrary NFractal)
                    static const char* kFracTypes[] = { "Hybrid Multifractal (Vanilla)", "Ridged Multifractal", "Hetero Terrain" };
                    int fType = static_cast<int>(fr.type);
                    ImGui::SetNextItemWidth(-1.0f);
                    if (ImGui::Combo("##FracType", &fType, kFracTypes, 3)) {
                        fr.type = static_cast<EFractalType>(fType);
                        paramChanged = true;
                    }

                    // Vanilla CFractalDialog parameters
                    if (ImGui::DragFloat("Lacunarity", &fr.lacunarity, 0.05f, 0.001f, 100.0f, "%.3f")) paramChanged = true;
                    if (ImGui::DragFloat("Fractal Dim (H)", &fr.fractalDimension, 0.005f, 0.001f, 10.0f, "%.3f")) paramChanged = true;
                    if (ImGui::DragFloat("Octaves", &fr.octaves, 0.25f, 1.0f, 100.0f, "%.1f")) paramChanged = true;

                    ImGui::Separator();
                    if (ImGui::DragFloat("Map Pos X", &fr.mapPosX, 250.0f, 0.0f, 1000000.0f, "%.0f")) paramChanged = true;
                    if (ImGui::DragFloat("Map Pos Y", &fr.mapPosY, 250.0f, 0.0f, 1000000.0f, "%.0f")) paramChanged = true;
                    if (ImGui::DragFloat("World Scaler", &fr.worldScaler, 0.01f, 0.001f, 10.0f, "%.3f")) paramChanged = true;
                    if (ImGui::InputInt("Seed", &fr.seed)) paramChanged = true;

                    float halfW = (ImGui::GetContentRegionAvail().x - 4.0f) * 0.5f;
                    if (ImGui::Button("Randomize Pos", ImVec2(halfW, 22))) {
                        fr.mapPosX = static_cast<float>((std::rand() * 31) % 900000);
                        fr.mapPosY = static_cast<float>((std::rand() * 37) % 900000);
                        paramChanged = true;
                    }
                    ImGui::SameLine(0, 4);
                    if (ImGui::Button("Vanilla Defaults", ImVec2(halfW, 22))) {
                        fr.type = EFractalType::HybridMultifractal;
                        fr.seed = 0;
                        fr.lacunarity = 2.0f;
                        fr.fractalDimension = 0.07f;
                        fr.octaves = 12.0f;
                        fr.mapPosX = 4000.0f;
                        fr.mapPosY = 60000.0f;
                        fr.worldScaler = 0.2f;
                        fr.useFalloff = false;
                        fr.falloffStart = 2000.0f;
                        fr.falloffEnd = 2500.0f;
                        paramChanged = true;
                    }

                    ImGui::Separator();
                    if (ImGui::Checkbox("Use Falloff", &fr.useFalloff)) paramChanged = true;
                    if (fr.useFalloff) {
                        if (ImGui::Checkbox("Center on Loaded Maps", &fr.falloffAroundLoadedMaps)) paramChanged = true;
                        if (ImGui::DragFloat("Start Falloff", &fr.falloffStart, 25.0f, 0.0f, 10000.0f, "%.0f m")) {
                            if (fr.falloffStart > fr.falloffEnd) fr.falloffEnd = fr.falloffStart;
                            paramChanged = true;
                        }
                        if (ImGui::DragFloat("End Falloff", &fr.falloffEnd, 25.0f, 0.0f, 10000.0f, "%.0f m")) {
                            if (fr.falloffEnd < fr.falloffStart) fr.falloffStart = fr.falloffEnd;
                            paramChanged = true;
                        }
                    }

                    ImGui::Checkbox("Auto-Update Preview", &fr.autoUpdatePreview);
                    if (ImGui::Button("Generate Fractal Preview", ImVec2(-1, 24)) || (paramChanged && fr.autoUpdatePreview)) {
                        he.UpdateFractalPreview(g_State.renderer3D);
                    }

                    ImGui::Separator();
                    ImGui::DragFloat("Height Scale", &fr.heightScale, 2.0f, 0.001f, 2048.0f, "%.1f m");
                    float qW = (ImGui::GetContentRegionAvail().x - 12.0f) * 0.25f;
                    if (ImGui::Button("64m", ImVec2(qW, 20))) fr.heightScale = 64.0f;
                    ImGui::SameLine(0, 4);
                    if (ImGui::Button("128m", ImVec2(qW, 20))) fr.heightScale = 128.0f;
                    ImGui::SameLine(0, 4);
                    if (ImGui::Button("256m", ImVec2(qW, 20))) fr.heightScale = 256.0f;
                    ImGui::SameLine(0, 4);
                    if (ImGui::Button("1000m", ImVec2(qW, 20))) fr.heightScale = 1000.0f;

                    ImGui::DragFloat("Base Altitude", &fr.baseAltitude, 0.5f, 0.0f, 1024.0f, "%.1f m");
                    static const char* kApplyModes[] = { "Replace (Vanilla)", "Add", "Blend", "Max (Raise Only)", "Min (Carve Only)" };
                    int am = static_cast<int>(fr.applyMode);
                    if (ImGui::Combo("Apply Mode", &am, kApplyModes, 5)) fr.applyMode = static_cast<EHeightApplyMode>(am);
                    if (fr.applyMode == EHeightApplyMode::Blend) {
                        ImGui::SliderFloat("Blend Strength", &fr.blendStrength, 0.0f, 1.0f, "%.2f");
                    }

                    ImGui::Spacing();
                    ImGui::BeginDisabled(liveChunks.empty());
                    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.68f, 0.53f, 0.22f, 0.95f));
                    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.78f, 0.62f, 0.28f, 1.0f));
                    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.08f, 0.08f, 0.10f, 1.0f));
                    if (ImGui::Button("Apply Fractal to Map(s)", ImVec2(-1, 28))) {
                        he.ApplyFractalToLoadedMaps(g_State.renderer3D);
                    }
                    ImGui::PopStyleColor(3);
                    ImGui::EndDisabled();

                    if (!he.fractalStatusMsg.empty()) {
                        ImGui::TextWrapped("%s", he.fractalStatusMsg.c_str());
                    }
                    ImGui::EndTabItem();
                }

                // ---- TAB 3: IMPORT / EXPORT (16-bit PNG & RAW) ----
                if (ImGui::BeginTabItem("Import / Export")) {
                    // --- EXPORT SECTION ---
                    ImGui::TextColored(ImVec4(0.88f, 0.74f, 0.38f, 1.0f), "Export 16-bit Heightmap");
                    if (he.exportTargetChunk >= static_cast<int>(liveChunks.size())) he.exportTargetChunk = -1;
                    const char* expLbl = (he.exportTargetChunk < 0)
                        ? "All Loaded Maps (Stitched)"
                        : liveChunks[he.exportTargetChunk].name.c_str();
                    ImGui::SetNextItemWidth(-1.0f);
                    if (ImGui::BeginCombo("##ExpTarget", expLbl)) {
                        if (ImGui::Selectable("All Loaded Maps (Stitched)", he.exportTargetChunk < 0)) he.exportTargetChunk = -1;
                        for (int ci = 0; ci < static_cast<int>(liveChunks.size()); ++ci) {
                            if (ImGui::Selectable(liveChunks[ci].name.c_str(), he.exportTargetChunk == ci)) he.exportTargetChunk = ci;
                        }
                        ImGui::EndCombo();
                    }
                    ImGui::Checkbox("Auto-Fit Min/Max Height##Exp", &he.exportAutoFit);
                    if (!he.exportAutoFit) {
                        ImGui::DragFloat("Min Height##Exp", &he.exportMinH, 0.5f, 0.0f, 2048.0f, "%.1f m");
                        ImGui::DragFloat("Max Height##Exp", &he.exportMaxH, 0.5f, 0.0f, 2048.0f, "%.1f m");
                    }
                    ImGui::Checkbox("North-Up (Flip Y)##Exp", &he.exportFlipY);

                    ImGui::BeginDisabled(liveChunks.empty());
                    if (ImGui::Button("Export 16-bit PNG / RAW...", ImVec2(-1, 26))) {
                        std::string savePath = SaveFileDialog(
                            "16-bit Grayscale PNG (*.png)\0*.png\0"
                            "16-bit Raw Heightmap (*.r16;*.raw)\0*.r16;*.raw\0"
                            "All Files (*.*)\0*.*\0");
                        if (!savePath.empty()) {
                            if (std::filesystem::path(savePath).extension().empty()) savePath += ".png";
                            float mn = 0, mx = 0;
                            int ow = 0, oh = 0;
                            std::string err;
                            he.ExportHeightmap(g_State.renderer3D, savePath, mn, mx, ow, oh, err);
                        }
                    }
                    ImGui::EndDisabled();

                    ImGui::Separator();

                    // --- IMPORT SECTION ---
                    ImGui::TextColored(ImVec4(0.88f, 0.74f, 0.38f, 1.0f), "Import Heightmap");
                    if (ImGui::Button("Browse Heightmap (PNG / R16 / RAW / BMP)...", ImVec2(-1, 24))) {
                        std::string openPath = OpenFileDialog(
                            "Heightmaps (*.png;*.r16;*.raw;*.bmp;*.tga;*.jpg)\0*.png;*.r16;*.raw;*.bmp;*.tga;*.jpg\0"
                            "All Files (*.*)\0*.*\0");
                        if (!openPath.empty()) {
                            std::string err;
                            he.LoadImportPreview(openPath, err);
                        }
                    }

                    if (he.GetImportPreviewSRV()) {
                        float prevSz = (std::min)(ImGui::GetContentRegionAvail().x, 160.0f);
                        float padX = (ImGui::GetContentRegionAvail().x - prevSz) * 0.5f;
                        if (padX > 0.0f) ImGui::SetCursorPosX(ImGui::GetCursorPosX() + padX);
                        ImGui::Image((ImTextureID)he.GetImportPreviewSRV(), ImVec2(prevSz, prevSz));
                        ImGui::TextDisabled("%s (%dx%d, %s)",
                            std::filesystem::path(he.importPath).filename().string().c_str(),
                            he.importW, he.importH, he.importWas16Bit ? "16-bit" : "8-bit");
                    }

                    if (he.importTargetChunk >= static_cast<int>(liveChunks.size())) he.importTargetChunk = -1;
                    const char* impLbl = (he.importTargetChunk < 0)
                        ? "All Loaded Maps (Stitched)"
                        : liveChunks[he.importTargetChunk].name.c_str();
                    ImGui::SetNextItemWidth(-1.0f);
                    if (ImGui::BeginCombo("##ImpTarget", impLbl)) {
                        if (ImGui::Selectable("All Loaded Maps (Stitched)", he.importTargetChunk < 0)) he.importTargetChunk = -1;
                        for (int ci = 0; ci < static_cast<int>(liveChunks.size()); ++ci) {
                            if (ImGui::Selectable(liveChunks[ci].name.c_str(), he.importTargetChunk == ci)) he.importTargetChunk = ci;
                        }
                        ImGui::EndCombo();
                    }

                    ImGui::DragFloat("Black = Min (m)", &he.importMinH, 0.5f, 0.0f, 2048.0f, "%.2f m");
                    ImGui::DragFloat("White = Max (m)", &he.importMaxH, 0.5f, 0.0f, 2048.0f, "%.2f m");
                    static const char* kImpModes[] = { "Replace", "Add", "Blend", "Max (Raise Only)", "Min (Carve Only)" };
                    int iam = static_cast<int>(he.importApplyMode);
                    if (ImGui::Combo("Mode##Imp", &iam, kImpModes, 5)) he.importApplyMode = static_cast<EHeightApplyMode>(iam);
                    if (he.importApplyMode == EHeightApplyMode::Blend) {
                        ImGui::SliderFloat("Blend##Imp", &he.importBlend, 0.0f, 1.0f, "%.2f");
                    }
                    ImGui::SliderInt("Post-Smooth Passes", &he.importSmoothPasses, 0, 4);
                    ImGui::Checkbox("North-Up (Flip Y)##Imp", &he.importFlipY);

                    ImGui::Spacing();
                    ImGui::BeginDisabled(liveChunks.empty() || he.importPixels.empty());
                    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.68f, 0.53f, 0.22f, 0.95f));
                    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.78f, 0.62f, 0.28f, 1.0f));
                    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.08f, 0.08f, 0.10f, 1.0f));
                    if (ImGui::Button("Apply Imported Heightmap", ImVec2(-1, 28))) {
                        he.ApplyImportedHeightmap(g_State.renderer3D);
                    }
                    ImGui::PopStyleColor(3);
                    ImGui::EndDisabled();

                    if (!he.ioStatusMsg.empty()) {
                        ImGui::TextWrapped("%s", he.ioStatusMsg.c_str());
                    }
                    ImGui::EndTabItem();
                }

                ImGui::EndTabBar();
            }
        }
        else if (g_State.activeMode == EEditorMode::Water) {
            g_State.assets.EnsureGameAssetsLoaded(g_AppConfig.GameRootPath);
            g_State.waterEditor.DrawLeftPaneUI(g_State.renderer3D, g_State.assets);
        }
        else if (g_State.activeMode == EEditorMode::EngineTheme) {
            g_State.assets.EnsureGameAssetsLoaded(g_AppConfig.GameRootPath);
            auto& te = g_State.themeEditor;
            te.EnsureValidSelection(g_State.assets);

            if (g_State.floraBuilder.active) {
                DrawFloraBuilderLeftPane(g_State.floraBuilder, g_State.assets, g_State.floraPreviewRenderer, g_AppConfig.GameRootPath, g_State.showRightPanel);
            }
            else {
            if (!g_State.renderer3D.HasGeometry()) {
                ImGui::TextColored(ImVec4(1.0f, 0.78f, 0.32f, 1.0f), "No live map loaded.");
                ImGui::TextWrapped("Load a map or region in World Mode first, then paint engine themes in 3D.");
                ImGui::Separator();
            }

            // Brush Size, Shape & Spray Can
            char sizeLbl[64];
            snprintf(sizeLbl, sizeof(sizeLbl), "%.2f m", te.GetBrushRadius());
            ImGui::SliderFloat("Brush Size", &te.brushSizeExp, -2.0f, 6.0f, sizeLbl);
            static const char* kThShapes[] = {
                "Circle", "Square", "Diamond", "Semicircle", "Triangle", "Ellipse",
                "Noise (Scatter)", "Noise (Holes)", "Noise (Veins)"
            };
            int thShape = static_cast<int>(te.brushShape);
            if (ImGui::Combo("Brush Shape", &thShape, kThShapes, 9)) {
                te.brushShape = static_cast<EBrushShape>(thShape);
            }
            ImGui::Checkbox("Spray Can (Hold to Paint)", &te.sprayCan);

            ImGui::Spacing();
            ImGui::TextColored(ImVec4(0.95f, 0.82f, 0.45f, 1.0f), "Theme Tool");
            int toolInt = static_cast<int>(te.tool);
            if (ImGui::RadioButton("Paint", &toolInt, static_cast<int>(EEngineThemeTool::Paint))) te.tool = EEngineThemeTool::Paint;
            ImGui::SameLine();
            if (ImGui::RadioButton("Smear", &toolInt, static_cast<int>(EEngineThemeTool::Smear))) te.tool = EEngineThemeTool::Smear;
            if (ImGui::RadioButton("Replace", &toolInt, static_cast<int>(EEngineThemeTool::Replace))) te.tool = EEngineThemeTool::Replace;
            ImGui::SameLine();
            if (ImGui::RadioButton("Flood Replace", &toolInt, static_cast<int>(EEngineThemeTool::FloodReplace))) te.tool = EEngineThemeTool::FloodReplace;
            if (ImGui::RadioButton("Spline Path", &toolInt, static_cast<int>(EEngineThemeTool::Spline))) te.tool = EEngineThemeTool::Spline;

            ImGui::Spacing();
            ImGui::TextColored(ImVec4(0.60f, 0.90f, 0.65f, 1.0f), "Local Detail (Flora) Tools");
            if (ImGui::RadioButton("Erase Flora", &toolInt, static_cast<int>(EEngineThemeTool::EraseFlora))) te.tool = EEngineThemeTool::EraseFlora;
            ImGui::SameLine();
            if (ImGui::RadioButton("Restore Flora", &toolInt, static_cast<int>(EEngineThemeTool::RestoreFlora))) te.tool = EEngineThemeTool::RestoreFlora;
            if (ImGui::RadioButton("Thin Flora", &toolInt, static_cast<int>(EEngineThemeTool::ThinFlora))) te.tool = EEngineThemeTool::ThinFlora;
            ImGui::SameLine();
            if (ImGui::RadioButton("Densify Flora", &toolInt, static_cast<int>(EEngineThemeTool::DensifyFlora))) te.tool = EEngineThemeTool::DensifyFlora;
            if (te.tool == EEngineThemeTool::ThinFlora) {
                ImGui::Indent(14.0f);
                float thinPct = te.floraThinDensity * 100.0f;
                if (ImGui::SliderFloat("Target Density", &thinPct, 5.0f, 95.0f, "%.0f%%")) {
                    te.floraThinDensity = thinPct * 0.01f;
                }
                ImGui::Unindent(14.0f);
            }
            if (te.tool == EEngineThemeTool::DensifyFlora) {
                ImGui::Indent(14.0f);
                ImGui::SliderFloat("Densify Multiplier", &te.floraDensifyMult, 1.2f, 3.0f, "%.2fx");
                ImGui::Unindent(14.0f);
            }

            if (te.tool == EEngineThemeTool::Spline) {
                ImGui::Separator();
                ImGui::TextColored(ImVec4(0.95f, 0.82f, 0.45f, 1.0f), "Theme Spline");
                ImGui::SliderFloat("Path Half-Width", &te.splineWidth, 0.5f, 16.0f, "%.1f m");
                ImGui::SliderFloat("Soft Blend Edge", &te.splineSoftEdge, 0.0f, 8.0f, "%.1f m");
                ImGui::TextDisabled("Points: %d (Click add, Drag move, RClick del)", te.themeSpline.Count());
                ImGui::BeginDisabled(te.themeSpline.Count() < 2 || te.paintTheme.empty());
                if (ImGui::Button("Apply Theme Spline", ImVec2(-1.0f, 0.0f))) {
                    int n = te.ApplyThemeSpline(g_State.renderer3D);
                    g_State.themeReplaceStatus = "Painted " + std::to_string(n) + " spline cells.";
                }
                ImGui::EndDisabled();
                if (ImGui::Button("Clear Spline##ThSplClr", ImVec2(-1.0f, 0.0f))) {
                    te.themeSpline.Clear();
                }
            }

            if (te.tool == EEngineThemeTool::Paint || te.tool == EEngineThemeTool::Spline) {
                if (ImGui::CollapsingHeader("Blend & Filters")) {
                    ImGui::SliderFloat("Blend Strength", &te.blendStrength, 0.05f, 1.0f, "%.2f");
                    ImGui::SliderFloat("Scatter / Dither", &te.noiseDither, 0.0f, 1.0f, "%.2f");
                    ImGui::Checkbox("Slope Filter (deg)", &te.useSlopeFilter);
                    if (te.useSlopeFilter) {
                        ImGui::DragFloatRange2("##SlopeRng", &te.minSlopeDeg, &te.maxSlopeDeg, 0.5f, 0.0f, 90.0f, "Min %.0f", "Max %.0f");
                    }
                    ImGui::Checkbox("Altitude Filter (m)", &te.useHeightFilter);
                    if (te.useHeightFilter) {
                        ImGui::DragFloatRange2("##HeightRng", &te.minHeightM, &te.maxHeightM, 0.5f, 0.0f, 2048.0f, "Min %.1fm", "Max %.1fm");
                    }
                }
            }

            auto drawThemePicker = [&](const char* title, const char* idPrefix, std::string& selGroup, std::string& selTheme, char* filterBuf, size_t filterCap) {
                ImGui::Separator();
                ImGui::TextColored(ImVec4(0.95f, 0.82f, 0.45f, 1.0f), "%s", title);

                // Bigger 72x72 ground texture preview + active theme name + Local Detail generator (#8)
                ID3D11ShaderResourceView* previewSRV = g_State.assets.GetThemePreviewSRV(selTheme);
                const float prevSz = 72.0f;
                if (previewSRV) {
                    ImGui::Image((ImTextureID)previewSRV, ImVec2(prevSz, prevSz), ImVec2(0, 0), ImVec2(1, 1),
                        ImVec4(1, 1, 1, 1), ImVec4(0.85f, 0.70f, 0.30f, 0.75f));
                }
                else {
                    ImVec2 p0 = ImGui::GetCursorScreenPos();
                    ImGui::GetWindowDrawList()->AddRectFilled(p0, ImVec2(p0.x + prevSz, p0.y + prevSz), IM_COL32(36, 36, 44, 255), 4.0f);
                    ImGui::GetWindowDrawList()->AddRect(p0, ImVec2(p0.x + prevSz, p0.y + prevSz), IM_COL32(215, 175, 75, 160), 4.0f);
                    ImGui::Dummy(ImVec2(prevSz, prevSz));
                }
                ImGui::SameLine();
                ImGui::BeginGroup();
                ImGui::TextWrapped("%s", selTheme.empty() ? "(None)" : selTheme.c_str());
                const auto* thDef = egostb::ThemeManager::instance().getTheme(selTheme);
                if (thDef && !thDef->localDetailGeneratorDef.empty()) {
                    ImGui::TextColored(ImVec4(0.58f, 0.90f, 0.62f, 1.0f), "%s", thDef->localDetailGeneratorDef.c_str());
                }
                else {
                    ImGui::TextDisabled("No Local Detail");
                }
                ImGui::EndGroup();

                // Theme Group selector
                char grpComboId[64], filterId[64], listId[64];
                snprintf(grpComboId, sizeof(grpComboId), "##%s_Grp", idPrefix);
                snprintf(filterId, sizeof(filterId), "##%s_Flt", idPrefix);
                snprintf(listId, sizeof(listId), "##%s_Lst", idPrefix);

                ImGui::SetNextItemWidth(-1.0f);
                const char* grpPrev = selGroup.empty() ? "All Theme Groups" : selGroup.c_str();
                if (ImGui::BeginCombo(grpComboId, grpPrev)) {
                    if (ImGui::Selectable("All Theme Groups", selGroup.empty())) {
                        selGroup.clear();
                    }
                    for (const auto& kv : g_State.assets.engineThemeGroups) {
                        bool gSel = (selGroup == kv.first);
                        char glbl[192];
                        snprintf(glbl, sizeof(glbl), "%s (%zu)", kv.first.c_str(), kv.second.size());
                        if (ImGui::Selectable(glbl, gSel)) {
                            selGroup = kv.first;
                            if (!kv.second.empty() &&
                                std::find(kv.second.begin(), kv.second.end(), selTheme) == kv.second.end()) {
                                selTheme = kv.second.front();
                            }
                        }
                        if (gSel) ImGui::SetItemDefaultFocus();
                    }
                    ImGui::EndCombo();
                }

                // Searchable list of ENGINE_THEME entries
                ImGui::SetNextItemWidth(-1.0f);
                ImGui::InputTextWithHint(filterId, "Filter engine themes...", filterBuf, filterCap);
                std::string fLow = detail::ToLowerCopy(filterBuf);

                const std::vector<std::string>* srcList = &g_State.assets.allEngineThemes;
                if (!selGroup.empty()) {
                    auto git = g_State.assets.engineThemeGroups.find(selGroup);
                    if (git != g_State.assets.engineThemeGroups.end()) srcList = &git->second;
                }

                float listH = (te.tool == EEngineThemeTool::Replace || te.tool == EEngineThemeTool::FloodReplace) ? 130.0f : 230.0f;
                if (ImGui::BeginChild(listId, ImVec2(0.0f, listH), true)) {
                    for (const auto& tName : *srcList) {
                        if (!fLow.empty() && detail::ToLowerCopy(tName).find(fLow) == std::string::npos) continue;
                        bool tSel = (selTheme == tName);
                        if (ImGui::Selectable(tName.c_str(), tSel)) {
                            selTheme = tName;
                            auto itG = g_State.assets.engineThemeToGroup.find(tName);
                            if (itG != g_State.assets.engineThemeToGroup.end()) selGroup = itG->second;
                        }
                    }
                }
                ImGui::EndChild();
            };

            if (te.tool != EEngineThemeTool::Smear &&
                te.tool != EEngineThemeTool::EraseFlora &&
                te.tool != EEngineThemeTool::RestoreFlora &&
                te.tool != EEngineThemeTool::ThinFlora &&
                te.tool != EEngineThemeTool::DensifyFlora) {
                drawThemePicker("Theme to Place", "PaintTh", te.paintGroup, te.paintTheme, g_State.paintThemeFilter, sizeof(g_State.paintThemeFilter));
            }
            if (te.tool == EEngineThemeTool::Replace || te.tool == EEngineThemeTool::FloodReplace) {
                drawThemePicker("Theme to Replace", "RepTh", te.replaceGroup, te.replaceTheme, g_State.replaceThemeFilter, sizeof(g_State.replaceThemeFilter));
                ImGui::Spacing();
                ImGui::BeginDisabled(!g_State.renderer3D.HasGeometry() || te.paintTheme.empty() || te.replaceTheme.empty() ||
                                     detail::ToLowerCopy(te.paintTheme) == detail::ToLowerCopy(te.replaceTheme));
                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.60f, 0.48f, 0.22f, 1.00f));
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.75f, 0.60f, 0.26f, 1.00f));
                ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.05f, 0.05f, 0.05f, 1.0f));
                if (ImGui::Button("Replace All in Loaded Map(s)", ImVec2(-1.0f, 0.0f))) {
                    int n = te.ReplaceAllInLoadedMaps(g_State.renderer3D);
                    g_State.themeReplaceStatus = "Replaced " + std::to_string(n) + " cells.";
                }
                ImGui::PopStyleColor(3);
                ImGui::EndDisabled();
                if (!g_State.themeReplaceStatus.empty()) {
                    ImGui::TextColored(ImVec4(0.55f, 0.92f, 0.62f, 1.0f), "%s", g_State.themeReplaceStatus.c_str());
                }
            }

            ImGui::Separator();
            ImGui::TextDisabled("Ctrl+Click: Eyedrop Theme");
            ImGui::TextDisabled("Ctrl+Shift+Click: Pick Replace Theme");
            ImGui::TextDisabled("[/]: Brush Size | Ctrl+Z/Y: Undo/Redo");
            }
        }
        else if (g_State.activeMode == EEditorMode::Survey) {
            auto& se = g_State.surveyEditor;
            g_State.renderer3D.overlayDefs.Load(g_AppConfig.GameRootPath);
            se.EnsureValidSelections(g_State.renderer3D.overlayDefs);

            if (!g_State.renderer3D.HasGeometry()) {
                ImGui::TextColored(ImVec4(1.0f, 0.78f, 0.32f, 1.0f), "No live map loaded.");
                ImGui::TextWrapped("Load a map or region in World Mode first to inspect or paint survey layers.");
                ImGui::Separator();
            }

            // Survey Layer selector (automatically syncs 3D overlay! Excludes unused cut Reflections brush #6)
            if (se.activeLayer == ESurveyLayer::Reflections) {
                se.activeLayer = ESurveyLayer::Passability;
            }
            ImGui::SetNextItemWidth(-1.0f);
            if (ImGui::BeginCombo("##SurveyLayerCombo", SurveyLayerName(se.activeLayer))) {
                for (int li = 0; li < 8; ++li) {
                    auto l = static_cast<ESurveyLayer>(li);
                    if (l == ESurveyLayer::Reflections) continue; // Cut legacy feature in FableWin (#6)
                    bool sel = (se.activeLayer == l);
                    if (ImGui::Selectable(SurveyLayerName(l), sel)) {
                        se.activeLayer = l;
                        se.navPickingSeed = false;
                        se.EnsureValidSelections(g_State.renderer3D.overlayDefs);
                        g_State.renderer3D.SetOverlayMode(SurveyLayerToOverlay(l), g_AppConfig.GameRootPath);
                    }
                    if (sel) ImGui::SetItemDefaultFocus();
                }
                ImGui::EndCombo();
            }
            if (g_State.renderer3D.overlayMode != SurveyLayerToOverlay(se.activeLayer)) {
                g_State.renderer3D.SetOverlayMode(SurveyLayerToOverlay(se.activeLayer), g_AppConfig.GameRootPath);
            }

            // Brush controls
            ImGui::Separator();
            char sizeLbl[64];
            snprintf(sizeLbl, sizeof(sizeLbl), "%.2f m", se.GetBrushRadius());
            ImGui::SliderFloat("Brush Size", &se.brushSizeExp, -2.0f, 6.0f, sizeLbl);
            static const char* kSurvShapes[] = {
                "Circle", "Square", "Diamond", "Semicircle", "Triangle", "Ellipse",
                "Noise (Scatter)", "Noise (Holes)", "Noise (Veins)"
            };
            int sShape = static_cast<int>(se.brushShape);
            if (ImGui::Combo("Brush Shape", &sShape, kSurvShapes, 9)) {
                se.brushShape = static_cast<EBrushShape>(sShape);
            }
            ImGui::Checkbox("Spray Can (Hold to Paint)", &se.sprayCan);

            int bt = static_cast<int>(se.brushTool);
            if (ImGui::RadioButton("Paint", &bt, static_cast<int>(ESurveyBrushTool::Paint))) se.brushTool = ESurveyBrushTool::Paint;
            if (se.LayerSupportsSmear()) {
                ImGui::SameLine();
                if (ImGui::RadioButton("Smear", &bt, static_cast<int>(ESurveyBrushTool::Smear))) se.brushTool = ESurveyBrushTool::Smear;
            }
            ImGui::SameLine();
            if (ImGui::RadioButton("Clear", &bt, static_cast<int>(ESurveyBrushTool::Clear))) se.brushTool = ESurveyBrushTool::Clear;

            ImGui::Separator();
            const auto& odefs = g_State.renderer3D.overlayDefs;
            float halfW = (ImGui::GetContentRegionAvail().x - 6.0f) * 0.5f;

            // --- LAYER-SPECIFIC CONTROLS ---
            if (se.activeLayer == ESurveyLayer::EnvironmentTheme) {
                ImGui::TextColored(ImVec4(0.95f, 0.82f, 0.45f, 1.0f), "Environment (Atmos) Theme");
                ImGui::SetNextItemWidth(-1.0f);
                ImGui::InputTextWithHint("##SurvAtmosFlt", "Filter environment themes...", g_State.surveyAtmosFilter, sizeof(g_State.surveyAtmosFilter));
                std::string fLow = detail::ToLowerCopy(g_State.surveyAtmosFilter);
                if (ImGui::BeginChild("##SurvAtmosList", ImVec2(0.0f, 200.0f), true)) {
                    for (const auto& name : odefs.allAtmosThemes) {
                        if (!fLow.empty() && detail::ToLowerCopy(name).find(fLow) == std::string::npos) continue;
                        auto cit = odefs.atmosColours.find(name);
                        RGBA8 col = (cit != odefs.atmosColours.end()) ? cit->second : HashColour(name, 255);
                        ImVec2 p = ImGui::GetCursorScreenPos();
                        ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(p.x + 2, p.y + 3), ImVec2(p.x + 14, p.y + 15),
                            IM_COL32(col[0], col[1], col[2], 255), 2.0f);
                        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 18.0f);
                        if (ImGui::Selectable(name.c_str(), se.selectedAtmosTheme == name)) {
                            se.selectedAtmosTheme = name;
                        }
                    }
                }
                ImGui::EndChild();
                if (ImGui::Button("Fill All", ImVec2(halfW, 0.0f))) se.FillActiveLayer(g_State.renderer3D, false);
                ImGui::SameLine(0.0f, 6.0f);
                if (ImGui::Button("Clear All", ImVec2(halfW, 0.0f))) se.FillActiveLayer(g_State.renderer3D, true);
            }
            else if (se.activeLayer == ESurveyLayer::SoundTheme) {
                ImGui::TextColored(ImVec4(0.95f, 0.82f, 0.45f, 1.0f), "Sound Theme");
                ImGui::SetNextItemWidth(-1.0f);
                ImGui::InputTextWithHint("##SurvSoundFlt", "Filter sound themes...", g_State.surveySoundFilter, sizeof(g_State.surveySoundFilter));
                std::string fLow = detail::ToLowerCopy(g_State.surveySoundFilter);
                if (ImGui::BeginChild("##SurvSoundList", ImVec2(0.0f, 200.0f), true)) {
                    for (const auto& name : odefs.allSoundThemes) {
                        if (!fLow.empty() && detail::ToLowerCopy(name).find(fLow) == std::string::npos) continue;
                        auto cit = odefs.soundColours.find(name);
                        RGBA8 col = (cit != odefs.soundColours.end()) ? cit->second : HashColour(name, 255);
                        ImVec2 p = ImGui::GetCursorScreenPos();
                        ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(p.x + 2, p.y + 3), ImVec2(p.x + 14, p.y + 15),
                            IM_COL32(col[0], col[1], col[2], 255), 2.0f);
                        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 18.0f);
                        if (ImGui::Selectable(name.c_str(), se.selectedSoundTheme == name)) {
                            se.selectedSoundTheme = name;
                        }
                    }
                }
                ImGui::EndChild();
                if (ImGui::Button("Fill All", ImVec2(halfW, 0.0f))) se.FillActiveLayer(g_State.renderer3D, false);
                ImGui::SameLine(0.0f, 6.0f);
                if (ImGui::Button("Clear All", ImVec2(halfW, 0.0f))) se.FillActiveLayer(g_State.renderer3D, true);
            }
            else if (se.activeLayer == ESurveyLayer::Passability) {
                int pv = se.passablePaintVal ? 1 : 0;
                if (ImGui::RadioButton("Passable (Walkable)", &pv, 1)) se.passablePaintVal = true;
                if (ImGui::RadioButton("Impassable (Blocked)", &pv, 0)) se.passablePaintVal = false;
                ImGui::Spacing();
                if (ImGui::Button("Fill Passable", ImVec2(halfW, 0.0f))) { se.passablePaintVal = true; se.FillActiveLayer(g_State.renderer3D, false); }
                ImGui::SameLine(0.0f, 6.0f);
                if (ImGui::Button("Fill Impassable", ImVec2(halfW, 0.0f))) { se.passablePaintVal = false; se.FillActiveLayer(g_State.renderer3D, false); }
            }
            else if (se.activeLayer == ESurveyLayer::CameraPassability) {
                int cv = se.camPassablePaintVal ? 1 : 0;
                if (ImGui::RadioButton("Camera Passable", &cv, 1)) se.camPassablePaintVal = true;
                if (ImGui::RadioButton("Camera Blocked", &cv, 0)) se.camPassablePaintVal = false;
                ImGui::Spacing();
                if (ImGui::Button("Fill Passable", ImVec2(halfW, 0.0f))) { se.camPassablePaintVal = true; se.FillActiveLayer(g_State.renderer3D, false); }
                ImGui::SameLine(0.0f, 6.0f);
                if (ImGui::Button("Fill Blocked", ImVec2(halfW, 0.0f))) { se.camPassablePaintVal = false; se.FillActiveLayer(g_State.renderer3D, false); }
            }
            else if (se.activeLayer == ESurveyLayer::Navigability) {
                ImGui::TextColored(ImVec4(0.95f, 0.82f, 0.45f, 1.0f), "Nav Layer");
                ImGui::SetNextItemWidth(-1.0f);
                char navLayerLbl[48];
                snprintf(navLayerLbl, sizeof(navLayerLbl), se.activeNavLayer == 0 ? "Layer 0 (Ground)" : "Layer %d (Upper Floor)", se.activeNavLayer);
                if (ImGui::BeginCombo("##NavLayerCombo", navLayerLbl)) {
                    for (int nl = 0; nl < egostb::LevData::kMaxNavLayers; ++nl) {
                        char optLbl[48];
                        snprintf(optLbl, sizeof(optLbl), nl == 0 ? "Layer 0 (Ground)" : "Layer %d (Upper Floor)", nl);
                        bool sel = (se.activeNavLayer == nl);
                        if (ImGui::Selectable(optLbl, sel)) {
                            se.activeNavLayer = nl;
                            g_State.renderer3D.SetActiveNavLayer(nl);
                        }
                        if (sel) ImGui::SetItemDefaultFocus();
                    }
                    ImGui::EndCombo();
                }
                if (g_State.renderer3D.activeNavLayer != se.activeNavLayer) {
                    g_State.renderer3D.SetActiveNavLayer(se.activeNavLayer);
                }

                ImGui::Spacing();
                ImGui::TextColored(ImVec4(0.95f, 0.82f, 0.45f, 1.0f), "Direct Paint");
                ImGui::RadioButton("Navigable (Yellow)", &se.navPaintState, 2);
                ImGui::RadioButton("Villager Preferred (Green)", &se.navPaintState, 1);
                ImGui::RadioButton("Partially Navigable (White)", &se.navPaintState, 3);
                ImGui::RadioButton("Blocked / Not Navigable (Red)", &se.navPaintState, 4);

                ImGui::Separator();
                ImGui::TextColored(ImVec4(0.95f, 0.82f, 0.45f, 1.0f), "Navigability Generator");
                ImGui::SliderFloat("Object Padding", &se.navObjectPadding, 0.0f, 2.0f, "%.2f m");
                ImGui::Checkbox("Prune Unreachable (Flood Seed)", &se.navUseSeedFloodFill);
                if (se.navUseSeedFloodFill) {
                    if (se.navPickingSeed) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.24f, 0.65f, 0.38f, 1.0f));
                    if (ImGui::Button(se.navPickingSeed ? "Click Terrain in 3D..." : (se.navHasSeed ? "Move Nav Seed in 3D" : "Pick Nav Seed in 3D"), ImVec2(-1.0f, 0.0f))) {
                        se.navPickingSeed = !se.navPickingSeed;
                    }
                    if (se.navPickingSeed) ImGui::PopStyleColor();
                    if (se.navHasSeed) {
                        ImGui::TextDisabled("Seed: (%.1f, %.1f)", se.navSeedPos.x, se.navSeedPos.z);
                    }
                }
                ImGui::Spacing();
                ImGui::BeginDisabled(!g_State.renderer3D.HasGeometry());
                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.60f, 0.48f, 0.22f, 1.00f));
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.75f, 0.60f, 0.26f, 1.00f));
                ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.05f, 0.05f, 0.05f, 1.0f));
                if (ImGui::Button("Generate Navigability", ImVec2(-1.0f, 0.0f))) {
                    se.GenerateNavigability(g_State.renderer3D);
                }
                ImGui::PopStyleColor(3);
                ImGui::EndDisabled();
                if (!se.navGenStatus.empty()) {
                    ImGui::TextColored(ImVec4(0.55f, 0.92f, 0.62f, 1.0f), "%s", se.navGenStatus.c_str());
                }
            }
            else if (se.activeLayer == ESurveyLayer::VillagerPreferability) {
                int pv = se.prefNavPaintVal ? 1 : 0;
                if (ImGui::RadioButton("Preferred (Roads / Paths)", &pv, 1)) se.prefNavPaintVal = true;
                if (ImGui::RadioButton("Normal (Not Preferred)", &pv, 0)) se.prefNavPaintVal = false;
                ImGui::Spacing();
                if (ImGui::Button("Clear All", ImVec2(-1.0f, 0.0f))) se.FillActiveLayer(g_State.renderer3D, true);
            }
            else if (se.activeLayer == ESurveyLayer::Reflections) {
                int rv = se.reflectionPaintVal ? 1 : 0;
                if (ImGui::RadioButton("Reflection / Shore ON", &rv, 1)) se.reflectionPaintVal = true;
                if (ImGui::RadioButton("Reflection OFF", &rv, 0)) se.reflectionPaintVal = false;
                ImGui::Spacing();
                if (ImGui::Button("Clear All", ImVec2(-1.0f, 0.0f))) se.FillActiveLayer(g_State.renderer3D, true);
            }
            else if (se.activeLayer == ESurveyLayer::MinimapZones) {
                ImGui::SliderInt("Minimap Zone", &se.minimapZoneVal, 1, 12, "Zone %d");
                if (ImGui::Button("Fill Zone", ImVec2(halfW, 0.0f))) se.FillActiveLayer(g_State.renderer3D, false);
                ImGui::SameLine(0.0f, 6.0f);
                if (ImGui::Button("Clear Zones", ImVec2(halfW, 0.0f))) se.FillActiveLayer(g_State.renderer3D, true);

                ImGui::Separator();
                ImGui::TextColored(ImVec4(0.95f, 0.82f, 0.45f, 1.0f), "Minimap Generator");
                ImGui::Checkbox("Include Water", &se.minimapShowWater);
                ImGui::SameLine();
                ImGui::Checkbox("Buildings", &se.minimapShowBuildings);
                ImGui::Checkbox("Paths/Passable", &se.minimapShowPaths);
                ImGui::SameLine();
                ImGui::Checkbox("Zone Tint", &se.minimapShowZones);

                ImGui::BeginDisabled(!g_State.renderer3D.HasGeometry());
                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.60f, 0.48f, 0.22f, 1.00f));
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.75f, 0.60f, 0.26f, 1.00f));
                ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.05f, 0.05f, 0.05f, 1.0f));
                if (ImGui::Button("Generate Minimap", ImVec2(-1.0f, 0.0f))) {
                    se.GenerateMinimap(g_State.renderer3D);
                }
                ImGui::PopStyleColor(3);
                ImGui::EndDisabled();

                if (se.GetMinimapPreviewSRV()) {
                    float prevSide = (std::min)(ImGui::GetContentRegionAvail().x, 240.0f);
                    float aspect = (se.minimapImgH > 0) ? (static_cast<float>(se.minimapImgW) / static_cast<float>(se.minimapImgH)) : 1.0f;
                    ImVec2 imgSz = (aspect >= 1.0f) ? ImVec2(prevSide, prevSide / aspect) : ImVec2(prevSide * aspect, prevSide);
                    ImGui::Image((ImTextureID)se.GetMinimapPreviewSRV(), imgSz, ImVec2(0, 0), ImVec2(1, 1),
                        ImVec4(1, 1, 1, 1), ImVec4(0.85f, 0.70f, 0.30f, 0.75f));
                    if (ImGui::Button("Export Minimap (.png)...", ImVec2(-1.0f, 0.0f))) {
                        std::string savePath = SaveFileDialog("PNG Image (*.png)\0*.png\0All Files\0*.*\0");
                        if (!savePath.empty()) se.ExportMinimapPNG(savePath);
                    }
                }
                if (!se.minimapStatus.empty()) {
                    ImGui::TextColored(ImVec4(0.55f, 0.92f, 0.62f, 1.0f), "%s", se.minimapStatus.c_str());
                }
            }

            // Live overlay legend
            if (!g_State.renderer3D.overlayLegend.empty()) {
                ImGui::Separator();
                ImGui::TextDisabled("Legend:");
                for (size_t li = 0; li < g_State.renderer3D.overlayLegend.size() && li < 10; ++li) {
                    const auto& le = g_State.renderer3D.overlayLegend[li];
                    ImVec2 p = ImGui::GetCursorScreenPos();
                    ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(p.x + 2, p.y + 3), ImVec2(p.x + 12, p.y + 13),
                        IM_COL32(le.r, le.g, le.b, 255), 2.0f);
                    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 16.0f);
                    ImGui::TextUnformatted(le.label.c_str());
                }
            }

            ImGui::Separator();
            ImGui::TextDisabled("Shift+Click: Inverse / Erase");
            ImGui::TextDisabled("Ctrl+Click: Eyedrop | [/]: Brush Size");
        }
        else if (g_State.activeMode == EEditorMode::Thing) {
            auto& te = g_State.thingEditor;
            auto& objs = g_State.renderer3D.GetObjects();
            auto& recs = objs.GetTngRecords();
            auto& things = objs.GetThings();

            if (!g_State.renderer3D.HasGeometry()) {
                ImGui::TextColored(ImVec4(1.0f, 0.78f, 0.32f, 1.0f), "No live map loaded.");
                ImGui::TextWrapped("Load a map or region in World Mode first to edit Things.");
                ImGui::Separator();
            }

            if (ImGui::BeginTabBar("##WE_ThingSubTabs")) {
                if (ImGui::BeginTabItem("Things")) {
                    te.subMode = EThingSubMode::SelectAndPlace;

                    g_State.assets.EnsureGameAssetsLoaded(g_AppConfig.GameRootPath);
                    const auto& allDefs = g_State.assets.objectDefs.GetAllDefs();

                    if (!te.placeDefType.empty()) {
                        ImGui::TextColored(ImVec4(0.95f, 0.82f, 0.45f, 1.0f), "Shift+Click: %s", te.placeDefType.c_str());
                    }

                    std::vector<std::string> cats = { "ALL", "OBJECT", "BUILDING", "CREATURE", "MARKER", "VILLAGE" };
                    ImGui::SetNextItemWidth(-1.0f);
                    if (ImGui::BeginCombo("##PlaceCatCombo", te.placeCategory.c_str())) {
                        for (const auto& c : cats) {
                            if (ImGui::Selectable(c.c_str(), te.placeCategory == c)) te.placeCategory = c;
                        }
                        ImGui::EndCombo();
                    }

                    ImGui::SetNextItemWidth(-1.0f);
                    ImGui::InputTextWithHint("##PlaceDefFlt", "Search definitions...", te.defBrowserFilter, sizeof(te.defBrowserFilter));
                    std::string fLow = detail::ToLowerCopy(te.defBrowserFilter);

                    const auto& secs = g_State.renderer3D.GetQuestSections();
                    ImGui::SetNextItemWidth(-1.0f);
                    if (ImGui::BeginCombo("##PlaceSecCombo", ("Section: " + te.placeSection).c_str())) {
                        if (ImGui::Selectable("NULL", te.placeSection == "NULL")) te.placeSection = "NULL";
                        for (const auto& s : secs) {
                            if (s.name == "NULL") continue;
                            if (ImGui::Selectable(s.name.c_str(), te.placeSection == s.name)) te.placeSection = s.name;
                        }
                        ImGui::EndCombo();
                    }

                    ImGui::Checkbox("Randomise Angles", &te.randomiseAngles);
                    if (!te.randomiseAngles) {
                        float yawW = ImGui::GetContentRegionAvail().x;
                        float numW = 68.0f;
                        ImGui::SetNextItemWidth((std::max)(80.0f, yawW - numW - 42.0f));
                        ImGui::SliderFloat("##PlaceYawSlider", &te.placeYawDeg, 0.0f, 360.0f, "%.0f°");
                        ImGui::SameLine(0.0f, 4.0f);
                        ImGui::SetNextItemWidth(numW);
                        if (ImGui::InputFloat("Yaw", &te.placeYawDeg, 0.0f, 0.0f, "%.1f")) {
                            while (te.placeYawDeg < 0.0f) te.placeYawDeg += 360.0f;
                            while (te.placeYawDeg >= 360.0f) te.placeYawDeg -= 360.0f;
                        }
                    }
                    te.constantHeight = false;
                    ImGui::Checkbox("Magnet Snap (AABB)", &g_State.gizmo.magnetSnap);
                    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Snap dragged Things' bounding box edges flush against nearby Things.");
                    ImGui::Checkbox("Auto-Tilt to Ground", &g_State.gizmo.autoTiltToGround);
                    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Automatically align dragged Thing to terrain slope using its bounding box.");

                    if (ImGui::BeginChild("##WE_DefBrowserList", ImVec2(0.0f, 0.0f), true)) {
                        std::vector<std::string> matches;
                        matches.reserve(256);
                        for (const auto& kv : allDefs) {
                            const auto& d = kv.second;
                            if (d.isTemplate) continue;
                            if (te.placeCategory != "ALL") {
                                if (te.placeCategory == "CREATURE" && !d.isCreature) continue;
                                else if (te.placeCategory == "MARKER" && !d.isEditorMarker && d.defCategory != "MARKER") continue;
                                else if (te.placeCategory != "CREATURE" && te.placeCategory != "MARKER" && d.defCategory != te.placeCategory) continue;
                            }
                            if (!fLow.empty() && detail::ToLowerCopy(d.defName).find(fLow) == std::string::npos) continue;
                            matches.push_back(d.defName);
                        }
                        std::sort(matches.begin(), matches.end());
                        size_t lim = (std::min)(matches.size(), size_t(400));
                        for (size_t mi = 0; mi < lim; ++mi) {
                            bool sel = (te.placeDefType == matches[mi]);
                            if (ImGui::Selectable(matches[mi].c_str(), sel)) {
                                te.placeDefType = matches[mi];
                            }
                            if (ImGui::IsItemHovered()) {
                                if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
                                    te.placeDefType = matches[mi];
                                    OpenThingMeshPreview(matches[mi]);
                                }
                                ImGui::SetTooltip("Double-click to preview mesh");
                            }
                        }
                        if (matches.size() > lim) {
                            ImGui::TextDisabled("... %zu more (type to filter)", matches.size() - lim);
                        }
                    }
                    ImGui::EndChild();
                    ImGui::EndTabItem();
                }

                if (ImGui::BeginTabItem("Scene")) {
                    te.subMode = EThingSubMode::SelectAndPlace;
                    te.EnsureRegisteredQuestsLoaded(g_AppConfig.GameRootPath);
                    auto& sections = g_State.renderer3D.GetQuestSections();

                    // Quest Sections filter under Scene tab (#4, #5)
                    if (!sections.empty() || !te.registeredQuests.empty()) {
                        char secHeader[64];
                        snprintf(secHeader, sizeof(secHeader), "Quest Sections (%zu)###WE_SceneQstSec", sections.size());
                        if (ImGui::CollapsingHeader(secHeader)) {
                            ImGui::SetNextItemWidth(-1.0f);
                            if (ImGui::BeginCombo("##WE_AddQuestSecCombo", "+ Add Quest Section (FinalAlbion.qst)...")) {
                                ImGui::SetNextItemWidth(-1.0f);
                                ImGui::InputTextWithHint("##WE_QstAddFlt", "Search registered quests...", te.questAddFilter, sizeof(te.questAddFilter));
                                std::string qLow = detail::ToLowerCopy(te.questAddFilter);
                                for (const auto& qName : te.registeredQuests) {
                                    if (!qLow.empty() && detail::ToLowerCopy(qName).find(qLow) == std::string::npos) continue;
                                    bool exists = false;
                                    for (const auto& s : sections) if (s.name == qName) { exists = true; break; }
                                    if (exists) ImGui::BeginDisabled(true);
                                    if (ImGui::Selectable(qName.c_str(), exists)) {
                                        objs.EnsureQuestSectionExists(qName);
                                        te.placeSection = qName;
                                    }
                                    if (exists) ImGui::EndDisabled();
                                }
                                ImGui::EndCombo();
                            }

                            float listH = (std::min)(140.0f, static_cast<float>(sections.size()) * 22.0f + 8.0f);
                            if (!sections.empty() && ImGui::BeginChild("##WE_QuestSections", ImVec2(0.0f, listH), true)) {
                                for (size_t si = 0; si < sections.size(); ++si) {
                                    auto& sec = sections[si];
                                    ImGui::PushID(static_cast<int>(si));
                                    uint32_t total = sec.objectCount + sec.creatureCount + sec.markerCount;
                                    const char* displayName = (sec.name == "NULL") ? "NULL (Base Map)" : sec.name.c_str();
                                    char lbl[192];
                                    snprintf(lbl, sizeof(lbl), "%s (%u)", displayName, total);
                                    ImGui::Checkbox(lbl, &sec.enabled);
                                    ImGui::PopID();
                                }
                            }
                            if (!sections.empty()) ImGui::EndChild();
                        }
                        ImGui::Separator();
                    }

                    ImGui::SetNextItemWidth(-1.0f);
                    ImGui::InputTextWithHint("##WE_ThingFilter", "Filter by def, script, category, UID...", g_State.thingListFilter, sizeof(g_State.thingListFilter));
                    {
                        static const char* kSceneCats[] = { "All Types", "Object", "AICreature", "Building", "Marker", "Village", "Holy Site", "Thing" };
                        static const char* kSceneScripts[] = { "All Scripts", "Has ScriptName", "NULL / No Script" };
                        float halfW = (ImGui::GetContentRegionAvail().x - 4.0f) * 0.5f;
                        ImGui::SetNextItemWidth(halfW);
                        ImGui::Combo("##WE_SceneCatFlt", &g_State.sceneCatFilterIdx, kSceneCats, 8);
                        ImGui::SameLine(0.0f, 4.0f);
                        ImGui::SetNextItemWidth(halfW);
                        ImGui::Combo("##WE_SceneScrFlt", &g_State.sceneScriptFilterIdx, kSceneScripts, 3);
                    }
                    std::string fLow = detail::ToLowerCopy(g_State.thingListFilter);

                    if (ImGui::BeginChild("##WE_ThingSceneList", ImVec2(0.0f, 0.0f), true)) {
                        int shown = 0;
                        for (int i = 0; i < static_cast<int>(recs.size()) && shown < 500; ++i) {
                            const auto& r = recs[i];
                            // Filter out Things belonging to disabled quest sections
                            bool secEnabled = true;
                            std::string rSec = r.sectionName.empty() ? "NULL" : r.sectionName;
                            for (const auto& s : sections) {
                                if (s.name == rSec) { secEnabled = s.enabled; break; }
                            }
                            if (!secEnabled) continue;

                            // Category / Type filter (#16)
                            if (g_State.sceneCatFilterIdx > 0) {
                                static const char* kCatMatch[] = { "", "Object", "AICreature", "Building", "Marker", "Village", "Holy Site", "Thing" };
                                if (g_State.sceneCatFilterIdx < 8 && r.category != kCatMatch[g_State.sceneCatFilterIdx]) continue;
                            }
                            // ScriptName presence filter (#16)
                            if (g_State.sceneScriptFilterIdx == 1) {
                                if (r.scriptName.empty() || r.scriptName == "NULL") continue;
                            }
                            else if (g_State.sceneScriptFilterIdx == 2) {
                                if (!r.scriptName.empty() && r.scriptName != "NULL") continue;
                            }

                            if (!fLow.empty()) {
                                bool match = detail::ToLowerCopy(r.defType).find(fLow) != std::string::npos ||
                                             detail::ToLowerCopy(r.scriptName).find(fLow) != std::string::npos ||
                                             detail::ToLowerCopy(r.category).find(fLow) != std::string::npos ||
                                             std::to_string(r.uid).find(fLow) != std::string::npos;
                                if (!match) continue;
                            }
                            ++shown;
                            char lbl[256];
                            if (!r.scriptName.empty() && r.scriptName != "NULL") {
                                snprintf(lbl, sizeof(lbl), "[%s] %s (%s)##th_%d", r.category.c_str(), r.defType.c_str(), r.scriptName.c_str(), i);
                            }
                            else {
                                snprintf(lbl, sizeof(lbl), "[%s] %s##th_%d", r.category.c_str(), r.defType.c_str(), i);
                            }
                            bool sel = (g_State.gizmo.selectedThingIdx == i);
                            if (ImGui::Selectable(lbl, sel)) {
                                g_State.gizmo.selectedThingIdx = i;
                                te.StopAttaching();
                            }
                            if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
                                g_State.gizmo.selectedThingIdx = i;
                                te.StopAttaching();
                                g_State.showRightPanel = true;
                                g_State.suppressViewportPickFrames = 2;
                                if (i < static_cast<int>(things.size())) {
                                    const auto& p = things[i].worldPos;
                                    g_State.renderer3D.FrameBox(p.x - 10, p.y - 4, p.z - 10, p.x + 10, p.y + 8, p.z + 10);
                                }
                            }
                        }
                    }
                    ImGui::EndChild();
                    ImGui::EndTabItem();
                }

                if (ImGui::BeginTabItem("Tracks")) {
                    te.subMode = EThingSubMode::TrackNodes;
                    te.StopAttaching();

                    ImGui::TextColored(ImVec4(0.95f, 0.82f, 0.45f, 1.0f), "Track Nodes Mode");
                    ImGui::RadioButton("Place & Chain Nodes", &te.trackSubTool, 0);
                    ImGui::RadioButton("Link / Unlink Nodes", &te.trackSubTool, 1);
                    ImGui::Separator();

                    ImGui::TextDisabled("Track Name (ScriptName)");
                    ImGui::SetNextItemWidth(-1.0f);
                    ImGui::InputText("##TrackNameInput", te.activeTrackName, sizeof(te.activeTrackName));
                    if (ImGui::Button("Start New Disconnected Chain", ImVec2(-1.0f, 0.0f))) {
                        te.lastTrackNodeIdx = -1;
                        te.linkFirstNodeIdx = -1;
                        te.statusMsg = "Ready to start a new track chain.";
                    }
                    ImGui::Checkbox("Show All Track Splines", &te.showAllTracks);

                    if (g_State.gizmo.selectedThingIdx >= 0 && g_State.gizmo.selectedThingIdx < static_cast<int>(recs.size())) {
                        const auto& selR = recs[g_State.gizmo.selectedThingIdx];
                        if (selR.FindCtc("CTCPreCalculatedNavigationRoute")) {
                            int nodeCnt = 0;
                            float trackLen = te.ComputeConnectedTrackLength(objs, g_State.gizmo.selectedThingIdx, nodeCnt);
                            ImGui::Separator();
                            ImGui::Text("Selected Track: %s", selR.scriptName.c_str());
                            ImGui::Text("Nodes: %d  |  Length: %.2f m", nodeCnt, trackLen);
                            if (ImGui::Button("Continue Chain From Selected", ImVec2(-1.0f, 0.0f))) {
                                te.lastTrackNodeIdx = g_State.gizmo.selectedThingIdx;
                                te.trackSubTool = 0;
                                snprintf(te.activeTrackName, sizeof(te.activeTrackName), "%s", selR.scriptName.c_str());
                            }
                        }
                    }
                    ImGui::EndTabItem();
                }

                if (ImGui::BeginTabItem("Spline")) {
                    te.subMode = EThingSubMode::SplinePlace;
                    ImGui::TextColored(ImVec4(0.95f, 0.82f, 0.45f, 1.0f), "Object Spline Placement");
                    if (te.placeDefType.empty()) {
                        ImGui::TextColored(ImVec4(1.0f, 0.55f, 0.40f, 1.0f), "Select a Definition in the Things tab first.");
                    }
                    else {
                        ImGui::TextWrapped("Object: %s", te.placeDefType.c_str());
                    }
                    {
                        float availW = ImGui::GetContentRegionAvail().x;
                        ImGui::SetNextItemWidth((std::max)(60.0f, availW - 76.0f));
                        ImGui::SliderFloat("##SplSpacingSld", &te.splineSpacing, 0.5f, 25.0f, "Spacing: %.2f m");
                        ImGui::SameLine(0.0f, 4.0f);
                        ImGui::SetNextItemWidth(72.0f);
                        if (ImGui::InputFloat("##SplSpacingInp", &te.splineSpacing, 0.0f, 0.0f, "%.2f")) {
                            te.splineSpacing = std::clamp(te.splineSpacing, 0.1f, 100.0f);
                        }
                    }
                    ImGui::Checkbox("Snap Point Distance", &te.splineSnapDistance);
                    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Lock each new/dragged spline point to exact Spacing distance from the previous point.");
                    ImGui::Checkbox("Auto-Rotate Along Spline", &te.splineAutoRotate);
                    ImGui::SliderFloat("Curvature Angle", &te.splineCurvatureBoost, 0.0f, 2.5f, "%.2fx");
                    if (ImGui::IsItemHovered()) ImGui::SetTooltip("1.0x = chord-aligned for flush fences; >1.0x increases turn angle on sharp curves.");
                    ImGui::SliderFloat("Angle Offset", &te.splineAngleOffsetDeg, -180.0f, 180.0f, "%.0f deg");
                    ImGui::Checkbox("Auto-Tilt to Ground##SplTilt", &te.splineAutoTilt);
                    ImGui::Separator();
                    ImGui::TextDisabled("Waypoints: %d (Click add, Drag move, RClick del)", te.objectSpline.Count());
                    if (te.objectSpline.Count() > 0 && ImGui::CollapsingHeader("Edit Spline Points")) {
                        int delPt = -1;
                        for (int pi = 0; pi < te.objectSpline.Count(); ++pi) {
                            ImGui::PushID(pi + 8100);
                            auto& pt = te.objectSpline.points[pi];
                            ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - 28.0f);
                            float xz[2] = { pt.x, pt.z };
                            char plbl[32];
                            snprintf(plbl, sizeof(plbl), "##SP_%d", pi);
                            if (ImGui::DragFloat2(plbl, xz, 0.1f, -4096.0f, 4096.0f, "%.1f")) {
                                pt.x = xz[0]; pt.z = xz[1];
                                float gh = pt.y;
                                if (g_State.renderer3D.SampleTerrainHeight(pt.x, pt.z, gh)) pt.y = gh;
                            }
                            ImGui::SameLine();
                            if (ImGui::SmallButton("X")) delPt = pi;
                            ImGui::PopID();
                        }
                        if (delPt >= 0) te.objectSpline.points.erase(te.objectSpline.points.begin() + delPt);
                    }
                    ImGui::BeginDisabled(te.objectSpline.Count() < 2 || te.placeDefType.empty());
                    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.60f, 0.48f, 0.22f, 1.00f));
                    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.75f, 0.60f, 0.26f, 1.00f));
                    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.05f, 0.05f, 0.05f, 1.0f));
                    if (ImGui::Button("Place Objects Along Spline", ImVec2(-1.0f, 0.0f))) {
                        te.PlaceObjectsAlongSpline(g_State.renderer3D, g_State.assets.objectDefs);
                    }
                    ImGui::PopStyleColor(3);
                    ImGui::EndDisabled();
                    if (ImGui::Button("Clear Spline##ObjSplClr", ImVec2(-1.0f, 0.0f))) {
                        te.objectSpline.Clear();
                    }
                    ImGui::EndTabItem();
                }
                ImGui::EndTabBar();
            }
        }
        else if (g_State.activeMode == EEditorMode::Lighting) {
            g_State.envSys.LoadFromGameRoot(g_AppConfig.GameRootPath);
            DrawLightingModeLeftPane(g_State.envSys, g_State.assets, g_State.renderer3D, g_State.lightingUI, g_State.timeOfDay);
        }
        else if (g_State.activeMode == EEditorMode::Cutscene) {
            DrawCutsceneModeLeftPane(g_State.cutsceneUI, g_State.cutsceneLib, g_State.cutscenePlayer, g_State.renderer3D, g_State.timeOfDay, g_State.envThemeIdx, g_AppConfig.GameRootPath);
        }
    }
    ImGui::EndChild();
    } // end showLeftPanel

    // Draggable vertical splitter for Left Panel (#4)
    if (g_State.showLeftPanel) {
        ImGui::SameLine(0, 0);
        ImGui::InvisibleButton("##WE_LeftSplit", ImVec2(panelGap, bodyHeight));
        if (ImGui::IsItemHovered() || ImGui::IsItemActive()) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
            ImVec2 rMin = ImGui::GetItemRectMin();
            ImVec2 rMax = ImGui::GetItemRectMax();
            ImGui::GetWindowDrawList()->AddRectFilled(
                ImVec2(rMin.x + 2.0f, rMin.y), ImVec2(rMax.x - 2.0f, rMax.y),
                ImGui::IsItemActive() ? IM_COL32(230, 190, 80, 220) : IM_COL32(210, 175, 75, 110));
        }
        if (ImGui::IsItemActive()) {
            if (isCutsceneSplit) {
                g_State.cutsceneLeftWidth = std::clamp(g_State.cutsceneLeftWidth + ImGui::GetIO().MouseDelta.x, 320.0f, (std::max)(360.0f, avail.x * 0.65f));
            }
            else {
                g_State.leftPanelWidth = std::clamp(g_State.leftPanelWidth + ImGui::GetIO().MouseDelta.x, 200.0f, 520.0f);
            }
        }
        if (ImGui::IsItemDeactivatedAfterEdit()) {
            g_AppConfig.WorldEditorLeftPanelWidth = g_State.leftPanelWidth;
            SaveConfig();
        }
        ImGui::SameLine(0, 0);
    }

    // --- CENTER VIEWPORT (2D World Map OR 3D Landscape) ---
    ImVec2 cursorWorldPos(0, 0);
    bool cursorInCanvas = false;

    auto drawBottomRightStatus = [&](ImDrawList* dl, ImVec2 cPos, ImVec2 cSize, int hoverMapIdx) {
        std::string statusText;
        if (hoverMapIdx >= 0 && hoverMapIdx < static_cast<int>(g_State.world.maps.size())) {
            const auto& hm = g_State.world.maps[hoverMapIdx];
            statusText = hm.shortName;
            if (hm.regionIndex >= 0 && hm.regionIndex < static_cast<int>(g_State.world.regions.size())) {
                const auto& hr = g_State.world.regions[hm.regionIndex];
                statusText += "  (" + (hr.name.empty() ? ("Region #" + std::to_string(hr.id)) : hr.name) + ")";
            }
        }
        else if (g_State.selectedRegionIdx >= 0 && g_State.selectedRegionIdx < static_cast<int>(g_State.world.regions.size())) {
            const auto& sr = g_State.world.regions[g_State.selectedRegionIdx];
            statusText = "Region: " + (sr.name.empty() ? ("Region #" + std::to_string(sr.id)) : sr.name);
        }
        else if (g_State.world.loaded && !g_State.world.filePath.empty()) {
            statusText = fs::path(g_State.world.filePath).stem().string();
        }
        if (statusText.empty()) return;

        ImVec2 ts = ImGui::CalcTextSize(statusText.c_str());
        ImVec2 bMax(cPos.x + cSize.x - 10.0f, cPos.y + cSize.y - 10.0f);
        ImVec2 bMin(bMax.x - ts.x - 16.0f, bMax.y - ts.y - 8.0f);
        dl->AddRectFilled(bMin, bMax, IM_COL32(16, 18, 24, 210), 5.0f);
        dl->AddRect(bMin, bMax, IM_COL32(215, 175, 75, 155), 5.0f, 0, 1.0f);
        dl->AddText(ImVec2(bMin.x + 8.0f, bMin.y + 4.0f), IM_COL32(242, 210, 120, 255), statusText.c_str());
    };

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(4, 4));
    if (ImGui::BeginChild("##WE_Canvas", ImVec2(centerWidth, bodyHeight), true,
            ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
        ImVec2 canvasPos = ImGui::GetCursorScreenPos();
        ImVec2 canvasSize = ImGui::GetContentRegionAvail();
        if (canvasSize.x < 16.0f) canvasSize.x = 16.0f;
        if (canvasSize.y < 16.0f) canvasSize.y = 16.0f;
        lastCanvasSize = canvasSize;

        if (g_State.stbCompiling.load()) {
            // Suspend 2D/3D viewport rendering while STB recompiles so CPU/GPU are fully dedicated
            // to the multithreaded compiler; automatically reopens as soon as compilation finishes.
            ImDrawList* dl = ImGui::GetWindowDrawList();
            dl->PushClipRect(canvasPos, ImVec2(canvasPos.x + canvasSize.x, canvasPos.y + canvasSize.y), true);
            dl->AddRectFilled(canvasPos, ImVec2(canvasPos.x + canvasSize.x, canvasPos.y + canvasSize.y), IM_COL32(15, 16, 21, 255), 4.0f);
            dl->PopClipRect();
            g_State.was3DViewportHovered = false;
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
        else if (g_State.viewMode == EViewMode::World2D) {
            if (g_State.needsFit && g_State.world.loaded && !g_State.world.maps.empty()) {
                FitCameraToBounds(g_State.world.minX, g_State.world.minY, g_State.world.maxX, g_State.world.maxY, canvasSize);
            }

            ImDrawList* dl = ImGui::GetWindowDrawList();
            dl->PushClipRect(canvasPos, ImVec2(canvasPos.x + canvasSize.x, canvasPos.y + canvasSize.y), true);
            dl->AddRectFilled(canvasPos, ImVec2(canvasPos.x + canvasSize.x, canvasPos.y + canvasSize.y), IM_COL32(15, 16, 21, 255), 4.0f);

            ImGui::InvisibleButton("##WE_CanvasInteract", canvasSize,
                ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle);
            bool isHovered = ImGui::IsItemHovered();
            ImGuiIO& io = ImGui::GetIO();

            auto worldToScreen = [&](float wx, float wy) -> ImVec2 {
                float sx = canvasPos.x + canvasSize.x * 0.5f + (wx - g_State.camX) * g_State.zoom;
                float sy = canvasPos.y + canvasSize.y * 0.5f - (wy - g_State.camY) * g_State.zoom;
                return ImVec2(sx, sy);
            };
            auto screenToWorld = [&](ImVec2 sp) -> ImVec2 {
                float wx = g_State.camX + (sp.x - (canvasPos.x + canvasSize.x * 0.5f)) / g_State.zoom;
                float wy = g_State.camY - (sp.y - (canvasPos.y + canvasSize.y * 0.5f)) / g_State.zoom;
                return ImVec2(wx, wy);
            };

            if (!io.WantTextInput) {
                // Arrow key panning in 2D World Map mode (#1)
                float panSpeedPx = (io.KeyShift ? 950.0f : 420.0f) * io.DeltaTime;
                float panWorld = panSpeedPx / (std::max)(g_State.zoom, 0.01f);
                if (ImGui::IsKeyDown(ImGuiKey_LeftArrow))  g_State.camX -= panWorld;
                if (ImGui::IsKeyDown(ImGuiKey_RightArrow)) g_State.camX += panWorld;
                if (ImGui::IsKeyDown(ImGuiKey_UpArrow))    g_State.camY += panWorld;
                if (ImGui::IsKeyDown(ImGuiKey_DownArrow))  g_State.camY -= panWorld;
            }

            if (isHovered) {
                cursorInCanvas = true;
                cursorWorldPos = screenToWorld(io.MousePos);

                if (io.MouseWheel != 0.0f) {
                    ImVec2 before = screenToWorld(io.MousePos);
                    float factor = std::pow(1.18f, io.MouseWheel);
                    g_State.zoom = std::clamp(g_State.zoom * factor, 0.01f, 8.0f);
                    ImVec2 after = screenToWorld(io.MousePos);
                    g_State.camX += (before.x - after.x);
                    g_State.camY += (before.y - after.y);
                }

                if (ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
                    g_State.rmbDownPos = io.MousePos;
                    if (g_State.map2DTool != EMap2DTool::None) {
                        g_State.map2DTool = EMap2DTool::None;
                        g_State.map2DToolTargetIdx = -1;
                    }
                }
                if (ImGui::IsMouseDragging(ImGuiMouseButton_Middle) || ImGui::IsMouseDragging(ImGuiMouseButton_Right, 4.0f)) {
                    g_State.camX -= io.MouseDelta.x / g_State.zoom;
                    g_State.camY += io.MouseDelta.y / g_State.zoom;
                }
            }

            if (!g_State.world.loaded) {
                const char* msg = g_State.lastError.empty()
                    ? "No .wld file loaded. Use File -> Open World (.wld) to load FinalAlbion.wld."
                    : g_State.lastError.c_str();
                ImVec2 ts = ImGui::CalcTextSize(msg);
                dl->AddText(ImVec2(canvasPos.x + (canvasSize.x - ts.x) * 0.5f, canvasPos.y + (canvasSize.y - ts.y) * 0.5f),
                    IM_COL32(205, 195, 170, 255), msg);
            }
            else {
                {
                    ImVec2 wA = worldToScreen(0.0f, static_cast<float>(kWorldMapSize));
                    ImVec2 wB = worldToScreen(static_cast<float>(kWorldMapSize), 0.0f);
                    dl->AddRectFilled(wA, wB, IM_COL32(22, 23, 30, 255));

                    if (g_State.showGrid) {
                        int step = kMapGranularity;
                        while (step * g_State.zoom < 7.0f) step *= 2;
                        ImVec2 wTL = screenToWorld(canvasPos);
                        ImVec2 wBR = screenToWorld(ImVec2(canvasPos.x + canvasSize.x, canvasPos.y + canvasSize.y));
                        int gx0 = (std::max)(0, static_cast<int>(std::floor(wTL.x / step)) * step);
                        int gx1 = (std::min)(kWorldMapSize, static_cast<int>(std::ceil(wBR.x / step)) * step);
                        int gy0 = (std::max)(0, static_cast<int>(std::floor(wBR.y / step)) * step);
                        int gy1 = (std::min)(kWorldMapSize, static_cast<int>(std::ceil(wTL.y / step)) * step);

                        for (int gx = gx0; gx <= gx1; gx += step) {
                            ImVec2 p0 = worldToScreen(static_cast<float>(gx), static_cast<float>(gy0));
                            ImVec2 p1 = worldToScreen(static_cast<float>(gx), static_cast<float>(gy1));
                            bool major = (gx % g_State.gridStep) == 0;
                            dl->AddLine(p0, p1, major ? IM_COL32(150, 70, 70, 120) : IM_COL32(110, 50, 50, 60), 1.0f);
                        }
                        for (int gy = gy0; gy <= gy1; gy += step) {
                            ImVec2 p0 = worldToScreen(static_cast<float>(gx0), static_cast<float>(gy));
                            ImVec2 p1 = worldToScreen(static_cast<float>(gx1), static_cast<float>(gy));
                            bool major = (gy % g_State.gridStep) == 0;
                            dl->AddLine(p0, p1, major ? IM_COL32(150, 70, 70, 120) : IM_COL32(110, 50, 50, 60), 1.0f);
                        }
                    }
                    dl->AddRect(wA, wB, IM_COL32(215, 175, 75, 200), 0.0f, 0, 2.0f);
                }

                g_State.hoveredMapIdx = -1;
                auto snapGrid = [](float v) -> int {
                    int s = static_cast<int>(std::round(v / static_cast<float>(kMapGranularity))) * kMapGranularity;
                    return std::clamp(s, 0, kWorldMapSize);
                };

                // Rule #6: Edge-drag resizing ONLY when Resize/Transform mode is explicitly enabled!
                int hoverEdgeMapIdx = -1;
                int hoverEdgeMask = 0; // bit 0=W, 1=E, 2=S, 3=N
                if (isHovered && !g_State.isDraggingNewMap && g_State.resizingEdgeMapIdx < 0 &&
                    g_State.map2DTool == EMap2DTool::ResizeMap) {
                    int candIdx = g_State.map2DToolTargetIdx;
                    if (candIdx >= 0 && candIdx < static_cast<int>(g_State.world.maps.size())) {
                        const auto& cm = g_State.world.maps[candIdx];
                        ImVec2 eTL = worldToScreen(static_cast<float>(cm.mapX), static_cast<float>(cm.mapY + cm.sizeY));
                        ImVec2 eBR = worldToScreen(static_cast<float>(cm.mapX + cm.sizeX), static_cast<float>(cm.mapY));
                        constexpr float kGrabPx = 7.0f;
                        bool inY = (io.MousePos.y >= eTL.y - kGrabPx && io.MousePos.y <= eBR.y + kGrabPx);
                        bool inX = (io.MousePos.x >= eTL.x - kGrabPx && io.MousePos.x <= eBR.x + kGrabPx);
                        int mask = 0;
                        if (inY && std::fabs(io.MousePos.x - eTL.x) <= kGrabPx) mask |= 1; // West
                        if (inY && std::fabs(io.MousePos.x - eBR.x) <= kGrabPx) mask |= 2; // East
                        if (inX && std::fabs(io.MousePos.y - eBR.y) <= kGrabPx) mask |= 4; // South
                        if (inX && std::fabs(io.MousePos.y - eTL.y) <= kGrabPx) mask |= 8; // North
                        if (mask != 0) {
                            hoverEdgeMapIdx = candIdx;
                            hoverEdgeMask = mask;
                            bool hasH = (mask & 3) != 0;
                            bool hasV = (mask & 12) != 0;
                            if (hasH && hasV) {
                                bool nwse = ((mask & 1) && (mask & 8)) || ((mask & 2) && (mask & 4));
                                ImGui::SetMouseCursor(nwse ? ImGuiMouseCursor_ResizeNWSE : ImGuiMouseCursor_ResizeNESW);
                            }
                            else if (hasH) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
                            else if (hasV) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNS);
                        }
                    }
                }

                if (!io.WantTextInput) {
                // Arrow key panning in 2D World Map mode (#1)
                float panSpeedPx = (io.KeyShift ? 950.0f : 420.0f) * io.DeltaTime;
                float panWorld = panSpeedPx / (std::max)(g_State.zoom, 0.01f);
                if (ImGui::IsKeyDown(ImGuiKey_LeftArrow))  g_State.camX -= panWorld;
                if (ImGui::IsKeyDown(ImGuiKey_RightArrow)) g_State.camX += panWorld;
                if (ImGui::IsKeyDown(ImGuiKey_UpArrow))    g_State.camY += panWorld;
                if (ImGui::IsKeyDown(ImGuiKey_DownArrow))  g_State.camY -= panWorld;
            }

            if (isHovered) {
                    for (int i = static_cast<int>(g_State.world.maps.size()) - 1; i >= 0; --i) {
                        if (g_State.map2DTool == EMap2DTool::MoveMap) {
                            if (g_State.selectedMapIndices.size() > 1 && g_State.selectedMapIndices.count(i)) continue;
                            if (i == g_State.map2DToolTargetIdx) continue;
                        }
                        const auto& m = g_State.world.maps[i];
                        if (cursorWorldPos.x >= m.mapX && cursorWorldPos.x <= m.mapX + m.sizeX &&
                            cursorWorldPos.y >= m.mapY && cursorWorldPos.y <= m.mapY + m.sizeY) {
                            g_State.hoveredMapIdx = i;
                            break;
                        }
                    }

                    if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
                        if ((g_State.map2DTool == EMap2DTool::PickRegionContains || g_State.map2DTool == EMap2DTool::PickRegionSees) &&
                            g_State.selectedRegionIdx >= 0 &&
                            g_State.selectedRegionIdx < static_cast<int>(g_State.world.regions.size())) {
                            if (g_State.hoveredMapIdx >= 0) {
                                if (g_State.map2DTool == EMap2DTool::PickRegionContains) {
                                    AddMapToRegionContains(g_State.selectedRegionIdx, g_State.hoveredMapIdx);
                                }
                                else {
                                    AddMapToRegionSees(g_State.selectedRegionIdx, g_State.hoveredMapIdx);
                                }
                            }
                        }
                        else if (hoverEdgeMapIdx >= 0 && hoverEdgeMask != 0) {
                            const auto& rm = g_State.world.maps[hoverEdgeMapIdx];
                            g_State.resizingEdgeMapIdx = hoverEdgeMapIdx;
                            g_State.resizingEdgeMask = hoverEdgeMask;
                            g_State.resizePreviewX0 = rm.mapX;
                            g_State.resizePreviewY0 = rm.mapY;
                            g_State.resizePreviewX1 = rm.mapX + rm.sizeX;
                            g_State.resizePreviewY1 = rm.mapY + rm.sizeY;
                        }
                        else if ((g_State.map2DTool == EMap2DTool::MoveMap || g_State.map2DTool == EMap2DTool::DuplicateMap) &&
                                 g_State.map2DToolTargetIdx >= 0 &&
                                 g_State.map2DToolTargetIdx < static_cast<int>(g_State.world.maps.size())) {
                            auto batchList = GetSelectedMapList();
                            if (g_State.map2DTool == EMap2DTool::MoveMap && batchList.size() > 1 &&
                                g_State.selectedMapIndices.count(g_State.map2DToolTargetIdx)) {
                                const auto& tm = g_State.world.maps[g_State.map2DToolTargetIdx];
                                int placeX = snapGrid(cursorWorldPos.x - tm.sizeX * 0.5f);
                                int placeY = snapGrid(cursorWorldPos.y - tm.sizeY * 0.5f);
                                int dx = placeX - tm.mapX;
                                int dy = placeY - tm.mapY;
                                if (MoveMapsBatchInWorld(batchList, dx, dy)) {
                                    g_State.map2DTool = EMap2DTool::None;
                                    g_State.map2DToolTargetIdx = -1;
                                }
                            }
                            else {
                                const auto& tm = g_State.world.maps[g_State.map2DToolTargetIdx];
                                int placeX = std::clamp(snapGrid(cursorWorldPos.x - tm.sizeX * 0.5f), 0, kWorldMapSize - tm.sizeX);
                                int placeY = std::clamp(snapGrid(cursorWorldPos.y - tm.sizeY * 0.5f), 0, kWorldMapSize - tm.sizeY);
                                int ignoreIdx = (g_State.map2DTool == EMap2DTool::MoveMap) ? g_State.map2DToolTargetIdx : -1;
                                if (!DoesBoxOverlapExistingMap(placeX, placeY, placeX + tm.sizeX, placeY + tm.sizeY, ignoreIdx)) {
                                    if (g_State.map2DTool == EMap2DTool::MoveMap) {
                                        MoveMapInWorld(g_State.map2DToolTargetIdx, placeX, placeY);
                                        g_State.map2DTool = EMap2DTool::None;
                                        g_State.map2DToolTargetIdx = -1;
                                    }
                                    else if (g_State.map2DTool == EMap2DTool::DuplicateMap) {
                                        std::string savePath = SaveFileDialog("Fable Level Files (*.lev)\0*.lev\0All Files\0*.*\0");
                                        if (!savePath.empty()) {
                                            std::string err;
                                            if (!DuplicateMapAtPos(g_State.map2DToolTargetIdx, placeX, placeY, savePath, err)) {
                                                g_State.lastError = err;
                                            }
                                            else {
                                                g_State.lastError.clear();
                                            }
                                        }
                                        g_State.map2DTool = EMap2DTool::None;
                                        g_State.map2DToolTargetIdx = -1;
                                    }
                                }
                            }
                        }
                        else if (g_State.hoveredMapIdx >= 0) {
                            if (io.KeyCtrl) {
                                // Toggle map in multi-selection
                                if (g_State.selectedMapIndices.empty() && g_State.selectedMapIdx >= 0) {
                                    g_State.selectedMapIndices.insert(g_State.selectedMapIdx);
                                }
                                if (g_State.selectedMapIndices.count(g_State.hoveredMapIdx)) {
                                    g_State.selectedMapIndices.erase(g_State.hoveredMapIdx);
                                    g_State.selectedMapIdx = g_State.selectedMapIndices.empty() ? -1 : *g_State.selectedMapIndices.begin();
                                }
                                else {
                                    g_State.selectedMapIndices.insert(g_State.hoveredMapIdx);
                                    g_State.selectedMapIdx = g_State.hoveredMapIdx;
                                }
                                g_State.selectedRegionIdx = -1;
                                g_State.inspectorMode = (g_State.selectedMapIdx >= 0)
                                    ? WorldEditorState::EInspectorMode::Map
                                    : WorldEditorState::EInspectorMode::None;
                            }
                            else if (io.KeyShift) {
                                // Add map to multi-selection
                                if (g_State.selectedMapIndices.empty() && g_State.selectedMapIdx >= 0) {
                                    g_State.selectedMapIndices.insert(g_State.selectedMapIdx);
                                }
                                g_State.selectedMapIndices.insert(g_State.hoveredMapIdx);
                                g_State.selectedMapIdx = g_State.hoveredMapIdx;
                                g_State.selectedRegionIdx = -1;
                                g_State.inspectorMode = WorldEditorState::EInspectorMode::Map;
                            }
                            else {
                                // Single click selects just this map
                                g_State.selectedMapIndices.clear();
                                g_State.selectedMapIndices.insert(g_State.hoveredMapIdx);
                                g_State.selectedMapIdx = g_State.hoveredMapIdx;
                                g_State.selectedRegionIdx = -1;
                                g_State.inspectorMode = WorldEditorState::EInspectorMode::Map;
                                if (g_State.map2DTool == EMap2DTool::ResizeMap && g_State.map2DToolTargetIdx != g_State.hoveredMapIdx) {
                                    g_State.map2DTool = EMap2DTool::None;
                                    g_State.map2DToolTargetIdx = -1;
                                }
                                if (g_State.activeMode == EEditorMode::World && g_State.map2DTool == EMap2DTool::None &&
                                    ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
                                    LoadMapOrParentRegion(g_State.hoveredMapIdx, true, false, false);
                                }
                            }
                        }
                        else if (io.KeyShift) {
                            // Shift+Drag on empty space starts marquee multi-map selection box
                            g_State.map2DTool = EMap2DTool::None;
                            g_State.map2DToolTargetIdx = -1;
                            g_State.isBoxSelectingMaps = true;
                            g_State.boxSelectStartScreen = io.MousePos;
                            g_State.boxSelectEndScreen = io.MousePos;
                        }
                        else if (cursorWorldPos.x >= 0.0f && cursorWorldPos.x <= kWorldMapSize &&
                                 cursorWorldPos.y >= 0.0f && cursorWorldPos.y <= kWorldMapSize) {
                            // Direct drag-and-drop on empty space in 2D creates a new map (no button needed!)
                            g_State.map2DTool = EMap2DTool::None;
                            g_State.map2DToolTargetIdx = -1;
                            ClearMultiMapSelection();
                            g_State.selectedRegionIdx = -1;
                            g_State.inspectorMode = WorldEditorState::EInspectorMode::None;
                            g_State.isDraggingNewMap = true;
                            g_State.dragStartX = snapGrid(cursorWorldPos.x);
                            g_State.dragStartY = snapGrid(cursorWorldPos.y);
                            g_State.dragEndX = g_State.dragStartX;
                            g_State.dragEndY = g_State.dragStartY;
                        }
                    }

                    // Rule #5: clean right-click on a map square opens Move / Duplicate / Delete / Resize / Load popup
                    if (g_State.map2DTool == EMap2DTool::None && g_State.resizingEdgeMapIdx < 0 &&
                        ImGui::IsMouseReleased(ImGuiMouseButton_Right) && g_State.hoveredMapIdx >= 0) {
                        float dx = io.MousePos.x - g_State.rmbDownPos.x;
                        float dy = io.MousePos.y - g_State.rmbDownPos.y;
                        if (dx * dx + dy * dy < 16.0f) {
                            // Preserve multi-selection when right-clicking a map that's already in it!
                            if (!(g_State.selectedMapIndices.size() > 1 && g_State.selectedMapIndices.count(g_State.hoveredMapIdx))) {
                                g_State.selectedMapIndices.clear();
                                g_State.selectedMapIndices.insert(g_State.hoveredMapIdx);
                                g_State.selectedMapIdx = g_State.hoveredMapIdx;
                            }
                            g_State.selectedRegionIdx = -1;
                            g_State.inspectorMode = WorldEditorState::EInspectorMode::Map;
                            g_State.contextMenuMapIdx = g_State.hoveredMapIdx;
                            g_State.open2DMapContextMenu = true;
                        }
                    }
                }

                // Active edge-drag resize update & commit (#3)
                if (g_State.resizingEdgeMapIdx >= 0 && g_State.resizingEdgeMapIdx < static_cast<int>(g_State.world.maps.size())) {
                    int rIdx = g_State.resizingEdgeMapIdx;
                    const auto& rm = g_State.world.maps[rIdx];
                    if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
                        ImVec2 curW = screenToWorld(io.MousePos);
                        int sx = snapGrid(curW.x);
                        int sy = snapGrid(curW.y);
                        if (g_State.resizingEdgeMask & 1) { // West edge
                            g_State.resizePreviewX0 = std::clamp(sx, (std::max)(0, g_State.resizePreviewX1 - kMaxMapSize), g_State.resizePreviewX1 - kMapGranularity);
                        }
                        if (g_State.resizingEdgeMask & 2) { // East edge
                            g_State.resizePreviewX1 = std::clamp(sx, g_State.resizePreviewX0 + kMapGranularity, (std::min)(kWorldMapSize, g_State.resizePreviewX0 + kMaxMapSize));
                        }
                        if (g_State.resizingEdgeMask & 4) { // South edge
                            g_State.resizePreviewY0 = std::clamp(sy, (std::max)(0, g_State.resizePreviewY1 - kMaxMapSize), g_State.resizePreviewY1 - kMapGranularity);
                        }
                        if (g_State.resizingEdgeMask & 8) { // North edge
                            g_State.resizePreviewY1 = std::clamp(sy, g_State.resizePreviewY0 + kMapGranularity, (std::min)(kWorldMapSize, g_State.resizePreviewY0 + kMaxMapSize));
                        }
                    }
                    else {
                        int x0 = g_State.resizePreviewX0;
                        int y0 = g_State.resizePreviewY0;
                        int x1 = g_State.resizePreviewX1;
                        int y1 = g_State.resizePreviewY1;
                        g_State.resizingEdgeMapIdx = -1;
                        g_State.resizingEdgeMask = 0;
                        if (x0 != rm.mapX || y0 != rm.mapY || (x1 - x0) != rm.sizeX || (y1 - y0) != rm.sizeY) {
                            std::string err;
                            if (!ResizeMapBoundsInWorld(rIdx, x0, y0, x1, y1, err)) {
                                g_State.lastError = err;
                            }
                            else {
                                g_State.lastError.clear();
                                if (g_State.map2DTool == EMap2DTool::ResizeMap) {
                                    g_State.map2DTool = EMap2DTool::None;
                                    g_State.map2DToolTargetIdx = -1;
                                }
                            }
                        }
                    }
                }

                if (g_State.isBoxSelectingMaps) {
                    if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
                        g_State.boxSelectEndScreen = io.MousePos;
                    }
                    else {
                        g_State.isBoxSelectingMaps = false;
                        ImVec2 wA = screenToWorld(g_State.boxSelectStartScreen);
                        ImVec2 wB = screenToWorld(g_State.boxSelectEndScreen);
                        float bx0 = (std::min)(wA.x, wB.x), bx1 = (std::max)(wA.x, wB.x);
                        float by0 = (std::min)(wA.y, wB.y), by1 = (std::max)(wA.y, wB.y);
                        if (!io.KeyCtrl) g_State.selectedMapIndices.clear();
                        int lastAdded = -1;
                        for (int i = 0; i < static_cast<int>(g_State.world.maps.size()); ++i) {
                            const auto& m = g_State.world.maps[i];
                            if (m.mapX < bx1 && (m.mapX + m.sizeX) > bx0 &&
                                m.mapY < by1 && (m.mapY + m.sizeY) > by0) {
                                g_State.selectedMapIndices.insert(i);
                                lastAdded = i;
                            }
                        }
                        if (lastAdded >= 0) {
                            g_State.selectedMapIdx = lastAdded;
                            g_State.selectedRegionIdx = -1;
                            g_State.inspectorMode = WorldEditorState::EInspectorMode::Map;
                        }
                        else if (g_State.selectedMapIndices.empty()) {
                            g_State.selectedMapIdx = -1;
                            g_State.inspectorMode = WorldEditorState::EInspectorMode::None;
                        }
                    }
                }

                if (g_State.isDraggingNewMap) {
                    if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
                        ImVec2 curW = screenToWorld(io.MousePos);
                        g_State.dragEndX = snapGrid(curW.x);
                        g_State.dragEndY = snapGrid(curW.y);
                    }
                    else {
                        g_State.isDraggingNewMap = false;
                        int x0 = (std::min)(g_State.dragStartX, g_State.dragEndX);
                        int y0 = (std::min)(g_State.dragStartY, g_State.dragEndY);
                        int x1 = (std::max)(g_State.dragStartX, g_State.dragEndX);
                        int y1 = (std::max)(g_State.dragStartY, g_State.dragEndY);
                        int w = x1 - x0;
                        int h = y1 - y0;
                        bool valid = (w >= kMapGranularity && h >= kMapGranularity &&
                                      w <= kMaxMapSize && h <= kMaxMapSize &&
                                      x0 >= 0 && y0 >= 0 && x1 <= kWorldMapSize && y1 <= kWorldMapSize &&
                                      !DoesBoxOverlapExistingMap(x0, y0, x1, y1));
                        if (valid) {
                            std::string savePath = SaveFileDialog("Fable Level Files (*.lev)\0*.lev\0All Files\0*.*\0");
                            if (!savePath.empty()) {
                                std::string err;
                                if (!CreateNewMapInWorld(x0, y0, w, h, savePath, err)) {
                                    g_State.lastError = err;
                                }
                                else {
                                    g_State.lastError.clear();
                                }
                            }
                        }
                    }
                }

                // Precompute selected region's Contains & SeesMap sets for distinct color highlighting (no connecting arrows!)
                std::unordered_set<int> selContainsSet, selSeesSet;
                if (g_State.showRegionOutlines && g_State.selectedRegionIdx >= 0 &&
                    g_State.selectedRegionIdx < static_cast<int>(g_State.world.regions.size())) {
                    const auto& sr = g_State.world.regions[g_State.selectedRegionIdx];
                    for (int idx : sr.containsMapIndices) selContainsSet.insert(idx);
                    for (int idx : sr.seesMapIndices) selSeesSet.insert(idx);
                }

                int reliefBuiltThisFrame = 0;
                for (int i = 0; i < static_cast<int>(g_State.world.maps.size()); ++i) {
                    // Rule #2: Hide original map square(s) while moving (only ghost follows cursor)
                    if (g_State.map2DTool == EMap2DTool::MoveMap) {
                        if (g_State.selectedMapIndices.size() > 1 && g_State.selectedMapIndices.count(i)) continue;
                        if (i == g_State.map2DToolTargetIdx) continue;
                    }
                    // Also hide original square while actively dragging its resize edge
                    if (g_State.resizingEdgeMapIdx == i) continue;
                    const auto& m = g_State.world.maps[i];
                    ImVec2 pTL = worldToScreen(static_cast<float>(m.mapX), static_cast<float>(m.mapY + m.sizeY));
                    ImVec2 pBR = worldToScreen(static_cast<float>(m.mapX + m.sizeX), static_cast<float>(m.mapY));

                    if (pBR.x < canvasPos.x || pTL.x > canvasPos.x + canvasSize.x ||
                        pBR.y < canvasPos.y || pTL.y > canvasPos.y + canvasSize.y)
                        continue;

                    bool isSelectedMap = IsMapInSelection(i);
                    bool isHoveredMap = (i == g_State.hoveredMapIdx);
                    bool isLoadedMap = (g_State.loadedEditMapSet.count(i) > 0);
                    bool isContains = (selContainsSet.count(i) > 0);
                    bool isSees = (!isContains && selSeesSet.count(i) > 0);

                    bool drewRelief = false;
                    if (g_State.colorMode == 1 && m.levExistsOnDisk) {
                        ID3D11ShaderResourceView* reliefSRV = nullptr;
                        if (g_State.assets.Has2DReliefCached(m.resolvedLevPath)) {
                            reliefSRV = g_State.assets.GetOrCreate2DReliefSRV(m.resolvedLevPath);
                        }
                        else if (reliefBuiltThisFrame < 4) {
                            reliefBuiltThisFrame++;
                            reliefSRV = g_State.assets.GetOrCreate2DReliefSRV(m.resolvedLevPath);
                        }
                        if (reliefSRV) {
                            dl->AddImage((ImTextureID)reliefSRV, pTL, pBR);
                            drewRelief = true;
                        }
                        else {
                            dl->AddRectFilled(pTL, pBR, IM_COL32(32, 36, 46, 175));
                            drewRelief = true;
                        }
                    }

                    if (!drewRelief) {
                        // Rules #2, #5, #7: Strict 2-color vanilla proximity coloring + distinct color for loaded maps
                        ImU32 fillCol = 0;
                        if (isLoadedMap) {
                            fillCol = IM_COL32(46, 185, 102, 200); // Distinct Emerald Green for loaded/locked maps
                        }
                        else if (m.loadedOnPlayerProximity) {
                            fillCol = IM_COL32(185, 55, 175, 165); // Vanilla LoadedOnPlayerProximity TRUE
                        }
                        else {
                            fillCol = IM_COL32(215, 190, 50, 165); // Vanilla LoadedOnPlayerProximity FALSE
                        }
                        dl->AddRectFilled(pTL, pBR, fillCol);
                    }
                    else if (isLoadedMap) {
                        dl->AddRectFilled(pTL, pBR, IM_COL32(46, 205, 110, 75));
                    }

                    // Region selection highlight overlays: Gold for Contains, Cyan for SeesMap
                    if (isContains) {
                        dl->AddRectFilled(pTL, pBR, IM_COL32(242, 193, 78, 75));
                    }
                    else if (isSees) {
                        dl->AddRectFilled(pTL, pBR, IM_COL32(55, 205, 245, 80));
                    }

                    if (isLoadedMap) {
                        dl->AddRect(ImVec2(pTL.x + 2.0f, pTL.y + 2.0f), ImVec2(pBR.x - 2.0f, pBR.y - 2.0f),
                            IM_COL32(115, 255, 160, 245), 0.0f, 0, 2.0f);
                    }

                    ImU32 borderCol = IM_COL32(220, 225, 240, 95);
                    float borderThick = 1.0f;
                    if (isSelectedMap) {
                        borderCol = IM_COL32(255, 220, 90, 255);
                        borderThick = 2.6f;
                    }
                    else if (isHoveredMap) {
                        borderCol = IM_COL32(255, 255, 255, 235);
                        borderThick = 2.0f;
                    }
                    else if (isContains) {
                        borderCol = IM_COL32(245, 198, 75, 245);
                        borderThick = 2.2f;
                    }
                    else if (isSees) {
                        borderCol = IM_COL32(65, 215, 255, 235);
                        borderThick = 2.0f;
                    }
                    dl->AddRect(pTL, pBR, borderCol, 0.0f, 0, borderThick);

                    if (g_State.showLabels && (pBR.x - pTL.x) > 42.0f && (pBR.y - pTL.y) > 16.0f) {
                        ImVec2 ts = ImGui::CalcTextSize(m.shortName.c_str());
                        float tx = pTL.x + ((pBR.x - pTL.x) - ts.x) * 0.5f;
                        float ty = pTL.y + ((pBR.y - pTL.y) - ts.y) * 0.5f;
                        if (ts.x <= (pBR.x - pTL.x) - 4.0f) {
                            dl->AddText(ImVec2(tx + 1, ty + 1), IM_COL32(0, 0, 0, 210), m.shortName.c_str());
                            dl->AddText(ImVec2(tx, ty), isLoadedMap ? IM_COL32(140, 255, 175, 255) : IM_COL32(245, 248, 255, 235), m.shortName.c_str());
                        }
                    }
                }

                // Rule #3: Highlight draggable resize edges / active resize preview
                if (g_State.map2DTool == EMap2DTool::ResizeMap &&
                    g_State.map2DToolTargetIdx >= 0 &&
                    g_State.map2DToolTargetIdx < static_cast<int>(g_State.world.maps.size()) &&
                    g_State.resizingEdgeMapIdx < 0) {
                    const auto& rm = g_State.world.maps[g_State.map2DToolTargetIdx];
                    ImVec2 rTL = worldToScreen(static_cast<float>(rm.mapX), static_cast<float>(rm.mapY + rm.sizeY));
                    ImVec2 rBR = worldToScreen(static_cast<float>(rm.mapX + rm.sizeX), static_cast<float>(rm.mapY));
                    ImVec2 rMid((rTL.x + rBR.x) * 0.5f, (rTL.y + rBR.y) * 0.5f);
                    ImU32 hCol = IM_COL32(255, 220, 95, 255);
                    dl->AddRect(rTL, rBR, hCol, 0.0f, 0, 3.0f);
                    // Draw 4 edge grab handles
                    dl->AddRectFilled(ImVec2(rTL.x - 4, rMid.y - 8), ImVec2(rTL.x + 4, rMid.y + 8), hCol, 2.0f);
                    dl->AddRectFilled(ImVec2(rBR.x - 4, rMid.y - 8), ImVec2(rBR.x + 4, rMid.y + 8), hCol, 2.0f);
                    dl->AddRectFilled(ImVec2(rMid.x - 8, rTL.y - 4), ImVec2(rMid.x + 8, rTL.y + 4), hCol, 2.0f);
                    dl->AddRectFilled(ImVec2(rMid.x - 8, rBR.y - 4), ImVec2(rMid.x + 8, rBR.y + 4), hCol, 2.0f);
                    dl->AddText(ImVec2(rTL.x + 6.0f, rTL.y - 18.0f), hCol, "Drag any edge to resize (Esc/RMB cancel)");
                }
                if (hoverEdgeMapIdx >= 0 && hoverEdgeMask != 0 && hoverEdgeMapIdx < static_cast<int>(g_State.world.maps.size())) {
                    const auto& hm = g_State.world.maps[hoverEdgeMapIdx];
                    ImVec2 eTL = worldToScreen(static_cast<float>(hm.mapX), static_cast<float>(hm.mapY + hm.sizeY));
                    ImVec2 eBR = worldToScreen(static_cast<float>(hm.mapX + hm.sizeX), static_cast<float>(hm.mapY));
                    ImU32 hiCol = IM_COL32(255, 235, 110, 255);
                    if (hoverEdgeMask & 1) dl->AddLine(ImVec2(eTL.x, eTL.y), ImVec2(eTL.x, eBR.y), hiCol, 4.0f);
                    if (hoverEdgeMask & 2) dl->AddLine(ImVec2(eBR.x, eTL.y), ImVec2(eBR.x, eBR.y), hiCol, 4.0f);
                    if (hoverEdgeMask & 4) dl->AddLine(ImVec2(eTL.x, eBR.y), ImVec2(eBR.x, eBR.y), hiCol, 4.0f);
                    if (hoverEdgeMask & 8) dl->AddLine(ImVec2(eTL.x, eTL.y), ImVec2(eBR.x, eTL.y), hiCol, 4.0f);
                }
                if (g_State.resizingEdgeMapIdx >= 0 && g_State.resizingEdgeMapIdx < static_cast<int>(g_State.world.maps.size())) {
                    int x0 = g_State.resizePreviewX0, y0 = g_State.resizePreviewY0;
                    int x1 = g_State.resizePreviewX1, y1 = g_State.resizePreviewY1;
                    int w = x1 - x0, h = y1 - y0;
                    bool overlaps = DoesBoxOverlapExistingMap(x0, y0, x1, y1, g_State.resizingEdgeMapIdx);
                    bool valid = (w >= kMapGranularity && h >= kMapGranularity && w <= kMaxMapSize && h <= kMaxMapSize && !overlaps);
                    ImVec2 pTL = worldToScreen(static_cast<float>(x0), static_cast<float>(y1));
                    ImVec2 pBR = worldToScreen(static_cast<float>(x1), static_cast<float>(y0));
                    ImU32 fillC = valid ? IM_COL32(85, 220, 125, 85) : IM_COL32(235, 65, 65, 95);
                    ImU32 lineC = valid ? IM_COL32(245, 210, 95, 255) : IM_COL32(255, 95, 95, 255);
                    dl->AddRectFilled(pTL, pBR, fillC);
                    dl->AddRect(pTL, pBR, lineC, 0.0f, 0, 2.8f);
                    char rBuf[160];
                    const auto& rm = g_State.world.maps[g_State.resizingEdgeMapIdx];
                    if (overlaps) snprintf(rBuf, sizeof(rBuf), "Resize %s: %dx%d m (OVERLAPS)", rm.shortName.c_str(), w, h);
                    else snprintf(rBuf, sizeof(rBuf), "Resize %s: %dx%d m @ (%d, %d)", rm.shortName.c_str(), w, h, x0, y0);
                    dl->AddText(ImVec2(pTL.x + 6.0f, pTL.y + 6.0f), lineC, rBuf);
                }

                // Ghost placement square(s) for Move (single or batch) / Duplicate Map tools
                if ((g_State.map2DTool == EMap2DTool::MoveMap || g_State.map2DTool == EMap2DTool::DuplicateMap) &&
                    g_State.map2DToolTargetIdx >= 0 &&
                    g_State.map2DToolTargetIdx < static_cast<int>(g_State.world.maps.size()) && isHovered) {
                    auto batchList = GetSelectedMapList();
                    if (g_State.map2DTool == EMap2DTool::MoveMap && batchList.size() > 1 &&
                        g_State.selectedMapIndices.count(g_State.map2DToolTargetIdx)) {
                        const auto& tm = g_State.world.maps[g_State.map2DToolTargetIdx];
                        int gx = snapGrid(cursorWorldPos.x - tm.sizeX * 0.5f);
                        int gy = snapGrid(cursorWorldPos.y - tm.sizeY * 0.5f);
                        int dx = gx - tm.mapX;
                        int dy = gy - tm.mapY;
                        std::unordered_set<int> ignoreSet(batchList.begin(), batchList.end());
                        std::vector<std::array<int, 4>> dstBoxes;
                        dstBoxes.reserve(batchList.size());
                        for (int bi : batchList) {
                            const auto& bm = g_State.world.maps[bi];
                            dstBoxes.push_back({ bm.mapX + dx, bm.mapY + dy, bm.mapX + dx + bm.sizeX, bm.mapY + dy + bm.sizeY });
                        }
                        bool invalid = DoesBatchOverlapOthers(dstBoxes, ignoreSet);
                        ImU32 fillC = invalid ? IM_COL32(235, 65, 65, 95) : IM_COL32(85, 220, 125, 85);
                        ImU32 lineC = invalid ? IM_COL32(255, 95, 95, 255) : IM_COL32(245, 210, 95, 255);
                        ImVec2 labelPos = { FLT_MAX, FLT_MAX };
                        for (size_t k = 0; k < batchList.size(); ++k) {
                            const auto& b = dstBoxes[k];
                            ImVec2 gTL = worldToScreen(static_cast<float>(b[0]), static_cast<float>(b[3]));
                            ImVec2 gBR = worldToScreen(static_cast<float>(b[2]), static_cast<float>(b[1]));
                            dl->AddRectFilled(gTL, gBR, fillC);
                            dl->AddRect(gTL, gBR, lineC, 0.0f, 0, 2.2f);
                            if (gTL.y < labelPos.y || (std::fabs(gTL.y - labelPos.y) < 1.0f && gTL.x < labelPos.x)) labelPos = gTL;
                        }
                        char ghostBuf[160];
                        if (invalid) snprintf(ghostBuf, sizeof(ghostBuf), "Move %zu maps: OVERLAPS / OUT OF BOUNDS (Esc/RMB cancel)", batchList.size());
                        else snprintf(ghostBuf, sizeof(ghostBuf), "Move %zu maps (dX:%+d, dY:%+d) [Left-Click place | Esc cancel]", batchList.size(), dx, dy);
                        dl->AddText(ImVec2(labelPos.x + 6.0f, labelPos.y - 18.0f), lineC, ghostBuf);
                    }
                    else {
                        const auto& tm = g_State.world.maps[g_State.map2DToolTargetIdx];
                        int gx = std::clamp(snapGrid(cursorWorldPos.x - tm.sizeX * 0.5f), 0, kWorldMapSize - tm.sizeX);
                        int gy = std::clamp(snapGrid(cursorWorldPos.y - tm.sizeY * 0.5f), 0, kWorldMapSize - tm.sizeY);
                        int ignoreIdx = (g_State.map2DTool == EMap2DTool::MoveMap) ? g_State.map2DToolTargetIdx : -1;
                        bool overlaps = DoesBoxOverlapExistingMap(gx, gy, gx + tm.sizeX, gy + tm.sizeY, ignoreIdx);

                        ImVec2 gTL = worldToScreen(static_cast<float>(gx), static_cast<float>(gy + tm.sizeY));
                        ImVec2 gBR = worldToScreen(static_cast<float>(gx + tm.sizeX), static_cast<float>(gy));
                        ImU32 fillC = overlaps ? IM_COL32(235, 65, 65, 95) : IM_COL32(85, 220, 125, 85);
                        ImU32 lineC = overlaps ? IM_COL32(255, 95, 95, 255) : IM_COL32(245, 210, 95, 255);
                        dl->AddRectFilled(gTL, gBR, fillC);
                        dl->AddRect(gTL, gBR, lineC, 0.0f, 0, 2.5f);

                        char ghostBuf[160];
                        const char* verb = (g_State.map2DTool == EMap2DTool::MoveMap) ? "Move" : "Duplicate";
                        if (overlaps) snprintf(ghostBuf, sizeof(ghostBuf), "%s %s: OVERLAPS (Right-click/Esc cancel)", verb, tm.shortName.c_str());
                        else snprintf(ghostBuf, sizeof(ghostBuf), "%s %s -> (%d, %d) [Left-Click place | Esc cancel]", verb, tm.shortName.c_str(), gx, gy);
                        dl->AddText(ImVec2(gTL.x + 6.0f, gTL.y + 6.0f), lineC, ghostBuf);
                    }
                }

                // Shift+Drag marquee multi-map selection box
                if (g_State.isBoxSelectingMaps) {
                    ImVec2 p0((std::min)(g_State.boxSelectStartScreen.x, g_State.boxSelectEndScreen.x),
                              (std::min)(g_State.boxSelectStartScreen.y, g_State.boxSelectEndScreen.y));
                    ImVec2 p1((std::max)(g_State.boxSelectStartScreen.x, g_State.boxSelectEndScreen.x),
                              (std::max)(g_State.boxSelectStartScreen.y, g_State.boxSelectEndScreen.y));
                    dl->AddRectFilled(p0, p1, IM_COL32(242, 198, 78, 42));
                    dl->AddRect(p0, p1, IM_COL32(255, 220, 95, 235), 0.0f, 0, 1.8f);
                }

                // Direct Drag-to-Create new map preview rectangle
                if (g_State.isBoxSelectingMaps) {
                    if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
                        g_State.boxSelectEndScreen = io.MousePos;
                    }
                    else {
                        g_State.isBoxSelectingMaps = false;
                        ImVec2 wA = screenToWorld(g_State.boxSelectStartScreen);
                        ImVec2 wB = screenToWorld(g_State.boxSelectEndScreen);
                        float bx0 = (std::min)(wA.x, wB.x), bx1 = (std::max)(wA.x, wB.x);
                        float by0 = (std::min)(wA.y, wB.y), by1 = (std::max)(wA.y, wB.y);
                        if (!io.KeyCtrl) g_State.selectedMapIndices.clear();
                        int lastAdded = -1;
                        for (int i = 0; i < static_cast<int>(g_State.world.maps.size()); ++i) {
                            const auto& m = g_State.world.maps[i];
                            if (m.mapX < bx1 && (m.mapX + m.sizeX) > bx0 &&
                                m.mapY < by1 && (m.mapY + m.sizeY) > by0) {
                                g_State.selectedMapIndices.insert(i);
                                lastAdded = i;
                            }
                        }
                        if (lastAdded >= 0) {
                            g_State.selectedMapIdx = lastAdded;
                            g_State.selectedRegionIdx = -1;
                            g_State.inspectorMode = WorldEditorState::EInspectorMode::Map;
                        }
                        else if (g_State.selectedMapIndices.empty()) {
                            g_State.selectedMapIdx = -1;
                            g_State.inspectorMode = WorldEditorState::EInspectorMode::None;
                        }
                    }
                }

                if (g_State.isDraggingNewMap) {
                    int x0 = (std::min)(g_State.dragStartX, g_State.dragEndX);
                    int y0 = (std::min)(g_State.dragStartY, g_State.dragEndY);
                    int x1 = (std::max)(g_State.dragStartX, g_State.dragEndX);
                    int y1 = (std::max)(g_State.dragStartY, g_State.dragEndY);
                    int w = x1 - x0;
                    int h = y1 - y0;
                    if (w > 0 || h > 0) {
                        bool overlaps = (w > 0 && h > 0) && DoesBoxOverlapExistingMap(x0, y0, x1, y1);
                        bool tooBig = (w > kMaxMapSize || h > kMaxMapSize);
                        bool valid = (w >= kMapGranularity && h >= kMapGranularity && !overlaps && !tooBig);

                        ImVec2 rTL = worldToScreen(static_cast<float>(x0), static_cast<float>(y1));
                        ImVec2 rBR = worldToScreen(static_cast<float>(x1), static_cast<float>(y0));
                        ImU32 fillC = valid ? IM_COL32(80, 210, 110, 75) : IM_COL32(230, 60, 60, 85);
                        ImU32 lineC = valid ? IM_COL32(242, 205, 110, 245) : IM_COL32(255, 85, 85, 255);
                        dl->AddRectFilled(rTL, rBR, fillC);
                        dl->AddRect(rTL, rBR, lineC, 0.0f, 0, 2.0f);

                        char previewBuf[128];
                        if (overlaps) snprintf(previewBuf, sizeof(previewBuf), "%d x %d m (OVERLAPS MAP)", w, h);
                        else if (tooBig) snprintf(previewBuf, sizeof(previewBuf), "%d x %d m (MAX %dx%d)", w, h, kMaxMapSize, kMaxMapSize);
                        else snprintf(previewBuf, sizeof(previewBuf), "New Map: %d x %d m @ (%d, %d)", w, h, x0, y0);
                        dl->AddText(ImVec2(rTL.x + 6.0f, rTL.y + 6.0f), lineC, previewBuf);
                    }
                }

                // 2D Measure Distance Tool (#7)
                if (g_State.measureToolActive) {
                    if (isHovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
                        if (!g_State.measureHasA || g_State.measureHasB) {
                            g_State.measure2DA = cursorWorldPos;
                            g_State.measureHasA = true;
                            g_State.measureHasB = false;
                        }
                        else {
                            g_State.measure2DB = cursorWorldPos;
                            g_State.measureHasB = true;
                        }
                    }
                    const char* mBanner = "Measure Distance Tool (M) — Click A & B | Esc Exit";
                    ImVec2 bts = ImGui::CalcTextSize(mBanner);
                    ImVec2 bmMin(canvasPos.x + (canvasSize.x - bts.x) * 0.5f - 10.0f, canvasPos.y + 10.0f);
                    dl->AddRectFilled(bmMin, ImVec2(bmMin.x + bts.x + 20.0f, bmMin.y + bts.y + 8.0f), IM_COL32(18, 28, 38, 225), 6.0f);
                    dl->AddRect(bmMin, ImVec2(bmMin.x + bts.x + 20.0f, bmMin.y + bts.y + 8.0f), IM_COL32(95, 225, 255, 210), 6.0f, 0, 1.5f);
                    dl->AddText(ImVec2(bmMin.x + 10.0f, bmMin.y + 4.0f), IM_COL32(235, 248, 255, 255), mBanner);

                    if (g_State.measureHasA) {
                        ImVec2 pEnd = g_State.measureHasB ? g_State.measure2DB : cursorWorldPos;
                        ImVec2 sA = worldToScreen(g_State.measure2DA.x, g_State.measure2DA.y);
                        ImVec2 sB = worldToScreen(pEnd.x, pEnd.y);
                        dl->AddLine(sA, sB, IM_COL32(255, 220, 85, 245), 2.2f);
                        dl->AddCircleFilled(sA, 4.5f, IM_COL32(95, 235, 255, 255));
                        dl->AddCircleFilled(sB, 4.5f, IM_COL32(255, 210, 75, 255));
                        float dx = pEnd.x - g_State.measure2DA.x;
                        float dy = pEnd.y - g_State.measure2DA.y;
                        float d2 = std::sqrt(dx * dx + dy * dy);
                        char dbuf[96];
                        snprintf(dbuf, sizeof(dbuf), "Dist: %.1f m  (dX: %+.1f, dY: %+.1f)", d2, dx, dy);
                        ImVec2 mid((sA.x + sB.x) * 0.5f, (sA.y + sB.y) * 0.5f - 18.0f);
                        ImVec2 dts = ImGui::CalcTextSize(dbuf);
                        dl->AddRectFilled(ImVec2(mid.x - dts.x * 0.5f - 6, mid.y - 3), ImVec2(mid.x + dts.x * 0.5f + 6, mid.y + dts.y + 3), IM_COL32(14, 16, 22, 230), 4.0f);
                        dl->AddText(ImVec2(mid.x - dts.x * 0.5f, mid.y), IM_COL32(255, 232, 130, 255), dbuf);
                    }
                }

                // Active 2D Region Pick Mode banner (#12)
                if ((g_State.map2DTool == EMap2DTool::PickRegionContains || g_State.map2DTool == EMap2DTool::PickRegionSees) &&
                    g_State.selectedRegionIdx >= 0 &&
                    g_State.selectedRegionIdx < static_cast<int>(g_State.world.regions.size())) {
                    const auto& pr = g_State.world.regions[g_State.selectedRegionIdx];
                    bool isC = (g_State.map2DTool == EMap2DTool::PickRegionContains);
                    char banner[256];
                    snprintf(banner, sizeof(banner), "Click maps in 2D to add to '%s' %s  (Right-Click / Esc to finish)",
                        pr.name.empty() ? ("Region #" + std::to_string(pr.id)).c_str() : pr.name.c_str(),
                        isC ? "Contains" : "Visibility");
                    ImVec2 ts = ImGui::CalcTextSize(banner);
                    ImVec2 bMin(canvasPos.x + (canvasSize.x - ts.x) * 0.5f - 12.0f, canvasPos.y + 10.0f);
                    ImVec2 bMax(bMin.x + ts.x + 24.0f, bMin.y + ts.y + 10.0f);
                    dl->AddRectFilled(bMin, bMax, isC ? IM_COL32(45, 36, 14, 235) : IM_COL32(16, 36, 48, 235), 6.0f);
                    dl->AddRect(bMin, bMax, isC ? IM_COL32(235, 190, 70, 220) : IM_COL32(85, 200, 240, 220), 6.0f, 0, 1.5f);
                    dl->AddText(ImVec2(bMin.x + 12.0f, bMin.y + 5.0f), IM_COL32(250, 245, 230, 255), banner);
                }

                // Bottom-Right status pill: World name when idle, or hovered Map (Region) — World mode only
                if (g_State.activeMode == EEditorMode::World) {
                    drawBottomRightStatus(dl, canvasPos, canvasSize, g_State.hoveredMapIdx);
                }
            }
            dl->PopClipRect();

            // 2D Map Square Right-Click Context Popup (#5)
            if (g_State.open2DMapContextMenu) {
                ImGui::OpenPopup("##WE_2DMapContext");
                g_State.open2DMapContextMenu = false;
            }
            if (ImGui::BeginPopup("##WE_2DMapContext")) {
                auto batchList = GetSelectedMapList();
                int cIdx = g_State.contextMenuMapIdx;
                if (batchList.size() > 1 && g_State.selectedMapIndices.count(cIdx)) {
                    ImGui::TextColored(ImVec4(0.95f, 0.82f, 0.45f, 1.0f), "%zu Maps Selected", batchList.size());
                    ImGui::Separator();
                    if (ImGui::MenuItem("Move Selected")) {
                        g_State.map2DTool = EMap2DTool::MoveMap;
                        g_State.map2DToolTargetIdx = cIdx;
                    }
                    auto runBatchRot = [&](int op, const char* msg) {
                        std::string err;
                        if (RotateMapsBatchInWorld(batchList, op, err)) {
                            g_State.batchTransformStatus = msg;
                            g_State.lastError.clear();
                        }
                        else {
                            g_State.batchTransformStatus = "Error: " + err;
                            g_State.lastError = err;
                        }
                    };
                    if (ImGui::MenuItem("Rotate Selected 90° CW")) runBatchRot(0, "Rotated batch 90° CW.");
                    if (ImGui::MenuItem("Rotate Selected 90° CCW")) runBatchRot(1, "Rotated batch 90° CCW.");
                    if (ImGui::MenuItem("Rotate Selected 180°")) runBatchRot(2, "Rotated batch 180°.");
                    ImGui::Separator();
                    if (ImGui::MenuItem("Clear Selection")) {
                        ClearMultiMapSelection();
                        g_State.inspectorMode = WorldEditorState::EInspectorMode::None;
                    }
                }
                else if (cIdx >= 0 && cIdx < static_cast<int>(g_State.world.maps.size())) {
                    const auto& cm = g_State.world.maps[cIdx];
                    bool cLocked = g_State.loadedEditMapSet.count(cIdx) > 0;
                    bool cDirty = cLocked && g_State.renderer3D.IsMapDirty(cm.mapX, cm.mapY);
                    ImGui::TextColored(ImVec4(0.95f, 0.82f, 0.45f, 1.0f), "%s", cm.shortName.c_str());
                    if (cm.regionIndex >= 0 && cm.regionIndex < static_cast<int>(g_State.world.regions.size())) {
                        ImGui::TextDisabled("Region: %s", g_State.world.regions[cm.regionIndex].name.c_str());
                    }
                    ImGui::Separator();
                    if (!cLocked) {
                        const char* loadLbl = (cm.regionIndex >= 0) ? "Load (Region)" : "Load";
                        if (ImGui::MenuItem(loadLbl)) {
                            LoadMapOrParentRegion(cIdx, true, false, false); // Stays in 2D!
                        }
                    }
                    else {
                        if (ImGui::MenuItem(cm.regionIndex >= 0 ? "Unload (Region)" : "Unload")) {
                            RequestUnloadMapOrRegion(false, cIdx);
                        }
                    }
                    ImGui::Separator();
                    if (ImGui::MenuItem("Move")) {
                        g_State.map2DTool = EMap2DTool::MoveMap;
                        g_State.map2DToolTargetIdx = cIdx;
                    }
                    if (ImGui::MenuItem("Copy...")) {
                        g_State.openCopyModal = true;
                        g_State.copyTargetMapIdx = cIdx;
                    }
                    if (ImGui::MenuItem("Transform...")) {
                        g_State.openTransformModal = true;
                        g_State.transformTargetMapIdx = cIdx;
                        g_State.transformStatus.clear();
                    }
                    if (ImGui::MenuItem("Delete")) {
                        g_State.openDeleteConfirmModal = true;
                        g_State.deleteConfirmIsRegion = false;
                        g_State.deleteConfirmIdx = cIdx;
                    }
                }
                ImGui::EndPopup();
            }
        }
        else {
            // --- 3D LANDSCAPE VIEWPORT (DX11 offscreen RT) ---
            float dt = ImGui::GetIO().DeltaTime;
            if (g_State.suppressViewportPickFrames > 0) --g_State.suppressViewportPickFrames;
            // Freeze editor time-of-day cycling while a cutscene is active so SetTime / FastForwardTimeTo has full control
            const bool cutsceneActiveNow = (g_State.activeMode == EEditorMode::Cutscene && g_State.cutscenePlayer.IsActive());
            if (g_State.animateTime && !cutsceneActiveNow) {
                g_State.timeOfDay = std::fmod(g_State.timeOfDay + dt * g_State.timeOfDaySpeed, 24.0f);
            }
            if (g_State.activeMode == EEditorMode::Thing) {
                g_State.thingEditor.UpdateAnimation(dt, g_State.gizmo.selectedThingIdx, g_State.renderer3D.GetObjects());
                g_State.thingEditor.UpdateCameraPreview(dt, g_State.gizmo.selectedThingIdx, g_State.renderer3D);
            }
            else if (g_State.thingEditor.camPreviewActive) {
                g_State.thingEditor.ExitCameraPreview(g_State.renderer3D);
            }

            // Keep Options Camera FOV delinked from Camera Point preview (#14)
            if (!g_State.thingEditor.camPreviewActive) {
                g_State.renderer3D.camFovDeg = g_State.editorFovDeg;
                g_State.renderer3D.camRollRad = 0.0f;
            }

            // Update translucent ground-attached placement ghost BEFORE rendering (Shift = place def, C = duplicate selected #6, #10)
            auto computeTerrainUpFable = [&](float wx, float wz) -> DirectX::XMFLOAT3 {
                float hL = 0, hR = 0, hB = 0, hF = 0;
                const float d = 0.75f;
                if (g_State.renderer3D.SampleTerrainHeight(wx - d, wz, hL) &&
                    g_State.renderer3D.SampleTerrainHeight(wx + d, wz, hR) &&
                    g_State.renderer3D.SampleTerrainHeight(wx, wz - d, hB) &&
                    g_State.renderer3D.SampleTerrainHeight(wx, wz + d, hF)) {
                    float nx = -(hR - hL) / (2.0f * d);
                    float ny = 1.0f;
                    float nz = -(hF - hB) / (2.0f * d);
                    float len = std::sqrt(nx * nx + ny * ny + nz * nz);
                    if (len > 1e-5f) return { nx / len, nz / len, ny / len };
                }
                return { 0.0f, 0.0f, 1.0f };
            };

            g_State.renderer3D.placementGhost.active = false;
            g_State.renderer3D.splineGhosts.clear();
            g_State.renderer3D.splineGhostDefName.clear();

            if (g_State.activeMode == EEditorMode::Thing &&
                g_State.thingEditor.subMode == EThingSubMode::SplinePlace &&
                !g_State.thingEditor.placeDefType.empty() &&
                g_State.thingEditor.objectSpline.Count() >= 2) {
                std::vector<SplineSample> samples;
                g_State.thingEditor.objectSpline.SampleUniform((std::max)(0.25f, g_State.thingEditor.splineSpacing), samples);
                g_State.renderer3D.splineGhostDefName = g_State.thingEditor.placeDefType;
                g_State.renderer3D.splineGhosts.reserve(samples.size());
                for (size_t si = 0; si < samples.size(); ++si) {
                    const auto& sp = samples[si];
                    LandscapeRenderer::SplineGhostEntry e;
                    e.worldPos = sp.pos;
                    float gh = e.worldPos.y;
                    if (g_State.renderer3D.SampleTerrainHeight(e.worldPos.x, e.worldPos.z, gh)) e.worldPos.y = gh;
                    float curveYaw = g_State.thingEditor.ComputeCurvatureAwareYaw(samples, si);
                    e.yawRad = (g_State.thingEditor.splineAutoRotate ? curveYaw : DirectX::XMConvertToRadians(g_State.thingEditor.placeYawDeg))
                             + DirectX::XMConvertToRadians(g_State.thingEditor.splineAngleOffsetDeg);
                    e.upFable = g_State.thingEditor.splineAutoTilt ? computeTerrainUpFable(e.worldPos.x, e.worldPos.z) : DirectX::XMFLOAT3{ 0.0f, 0.0f, 1.0f };
                    g_State.renderer3D.splineGhosts.push_back(e);
                }
            }

            if (g_State.activeMode == EEditorMode::Thing &&
                g_State.thingEditor.subMode == EThingSubMode::SelectAndPlace &&
                !g_State.thingEditor.isAttaching &&
                !g_State.thingEditor.camPreviewActive &&
                !g_State.gizmo.IsDragging() &&
                g_State.was3DViewportHovered) {
                ImGuiIO& gIO = ImGui::GetIO();
                const auto& recsRef = g_State.renderer3D.GetObjects().GetTngRecords();
                bool cDupGhost = !gIO.WantTextInput && !gIO.KeyCtrl && !gIO.KeyAlt && ImGui::IsKeyDown(ImGuiKey_C) &&
                                 g_State.gizmo.selectedThingIdx >= 0 && g_State.gizmo.selectedThingIdx < static_cast<int>(recsRef.size());
                bool shiftGhost = !cDupGhost && gIO.KeyShift && !g_State.thingEditor.placeDefType.empty();
                if (cDupGhost || shiftGhost) {
                    ImVec2 mp = gIO.MousePos;
                    DirectX::XMFLOAT3 ro, rd;
                    float hitT = 1e9f;
                    if (g_State.renderer3D.BuildPickRay(mp.x - canvasPos.x, mp.y - canvasPos.y, canvasSize.x, canvasSize.y, ro, rd) &&
                        g_State.renderer3D.RayIntersectTerrain(ro, rd, hitT)) {
                        DirectX::XMFLOAT3 hitPos = { ro.x + rd.x * hitT, ro.y + rd.y * hitT, ro.z + rd.z * hitT };
                        g_State.renderer3D.placementGhost.active = true;
                        g_State.renderer3D.placementGhost.defName = cDupGhost ? recsRef[g_State.gizmo.selectedThingIdx].defType : g_State.thingEditor.placeDefType;
                        g_State.renderer3D.placementGhost.worldPos = hitPos;
                        g_State.renderer3D.placementGhost.yawRad = DirectX::XMConvertToRadians(g_State.thingEditor.placeYawDeg);
                        g_State.renderer3D.placementGhost.upFable = g_State.gizmo.autoTiltToGround ? computeTerrainUpFable(hitPos.x, hitPos.z) : DirectX::XMFLOAT3{ 0.0f, 0.0f, 1.0f };
                    }
                }
            }

            // Active Flora Builder preview renderer vs main world renderer (#10)
            bool inFloraPreview = (g_State.activeMode == EEditorMode::EngineTheme && g_State.floraBuilder.active);
            LandscapeRenderer& activeRenderer = inFloraPreview ? g_State.floraPreviewRenderer : g_State.renderer3D;
            if (inFloraPreview) {
                auto& pr = g_State.floraPreviewRenderer;
                auto& mr = g_State.renderer3D;
                pr.showShadows = mr.showShadows;
                pr.showBloom = mr.showBloom;
                pr.showWeather = mr.showWeather;
                pr.showFog = mr.showFog;
                pr.showSunFlare = mr.showSunFlare;
                pr.terrainBgFadeStart = mr.terrainBgFadeStart;
                pr.showFlora = true;
                pr.showWater = true;
                pr.showStbBackdrop = false;
                pr.msaaSamples = mr.msaaSamples;
                pr.shadowResolution = mr.shadowResolution;
                pr.shadowDistanceMult = mr.shadowDistanceMult;
                pr.floraDistanceScale = mr.floraDistanceScale;
                pr.moveSpeed = mr.moveSpeed;
                pr.camFovDeg = mr.camFovDeg;
                pr.navMode = mr.navMode;
                pr.flatMovement = mr.flatMovement;
                pr.invertMouseY = mr.invertMouseY;
                pr.rmbWheelSpeed = mr.rmbWheelSpeed;
                pr.mouseSensitivity = mr.mouseSensitivity;
            }

            // Step Cutscene Player (15 FPS logical clock + smooth camera/actor interpolation) BEFORE rendering
            bool cutsceneDrivingCam = false;
            if (g_State.activeMode == EEditorMode::Cutscene && g_State.cutscenePlayer.IsActive()) {
                if (canvasSize.y > 1.0f) g_State.cutscenePlayer.viewportAspect = canvasSize.x / canvasSize.y;
                g_State.cutscenePlayer.Update(dt, g_State.renderer3D, g_State.assets, g_State.envSys, g_State.timeOfDay, g_State.envThemeIdx);
                cutsceneDrivingCam = g_State.cutscenePlayer.cameraOverride && g_State.cutscenePlayer.IsPlaying();
            }

            // Update camera BEFORE rendering this frame so camera movement has zero 1-frame lag even at 30 FPS (#14)
            if (!g_State.thingEditor.camPreviewActive && !cutsceneDrivingCam) {
                ImVec2 mp = ImGui::GetIO().MousePos;
                bool mouseInsideCanvas = (mp.x >= canvasPos.x && mp.x <= canvasPos.x + canvasSize.x &&
                                          mp.y >= canvasPos.y && mp.y <= canvasPos.y + canvasSize.y);
                bool canCamInput = (g_State.was3DViewportHovered || (ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem) && mouseInsideCanvas))
                                   && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId);
                activeRenderer.UpdateCameraFromInput(canCamInput, dt, canvasPos.x, canvasPos.y, canvasSize.x, canvasSize.y);
            }

            // Gradual smooth crossfade between environment themes (or instant live preview in Lighting Mode)
            int activeEnvIdx = g_State.envThemeIdx;
            if (g_State.activeMode == EEditorMode::Lighting && !g_State.envSys.themes.empty()) {
                activeEnvIdx = std::clamp(g_State.lightingUI.selectedThemeIdx, 0, static_cast<int>(g_State.envSys.themes.size()) - 1);
                g_State.blendedEnv = g_State.envSys.Evaluate(activeEnvIdx, g_State.timeOfDay);
                g_State.hasBlendedEnv = true;
                g_State.lastEnvTargetIdx = activeEnvIdx;
                g_State.envFadeTimer = 0.0f;
            }
            else {
                const bool cutsceneThemeLocked = (g_State.activeMode == EEditorMode::Cutscene &&
                                                  g_State.cutscenePlayer.IsActive() &&
                                                  g_State.cutscenePlayer.themeOverrideActive);
                if (!cutsceneThemeLocked) {
                    UpdateAutoEnvironmentTheme();
                }
                EvaluatedEnvironment targetEnv = g_State.envSys.Evaluate(g_State.envThemeIdx, g_State.timeOfDay);
                float cutsceneTransDur = 0.0f;
                bool hasCutsceneTrans = g_State.cutscenePlayer.ConsumePendingThemeTransition(cutsceneTransDur);

                if (!g_State.hasBlendedEnv) {
                    g_State.blendedEnv = targetEnv;
                    g_State.envFadeStart = targetEnv;
                    g_State.hasBlendedEnv = true;
                    g_State.lastEnvTargetIdx = g_State.envThemeIdx;
                    g_State.envFadeTimer = 0.0f;
                    g_State.envFadeDuration = 0.0f;
                }
                else {
                    if (hasCutsceneTrans) {
                        g_State.lastEnvTargetIdx = g_State.envThemeIdx;
                        if (cutsceneTransDur <= 0.001f) {
                            g_State.envFadeTimer = 0.0f;
                            g_State.envFadeDuration = 0.0f;
                            g_State.blendedEnv = targetEnv;
                        }
                        else {
                            g_State.envFadeStart = g_State.blendedEnv;
                            g_State.envFadeDuration = cutsceneTransDur;
                            g_State.envFadeTimer = cutsceneTransDur;
                        }
                    }
                    else if (g_State.lastEnvTargetIdx != g_State.envThemeIdx) {
                        g_State.lastEnvTargetIdx = g_State.envThemeIdx;
                        g_State.envFadeStart = g_State.blendedEnv;
                        g_State.envFadeDuration = 1.6f;
                        g_State.envFadeTimer = 1.6f;
                    }
                    if (g_State.envFadeTimer > 0.0f && g_State.envFadeDuration > 0.001f) {
                        g_State.envFadeTimer = (std::max)(0.0f, g_State.envFadeTimer - dt);
                        float t = std::clamp(1.0f - (g_State.envFadeTimer / g_State.envFadeDuration), 0.0f, 1.0f);
                        g_State.blendedEnv = LerpEnvironment(g_State.envFadeStart, targetEnv, t);
                        if (g_State.envFadeTimer <= 0.0f) g_State.blendedEnv = targetEnv;
                    }
                    else {
                        g_State.blendedEnv = targetEnv;
                    }
                }
            }
            g_State.blendedEnv.spotlightShadowMode = g_State.regionSpotlightShadowMode;

            // Populate depth-tested DX11 uncompiled map planes ONLY when in World Mode (#16)
            g_State.renderer3D.uncompiledMapQuads.clear();
            std::unordered_set<int> stbMapIndicesPre;
            if (g_State.renderer3D.HasStbWorld()) {
                for (const auto& sm : g_State.renderer3D.GetStbWorld().GetMaps()) {
                    if (sm.wldMapIndex >= 0) stbMapIndicesPre.insert(sm.wldMapIndex);
                }
            }
            if (g_State.activeMode == EEditorMode::World && g_State.world.loaded && g_State.renderer3D.showStbBackdrop) {
                for (int mi = 0; mi < static_cast<int>(g_State.world.maps.size()); ++mi) {
                    if (g_State.loadedEditMapSet.count(mi) || stbMapIndicesPre.count(mi)) continue;
                    const auto& m = g_State.world.maps[mi];
                    bool isSel = (g_State.selectedMapIdx == mi && g_State.inspectorMode == WorldEditorState::EInspectorMode::Map);
                    g_State.renderer3D.uncompiledMapQuads.push_back({
                        static_cast<float>(m.mapX), static_cast<float>(m.mapY),
                        static_cast<float>(m.mapX + m.sizeX), static_cast<float>(m.mapY + m.sizeY),
                        2.0f, isSel
                    });
                }
            }

            int vpW = static_cast<int>(canvasSize.x);
            int vpH = static_cast<int>(canvasSize.y);
            int activeSel = (!inFloraPreview && g_State.activeMode == EEditorMode::Thing) ? g_State.gizmo.selectedThingIdx : -1;
            EvaluatedEnvironment lightningEnv;
            const EvaluatedEnvironment* pLightningEnv = nullptr;
            int lightIdx = g_State.envSys.FindLightningThemeIndex();
            if (lightIdx >= 0) {
                lightningEnv = g_State.envSys.Evaluate(lightIdx, g_State.timeOfDay);
                pLightningEnv = &lightningEnv;
            }
            // Auto-hide markers while a cutscene is active/playing without altering the user's View preference (#3)
            const bool savedShowMarkers = activeRenderer.showMarkers;
            if (g_State.activeMode == EEditorMode::Cutscene && g_State.cutscenePlayer.IsActive()) {
                activeRenderer.showMarkers = false;
            }
            activeRenderer.Render(vpW, vpH, dt, g_State.blendedEnv, &g_State.skyRenderer, g_State.showSkybox, activeSel, pLightningEnv);
            activeRenderer.showMarkers = savedShowMarkers;

            if (activeRenderer.GetSRV()) {
                ImGui::Image((ImTextureID)activeRenderer.GetSRV(), canvasSize);
                bool isHovered = ImGui::IsItemHovered();
                g_State.was3DViewportHovered = isHovered;
                ImDrawList* dl = ImGui::GetWindowDrawList();
                dl->PushClipRect(canvasPos, ImVec2(canvasPos.x + canvasSize.x, canvasPos.y + canvasSize.y), true);

                g_State.heightEditor.showOnScreenTooltips = g_State.showOnScreenTooltips;
                g_State.themeEditor.showOnScreenTooltips = g_State.showOnScreenTooltips;
                g_State.surveyEditor.showOnScreenTooltips = g_State.showOnScreenTooltips;
                g_State.thingEditor.showOnScreenTooltips = g_State.showOnScreenTooltips;

                if (g_State.measureToolActive) {
                    // 3D Measure Distance Tool (#7)
                    activeRenderer.suppressRightDragLook = false;
                    ImGuiIO& mio = ImGui::GetIO();
                    DirectX::XMFLOAT3 rayO, rayD, hitP = {};
                    bool hasHit = false;
                    if (isHovered && activeRenderer.BuildPickRay(mio.MousePos.x - canvasPos.x, mio.MousePos.y - canvasPos.y, canvasSize.x, canvasSize.y, rayO, rayD)) {
                        float hitT = 0.0f;
                        if (activeRenderer.RayIntersectTerrain(rayO, rayD, hitT) && hitT > 0.01f) {
                            hitP = { rayO.x + rayD.x * hitT, rayO.y + rayD.y * hitT, rayO.z + rayD.z * hitT };
                            hasHit = true;
                        }
                        else if (std::fabs(rayD.y) > 1e-4f) {
                            float t = (0.0f - rayO.y) / rayD.y;
                            if (t > 0.0f && t < 4000.0f) {
                                hitP = { rayO.x + rayD.x * t, 0.0f, rayO.z + rayD.z * t };
                                hasHit = true;
                            }
                        }
                    }
                    if (isHovered && hasHit && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
                        if (!g_State.measureHasA || g_State.measureHasB) {
                            g_State.measureA = hitP;
                            g_State.measureHasA = true;
                            g_State.measureHasB = false;
                        }
                        else {
                            g_State.measureB = hitP;
                            g_State.measureHasB = true;
                        }
                    }
                    if (isHovered && ImGui::IsMouseClicked(ImGuiMouseButton_Right) && !ImGui::IsMouseDragging(ImGuiMouseButton_Right)) {
                        g_State.measureHasA = false;
                        g_State.measureHasB = false;
                    }

                    auto proj3D = [&](const DirectX::XMFLOAT3& wp, ImVec2& outScr) -> bool {
                        DirectX::XMMATRIX vpM = DirectX::XMMatrixMultiply(activeRenderer.GetLastView(), activeRenderer.GetLastProj());
                        DirectX::XMVECTOR p = DirectX::XMVector4Transform(DirectX::XMVectorSet(wp.x, wp.y, wp.z, 1.0f), vpM);
                        float w = DirectX::XMVectorGetW(p);
                        if (w <= 0.01f) return false;
                        float nx = DirectX::XMVectorGetX(p) / w;
                        float ny = DirectX::XMVectorGetY(p) / w;
                        outScr.x = canvasPos.x + (nx * 0.5f + 0.5f) * canvasSize.x;
                        outScr.y = canvasPos.y + (-ny * 0.5f + 0.5f) * canvasSize.y;
                        return true;
                    };

                    const char* mBanner = "Measure Distance Tool (M) — Left-Click A & B | Right-Click Clear | Esc Exit";
                    ImVec2 bts = ImGui::CalcTextSize(mBanner);
                    ImVec2 bmMin(canvasPos.x + (canvasSize.x - bts.x) * 0.5f - 10.0f, canvasPos.y + 10.0f);
                    dl->AddRectFilled(bmMin, ImVec2(bmMin.x + bts.x + 20.0f, bmMin.y + bts.y + 8.0f), IM_COL32(18, 28, 38, 225), 6.0f);
                    dl->AddRect(bmMin, ImVec2(bmMin.x + bts.x + 20.0f, bmMin.y + bts.y + 8.0f), IM_COL32(95, 225, 255, 210), 6.0f, 0, 1.5f);
                    dl->AddText(ImVec2(bmMin.x + 10.0f, bmMin.y + 4.0f), IM_COL32(235, 248, 255, 255), mBanner);

                    DirectX::XMFLOAT3 pEnd = g_State.measureHasB ? g_State.measureB : hitP;
                    bool showSeg = g_State.measureHasA && (g_State.measureHasB || hasHit);
                    ImVec2 sA, sB;
                    if (g_State.measureHasA && proj3D(g_State.measureA, sA)) {
                        dl->AddCircleFilled(sA, 5.0f, IM_COL32(95, 235, 255, 255));
                    }
                    if (showSeg && proj3D(g_State.measureA, sA) && proj3D(pEnd, sB)) {
                        dl->AddLine(sA, sB, IM_COL32(255, 220, 85, 245), 2.5f);
                        dl->AddCircleFilled(sB, 5.0f, IM_COL32(255, 210, 75, 255));
                        float dx = pEnd.x - g_State.measureA.x;
                        float dy = pEnd.y - g_State.measureA.y;
                        float dz = pEnd.z - g_State.measureA.z;
                        float d3 = std::sqrt(dx * dx + dy * dy + dz * dz);
                        float dH = std::sqrt(dx * dx + dz * dz);
                        char dbuf[128];
                        snprintf(dbuf, sizeof(dbuf), "Dist: %.2f m  |  Horiz: %.2f m  |  dY: %+.2f m", d3, dH, dy);
                        ImVec2 mid((sA.x + sB.x) * 0.5f, (sA.y + sB.y) * 0.5f - 20.0f);
                        ImVec2 dts = ImGui::CalcTextSize(dbuf);
                        dl->AddRectFilled(ImVec2(mid.x - dts.x * 0.5f - 7, mid.y - 3), ImVec2(mid.x + dts.x * 0.5f + 7, mid.y + dts.y + 4), IM_COL32(14, 16, 22, 230), 4.0f);
                        dl->AddRect(ImVec2(mid.x - dts.x * 0.5f - 7, mid.y - 3), ImVec2(mid.x + dts.x * 0.5f + 7, mid.y + dts.y + 4), IM_COL32(245, 205, 80, 200), 4.0f, 0, 1.0f);
                        dl->AddText(ImVec2(mid.x - dts.x * 0.5f, mid.y), IM_COL32(255, 232, 130, 255), dbuf);
                    }
                }
                else if (inFloraPreview) {
                    activeRenderer.suppressRightDragLook = false;
                }
                else if (g_State.activeMode == EEditorMode::Height) {
                    g_State.renderer3D.suppressRightDragLook = false;
                    g_State.heightEditor.UpdateAndDraw(dl, canvasPos, canvasSize, isHovered, g_State.renderer3D);
                }
                else if (g_State.activeMode == EEditorMode::Water) {
                    g_State.renderer3D.suppressRightDragLook = false;
                    g_State.waterEditor.UpdateAndDraw(g_State.renderer3D, g_State.assets, dl, canvasPos, canvasSize, isHovered, dt);
                }
                else if (g_State.activeMode == EEditorMode::EngineTheme) {
                    g_State.renderer3D.suppressRightDragLook = false;
                    g_State.themeEditor.UpdateAndDraw(dl, canvasPos, canvasSize, isHovered, g_State.renderer3D);
                }
                else if (g_State.activeMode == EEditorMode::Survey) {
                    g_State.renderer3D.suppressRightDragLook = false;
                    g_State.surveyEditor.UpdateAndDraw(dl, canvasPos, canvasSize, isHovered, g_State.renderer3D);
                }
                else if (g_State.activeMode == EEditorMode::Thing) {
                    bool allowThingInput = isHovered && (g_State.suppressViewportPickFrames == 0);
                    g_State.thingEditor.UpdateAndDraw(g_State.renderer3D, g_State.gizmo, g_State.assets.objectDefs, dl, canvasPos, canvasSize, allowThingInput);
                }
                else {
                    g_State.renderer3D.suppressRightDragLook = false;
                }

                // 3D Spotlight Cones & Radius Sphere Helpers (gated by Show On-Screen Tooltips & Helpers)
                if (!inFloraPreview && g_State.showOnScreenTooltips) {
                    g_State.thingEditor.Draw3DHelpers(activeRenderer, g_State.gizmo.selectedThingIdx, dl, canvasPos, canvasSize);
                }

                // Collect compiled STB map indices once for both ray-picking and uncompiled placeholder rendering (#3)
                std::unordered_set<int> stbMapIndices;
                if (g_State.renderer3D.HasStbWorld()) {
                    for (const auto& sm : g_State.renderer3D.GetStbWorld().GetMaps()) {
                        if (sm.wldMapIndex >= 0) stbMapIndices.insert(sm.wldMapIndex);
                    }
                }

                // Hover & selection in 3D World Mode (includes STB maps, loaded .lev chunks, AND uncompiled placeholder maps #3)
                g_State.hoveredStbMapIdx = -1;
                if (isHovered && g_State.activeMode == EEditorMode::World) {
                    ImVec2 mp = ImGui::GetIO().MousePos;
                    DirectX::XMFLOAT3 rayOrig, rayDir;
                    if (g_State.renderer3D.BuildPickRay(mp.x - canvasPos.x, mp.y - canvasPos.y, canvasSize.x, canvasSize.y, rayOrig, rayDir)) {
                        int pickedMap = -1;
                        float bestT = 1e30f;

                        // 1. Check non-suppressed STB maps
                        if (g_State.renderer3D.HasStbWorld() && g_State.renderer3D.showStbBackdrop) {
                            float hitDist = 0.0f;
                            DirectX::XMFLOAT3 hitPos = {};
                            int stbIdx = g_State.renderer3D.GetStbWorld().RayPickStbMap(rayOrig, rayDir, hitDist, hitPos);
                            if (stbIdx >= 0 && stbIdx < static_cast<int>(g_State.world.maps.size())) {
                                pickedMap = stbIdx;
                                bestT = hitDist;
                            }
                        }
                        // 2. Check loaded .lev chunks
                        for (int lIdx : g_State.loadedEditMapIndices) {
                            if (lIdx < 0 || lIdx >= static_cast<int>(g_State.world.maps.size())) continue;
                            const auto& lm = g_State.world.maps[lIdx];
                            float minY = -20.0f, maxY = 180.0f;
                            for (const auto& c : g_State.renderer3D.GetChunks()) {
                                if (c.mapX == lm.mapX && c.mapY == lm.mapY) { minY = c.bmin.y; maxY = c.bmax.y; break; }
                            }
                            DirectX::XMFLOAT3 bmin = { static_cast<float>(lm.mapX), minY, static_cast<float>(lm.mapY) };
                            DirectX::XMFLOAT3 bmax = { static_cast<float>(lm.mapX + lm.sizeX), maxY, static_cast<float>(lm.mapY + lm.sizeY) };
                            float tmin = -1e30f, tmax = 1e30f;
                            auto slab = [&](float o, float d, float mn, float mx) -> bool {
                                if (std::fabs(d) < 1e-7f) return (o >= mn && o <= mx);
                                float t0 = (mn - o) / d, t1 = (mx - o) / d;
                                if (t0 > t1) std::swap(t0, t1);
                                if (t0 > tmin) tmin = t0;
                                if (t1 < tmax) tmax = t1;
                                return tmin <= tmax;
                            };
                            if (slab(rayOrig.x, rayDir.x, bmin.x, bmax.x) &&
                                slab(rayOrig.y, rayDir.y, bmin.y, bmax.y) &&
                                slab(rayOrig.z, rayDir.z, bmin.z, bmax.z) && tmax >= 0.0f) {
                                float tn = (tmin >= 0.0f) ? tmin : 0.0f;
                                if (tn < bestT) { bestT = tn; pickedMap = lIdx; }
                            }
                        }
                        // 3. Check uncompiled .lev placeholder planes at y = 2.0f (#3)
                        if (g_State.world.loaded && std::fabs(rayDir.y) > 1e-6f) {
                            float tPlane = (2.0f - rayOrig.y) / rayDir.y;
                            if (tPlane > 0.0f && tPlane < bestT) {
                                float hx = rayOrig.x + rayDir.x * tPlane;
                                float hz = rayOrig.z + rayDir.z * tPlane;
                                for (int mi = 0; mi < static_cast<int>(g_State.world.maps.size()); ++mi) {
                                    if (g_State.loadedEditMapSet.count(mi) || stbMapIndices.count(mi)) continue;
                                    const auto& um = g_State.world.maps[mi];
                                    if (hx >= static_cast<float>(um.mapX) && hx <= static_cast<float>(um.mapX + um.sizeX) &&
                                        hz >= static_cast<float>(um.mapY) && hz <= static_cast<float>(um.mapY + um.sizeY)) {
                                        bestT = tPlane;
                                        pickedMap = mi;
                                        break;
                                    }
                                }
                            }
                        }

                        if (pickedMap >= 0) {
                            g_State.hoveredStbMapIdx = pickedMap;
                            if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
                                g_State.selectedMapIdx = pickedMap;
                                g_State.selectedRegionIdx = -1;
                                g_State.inspectorMode = WorldEditorState::EInspectorMode::Map;
                                LoadMapOrParentRegion(pickedMap, true, false, false);
                            }
                            else if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
                                g_State.selectedMapIdx = pickedMap;
                                g_State.selectedRegionIdx = -1;
                                g_State.inspectorMode = WorldEditorState::EInspectorMode::Map;
                                if (ImGui::GetIO().KeyCtrl) {
                                    LoadMapOrParentRegion(pickedMap, true, false, false);
                                }
                            }
                        }
                    }
                }

                // Uncompiled map labels in World Mode ONLY (actual quads are now depth-tested in DX11 so foreground 3D objects occlude them #16)
                if (g_State.activeMode == EEditorMode::World && g_State.world.loaded && g_State.renderer3D.showStbBackdrop) {
                    for (int mi = 0; mi < static_cast<int>(g_State.world.maps.size()); ++mi) {
                        if (g_State.loadedEditMapSet.count(mi) || stbMapIndices.count(mi)) continue;
                        const auto& m = g_State.world.maps[mi];
                        DirectX::XMFLOAT3 center3 = {
                            static_cast<float>(m.mapX) + m.sizeX * 0.5f,
                            2.5f,
                            static_cast<float>(m.mapY) + m.sizeY * 0.5f
                        };
                        ImVec2 mid;
                        if (g_State.renderer3D.ProjectWorldToScreen(center3, canvasPos.x, canvasPos.y, canvasSize.x, canvasSize.y, mid.x, mid.y)) {
                            ImVec2 lsz = ImGui::CalcTextSize(m.shortName.c_str());
                            dl->AddText(ImVec2(mid.x - lsz.x * 0.5f + 1.0f, mid.y - lsz.y * 0.5f + 1.0f), IM_COL32(10, 12, 16, 210), m.shortName.c_str());
                            dl->AddText(ImVec2(mid.x - lsz.x * 0.5f, mid.y - lsz.y * 0.5f), IM_COL32(235, 225, 195, 210), m.shortName.c_str());
                        }
                    }
                }

                // Rule #10: ONLY the hovered map gets an outline in 3D World Mode
                if (g_State.activeMode == EEditorMode::World && g_State.hoveredStbMapIdx >= 0 &&
                    g_State.hoveredStbMapIdx < static_cast<int>(g_State.world.maps.size())) {
                    int mapIdx = g_State.hoveredStbMapIdx;
                    const auto& m = g_State.world.maps[mapIdx];
                    float y = 2.0f;
                    bool foundHeight = false;
                    for (const auto& sm : g_State.renderer3D.GetStbWorld().GetMaps()) {
                        if (sm.wldMapIndex == mapIdx) { y = (sm.bmin.y + sm.bmax.y) * 0.5f; foundHeight = true; break; }
                    }
                    if (!foundHeight) {
                        for (const auto& ch : g_State.renderer3D.GetChunks()) {
                            if (ch.mapX == m.mapX && ch.mapY == m.mapY) { y = (ch.bmin.y + ch.bmax.y) * 0.5f; foundHeight = true; break; }
                        }
                    }
                    DirectX::XMFLOAT3 corners[4] = {
                        { static_cast<float>(m.mapX), y, static_cast<float>(m.mapY) },
                        { static_cast<float>(m.mapX + m.sizeX), y, static_cast<float>(m.mapY) },
                        { static_cast<float>(m.mapX + m.sizeX), y, static_cast<float>(m.mapY + m.sizeY) },
                        { static_cast<float>(m.mapX), y, static_cast<float>(m.mapY + m.sizeY) }
                    };
                    ImVec2 pts[4];
                    bool ok[4];
                    for (int k = 0; k < 4; ++k) {
                        ok[k] = g_State.renderer3D.ProjectWorldToScreen(corners[k], canvasPos.x, canvasPos.y, canvasSize.x, canvasSize.y, pts[k].x, pts[k].y);
                    }
                    bool isLoaded = g_State.loadedEditMapSet.count(mapIdx) > 0;
                    ImU32 col = isLoaded ? IM_COL32(105, 245, 145, 240) : IM_COL32(250, 215, 95, 240);
                    for (int k = 0; k < 4; ++k) {
                        int n = (k + 1) & 3;
                        if (ok[k] && ok[n]) dl->AddLine(pts[k], pts[n], col, 2.4f);
                    }
                }

                if (g_State.showFpsCounter) {
                    float fps = ImGui::GetIO().Framerate;
                    float ms = (fps > 0.001f) ? (1000.0f / fps) : 0.0f;
                    int aa = g_State.renderer3D.GetActiveMsaaSamples();
                    const char* vsyncTxt = (g_VSyncInterval == 0) ? "" :
                        (g_VSyncInterval == 1 ? " [1x VSync]" : (g_VSyncInterval == 2 ? " [2x VSync]" : (g_VSyncInterval == 3 ? " [3x VSync]" : " [4x VSync]")));
                    char hudBuf[256];
                    if (g_State.renderer3D.HasStbWorld() && g_State.renderer3D.showStbBackdrop) {
                        if (aa > 1) {
                            snprintf(hudBuf, sizeof(hudBuf), "FPS: %.1f (%.2f ms)%s  |  %dx MSAA  |  STB: %u patches  |  Locked: %zu",
                                fps, ms, vsyncTxt, aa, g_State.renderer3D.GetStbWorld().GetDrawnPatchCount(), g_State.loadedEditMapIndices.size());
                        }
                        else {
                            snprintf(hudBuf, sizeof(hudBuf), "FPS: %.1f (%.2f ms)%s  |  STB: %u patches  |  Locked: %zu",
                                fps, ms, vsyncTxt, g_State.renderer3D.GetStbWorld().GetDrawnPatchCount(), g_State.loadedEditMapIndices.size());
                        }
                    }
                    else if (aa > 1) {
                        snprintf(hudBuf, sizeof(hudBuf), "FPS: %.1f (%.2f ms)%s  |  %dx MSAA",
                            fps, ms, vsyncTxt, aa);
                    }
                    else {
                        snprintf(hudBuf, sizeof(hudBuf), "FPS: %.1f (%.2f ms)%s",
                            fps, ms, vsyncTxt);
                    }
                    ImVec2 ts = ImGui::CalcTextSize(hudBuf);
                    ImVec2 boxMin(canvasPos.x + 10.0f, canvasPos.y + 10.0f);
                    ImVec2 boxMax(boxMin.x + ts.x + 14.0f, boxMin.y + ts.y + 8.0f);
                    dl->AddRectFilled(boxMin, boxMax, IM_COL32(18, 20, 26, 195), 5.0f);
                    dl->AddRect(boxMin, boxMax, IM_COL32(215, 175, 75, 140), 5.0f, 0, 1.0f);
                    dl->AddText(ImVec2(boxMin.x + 7.0f, boxMin.y + 4.0f), IM_COL32(242, 205, 110, 255), hudBuf);
                }

                // Rule #13: Togglable 3D Compass (top-right of 3D viewport)
                if (g_State.showCompass) {
                    const float cRad = 32.0f;
                    ImVec2 cc(canvasPos.x + canvasSize.x - cRad - 16.0f, canvasPos.y + cRad + 16.0f);
                    dl->AddCircleFilled(cc, cRad + 4.0f, IM_COL32(16, 18, 24, 195), 40);
                    dl->AddCircle(cc, cRad + 4.0f, IM_COL32(215, 175, 75, 165), 40, 1.5f);
                    dl->AddCircle(cc, cRad - 2.0f, IM_COL32(215, 175, 75, 55), 32, 1.0f);

                    float yaw = g_State.renderer3D.camYaw; // 0 = +Z (North)
                    const char* dirs[4] = { "N", "E", "S", "W" };
                    const float dirAngles[4] = { 0.0f, 1.5707963f, 3.1415926f, -1.5707963f };
                    for (int d = 0; d < 4; ++d) {
                        float rel = dirAngles[d] - yaw;
                        float dx = std::sin(rel);
                        float dy = -std::cos(rel);
                        ImVec2 lp(cc.x + dx * (cRad - 10.0f), cc.y + dy * (cRad - 10.0f));
                        ImVec2 tsD = ImGui::CalcTextSize(dirs[d]);
                        ImU32 col = (d == 0) ? IM_COL32(255, 205, 80, 255) : IM_COL32(195, 200, 210, 220);
                        dl->AddText(ImVec2(lp.x - tsD.x * 0.5f, lp.y - tsD.y * 0.5f), col, dirs[d]);
                        dl->AddLine(ImVec2(cc.x + dx * (cRad - 2.0f), cc.y + dy * (cRad - 2.0f)),
                                    ImVec2(cc.x + dx * (cRad + 2.0f), cc.y + dy * (cRad + 2.0f)), col, 1.5f);
                    }
                    dl->AddTriangleFilled(
                        ImVec2(cc.x, cc.y - 9.0f),
                        ImVec2(cc.x - 4.5f, cc.y + 4.0f),
                        ImVec2(cc.x + 4.5f, cc.y + 4.0f),
                        IM_COL32(240, 195, 75, 235));
                    float deg = std::fmod(yaw * 57.2957795f + 360.0f, 360.0f);
                    char degBuf[16];
                    snprintf(degBuf, sizeof(degBuf), "%03.0f°", deg);
                    ImVec2 dsz = ImGui::CalcTextSize(degBuf);
                    dl->AddText(ImVec2(cc.x - dsz.x * 0.5f, cc.y + cRad + 7.0f), IM_COL32(220, 205, 160, 220), degBuf);
                }

                // Cutscene cinematic overlays (letterbox, FadeOut/FadeIn, ScreenTitle, DebugCam, A* Paths, Subtitles)
                if (g_State.activeMode == EEditorMode::Cutscene) {
                    DrawCutsceneViewportOverlays(g_State.cutscenePlayer, activeRenderer, dl, canvasPos, canvasSize);
                }

                // Rule #9: Bottom-left STB text removed; only bottom-right status pill remains (World mode only)
                if (g_State.activeMode == EEditorMode::World) {
                    drawBottomRightStatus(dl, canvasPos, canvasSize, g_State.hoveredStbMapIdx);
                }
                dl->PopClipRect();

                // Transparent floating 24h Time-of-Day toolbar at bottom of 3D viewport in Lighting Mode
                if (g_State.activeMode == EEditorMode::Lighting) {
                    DrawLightingModeBottomBar(g_State.envSys, g_State.renderer3D, g_State.lightingUI,
                        g_State.timeOfDay, g_State.animateTime, g_State.timeOfDaySpeed, canvasPos, canvasSize);
                }
                else if (g_State.activeMode == EEditorMode::Cutscene) {
                    DrawCutsceneBottomBar(
                        g_State.cutsceneUI, g_State.cutsceneLib, g_State.cutscenePlayer,
                        g_State.renderer3D, g_State.assets, g_State.envSys, g_State.world,
                        g_State.timeOfDay, g_State.envThemeIdx, canvasPos, canvasSize,
                        [&](int rIdx) { LoadRegionIn3D(rIdx, true, false, false, true); });
                }
            }

            if (!g_State.renderer3D.HasGeometry() && !g_State.renderer3D.HasStbWorld()) {
                ImDrawList* dl = ImGui::GetWindowDrawList();
                const char* msg = g_State.renderer3D.lastError.empty()
                    ? "Select a map or region and load it in 3D (or double-click a map in 2D)."
                    : g_State.renderer3D.lastError.c_str();
                ImVec2 ts = ImGui::CalcTextSize(msg);
                dl->AddText(ImVec2(canvasPos.x + (canvasSize.x - ts.x) * 0.5f, canvasPos.y + (canvasSize.y - ts.y) * 0.5f),
                    IM_COL32(235, 200, 110, 255), msg);
            }
        }
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();

    // --- RIGHT INSPECTOR PANEL (Collapsible, Resizable & Auto-Hides When Empty #16) ---
    if (showRightNow) {
    // Draggable vertical splitter for Right Panel (#4)
    ImGui::SameLine(0, 0);
    ImGui::InvisibleButton("##WE_RightSplit", ImVec2(panelGap, bodyHeight));
    if (ImGui::IsItemHovered() || ImGui::IsItemActive()) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
        ImVec2 rMin = ImGui::GetItemRectMin();
        ImVec2 rMax = ImGui::GetItemRectMax();
        ImGui::GetWindowDrawList()->AddRectFilled(
            ImVec2(rMin.x + 2.0f, rMin.y), ImVec2(rMax.x - 2.0f, rMax.y),
            ImGui::IsItemActive() ? IM_COL32(230, 190, 80, 220) : IM_COL32(210, 175, 75, 110));
    }
    if (ImGui::IsItemActive()) {
        g_State.rightPanelWidth = std::clamp(g_State.rightPanelWidth - ImGui::GetIO().MouseDelta.x, 220.0f, 560.0f);
    }
    if (ImGui::IsItemDeactivatedAfterEdit()) {
        g_AppConfig.WorldEditorRightPanelWidth = g_State.rightPanelWidth;
        SaveConfig();
    }
    ImGui::SameLine(0, 0);

    if (ImGui::BeginChild("##WE_Right", ImVec2(rightWidth, bodyHeight), true)) {
        // Rule #5: Removed yellow "Inspector" title

        if (!g_State.smartSaveStatus.empty()) {
            ImGui::TextColored(ImVec4(0.55f, 0.90f, 0.62f, 1.0f), "%s", g_State.smartSaveStatus.c_str());
            ImGui::Separator();
        }

        auto drawIconActionBtn = [&](const char* id, ImTextureID icon, const char* text, ImVec2 sz, ImVec4 bg, ImVec4 bgHov, ImVec4 txtCol) -> bool {
            ImGui::PushStyleColor(ImGuiCol_Button, bg);
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, bgHov);
            ImGui::PushStyleColor(ImGuiCol_Text, txtCol);
            bool clicked = ImGui::Button(id, sz);
            ImVec2 rMin = ImGui::GetItemRectMin();
            ImVec2 rMax = ImGui::GetItemRectMax();
            ImDrawList* bdl = ImGui::GetWindowDrawList();
            float cy = (rMin.y + rMax.y) * 0.5f;
            float iconSz = 15.0f;
            ImVec2 tSz = ImGui::CalcTextSize(text);
            float totalW = (icon ? (iconSz + (tSz.x > 0.0f ? 6.0f : 0.0f)) : 0.0f) + tSz.x;
            float startX = (rMin.x + rMax.x - totalW) * 0.5f;
            if (icon) {
                bdl->AddImage(icon, ImVec2(startX, cy - iconSz * 0.5f), ImVec2(startX + iconSz, cy + iconSz * 0.5f));
                startX += iconSz + 6.0f;
            }
            if (tSz.x > 0.0f) {
                bdl->AddText(ImVec2(startX, cy - tSz.y * 0.5f), ImGui::ColorConvertFloat4ToU32(txtCol), text);
            }
            ImGui::PopStyleColor(3);
            return clicked;
        };

        const ImVec4 kYellowLabel(0.95f, 0.82f, 0.45f, 1.0f);

        // --- WORLD MODE INSPECTOR ONLY (#21: never leak World Mode UI into other modes!) ---
        if (g_State.activeMode == EEditorMode::EngineTheme && g_State.floraBuilder.active) {
            DrawFloraBuilderRightPane(g_State.floraBuilder);
        }
        else if (g_State.activeMode == EEditorMode::World &&
            g_State.inspectorMode == WorldEditorState::EInspectorMode::Region &&
            g_State.selectedRegionIdx >= 0 && g_State.selectedRegionIdx < static_cast<int>(g_State.world.regions.size())) {
            int rIdx = g_State.selectedRegionIdx;
            WldRegionEntry& reg = g_State.world.regions[rIdx];

            bool anyLoaded = false;
            for (int cmIdx : reg.containsMapIndices) {
                if (g_State.loadedEditMapSet.count(cmIdx)) { anyLoaded = true; break; }
            }

            auto editStringField = [&](const char* label, const char* id, std::string& field) {
                char buf[256];
                snprintf(buf, sizeof(buf), "%s", field.c_str());
                ImGui::TextColored(kYellowLabel, "%s", label);
                ImGui::SetNextItemWidth(-1.0f);
                if (ImGui::InputText(id, buf, sizeof(buf))) {
                    if (field != buf) {
                        PushWorldUndo();
                        field = buf;
                        g_State.wldDirty = true;
                    }
                }
            };

            editStringField("Region Name", "##RegName", reg.name);
            editStringField("Display Name", "##RegDispName", reg.newDisplayName);

            ImGui::TextColored(kYellowLabel, "Region Def");
            ImGui::SetNextItemWidth(-1.0f);
            const char* curDefPreview = reg.regionDef.empty() ? "(None)" : reg.regionDef.c_str();
            if (ImGui::BeginCombo("##RegDefCombo", curDefPreview)) {
                ImGui::SetNextItemWidth(-1.0f);
                ImGui::InputTextWithHint("##RegDefSearch", "Search RegionDef...", g_State.regionDefFilter, sizeof(g_State.regionDefFilter));
                std::string dfLow = detail::ToLowerCopy(g_State.regionDefFilter);
                if (ImGui::Selectable("(None)", reg.regionDef.empty())) {
                    PushWorldUndo();
                    reg.regionDef.clear();
                    g_State.wldDirty = true;
                }
                for (const auto& defName : g_State.envSys.allRegionDefs) {
                    if (!dfLow.empty() && detail::ToLowerCopy(defName).find(dfLow) == std::string::npos) continue;
                    bool sel = (reg.regionDef == defName);
                    if (ImGui::Selectable(defName.c_str(), sel)) {
                        PushWorldUndo();
                        reg.regionDef = defName;
                        g_State.wldDirty = true;
                        ApplyEnvironmentThemeForRegionIndex(rIdx);
                    }
                    if (sel) ImGui::SetItemDefaultFocus();
                }
                ImGui::EndCombo();
            }

            bool appear = reg.appearOnWorldMap;
            if (ImGui::Checkbox("Appear On World Map", &appear)) {
                PushWorldUndo();
                reg.appearOnWorldMap = appear;
                g_State.wldDirty = true;
            }

            if (ImGui::CollapsingHeader("Minimap & World Map Offsets")) {
                editStringField("MiniMap Graphic", "##RegMMG", reg.miniMapGraphic);
                float sc = reg.miniMapScale;
                if (ImGui::DragFloat("MiniMap Scale", &sc, 0.02f, 0.05f, 10.0f, "%.2f")) {
                    if (ImGui::IsItemActivated()) PushWorldUndo();
                    reg.miniMapScale = sc;
                    g_State.wldDirty = true;
                }
                float mmOff[2] = { reg.miniMapOffsetX, reg.miniMapOffsetY };
                if (ImGui::DragFloat2("MiniMap Offset", mmOff, 0.5f)) {
                    if (ImGui::IsItemActivated()) PushWorldUndo();
                    reg.miniMapOffsetX = mmOff[0];
                    reg.miniMapOffsetY = mmOff[1];
                    g_State.wldDirty = true;
                }
                float wmOff[2] = { reg.worldMapOffsetX, reg.worldMapOffsetY };
                if (ImGui::DragFloat2("WorldMap Offset", wmOff, 0.5f)) {
                    if (ImGui::IsItemActivated()) PushWorldUndo();
                    reg.worldMapOffsetX = wmOff[0];
                    reg.worldMapOffsetY = wmOff[1];
                    g_State.wldDirty = true;
                }
                float ngOff[2] = { reg.nameGraphicOffsetX, reg.nameGraphicOffsetY };
                if (ImGui::DragFloat2("Name Graphic Offset", ngOff, 0.5f)) {
                    if (ImGui::IsItemActivated()) PushWorldUndo();
                    reg.nameGraphicOffsetX = ngOff[0];
                    reg.nameGraphicOffsetY = ngOff[1];
                    g_State.wldDirty = true;
                }
            }

            ImGui::Spacing();
            // Rule #3 & #7: 2.5x taller Contains / Visibility tables
            float tableMaxH = (std::max)(220.0f, ImGui::GetContentRegionAvail().y - 76.0f);
            if (ImGui::BeginTabBar("##WE_RegionMembershipTabs")) {
                char cTabLbl[64], sTabLbl[64];
                snprintf(cTabLbl, sizeof(cTabLbl), "Contains (%zu)###RegContainsTab", reg.containsMapIndices.size());
                snprintf(sTabLbl, sizeof(sTabLbl), "Visibility (%zu)###RegSeesTab", reg.seesMapIndices.size());

                if (ImGui::BeginTabItem(cTabLbl)) {
                    bool pickC = (g_State.map2DTool == EMap2DTool::PickRegionContains);
                    float pickBtnW = 76.0f;
                    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - pickBtnW - 4.0f);
                    if (ImGui::BeginCombo("##AddContainsCombo", "+ Add Map to Contains...")) {
                        ImGui::SetNextItemWidth(-1.0f);
                        ImGui::InputTextWithHint("##AddCFilter", "Filter maps...", g_State.addMapFilter, sizeof(g_State.addMapFilter));
                        std::string afLow = detail::ToLowerCopy(g_State.addMapFilter);
                        for (int mi = 0; mi < static_cast<int>(g_State.world.maps.size()); ++mi) {
                            const auto& wm = g_State.world.maps[mi];
                            if (wm.regionIndex == rIdx) continue;
                            if (!afLow.empty() && detail::ToLowerCopy(wm.shortName).find(afLow) == std::string::npos) continue;
                            char mlbl[192];
                            if (wm.regionIndex >= 0) {
                                snprintf(mlbl, sizeof(mlbl), "%s (from %s)##ac_%d", wm.shortName.c_str(), g_State.world.regions[wm.regionIndex].name.c_str(), mi);
                            }
                            else {
                                snprintf(mlbl, sizeof(mlbl), "%s##ac_%d", wm.shortName.c_str(), mi);
                            }
                            if (ImGui::Selectable(mlbl)) {
                                AddMapToRegionContains(rIdx, mi);
                            }
                        }
                        ImGui::EndCombo();
                    }
                    ImGui::SameLine(0.0f, 4.0f);
                    if (pickC) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.65f, 0.52f, 0.18f, 1.0f));
                    if (ImGui::Button(pickC ? "Picking..." : "Pick 2D##PickC", ImVec2(pickBtnW, 0.0f))) {
                        g_State.map2DTool = pickC ? EMap2DTool::None : EMap2DTool::PickRegionContains;
                        g_State.map2DToolTargetIdx = rIdx;
                        if (!pickC) g_State.viewMode = EViewMode::World2D;
                    }
                    if (pickC) ImGui::PopStyleColor();
                    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Click maps in 2D view to add to Contains (Right-Click / Esc to stop)");

                    int removeContainsIdx = -1;
                    float listH = (std::min)(450.0f, (std::max)(180.0f, tableMaxH - 30.0f));
                    if (ImGui::BeginChild("##WE_ContainsList", ImVec2(0.0f, listH), true)) {
                        for (int cmIdx : reg.containsMapIndices) {
                            if (cmIdx < 0 || cmIdx >= static_cast<int>(g_State.world.maps.size())) continue;
                            const auto& cm = g_State.world.maps[cmIdx];
                            ImGui::PushID(cmIdx + 10000);
                            if (ImGui::SmallButton("-")) removeContainsIdx = cmIdx;
                            ImGui::SameLine();
                            if (ImGui::Selectable(cm.shortName.c_str(), g_State.selectedMapIdx == cmIdx)) {
                                g_State.selectedMapIdx = cmIdx;
                                g_State.inspectorMode = WorldEditorState::EInspectorMode::Map;
                            }
                            ImGui::PopID();
                        }
                    }
                    ImGui::EndChild();
                    if (removeContainsIdx >= 0) RemoveMapFromRegionContains(rIdx, removeContainsIdx);
                    ImGui::EndTabItem();
                }

                if (ImGui::BeginTabItem(sTabLbl)) {
                    bool pickS = (g_State.map2DTool == EMap2DTool::PickRegionSees);
                    float pickBtnW = 76.0f;
                    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - pickBtnW - 4.0f);
                    if (ImGui::BeginCombo("##AddSeesCombo", "+ Add Map to Visibility...")) {
                        ImGui::SetNextItemWidth(-1.0f);
                        ImGui::InputTextWithHint("##AddSFilter", "Filter maps...", g_State.addMapFilter, sizeof(g_State.addMapFilter));
                        std::string afLow = detail::ToLowerCopy(g_State.addMapFilter);
                        for (int mi = 0; mi < static_cast<int>(g_State.world.maps.size()); ++mi) {
                            const auto& wm = g_State.world.maps[mi];
                            if (std::find(reg.seesMapIndices.begin(), reg.seesMapIndices.end(), mi) != reg.seesMapIndices.end()) continue;
                            if (!afLow.empty() && detail::ToLowerCopy(wm.shortName).find(afLow) == std::string::npos) continue;
                            char mlbl[192];
                            snprintf(mlbl, sizeof(mlbl), "%s##as_%d", wm.shortName.c_str(), mi);
                            if (ImGui::Selectable(mlbl)) {
                                AddMapToRegionSees(rIdx, mi);
                            }
                        }
                        ImGui::EndCombo();
                    }
                    ImGui::SameLine(0.0f, 4.0f);
                    if (pickS) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.25f, 0.55f, 0.72f, 1.0f));
                    if (ImGui::Button(pickS ? "Picking..." : "Pick 2D##PickS", ImVec2(pickBtnW, 0.0f))) {
                        g_State.map2DTool = pickS ? EMap2DTool::None : EMap2DTool::PickRegionSees;
                        g_State.map2DToolTargetIdx = rIdx;
                        if (!pickS) g_State.viewMode = EViewMode::World2D;
                    }
                    if (pickS) ImGui::PopStyleColor();
                    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Click maps in 2D view to add to Visibility (Right-Click / Esc to stop)");

                    int removeSeesIdx = -1;
                    float listH = (std::min)(450.0f, (std::max)(180.0f, tableMaxH - 30.0f));
                    if (ImGui::BeginChild("##WE_SeesList", ImVec2(0.0f, listH), true)) {
                        for (int smIdx : reg.seesMapIndices) {
                            if (smIdx < 0 || smIdx >= static_cast<int>(g_State.world.maps.size())) continue;
                            const auto& sm = g_State.world.maps[smIdx];
                            ImGui::PushID(smIdx + 20000);
                            if (ImGui::SmallButton("-")) removeSeesIdx = smIdx;
                            ImGui::SameLine();
                            if (ImGui::Selectable(sm.shortName.c_str(), g_State.selectedMapIdx == smIdx)) {
                                g_State.selectedMapIdx = smIdx;
                                g_State.inspectorMode = WorldEditorState::EInspectorMode::Map;
                            }
                            ImGui::PopID();
                        }
                    }
                    ImGui::EndChild();
                    if (removeSeesIdx >= 0) RemoveMapFromRegionSees(rIdx, removeSeesIdx);
                    ImGui::EndTabItem();
                }
                ImGui::EndTabBar();
            }

            // Bottom Load/Unload icon button + Delete icon button (#7)
            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();
            float delW = 34.0f;
            float loadW = ImGui::GetContentRegionAvail().x - delW - 6.0f;
            if (!anyLoaded) {
                if (drawIconActionBtn("##RegLoadBtn", g_LoadTexture, "Load Region", ImVec2(loadW, 28.0f),
                        ImVec4(0.18f, 0.52f, 0.30f, 0.95f), ImVec4(0.24f, 0.65f, 0.38f, 1.0f), ImVec4(0.95f, 0.98f, 0.95f, 1.0f))) {
                    LoadRegionIn3D(rIdx, false, false, true, false);
                }
            }
            else {
                if (drawIconActionBtn("##RegUnloadBtn", g_UnloadTexture, "Unload Region", ImVec2(loadW, 28.0f),
                        ImVec4(0.58f, 0.38f, 0.14f, 0.95f), ImVec4(0.72f, 0.48f, 0.18f, 1.0f), ImVec4(0.98f, 0.95f, 0.90f, 1.0f))) {
                    RequestUnloadMapOrRegion(true, rIdx);
                }
            }
            ImGui::SameLine(0.0f, 6.0f);
            if (drawIconActionBtn("##RegDelBtn", g_DeleteTexture, "", ImVec2(delW, 28.0f),
                    ImVec4(0.52f, 0.16f, 0.16f, 0.95f), ImVec4(0.68f, 0.22f, 0.22f, 1.0f), ImVec4(1.0f, 1.0f, 1.0f, 1.0f))) {
                g_State.openDeleteConfirmModal = true;
                g_State.deleteConfirmIsRegion = true;
                g_State.deleteConfirmIdx = rIdx;
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Delete Region");
        }
        // --- BATCH MAP PROPERTIES (multi-selection in 2D World Mode) ---
        else if (g_State.activeMode == EEditorMode::World &&
                 g_State.inspectorMode == WorldEditorState::EInspectorMode::Map &&
                 g_State.selectedMapIndices.size() > 1) {
            auto batchList = GetSelectedMapList();
            int minX = INT_MAX, minY = INT_MAX, maxX = INT_MIN, maxY = INT_MIN;
            for (int bi : batchList) {
                const auto& bm = g_State.world.maps[bi];
                minX = (std::min)(minX, bm.mapX);
                minY = (std::min)(minY, bm.mapY);
                maxX = (std::max)(maxX, bm.mapX + bm.sizeX);
                maxY = (std::max)(maxY, bm.mapY + bm.sizeY);
            }
            ImGui::TextColored(kYellowLabel, "%zu Maps Selected", batchList.size());
            ImGui::TextDisabled("Bounds: [%d, %d] (%dx%d m)", minX, minY, maxX - minX, maxY - minY);
            ImGui::TextDisabled("Ctrl+Click toggle | Shift+Drag box");
            ImGui::Separator();
            ImGui::Spacing();

            bool movingBatch = (g_State.map2DTool == EMap2DTool::MoveMap &&
                                g_State.selectedMapIndices.count(g_State.map2DToolTargetIdx) > 0);
            if (movingBatch) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.62f, 0.50f, 0.22f, 1.0f));
            if (ImGui::Button(movingBatch ? "Move Batch (Click 2D)" : "Move Selected", ImVec2(-1.0f, 26.0f))) {
                switchTo2DMode();
                g_State.map2DTool = movingBatch ? EMap2DTool::None : EMap2DTool::MoveMap;
                g_State.map2DToolTargetIdx = movingBatch ? -1 : batchList.front();
            }
            if (movingBatch) ImGui::PopStyleColor();

            ImGui::Spacing();
            ImGui::TextColored(kYellowLabel, "Batch Rotate");
            auto runBatchRot = [&](int op, const char* msg) {
                std::string err;
                if (RotateMapsBatchInWorld(batchList, op, err)) {
                    g_State.batchTransformStatus = msg;
                    g_State.lastError.clear();
                }
                else {
                    g_State.batchTransformStatus = "Error: " + err;
                    g_State.lastError = err;
                }
            };
            float w3 = (ImGui::GetContentRegionAvail().x - 8.0f) / 3.0f;
            if (ImGui::Button("90° CW", ImVec2(w3, 26.0f))) runBatchRot(0, "Rotated batch 90° CW.");
            ImGui::SameLine(0, 4);
            if (ImGui::Button("90° CCW", ImVec2(w3, 26.0f))) runBatchRot(1, "Rotated batch 90° CCW.");
            ImGui::SameLine(0, 4);
            if (ImGui::Button("180°", ImVec2(w3, 26.0f))) runBatchRot(2, "Rotated batch 180°.");

            if (!g_State.batchTransformStatus.empty()) {
                ImGui::Spacing();
                ImGui::TextWrapped("%s", g_State.batchTransformStatus.c_str());
            }

            ImGui::Spacing();
            ImGui::Separator();
            ImGui::TextColored(kYellowLabel, "Selected Maps");
            float listH = (std::max)(80.0f, ImGui::GetContentRegionAvail().y - 38.0f);
            if (ImGui::BeginChild("##WE_BatchMapList", ImVec2(0.0f, listH), true)) {
                for (int bi : batchList) {
                    const auto& bm = g_State.world.maps[bi];
                    ImGui::Text("%s  (%d, %d)", bm.shortName.c_str(), bm.mapX, bm.mapY);
                }
            }
            ImGui::EndChild();
            if (ImGui::Button("Clear Selection", ImVec2(-1.0f, 24.0f))) {
                ClearMultiMapSelection();
                g_State.inspectorMode = WorldEditorState::EInspectorMode::None;
            }
        }
        // --- MAP PROPERTIES (#6, strictly World Mode #21) ---
        else if (g_State.activeMode == EEditorMode::World &&
                 g_State.inspectorMode == WorldEditorState::EInspectorMode::Map &&
                 g_State.selectedMapIdx >= 0 && g_State.selectedMapIdx < static_cast<int>(g_State.world.maps.size())) {
            int selIdx = g_State.selectedMapIdx;
            auto& m = g_State.world.maps[selIdx];
            bool isLocked = g_State.loadedEditMapSet.count(selIdx) > 0;

            if (g_State.renameEditingMapIdx != selIdx) {
                g_State.renameEditingMapIdx = selIdx;
                snprintf(g_State.renameMapBuf, sizeof(g_State.renameMapBuf), "%s", m.shortName.c_str());
                g_State.renameError.clear();
            }

            // Level Name (stem only, syncs regions on commit)
            ImGui::TextColored(kYellowLabel, "Level Name");
            ImGui::SetNextItemWidth(-1.0f);
            bool enterPressed = ImGui::InputText("##MapLevelName", g_State.renameMapBuf, sizeof(g_State.renameMapBuf), ImGuiInputTextFlags_EnterReturnsTrue);
            if (enterPressed || (ImGui::IsItemDeactivatedAfterEdit() && m.shortName != g_State.renameMapBuf)) {
                std::string rErr;
                if (!RenameMapInWorld(selIdx, g_State.renameMapBuf, rErr)) {
                    g_State.renameError = rErr;
                    snprintf(g_State.renameMapBuf, sizeof(g_State.renameMapBuf), "%s", m.shortName.c_str());
                }
                else {
                    g_State.renameError.clear();
                    snprintf(g_State.renameMapBuf, sizeof(g_State.renameMapBuf), "%s", m.shortName.c_str());
                }
            }
            if (!g_State.renameError.empty()) {
                ImGui::TextColored(ImVec4(1.0f, 0.45f, 0.35f, 1.0f), "%s", g_State.renameError.c_str());
            }

            // Level Script Name
            ImGui::TextColored(kYellowLabel, "Level Script Name");
            char scriptBuf[128];
            snprintf(scriptBuf, sizeof(scriptBuf), "%s", m.levelScriptName.c_str());
            ImGui::SetNextItemWidth(-1.0f);
            if (ImGui::InputText("##MapScriptName", scriptBuf, sizeof(scriptBuf))) {
                if (m.levelScriptName != scriptBuf) {
                    PushWorldUndo();
                    m.levelScriptName = scriptBuf;
                    g_State.wldDirty = true;
                }
            }

            // Is Sea -- Loaded On Player Proximity
            bool isSea = m.isSea;
            if (ImGui::Checkbox("Is Sea", &isSea)) {
                PushWorldUndo();
                m.isSea = isSea;
                g_State.wldDirty = true;
            }
            ImGui::SameLine();
            bool prox = m.loadedOnPlayerProximity;
            if (ImGui::Checkbox("Loaded On Player Proximity", &prox)) {
                PushWorldUndo();
                m.loadedOnPlayerProximity = prox;
                g_State.wldDirty = true;
            }

            // Collapsible Info tab (UID, Coordinates, File Path — NO DISK OK / TNG OK)
            ImGui::Spacing();
            if (ImGui::CollapsingHeader("Info")) {
                ImGui::Text("Level UID: %d", m.mapUID);
                ImGui::Text("Level Coordinates: [%d, %d] (%dx%d m)", m.mapX, m.mapY, m.sizeX, m.sizeY);
                ImGui::TextWrapped("Level File Path: %s", m.levelName.c_str());
            }

            // Copy | Move | Transform buttons
            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();
            bool movingThis = (g_State.map2DTool == EMap2DTool::MoveMap && g_State.map2DToolTargetIdx == selIdx);
            bool resizingThis = (g_State.map2DTool == EMap2DTool::ResizeMap && g_State.map2DToolTargetIdx == selIdx);

            if (ImGui::Button("Copy...", ImVec2(-1.0f, 26.0f))) {
                g_State.openCopyModal = true;
                g_State.copyTargetMapIdx = selIdx;
            }

            if (movingThis) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.62f, 0.50f, 0.22f, 1.0f));
            if (ImGui::Button(movingThis ? "Move (Active - Click 2D)" : "Move", ImVec2(-1.0f, 26.0f))) {
                switchTo2DMode();
                g_State.map2DTool = movingThis ? EMap2DTool::None : EMap2DTool::MoveMap;
                g_State.map2DToolTargetIdx = movingThis ? -1 : selIdx;
            }
            if (movingThis) ImGui::PopStyleColor();

            if (resizingThis) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.62f, 0.50f, 0.22f, 1.0f));
            if (ImGui::Button(resizingThis ? "Transform (Resize Active)..." : "Transform...", ImVec2(-1.0f, 26.0f))) {
                g_State.openTransformModal = true;
                g_State.transformTargetMapIdx = selIdx;
                g_State.transformStatus.clear();
            }
            if (resizingThis) ImGui::PopStyleColor();

            // Bottom colored Load/Unload icon button + Delete icon button
            float remY = ImGui::GetContentRegionAvail().y;
            if (remY > 44.0f) ImGui::Dummy(ImVec2(0.0f, remY - 40.0f));
            ImGui::Separator();
            ImGui::Spacing();
            float delW = 34.0f;
            float loadW = ImGui::GetContentRegionAvail().x - delW - 6.0f;
            if (!isLocked) {
                ImGui::BeginDisabled(!m.levExistsOnDisk);
                const char* loadLbl = (m.regionIndex >= 0) ? "Load Region" : "Load Map";
                if (drawIconActionBtn("##MapLoadBtn", g_LoadTexture, loadLbl, ImVec2(loadW, 28.0f),
                        ImVec4(0.18f, 0.52f, 0.30f, 0.95f), ImVec4(0.24f, 0.65f, 0.38f, 1.0f), ImVec4(0.95f, 0.98f, 0.95f, 1.0f))) {
                    LoadMapOrParentRegion(selIdx, true, false, false);
                }
                ImGui::EndDisabled();
            }
            else {
                const char* unloadLbl = (m.regionIndex >= 0) ? "Unload Region" : "Unload Map";
                if (drawIconActionBtn("##MapUnloadBtn", g_UnloadTexture, unloadLbl, ImVec2(loadW, 28.0f),
                        ImVec4(0.58f, 0.38f, 0.14f, 0.95f), ImVec4(0.72f, 0.48f, 0.18f, 1.0f), ImVec4(0.98f, 0.95f, 0.90f, 1.0f))) {
                    RequestUnloadMapOrRegion(false, selIdx);
                }
            }
            ImGui::SameLine(0.0f, 6.0f);
            if (drawIconActionBtn("##MapDelBtn", g_DeleteTexture, "", ImVec2(delW, 28.0f),
                    ImVec4(0.52f, 0.16f, 0.16f, 0.95f), ImVec4(0.68f, 0.22f, 0.22f, 1.0f), ImVec4(1.0f, 1.0f, 1.0f, 1.0f))) {
                g_State.openDeleteConfirmModal = true;
                g_State.deleteConfirmIsRegion = false;
                g_State.deleteConfirmIdx = selIdx;
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Delete Map");
        }
        else if (g_State.activeMode == EEditorMode::World) {
            ImGui::TextDisabled("Select a region or map to inspect its properties.");
        }

        // Thing Mode Right Inspector (Selected Thing Properties/Links/CTCs/Anim)
        if (g_State.viewMode == EViewMode::Landscape3D && g_State.activeMode == EEditorMode::Thing) {
            auto& te = g_State.thingEditor;
            auto& objs = g_State.renderer3D.GetObjects();
            auto& sections = g_State.renderer3D.GetQuestSections();

            {
                auto& things = objs.GetThings();
                auto& recs = objs.GetTngRecords();
                int selIdx = g_State.gizmo.selectedThingIdx;

                if (selIdx >= 0 && selIdx < static_cast<int>(recs.size()) && selIdx < static_cast<int>(things.size())) {
                    auto& rec = recs[selIdx];
                    auto& th = things[selIdx];
                    const ObjectGraphicDef* selDef = g_State.assets.objectDefs.Find(rec.defType);

                    // Scrollable body leaving room at bottom of entire Right Window for pinned Copy & Delete icon buttons (#6)
                    if (ImGui::BeginChild("##WE_ThingInspBody", ImVec2(0.0f, -38.0f), false)) {
                    ImGui::TextColored(ImVec4(0.95f, 0.82f, 0.45f, 1.0f), "Thing Inspector");
                    ImGui::TextWrapped("%s", rec.defType.c_str());

                    // Editable UID + Regenerate icon button (loop.png) that updates all references in .tng & .gtg (#5)
                    {
                        char uidBuf[32];
                        snprintf(uidBuf, sizeof(uidBuf), "%llu", static_cast<unsigned long long>(rec.uid));
                        ImGui::AlignTextToFramePadding();
                        ImGui::TextDisabled("UID");
                        ImGui::SameLine();
                        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - 32.0f);
                        if (ImGui::InputText("##ThingUIDEdit", uidBuf, sizeof(uidBuf), ImGuiInputTextFlags_CharsDecimal | ImGuiInputTextFlags_EnterReturnsTrue)) {
                            uint64_t newUid = tng_detail::ParseUidVal(uidBuf);
                            if (newUid != 0 && newUid != rec.uid) {
                                te.PushSnapshotBeforeEdit(objs, "Change Thing UID");
                                objs.ReplaceThingUIDEverywhere(selIdx, newUid, g_State.world.filePath);
                            }
                        }
                        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Edit UID and press Enter (updates all references in .tng & .gtg)");
                        ImGui::SameLine(0.0f, 4.0f);
                        if (drawIconActionBtn("##RegenUIDBtn", g_LoopTexture, g_LoopTexture ? "" : "R", ImVec2(26.0f, 24.0f),
                                ImVec4(0.22f, 0.25f, 0.32f, 1.0f), ImVec4(0.35f, 0.40f, 0.50f, 1.0f), ImVec4(0.95f, 0.88f, 0.55f, 1.0f))) {
                            te.PushSnapshotBeforeEdit(objs, "Regenerate Thing UID");
                            uint64_t freshUid = objs.GenerateUniqueThingUID();
                            objs.ReplaceThingUIDEverywhere(selIdx, freshUid, g_State.world.filePath);
                        }
                        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Regenerate UID & update all .tng/.gtg references");
                    }

                    if (ImGui::BeginTabBar("##WE_ThingPropTabs")) {
                        // --- TAB 1: CORE PROPERTIES, TRANSFORM & CONTEXTUAL INLINE LINKS (#20) ---
                        if (ImGui::BeginTabItem("Properties")) {
                            auto editStr = [&](const char* lbl, const char* id, std::string& field, bool resync3D) {
                                char buf[256];
                                snprintf(buf, sizeof(buf), "%s", field.c_str());
                                ImGui::TextDisabled("%s", lbl);
                                ImGui::SetNextItemWidth(-1.0f);
                                if (ImGui::InputText(id, buf, sizeof(buf))) {
                                    if (field != buf) {
                                        if (ImGui::IsItemActivated()) te.PushSnapshotBeforeEdit(objs, std::string("Edit ") + lbl);
                                        field = buf;
                                        objs.MarkThingMapDirty(selIdx);
                                        if (resync3D) objs.SyncThingFromRecord(selIdx);
                                    }
                                }
                            };

                            editStr("ScriptName", "##ThScrName", rec.scriptName, false);
                            editStr("ScriptData", "##ThScrData", rec.scriptData, false);
                            editStr("Category (NewThing)", "##ThCat", rec.category, true);

                            // Quest Section combo (existing sections + registered FinalAlbion.qst quests)
                            ImGui::TextDisabled("Quest Section");
                            ImGui::SetNextItemWidth(-1.0f);
                            if (ImGui::BeginCombo("##ThSecCombo", rec.sectionName.c_str())) {
                                if (ImGui::Selectable("NULL", rec.sectionName == "NULL")) {
                                    te.PushSnapshotBeforeEdit(objs, "Change Quest Section");
                                    rec.sectionName = "NULL";
                                    objs.SyncThingFromRecord(selIdx);
                                }
                                for (const auto& s : sections) {
                                    if (s.name == "NULL") continue;
                                    if (ImGui::Selectable(s.name.c_str(), rec.sectionName == s.name)) {
                                        te.PushSnapshotBeforeEdit(objs, "Change Quest Section");
                                        rec.sectionName = s.name;
                                        objs.SyncThingFromRecord(selIdx);
                                    }
                                }
                                ImGui::EndCombo();
                            }

                            if (ImGui::DragInt("Player", &rec.player, 1, -1, 16)) {
                                objs.MarkThingMapDirty(selIdx);
                            }
                            if (ImGui::Checkbox("Game Persistent", &rec.thingGamePersistent)) objs.MarkThingMapDirty(selIdx);
                            ImGui::SameLine();
                            if (ImGui::Checkbox("Level Persistent", &rec.thingLevelPersistent)) objs.MarkThingMapDirty(selIdx);

                            float sc = rec.hasObjectScale ? rec.objectScale : 1.0f;
                            if (ImGui::DragFloat("Scale", &sc, 0.02f, 0.05f, 20.0f, "%.2f")) {
                                rec.hasObjectScale = true;
                                rec.objectScale = sc;
                                th.thingScale = sc;
                                objs.UpdateSingleThingTransform(selIdx);
                            }
                            if (ImGui::DragFloat("Health", &rec.health, 0.05f, 0.0f, 10000.0f, "%.2f")) {
                                rec.hasHealth = true;
                                objs.MarkThingMapDirty(selIdx);
                            }

                            ImGui::Separator();
                            float pos[3] = { th.worldPos.x, th.worldPos.y, th.worldPos.z };
                            if (ImGui::DragFloat3("Position", pos, 0.1f)) {
                                th.worldPos = { pos[0], pos[1], pos[2] };
                                objs.UpdateSingleThingTransform(selIdx);
                            }
                            float yawDeg = std::atan2(th.fwd.x, th.fwd.y) * 180.0f / 3.14159265f;
                            if (yawDeg < 0.0f) yawDeg += 360.0f;
                            bool yawEdited = false;
                            ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x * 0.50f);
                            if (ImGui::SliderFloat("##InspYawSlider", &yawDeg, 0.0f, 360.0f, "%.1f°")) {
                                yawEdited = true;
                            }
                            ImGui::SameLine();
                            ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - 62.0f);
                            if (ImGui::InputFloat("Yaw (deg)", &yawDeg, 0.0f, 0.0f, "%.1f")) {
                                yawEdited = true;
                            }
                            if (yawEdited) {
                                yawDeg = std::fmod(yawDeg, 360.0f);
                                if (yawDeg < 0.0f) yawDeg += 360.0f;
                                float r = yawDeg * 3.14159265f / 180.0f;
                                th.fwd = { std::sin(r), std::cos(r), 0.0f };
                                objs.UpdateSingleThingTransform(selIdx);
                            }
                            if (ImGui::Button("Align to Ground Slope", ImVec2(-1.0f, 0.0f))) {
                                ObjectRenderer::UndoTransform u;
                                u.thingIndex = selIdx;
                                u.oldPos = th.worldPos; u.oldFwd = th.fwd; u.oldUp = th.up; u.oldScale = th.thingScale;
                                if (GizmoController::AlignThingToGroundSlope(objs, selIdx, g_State.renderer3D)) {
                                    u.newPos = th.worldPos; u.newFwd = th.fwd; u.newUp = th.up; u.newScale = th.thingScale;
                                    objs.PushUndo(u);
                                }
                            }

                            // --- CONTEXTUAL INLINE LINKING BUTTONS (matching FableWin CEditThingPropertyDialog #20) ---
                            auto viableLinks = ThingEditor::GetViableAttachModes(rec, selDef);
                            if (!viableLinks.empty()) {
                                ImGui::Separator();
                                ImGui::TextColored(ImVec4(0.95f, 0.82f, 0.45f, 1.0f), "Links & Attachments");
                                if (te.isAttaching && te.attachSourceIdx == selIdx) {
                                    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.18f, 0.45f, 0.72f, 1.0f));
                                    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.24f, 0.56f, 0.88f, 1.0f));
                                    if (ImGui::Button("Stop Attaching (ESC)", ImVec2(-1.0f, 24.0f))) {
                                        te.StopAttaching();
                                    }
                                    ImGui::PopStyleColor(2);
                                }
                                for (size_t li = 0; li < viableLinks.size(); ++li) {
                                    const auto& opt = viableLinks[li];
                                    bool activeThis = (te.isAttaching && te.attachSourceIdx == selIdx &&
                                                       te.attachMode == opt.mode && te.attachSourceIsContainer == opt.sourceIsOwnerOrContainer);
                                    if (activeThis) {
                                        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.20f, 0.52f, 0.32f, 1.0f));
                                    }
                                    ImGui::PushID(static_cast<int>(li) + 6000);
                                    if (ImGui::Button(opt.buttonLabel, ImVec2(-1.0f, 0.0f))) {
                                        if (activeThis) te.StopAttaching();
                                        else te.StartAttaching(selIdx, opt.mode, opt.sourceIsOwnerOrContainer, opt.buttonLabel);
                                    }
                                    ImGui::PopID();
                                    if (activeThis) ImGui::PopStyleColor();
                                }
                            }

                            if (!rec.extraProps.empty() && ImGui::CollapsingHeader("Extra Top-Level Props")) {
                                int rmIdx = -1;
                                for (int pi = 0; pi < static_cast<int>(rec.extraProps.size()); ++pi) {
                                    ImGui::PushID(pi + 4000);
                                    // Label on top + [X] remove button so wide keys never clip off the right edge (#2)
                                    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.45f, 0.16f, 0.16f, 0.90f));
                                    if (ImGui::SmallButton("-")) rmIdx = pi;
                                    ImGui::PopStyleColor();
                                    ImGui::SameLine();
                                    ImGui::TextDisabled("%s", rec.extraProps[pi].key.c_str());
                                    char vbuf[256];
                                    snprintf(vbuf, sizeof(vbuf), "%s", rec.extraProps[pi].value.c_str());
                                    ImGui::SetNextItemWidth(-1.0f);
                                    if (ImGui::InputText("##ExtraPropVal", vbuf, sizeof(vbuf))) {
                                        rec.extraProps[pi].value = vbuf;
                                        objs.MarkThingMapDirty(selIdx);
                                    }
                                    ImGui::PopID();
                                }
                                if (rmIdx >= 0) {
                                    te.PushSnapshotBeforeEdit(objs, "Remove Extra Prop");
                                    rec.extraProps.erase(rec.extraProps.begin() + rmIdx);
                                    objs.MarkThingMapDirty(selIdx);
                                }
                            }
                            ImGui::EndTabItem();
                        }

                        // --- TAB 2: CTC COMPONENTS (ADD / REMOVE / EDIT ALL PROPS + PARTICLE EFFECT PICKER #24) ---
                        if (ImGui::BeginTabItem("CTCs")) {
                            const auto& templates = GetKnownCtcTemplates();
                            ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - 32.0f);
                            const char* tplPrev = (te.addCtcTemplateIdx >= 0 && te.addCtcTemplateIdx < static_cast<int>(templates.size()))
                                ? templates[te.addCtcTemplateIdx].name : "CTCEditor";
                            if (ImGui::BeginCombo("##AddCtcCombo", tplPrev)) {
                                for (int ti = 0; ti < static_cast<int>(templates.size()); ++ti) {
                                    bool sel = (te.addCtcTemplateIdx == ti);
                                    if (ImGui::Selectable(templates[ti].name, sel)) te.addCtcTemplateIdx = ti;
                                    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", templates[ti].description);
                                }
                                ImGui::EndCombo();
                            }
                            ImGui::SameLine();
                            bool addCtcClicked = false;
                            if (g_AddTexture) {
                                addCtcClicked = ImGui::ImageButton("##AddCtcBtn", g_AddTexture, ImVec2(16.0f, 16.0f),
                                    ImVec2(0, 0), ImVec2(1, 1), ImVec4(0, 0, 0, 0), ImVec4(0.95f, 0.82f, 0.45f, 1.0f));
                            }
                            else {
                                addCtcClicked = ImGui::Button("+", ImVec2(24.0f, 0.0f));
                            }
                            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Add selected CTC component");
                            if (addCtcClicked) {
                                const auto& tpl = templates[te.addCtcTemplateIdx];
                                te.PushSnapshotBeforeEdit(objs, std::string("Add ") + tpl.name);
                                auto& blk = rec.GetOrAddCtc(tpl.name);
                                for (const auto& dp : tpl.defaultProps) {
                                    if (blk.GetProp(dp.key).empty()) blk.SetProp(dp.key, dp.value);
                                }
                                objs.SyncThingFromRecord(selIdx);
                            }
                            ImGui::Separator();

                            int removeCtcIdx = -1;
                            int jumpToThingIdx = -1;
                            for (int ci = 0; ci < static_cast<int>(rec.ctcs.size()); ++ci) {
                                auto& ctc = rec.ctcs[ci];
                                ImGui::PushID(ci + 1000);

                                // CTC tabs default to COLLAPSED (#5) + red [-] button directly in the header bar (#9)
                                ImVec2 hdrStart = ImGui::GetCursorScreenPos();
                                float hdrRight = ImGui::GetWindowPos().x + ImGui::GetWindowContentRegionMax().x;
                                bool open = ImGui::CollapsingHeader(ctc.name.c_str(), ImGuiTreeNodeFlags_AllowOverlap);
                                ImVec2 afterHdr = ImGui::GetCursorScreenPos();
                                ImGui::SetCursorScreenPos(ImVec2(hdrRight - 22.0f, hdrStart.y + 1.0f));
                                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.55f, 0.16f, 0.16f, 0.95f));
                                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.75f, 0.22f, 0.22f, 1.0f));
                                if (ImGui::SmallButton("-##RmCtc")) removeCtcIdx = ci;
                                ImGui::PopStyleColor(2);
                                if (ImGui::IsItemHovered()) ImGui::SetTooltip("Remove %s", ctc.name.c_str());
                                ImGui::SetCursorScreenPos(afterHdr);
                                ImGui::Dummy(ImVec2(0.0f, 0.0f));

                                if (open) {
                                    // Dedicated Camera Point CTC UI (Preview, Fixed Angle Capture & Intuitive Spline Authoring)
                                    bool isCameraCtc = (ctc.name == "CTCCameraPointFixedPoint" ||
                                                        ctc.name == "CTCCameraPointScripted" ||
                                                        ctc.name == "CTCCameraPointScriptedSpline");
                                    if (isCameraCtc) {
                                        bool isPreviewingThis = (te.camPreviewActive && te.camPreviewThingIdx == selIdx);
                                        if (isPreviewingThis) {
                                            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.65f, 0.22f, 0.22f, 1.0f));
                                            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.80f, 0.28f, 0.28f, 1.0f));
                                            if (ImGui::Button("Exit Camera Preview (ESC)", ImVec2(-1.0f, 0.0f))) {
                                                te.ExitCameraPreview(g_State.renderer3D);
                                            }
                                            ImGui::PopStyleColor(2);
                                        }
                                        else {
                                            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.60f, 0.48f, 0.20f, 1.0f));
                                            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.76f, 0.62f, 0.26f, 1.0f));
                                            ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.05f, 0.05f, 0.05f, 1.0f));
                                            if (ImGui::Button("Preview Through Camera", ImVec2(-1.0f, 0.0f))) {
                                                te.EnterCameraPreview(g_State.renderer3D, selIdx, false);
                                            }
                                            ImGui::PopStyleColor(3);
                                        }

                                        if (ctc.name == "CTCCameraPointFixedPoint") {
                                            ImGui::BeginDisabled(isPreviewingThis);
                                            if (ImGui::Button("Capture Pos & Angle From View", ImVec2(-1.0f, 0.0f))) {
                                                te.PushSnapshotBeforeEdit(objs, "Capture Fixed Camera");
                                                const auto& tfiles = objs.GetTngFiles();
                                                if (rec.mapIndex >= 0 && rec.mapIndex < static_cast<int>(tfiles.size())) {
                                                    const auto& fm = tfiles[rec.mapIndex];
                                                    rec.posFable = {
                                                        (g_State.renderer3D.camPos.x - fm.baseX) / (fm.stepX > 1e-5f ? fm.stepX : 1.0f),
                                                        (g_State.renderer3D.camPos.z - fm.baseZ) / (fm.stepZ > 1e-5f ? fm.stepZ : 1.0f),
                                                        g_State.renderer3D.camPos.y
                                                    };
                                                }
                                                DirectX::XMFLOAT3 fwdF = ThingEditor::DXToFable(ThingEditor::GetEditorCamForwardDX(g_State.renderer3D));
                                                ctc.SetProp("LookVector.X", ThingEditor::FormatFloatClean(fwdF.x));
                                                ctc.SetProp("LookVector.Y", ThingEditor::FormatFloatClean(fwdF.y));
                                                ctc.SetProp("LookVector.Z", ThingEditor::FormatFloatClean(fwdF.z));
                                                objs.SyncThingFromRecord(selIdx);
                                            }
                                            if (ImGui::Button("Set Angle Only From View", ImVec2(-1.0f, 0.0f))) {
                                                te.PushSnapshotBeforeEdit(objs, "Set Fixed Camera Angle");
                                                DirectX::XMFLOAT3 fwdF = ThingEditor::DXToFable(ThingEditor::GetEditorCamForwardDX(g_State.renderer3D));
                                                ctc.SetProp("LookVector.X", ThingEditor::FormatFloatClean(fwdF.x));
                                                ctc.SetProp("LookVector.Y", ThingEditor::FormatFloatClean(fwdF.y));
                                                ctc.SetProp("LookVector.Z", ThingEditor::FormatFloatClean(fwdF.z));
                                                objs.MarkThingMapDirty(selIdx);
                                            }
                                            ImGui::EndDisabled();
                                            float fovDeg = tng_detail::ParseFloatVal(ctc.GetProp("FOV"), 72.0f);
                                            if (fovDeg > 0.01f && fovDeg <= 2.0f) fovDeg *= 360.0f;
                                            if (ImGui::SliderFloat("Camera FOV##FixCamFov", &fovDeg, 15.0f, 110.0f, "%.1f deg")) {
                                                ctc.SetProp("FOV", ThingEditor::FormatFloatClean(fovDeg));
                                                objs.MarkThingMapDirty(selIdx);
                                            }
                                            bool trk = tng_detail::ParseBoolVal(ctc.GetProp("TrackThing"));
                                            if (ImGui::Checkbox("Track Target Thing##FixCamTrk", &trk)) {
                                                te.PushSnapshotBeforeEdit(objs, "Toggle TrackThing");
                                                ctc.SetProp("TrackThing", trk ? "TRUE" : "FALSE");
                                                objs.MarkThingMapDirty(selIdx);
                                            }
                                        }
                                        else if (ctc.name == "CTCCameraPointScripted") {
                                            float halfW = (ImGui::GetContentRegionAvail().x - 6.0f) * 0.5f;
                                            ImGui::BeginDisabled(isPreviewingThis);
                                            if (ImGui::Button("Set Start From View", ImVec2(halfW, 0.0f))) {
                                                te.PushSnapshotBeforeEdit(objs, "Set Scripted Start");
                                                DirectX::XMFLOAT3 rel = ThingEditor::WorldDeltaDXToRelFable(g_State.renderer3D.camPos, th.worldPos);
                                                DirectX::XMFLOAT3 fwdF = ThingEditor::DXToFable(ThingEditor::GetEditorCamForwardDX(g_State.renderer3D));
                                                ctc.SetProp("StartPos.X", ThingEditor::FormatFloatClean(rel.x));
                                                ctc.SetProp("StartPos.Y", ThingEditor::FormatFloatClean(rel.y));
                                                ctc.SetProp("StartPos.Z", ThingEditor::FormatFloatClean(rel.z));
                                                ctc.SetProp("LookDirection.X", ThingEditor::FormatFloatClean(fwdF.x));
                                                ctc.SetProp("LookDirection.Y", ThingEditor::FormatFloatClean(fwdF.y));
                                                ctc.SetProp("LookDirection.Z", ThingEditor::FormatFloatClean(fwdF.z));
                                                objs.MarkThingMapDirty(selIdx);
                                            }
                                            ImGui::SameLine(0.0f, 6.0f);
                                            if (ImGui::Button("Set End From View", ImVec2(halfW, 0.0f))) {
                                                te.PushSnapshotBeforeEdit(objs, "Set Scripted End");
                                                DirectX::XMFLOAT3 rel = ThingEditor::WorldDeltaDXToRelFable(g_State.renderer3D.camPos, th.worldPos);
                                                DirectX::XMFLOAT3 fwdF = ThingEditor::DXToFable(ThingEditor::GetEditorCamForwardDX(g_State.renderer3D));
                                                ctc.SetProp("EndPos.X", ThingEditor::FormatFloatClean(rel.x));
                                                ctc.SetProp("EndPos.Y", ThingEditor::FormatFloatClean(rel.y));
                                                ctc.SetProp("EndPos.Z", ThingEditor::FormatFloatClean(rel.z));
                                                ctc.SetProp("LookDirectionEnd.X", ThingEditor::FormatFloatClean(fwdF.x));
                                                ctc.SetProp("LookDirectionEnd.Y", ThingEditor::FormatFloatClean(fwdF.y));
                                                ctc.SetProp("LookDirectionEnd.Z", ThingEditor::FormatFloatClean(fwdF.z));
                                                objs.MarkThingMapDirty(selIdx);
                                            }
                                            ImGui::EndDisabled();

                                            float transT = tng_detail::ParseFloatVal(ctc.GetProp("TransitionTime"), 0.0f);
                                            if (ImGui::DragFloat("Transition Time (s)##ScrCamT", &transT, 0.1f, 0.0f, 120.0f, "%.2f s")) {
                                                ctc.SetProp("TransitionTime", ThingEditor::FormatFloatClean(transT));
                                                objs.MarkThingMapDirty(selIdx);
                                            }
                                            if (transT > 0.01f) {
                                                if (ImGui::Button(te.camPreviewPlaying ? "Pause##ScrPlay" : "Play Transition##ScrPlay", ImVec2(halfW, 0.0f))) {
                                                    if (!isPreviewingThis) te.EnterCameraPreview(g_State.renderer3D, selIdx, true);
                                                    else te.camPreviewPlaying = !te.camPreviewPlaying;
                                                }
                                                ImGui::SameLine(0.0f, 6.0f);
                                                ImGui::Checkbox("Loop##ScrLoop", &te.camPreviewLoop);
                                                ImGui::SetNextItemWidth(-1.0f);
                                                if (ImGui::SliderFloat("##ScrScrub", &te.camPreviewTime, 0.0f, transT, "%.2f s")) {
                                                    if (!isPreviewingThis) te.EnterCameraPreview(g_State.renderer3D, selIdx, false);
                                                    te.camPreviewPlaying = false;
                                                }
                                            }
                                        }
                                        else if (ctc.name == "CTCCameraPointScriptedSpline") {
                                            auto keys = ThingEditor::LoadSplineKeys(ctc);
                                            float totalDur = ThingEditor::ComputeSplineTotalDuration(keys);
                                            float halfW = (ImGui::GetContentRegionAvail().x - 6.0f) * 0.5f;

                                            ImGui::BeginDisabled(isPreviewingThis);
                                            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.18f, 0.44f, 0.28f, 1.0f));
                                            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.24f, 0.56f, 0.36f, 1.0f));
                                            if (ImGui::Button("+ Add Spline Key From Current View", ImVec2(-1.0f, 0.0f))) {
                                                te.PushSnapshotBeforeEdit(objs, "Add Spline Key");
                                                ThingEditor::SplineKeyCam nk;
                                                nk.relPosFable = ThingEditor::WorldDeltaDXToRelFable(g_State.renderer3D.camPos, th.worldPos);
                                                nk.lookDirFable = ThingEditor::DXToFable(ThingEditor::GetEditorCamForwardDX(g_State.renderer3D));
                                                nk.fovTurns = 0.2f;
                                                nk.duration = 2.5f;
                                                keys.push_back(nk);
                                                ThingEditor::SaveSplineKeys(ctc, keys);
                                                te.selectedSplineKeyIdx = static_cast<int>(keys.size()) - 1;
                                                objs.MarkThingMapDirty(selIdx);
                                                totalDur = ThingEditor::ComputeSplineTotalDuration(keys);
                                            }
                                            ImGui::PopStyleColor(2);
                                            ImGui::EndDisabled();

                                            if (keys.size() >= 2 && totalDur > 0.01f) {
                                                if (ImGui::Button(te.camPreviewPlaying ? "Pause Spline" : "Play Spline", ImVec2(halfW, 0.0f))) {
                                                    if (!isPreviewingThis) te.EnterCameraPreview(g_State.renderer3D, selIdx, true);
                                                    else te.camPreviewPlaying = !te.camPreviewPlaying;
                                                }
                                                ImGui::SameLine(0.0f, 6.0f);
                                                ImGui::Checkbox("Loop##SpLoop", &te.camPreviewLoop);
                                                ImGui::SetNextItemWidth(-1.0f);
                                                if (ImGui::SliderFloat("##SpScrub", &te.camPreviewTime, 0.0f, totalDur, "t = %.2f s")) {
                                                    if (!isPreviewingThis) te.EnterCameraPreview(g_State.renderer3D, selIdx, false);
                                                    te.camPreviewPlaying = false;
                                                }
                                            }
                                            else {
                                                ImGui::TextDisabled("Fly to each shot and click '+ Add Spline Key' (min 2 keys).");
                                            }

                                            if (!keys.empty()) {
                                                te.selectedSplineKeyIdx = std::clamp(te.selectedSplineKeyIdx, 0, static_cast<int>(keys.size()) - 1);
                                                ImGui::TextDisabled("Spline Keys (%zu)  |  Total: %.1fs", keys.size(), totalDur);
                                                float listH = (std::min)(130.0f, 24.0f * static_cast<float>(keys.size()) + 8.0f);
                                                bool keysModified = false;
                                                if (ImGui::BeginChild("##SpKeyList", ImVec2(0.0f, listH), true)) {
                                                    for (int ki = 0; ki < static_cast<int>(keys.size()); ++ki) {
                                                        ImGui::PushID(ki);
                                                        bool kSel = (te.selectedSplineKeyIdx == ki);
                                                        char klbl[64];
                                                        snprintf(klbl, sizeof(klbl), "Key #%d (%.1fs)##sk", ki, keys[ki].duration);
                                                        if (ImGui::Selectable(klbl, kSel, 0, ImVec2(ImGui::GetContentRegionAvail().x - 108.0f, 0.0f))) {
                                                            te.selectedSplineKeyIdx = ki;
                                                        }
                                                        ImGui::SameLine();
                                                        if (ImGui::SmallButton("Go")) {
                                                            te.selectedSplineKeyIdx = ki;
                                                            if (isPreviewingThis) te.ExitCameraPreview(g_State.renderer3D);
                                                            DirectX::XMFLOAT3 wDX = ThingEditor::RelFableToWorldDX(th.worldPos, keys[ki].relPosFable);
                                                            ThingEditor::SetEditorCamFromWorldPoseDX(g_State.renderer3D, wDX, ThingEditor::FableToDX(keys[ki].lookDirFable), 45.0f, 0.0f);
                                                        }
                                                        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Jump editor camera to Key #%d", ki);
                                                        ImGui::SameLine();
                                                        ImGui::BeginDisabled(isPreviewingThis);
                                                        if (ImGui::SmallButton("Set")) {
                                                            te.PushSnapshotBeforeEdit(objs, "Update Spline Key");
                                                            keys[ki].relPosFable = ThingEditor::WorldDeltaDXToRelFable(g_State.renderer3D.camPos, th.worldPos);
                                                            keys[ki].lookDirFable = ThingEditor::DXToFable(ThingEditor::GetEditorCamForwardDX(g_State.renderer3D));
                                                            keysModified = true;
                                                        }
                                                        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Overwrite Key #%d from current 3D view", ki);
                                                        ImGui::EndDisabled();
                                                        ImGui::SameLine();
                                                        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.55f, 0.16f, 0.16f, 1.0f));
                                                        if (ImGui::SmallButton("X")) {
                                                            te.PushSnapshotBeforeEdit(objs, "Delete Spline Key");
                                                            keys.erase(keys.begin() + ki);
                                                            keysModified = true;
                                                            ImGui::PopStyleColor();
                                                            ImGui::PopID();
                                                            break;
                                                        }
                                                        ImGui::PopStyleColor();
                                                        ImGui::PopID();
                                                    }
                                                }
                                                ImGui::EndChild();

                                                if (!keys.empty()) {
                                                    te.selectedSplineKeyIdx = std::clamp(te.selectedSplineKeyIdx, 0, static_cast<int>(keys.size()) - 1);
                                                    auto& sk = keys[te.selectedSplineKeyIdx];
                                                    ImGui::TextColored(ImVec4(0.95f, 0.82f, 0.45f, 1.0f), "Key #%d Settings", te.selectedSplineKeyIdx);
                                                    if (ImGui::DragFloat("Duration (s)##SpKD", &sk.duration, 0.1f, 0.05f, 120.0f, "%.2f s")) keysModified = true;
                                                    if (ImGui::DragFloat("Pause (s)##SpKP", &sk.pauseTime, 0.1f, 0.0f, 60.0f, "%.2f s")) keysModified = true;
                                                    float kFovDeg = std::clamp(sk.fovTurns * 360.0f, 15.0f, 120.0f);
                                                    if (ImGui::SliderFloat("FOV (deg)##SpKF", &kFovDeg, 15.0f, 110.0f, "%.1f deg")) {
                                                        sk.fovTurns = kFovDeg / 360.0f;
                                                        keysModified = true;
                                                    }
                                                    if (ImGui::SliderFloat("Roll##SpKR", &sk.rollAngle, -0.5f, 0.5f, "%.2f")) keysModified = true;

                                                    ImGui::BeginDisabled(isPreviewingThis);
                                                    if (ImGui::SmallButton("Insert Before (From View)")) {
                                                        te.PushSnapshotBeforeEdit(objs, "Insert Spline Key");
                                                        ThingEditor::SplineKeyCam nk;
                                                        nk.relPosFable = ThingEditor::WorldDeltaDXToRelFable(g_State.renderer3D.camPos, th.worldPos);
                                                        nk.lookDirFable = ThingEditor::DXToFable(ThingEditor::GetEditorCamForwardDX(g_State.renderer3D));
                                                        nk.fovTurns = sk.fovTurns;
                                                        nk.duration = 2.5f;
                                                        keys.insert(keys.begin() + te.selectedSplineKeyIdx, nk);
                                                        keysModified = true;
                                                    }
                                                    ImGui::EndDisabled();
                                                    ImGui::SameLine();
                                                    ImGui::BeginDisabled(te.selectedSplineKeyIdx <= 0);
                                                    if (ImGui::SmallButton("Up")) {
                                                        te.PushSnapshotBeforeEdit(objs, "Reorder Spline Key");
                                                        std::swap(keys[te.selectedSplineKeyIdx], keys[te.selectedSplineKeyIdx - 1]);
                                                        te.selectedSplineKeyIdx--;
                                                        keysModified = true;
                                                    }
                                                    ImGui::EndDisabled();
                                                    ImGui::SameLine();
                                                    ImGui::BeginDisabled(te.selectedSplineKeyIdx + 1 >= static_cast<int>(keys.size()));
                                                    if (ImGui::SmallButton("Dn")) {
                                                        te.PushSnapshotBeforeEdit(objs, "Reorder Spline Key");
                                                        std::swap(keys[te.selectedSplineKeyIdx], keys[te.selectedSplineKeyIdx + 1]);
                                                        te.selectedSplineKeyIdx++;
                                                        keysModified = true;
                                                    }
                                                    ImGui::EndDisabled();
                                                }

                                                if (keysModified) {
                                                    ThingEditor::SaveSplineKeys(ctc, keys);
                                                    objs.MarkThingMapDirty(selIdx);
                                                }
                                            }
                                        }
                                        ImGui::Separator();
                                    }

                                    // Dedicated complete CTCActionUseScriptedHook panel (FableWin tc_action_use_scripted_hook.cpp + Teleporter Region/Entrance linking #9)
                                    bool isScriptedHookCtc = (ctc.name == "CTCActionUseScriptedHook");
                                    if (isScriptedHookCtc) {
                                        auto hookBool = [&](const char* lbl, const char* key, bool defVal) {
                                            std::string cur = ctc.GetProp(key);
                                            bool bv = cur.empty() ? defVal : tng_detail::ParseBoolVal(cur);
                                            if (ImGui::Checkbox(lbl, &bv)) {
                                                te.PushSnapshotBeforeEdit(objs, std::string("Toggle ") + key);
                                                ctc.SetProp("VersionNumber", "1");
                                                ctc.SetProp(key, bv ? "TRUE" : "FALSE");
                                                objs.MarkThingMapDirty(selIdx);
                                            }
                                            return bv;
                                        };
                                        hookBool("Usable##SH_U", "Usable", true);
                                        hookBool("Force Confirmation##SH_FC", "ForceConfirmation", false);
                                        bool tpEnabled = hookBool("Teleport To Region Entrance##SH_TP", "TeleportToRegionEntrance", false);
                                        hookBool("Reversed On MiniMap##SH_RM", "ReversedOnMiniMap", false);
                                        hookBool("Hidden On MiniMap##SH_HM", "HiddenOnMiniMap", false);

                                        // Readable / Display Text Tag (stored in parent Thing's quoted ScriptData, read by CTCActionUseScriptedHook::OnActionUse)
                                        {
                                            std::string curSd = tng_detail::Unquote(rec.scriptData);
                                            if (curSd == "NULL") curSd.clear();
                                            char sdBuf[256];
                                            snprintf(sdBuf, sizeof(sdBuf), "%s", curSd.c_str());
                                            ImGui::TextDisabled("Display Text Tag (ScriptData)");
                                            ImGui::SetNextItemWidth(-1.0f);
                                            if (ImGui::InputTextWithHint("##SH_ScriptData", "TEXT_... (text.big tag)", sdBuf, sizeof(sdBuf))) {
                                                if (ImGui::IsItemActivated()) te.PushSnapshotBeforeEdit(objs, "Edit Readable Text Tag");
                                                std::string trimmed = tng_detail::TrimLine(sdBuf);
                                                rec.scriptData = trimmed.empty() ? "\"NULL\"" : ("\"" + trimmed + "\"");
                                                objs.MarkThingMapDirty(selIdx);
                                            }
                                            if (ImGui::IsItemHovered()) {
                                                ImGui::SetTooltip("Text tag from text.big shown as a subtitle (or Yes/No prompt if Force Confirmation is checked) when the Hero uses this object.");
                                            }
                                        }

                                        // Warn if CTCTargeted exists with Targetable FALSE (prevents Hero from targeting/reading the object)
                                        if (auto* tgtCtc = rec.FindCtc("CTCTargeted")) {
                                            if (!tgtCtc->GetProp("Targetable").empty() && !tng_detail::ParseBoolVal(tgtCtc->GetProp("Targetable"))) {
                                                ImGui::TextColored(ImVec4(1.0f, 0.72f, 0.28f, 1.0f), "Warning: CTCTargeted has Targetable=FALSE");
                                                if (ImGui::SmallButton("Enable Targetable##SH_Tgt")) {
                                                    te.PushSnapshotBeforeEdit(objs, "Enable Targetable");
                                                    tgtCtc->SetProp("Targetable", "TRUE");
                                                    objs.MarkThingMapDirty(selIdx);
                                                }
                                            }
                                        }

                                        // Teleport Destination (Spawn Global Marker, 3D Link, Loaded Maps & World .gtg Picker)
                                        if (tpEnabled || !ctc.GetProp("EntranceConnectedToUID").empty()) {
                                            ImGui::Separator();
                                            ImGui::TextColored(ImVec4(0.45f, 0.88f, 1.0f, 1.0f), "Teleport Destination");
                                            te.EnsureWorldEntrancesLoaded(g_State.world);

                                            const auto& tngFiles = objs.GetTngFiles();
                                            auto resolveLoadedMapName = [&](int mi) -> std::string {
                                                if (mi >= 0 && mi < static_cast<int>(tngFiles.size()) && !tngFiles[mi].tngPath.empty()) {
                                                    return fs::path(tngFiles[mi].tngPath).stem().string();
                                                }
                                                return "Map #" + std::to_string(mi);
                                            };

                                            uint64_t curEntUid = tng_detail::ParseUidVal(ctc.GetProp("EntranceConnectedToUID"));
                                            std::string curEntDesc = "(None)";
                                            if (curEntUid != 0) {
                                                int loadedTargetIdx = objs.FindThingIndexByUID(curEntUid);
                                                if (loadedTargetIdx >= 0 && loadedTargetIdx < static_cast<int>(recs.size())) {
                                                    const auto& tr = recs[loadedTargetIdx];
                                                    curEntDesc = "[Loaded] " + resolveLoadedMapName(tr.mapIndex) + " / " + tr.defType;
                                                    if (!tr.scriptName.empty() && tr.scriptName != "NULL") curEntDesc += " [" + tr.scriptName + "]";
                                                    curEntDesc += " (UID " + std::to_string(curEntUid) + ")";
                                                }
                                                else {
                                                    uint64_t decodedMapUid = (curEntUid >> 40);
                                                    curEntDesc = "UID " + std::to_string(curEntUid) + " (MapUID " + std::to_string(decodedMapUid) + ")";
                                                    for (const auto& we : te.worldEntrances) {
                                                        if (we.uid == curEntUid) { curEntDesc = we.displayLabel; break; }
                                                    }
                                                }
                                            }
                                            ImGui::TextWrapped("Target: %s", curEntDesc.c_str());

                                            // Direct global UID input (supports any map/world UID even without loading that map #17)
                                            {
                                                char entUidBuf[32];
                                                snprintf(entUidBuf, sizeof(entUidBuf), "%llu", static_cast<unsigned long long>(curEntUid));
                                                ImGui::SetNextItemWidth(-1.0f);
                                                if (ImGui::InputTextWithHint("##SH_RawUid", "Global Entrance UID...", entUidBuf, sizeof(entUidBuf),
                                                        ImGuiInputTextFlags_CharsDecimal | ImGuiInputTextFlags_EnterReturnsTrue)) {
                                                    uint64_t uVal = tng_detail::ParseUidVal(entUidBuf);
                                                    te.PushSnapshotBeforeEdit(objs, "Set Teleport UID");
                                                    ctc.SetProp("VersionNumber", "1");
                                                    ctc.SetProp("EntranceConnectedToUID", std::to_string(uVal));
                                                    if (uVal != 0) ctc.SetProp("TeleportToRegionEntrance", "TRUE");
                                                    objs.MarkThingMapDirty(selIdx);
                                                }
                                                if (ImGui::IsItemHovered()) ImGui::SetTooltip("Enter any global Fable Thing UID ((MapUID << 40) + LocalUID) and press Enter");
                                            }

                                            // Spawn & Link Global Teleport Marker by clicking any coordinate in loaded maps
                                            bool spawningHookMarker = (te.isAttaching && te.attachSourceIdx == selIdx && te.attachMode == EThingAttachMode::ScriptedHookSpawnTeleportMarker);
                                            if (spawningHookMarker) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.14f, 0.56f, 0.62f, 1.0f));
                                            if (ImGui::Button(spawningHookMarker ? "Cancel Spawn Marker (ESC)" : "Spawn & Link Global Marker in 3D...", ImVec2(-1.0f, 0.0f))) {
                                                if (spawningHookMarker) te.StopAttaching();
                                                else te.StartAttaching(selIdx, EThingAttachMode::ScriptedHookSpawnTeleportMarker, false, "Click terrain in loaded maps to spawn REGION_ENTRANCE_POINT");
                                            }
                                            if (spawningHookMarker) ImGui::PopStyleColor();
                                            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Click any coordinate across loaded maps to spawn a global REGION_ENTRANCE_POINT marker and link this hook to it");

                                            bool linkingHook = (te.isAttaching && te.attachSourceIdx == selIdx && te.attachMode == EThingAttachMode::ScriptedHookToEntrance);
                                            if (linkingHook) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.18f, 0.50f, 0.78f, 1.0f));
                                            if (ImGui::Button(linkingHook ? "Stop Linking Entrance (ESC)" : "Link Existing Entrance in 3D...", ImVec2(-1.0f, 0.0f))) {
                                                if (linkingHook) te.StopAttaching();
                                                else te.StartAttaching(selIdx, EThingAttachMode::ScriptedHookToEntrance, false, "Click a REGION_ENTRANCE_POINT in 3D");
                                            }
                                            if (linkingHook) ImGui::PopStyleColor();

                                            ImGui::SetNextItemWidth(-1.0f);
                                            if (ImGui::BeginCombo("##SH_WorldEntPick", "Pick Entrance (Loaded Maps / World)...")) {
                                                ImGui::SetNextItemWidth(-1.0f);
                                                ImGui::InputTextWithHint("##SH_EntFlt", "Filter region, map, script...", te.hookEntranceFilter, sizeof(te.hookEntranceFilter));
                                                std::string efLow = detail::ToLowerCopy(te.hookEntranceFilter);
                                                if (ImGui::Selectable("(None / Clear)", curEntUid == 0)) {
                                                    te.PushSnapshotBeforeEdit(objs, "Clear Teleport Entrance");
                                                    ctc.SetProp("VersionNumber", "1");
                                                    ctc.SetProp("EntranceConnectedToUID", "0");
                                                    objs.MarkThingMapDirty(selIdx);
                                                }

                                                // 1. Loaded map entrance / global markers (including unsaved/newly spawned markers)
                                                bool anyLoadedEnt = false;
                                                for (int ri = 0; ri < static_cast<int>(recs.size()); ++ri) {
                                                    if (ri == selIdx) continue;
                                                    const auto& lr = recs[ri];
                                                    bool isGlobalEnt = (lr.defType == "REGION_ENTRANCE_POINT" ||
                                                                        lr.defType == "MARKER_GLOBAL" ||
                                                                        lr.FindCtc("CTCDRegionEntrance") != nullptr);
                                                    if (!isGlobalEnt) continue;
                                                    uint64_t targetUid = lr.uid;
                                                    if (lr.mapIndex != rec.mapIndex && lr.mapIndex >= 0 && lr.mapIndex < static_cast<int>(tngFiles.size())) {
                                                        targetUid = CalcGlobalThingUID(tngFiles[lr.mapIndex].mapUID, lr.uid);
                                                    }
                                                    std::string lbl = "[Loaded] " + resolveLoadedMapName(lr.mapIndex) + " / " + lr.defType;
                                                    if (!lr.scriptName.empty() && lr.scriptName != "NULL") lbl += " [" + lr.scriptName + "]";
                                                    lbl += " (UID " + std::to_string(targetUid) + ")##SH_LE_" + std::to_string(ri);
                                                    if (!efLow.empty() && detail::ToLowerCopy(lbl).find(efLow) == std::string::npos) continue;
                                                    if (!anyLoadedEnt) {
                                                        ImGui::Separator();
                                                        ImGui::TextDisabled("Loaded Maps");
                                                        anyLoadedEnt = true;
                                                    }
                                                    bool selEnt = (targetUid == curEntUid);
                                                    if (ImGui::Selectable(lbl.c_str(), selEnt)) {
                                                        te.PushSnapshotBeforeEdit(objs, "Set Teleport Entrance");
                                                        ctc.SetProp("VersionNumber", "1");
                                                        ctc.SetProp("TeleportToRegionEntrance", "TRUE");
                                                        ctc.SetProp("EntranceConnectedToUID", std::to_string(targetUid));
                                                        objs.MarkThingMapDirty(selIdx);
                                                    }
                                                    if (selEnt) ImGui::SetItemDefaultFocus();
                                                }

                                                // 2. World (.gtg) region entrances
                                                if (!te.worldEntrances.empty()) {
                                                    ImGui::Separator();
                                                    ImGui::TextDisabled("World (.gtg) Entrances");
                                                }
                                                int shownEnt = 0;
                                                for (const auto& we : te.worldEntrances) {
                                                    if (!efLow.empty() && detail::ToLowerCopy(we.displayLabel).find(efLow) == std::string::npos) continue;
                                                    if (++shownEnt > 300) break;
                                                    bool selEnt = (we.uid == curEntUid);
                                                    if (ImGui::Selectable(we.displayLabel.c_str(), selEnt)) {
                                                        te.PushSnapshotBeforeEdit(objs, "Set Teleport Entrance");
                                                        ctc.SetProp("VersionNumber", "1");
                                                        ctc.SetProp("TeleportToRegionEntrance", "TRUE");
                                                        ctc.SetProp("EntranceConnectedToUID", std::to_string(we.uid));
                                                        objs.MarkThingMapDirty(selIdx);
                                                    }
                                                    if (selEnt) ImGui::SetItemDefaultFocus();
                                                }
                                                ImGui::EndCombo();
                                            }

                                            if (curEntUid != 0) {
                                                int entIdx = objs.FindThingIndexByUID(curEntUid);
                                                if (entIdx >= 0) {
                                                    if (ImGui::SmallButton("Go To Entrance##SH_Go")) jumpToThingIdx = entIdx;
                                                    ImGui::SameLine();
                                                }
                                                if (ImGui::SmallButton("Clear##SH_Clr")) {
                                                    te.PushSnapshotBeforeEdit(objs, "Clear Teleport Entrance");
                                                    ctc.SetProp("EntranceConnectedToUID", "0");
                                                    objs.MarkThingMapDirty(selIdx);
                                                }
                                            }
                                            ImGui::Separator();
                                        }

                                        // Camera Track picker (lists all Camera Points in loaded maps, matching FableWin)
                                        uint64_t curCamUid = tng_detail::ParseUidVal(ctc.GetProp("CameraTrackUID"));
                                        std::string curCamLabel = "<no camera track>";
                                        if (curCamUid != 0) {
                                            int ci = objs.FindThingIndexByUID(curCamUid);
                                            if (ci >= 0) {
                                                const auto& cr = recs[ci];
                                                curCamLabel = (!cr.scriptName.empty() && cr.scriptName != "NULL") ? cr.scriptName : (cr.defType + " (" + std::to_string(cr.uid) + ")");
                                            }
                                            else curCamLabel = "UID " + std::to_string(curCamUid);
                                        }
                                        ImGui::TextDisabled("Camera Track");
                                        ImGui::SetNextItemWidth(-1.0f);
                                        if (ImGui::BeginCombo("##SH_CamTrack", curCamLabel.c_str())) {
                                            if (ImGui::Selectable("<no camera track>", curCamUid == 0)) {
                                                te.PushSnapshotBeforeEdit(objs, "Clear Camera Track");
                                                ctc.SetProp("VersionNumber", "1");
                                                ctc.SetProp("CameraTrackUID", "0");
                                                objs.MarkThingMapDirty(selIdx);
                                            }
                                            for (int ci = 0; ci < static_cast<int>(recs.size()); ++ci) {
                                                if (!ThingEditor::HasCameraPointCtc(recs[ci])) continue;
                                                const auto& cr = recs[ci];
                                                std::string lbl = (!cr.scriptName.empty() && cr.scriptName != "NULL") ? cr.scriptName : (cr.defType + " (" + std::to_string(cr.uid) + ")");
                                                bool selC = (cr.uid == curCamUid);
                                                if (ImGui::Selectable((lbl + "##shc_" + std::to_string(ci)).c_str(), selC)) {
                                                    te.PushSnapshotBeforeEdit(objs, "Set Camera Track");
                                                    ctc.SetProp("VersionNumber", "1");
                                                    ctc.SetProp("CameraTrackUID", std::to_string(cr.uid));
                                                    objs.MarkThingMapDirty(selIdx);
                                                }
                                            }
                                            ImGui::EndCombo();
                                        }

                                        // SoundName, AnimationName, ReplacementObject
                                        auto hookStr = [&](const char* lbl, const char* id, const char* key) {
                                            std::string val = tng_detail::Unquote(ctc.GetProp(key));
                                            char buf[192];
                                            snprintf(buf, sizeof(buf), "%s", val.c_str());
                                            ImGui::TextDisabled("%s", lbl);
                                            ImGui::SetNextItemWidth(-1.0f);
                                            if (ImGui::InputText(id, buf, sizeof(buf))) {
                                                ctc.SetProp("VersionNumber", "1");
                                                ctc.SetProp(key, std::string("\"") + buf + "\"");
                                                objs.MarkThingMapDirty(selIdx);
                                            }
                                        };
                                        hookStr("SoundName", "##SH_Snd", "SoundName");
                                        hookStr("AnimationName", "##SH_Anim", "AnimationName");
                                        int repObj = tng_detail::ParseIntVal(ctc.GetProp("ReplacementObject"), 0);
                                        if (ImGui::DragInt("ReplacementObject##SH_Rep", &repObj, 1, 0, 100000)) {
                                            ctc.SetProp("VersionNumber", "1");
                                            ctc.SetProp("ReplacementObject", std::to_string(repObj));
                                            objs.MarkThingMapDirty(selIdx);
                                        }
                                    }

                                    // Dedicated live Particle Effect Picker for CTCParticleEmitter / CTCDParticleEmitter (#24)
                                    bool isParticleCtc = (ctc.name == "CTCDParticleEmitter" || ctc.name == "CTCParticleEmitter");
                                    if (isParticleCtc) {
                                        auto& pr = g_State.renderer3D.GetParticles();
                                        pr.LoadEffectsBank(g_AppConfig.GameRootPath);
                                        const auto& effNames = pr.GetAllEffectNames();
                                        const char* effKey = "ParticleTypeName";
                                        std::string curEff = tng_detail::Unquote(ctc.GetProp("ParticleTypeName"));
                                        if (curEff.empty() && !ctc.GetProp("ParticleType").empty()) { effKey = "ParticleType"; curEff = tng_detail::Unquote(ctc.GetProp("ParticleType")); }
                                        if (curEff.empty() && !ctc.GetProp("ParticleName").empty()) { effKey = "ParticleName"; curEff = tng_detail::Unquote(ctc.GetProp("ParticleName")); }
                                        ImGui::TextColored(ImVec4(0.95f, 0.82f, 0.45f, 1.0f), "Effect (%zu in bank)", effNames.size());
                                        ImGui::SetNextItemWidth(-1.0f);
                                        if (ImGui::BeginCombo("##ParticleEffectPicker", curEff.empty() ? "(Select Effect...)" : curEff.c_str())) {
                                            ImGui::SetNextItemWidth(-1.0f);
                                            ImGui::InputTextWithHint("##EffFlt", "Search effects.big...", te.particleEffectFilter, sizeof(te.particleEffectFilter));
                                            std::string efLow = detail::ToLowerCopy(te.particleEffectFilter);
                                            int shownEff = 0;
                                            for (const auto& en : effNames) {
                                                if (!efLow.empty() && detail::ToLowerCopy(en).find(efLow) == std::string::npos) continue;
                                                if (++shownEff > 400) break;
                                                bool selE = (en == curEff);
                                                if (ImGui::Selectable(en.c_str(), selE)) {
                                                    te.PushSnapshotBeforeEdit(objs, "Set Particle Effect");
                                                    ctc.SetProp(effKey, "\"" + en + "\"");
                                                    if (ctc.GetProp("Active").empty()) ctc.SetProp("Active", "TRUE");
                                                    g_State.renderer3D.showParticles = true;
                                                    objs.SyncThingFromRecord(selIdx);
                                                }
                                                if (selE) ImGui::SetItemDefaultFocus();
                                            }
                                            ImGui::EndCombo();
                                        }
                                    }

                                    // Dedicated multi-item OBJECT_* Container Picker Modal for CTCChest, CTCSearchableContainer & CTCContainerRewardHero
                                    bool isContainerRewardCtc = (ctc.name == "CTCContainerRewardHero" ||
                                                                 ctc.name == "CTCChest" ||
                                                                 ctc.name == "CTCSearchableContainer");
                                    if (isContainerRewardCtc) {
                                        g_State.assets.EnsureGameAssetsLoaded(g_AppConfig.GameRootPath);
                                        // Gather current ContainerContents[i] items
                                        std::vector<std::string> contents;
                                        for (const auto& p : ctc.props) {
                                            if (p.key.rfind("ContainerContents[", 0) == 0) {
                                                contents.push_back(tng_detail::Unquote(p.value));
                                            }
                                        }
                                        auto writeBackContents = [&]() {
                                            ctc.props.erase(std::remove_if(ctc.props.begin(), ctc.props.end(), [](const auto& p) {
                                                return p.key.rfind("ContainerContents[", 0) == 0;
                                            }), ctc.props.end());
                                            for (size_t ri = 0; ri < contents.size(); ++ri) {
                                                ctc.SetProp("ContainerContents[" + std::to_string(ri) + "]", "\"" + contents[ri] + "\"");
                                            }
                                            objs.MarkThingMapDirty(selIdx);
                                        };

                                        ImGui::TextColored(ImVec4(0.95f, 0.82f, 0.45f, 1.0f), "Container Contents (%zu)", contents.size());
                                        ImGui::SameLine();
                                        if (ImGui::SmallButton("+ Add Item##OpenContModal")) {
                                            te.openContainerItemModal = true;
                                            te.containerModalThingIdx = selIdx;
                                            te.containerModalCtcIdx = ci;
                                            te.containerModalItemIdx = -1;
                                        }
                                        bool rewardChanged = false;
                                        for (int ri = 0; ri < static_cast<int>(contents.size()); ++ri) {
                                            ImGui::PushID(9500 + ri);
                                            float btnW = (std::max)(80.0f, ImGui::GetContentRegionAvail().x - 28.0f);
                                            std::string lbl = contents[ri].empty() ? "(Select Object...)" : contents[ri];
                                            if (ImGui::Button((lbl + "##PickContItem").c_str(), ImVec2(btnW, 0.0f))) {
                                                te.openContainerItemModal = true;
                                                te.containerModalThingIdx = selIdx;
                                                te.containerModalCtcIdx = ci;
                                                te.containerModalItemIdx = ri;
                                            }
                                            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Click to change item");
                                            ImGui::SameLine();
                                            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.55f, 0.16f, 0.16f, 1.0f));
                                            if (ImGui::SmallButton("X")) {
                                                te.PushSnapshotBeforeEdit(objs, "Remove Container Item");
                                                contents.erase(contents.begin() + ri);
                                                rewardChanged = true;
                                                ImGui::PopStyleColor();
                                                ImGui::PopID();
                                                break;
                                            }
                                            ImGui::PopStyleColor();
                                            ImGui::PopID();
                                        }
                                        if (rewardChanged) writeBackContents();
                                    }

                                    // Dedicated full CTCLight / CTCSpotLight inspector (Overridden toggle + Color picker + Def fallback #7, #8)
                                    bool isLightCtc = (ctc.name == "CTCLight" || ctc.name == "CTCSpotLight");
                                    if (isLightCtc) {
                                        bool activeVal = ctc.GetProp("Active").empty()
                                            ? (selDef ? selDef->lightStartActive : true)
                                            : tng_detail::ParseBoolVal(ctc.GetProp("Active"));
                                        if (ImGui::Checkbox("Active", &activeVal)) {
                                            te.PushSnapshotBeforeEdit(objs, "Toggle Light Active");
                                            ctc.SetProp("Active", activeVal ? "TRUE" : "FALSE");
                                            objs.SyncThingFromRecord(selIdx);
                                        }
                                        ImGui::SameLine();
                                        bool ovrVal = ctc.GetProp("Overridden").empty()
                                            ? false
                                            : tng_detail::ParseBoolVal(ctc.GetProp("Overridden"));
                                        if (ImGui::Checkbox("Overridden", &ovrVal)) {
                                            te.PushSnapshotBeforeEdit(objs, "Toggle Light Overridden");
                                            ctc.SetProp("Overridden", ovrVal ? "TRUE" : "FALSE");
                                            if (ovrVal && ctc.GetProp("Colour").empty() && selDef && selDef->hasLight) {
                                                ctc.SetProp("Colour", FormatFableRGBColour(selDef->lightColor));
                                                char b1[32], b2[32], b3[32];
                                                snprintf(b1, sizeof(b1), "%.2f", selDef->lightInnerRadius); ctc.SetProp("InnerRadius", b1);
                                                snprintf(b2, sizeof(b2), "%.2f", selDef->lightOuterRadius); ctc.SetProp("OuterRadius", b2);
                                                snprintf(b3, sizeof(b3), "%.2f", selDef->lightFlicker);     ctc.SetProp("Flicker", b3);
                                                if (ctc.name == "CTCSpotLight") {
                                                    char b4[32], b5[32];
                                                    snprintf(b4, sizeof(b4), "%.3f", selDef->lightSpotAngle); ctc.SetProp("Angle", b4);
                                                    snprintf(b5, sizeof(b5), "%.2f", selDef->lightSpotWidth); ctc.SetProp("Width", b5);
                                                }
                                            }
                                            objs.SyncThingFromRecord(selIdx);
                                        }
                                        ImGui::BeginDisabled(!ovrVal);
                                        float colRGB[3] = { th.light.color[0], th.light.color[1], th.light.color[2] };
                                        if (ImGui::ColorEdit3("Light Colour", colRGB)) {
                                            ctc.SetProp("Colour", FormatFableRGBColour(colRGB));
                                            objs.SyncThingFromRecord(selIdx);
                                        }
                                        float innerR = th.light.innerRadius, outerR = th.light.outerRadius, flick = th.light.flicker;
                                        if (ImGui::DragFloat("Inner Radius", &innerR, 0.1f, 0.0f, 50.0f, "%.2f m")) {
                                            char b[32]; snprintf(b, sizeof(b), "%.2f", innerR); ctc.SetProp("InnerRadius", b);
                                            objs.SyncThingFromRecord(selIdx);
                                        }
                                        if (ImGui::DragFloat("Outer Radius", &outerR, 0.1f, 0.05f, 80.0f, "%.2f m")) {
                                            char b[32]; snprintf(b, sizeof(b), "%.2f", outerR); ctc.SetProp("OuterRadius", b);
                                            objs.SyncThingFromRecord(selIdx);
                                        }
                                        if (ImGui::DragFloat("Flicker", &flick, 0.02f, 0.0f, 1.0f, "%.2f")) {
                                            char b[32]; snprintf(b, sizeof(b), "%.2f", flick); ctc.SetProp("Flicker", b);
                                            objs.SyncThingFromRecord(selIdx);
                                        }
                                        if (ctc.name == "CTCLight") {
                                            bool invVal = th.light.inverted;
                                            if (ImGui::Checkbox("Inverted (Invert Attenuator)", &invVal)) {
                                                ctc.SetProp("Inverted", invVal ? "TRUE" : "FALSE");
                                                objs.SyncThingFromRecord(selIdx);
                                            }
                                        }
                                        if (ctc.name == "CTCSpotLight") {
                                            float sAng = th.light.spotAngle, sWid = th.light.spotWidth;
                                            if (ImGui::DragFloat("Pitch Angle (turns)", &sAng, 0.005f, -0.5f, 0.5f, "%.3f")) {
                                                char b[32]; snprintf(b, sizeof(b), "%.3f", sAng); ctc.SetProp("Angle", b);
                                                objs.SyncThingFromRecord(selIdx);
                                            }
                                            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Fable turns: 0.00 = straight down, 0.25 = horizontal forward, -0.25 = backward");
                                            if (ImGui::DragFloat("Cone Width (m)", &sWid, 0.25f, 0.2f, 100.0f, "%.2f m")) {
                                                char b[32]; snprintf(b, sizeof(b), "%.2f", sWid); ctc.SetProp("Width", b);
                                                objs.SyncThingFromRecord(selIdx);
                                            }
                                        }
                                        ImGui::EndDisabled();

                                        // Live Fable attenuator & spotlight status readout
                                        if (ctc.name == "CTCLight") {
                                            if (th.light.daylightAttenuator) {
                                                float a = ComputeFableDaylightAttenuation(
                                                    g_State.timeOfDay,
                                                    th.light.daylightFadeInStart, th.light.daylightFadeInEnd,
                                                    th.light.daylightFadeOutStart, th.light.daylightFadeOutEnd);
                                                if (th.light.inverted) a = 1.0f - a;
                                                ImGui::TextColored(ImVec4(0.85f, 0.80f, 0.45f, 1.0f),
                                                    "Daylight Attenuator: %.0f%% (In %.1f-%.1fh, Out %.1f-%.1fh%s)",
                                                    a * 100.0f,
                                                    th.light.daylightFadeInStart, th.light.daylightFadeInEnd,
                                                    th.light.daylightFadeOutStart, th.light.daylightFadeOutEnd,
                                                    th.light.inverted ? ", Inverted" : "");
                                            }
                                            else if (th.light.sunlightAttenuator) {
                                                float a = ComputeFableSunlightAttenuation(
                                                    th.fwd, g_State.blendedEnv.sunDir,
                                                    g_State.blendedEnv.sunlightAttenuatorAngleFadeStart,
                                                    g_State.blendedEnv.sunlightAttenuatorAngleFadeEnd);
                                                if (th.light.inverted) a = 1.0f - a;
                                                ImGui::TextColored(ImVec4(0.95f, 0.78f, 0.38f, 1.0f),
                                                    "Sunlight Attenuator: %.0f%% (uses Env Diffuse colour%s)",
                                                    a * 100.0f, th.light.inverted ? ", Inverted" : "");
                                            }
                                            if (!th.light.helperWorldPositions.empty()) {
                                                ImGui::TextDisabled("LIGHT_POINT helpers: %zu", th.light.helperWorldPositions.size());
                                            }
                                        }
                                        else if (ctc.name == "CTCSpotLight" && !g_State.blendedEnv.spotlightShadowMode) {
                                            ImGui::TextColored(ImVec4(0.95f, 0.72f, 0.30f, 1.0f),
                                                "Region EnableSpotlightShadowMode is FALSE (spotlights only active in spotlight-enabled regions).");
                                        }
                                        ImGui::BeginDisabled(!g_State.showOnScreenTooltips);
                                        if (ctc.name == "CTCSpotLight") {
                                            ImGui::Checkbox("Show Spotlight Cone Helper##SL_ConeHlp", &te.showSpotlightCones);
                                        }
                                        else {
                                            ImGui::Checkbox("Show Radius Spheres Helper##LT_RadHlp", &te.showRadiusHelpers);
                                        }
                                        ImGui::EndDisabled();
                                        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                                            ImGui::SetTooltip("Controlled by View -> Display -> Show On-Screen Tooltips & Helpers.");
                                        }
                                    }

                                    // Show ALL known template properties for this CTC (even if not yet explicitly set in .tng #8)
                                    const CtcTemplateDef* matchedTpl = nullptr;
                                    for (const auto& tpl : templates) {
                                        if (ctc.name == tpl.name) { matchedTpl = &tpl; break; }
                                    }
                                    if (!isLightCtc && matchedTpl && !matchedTpl->defaultProps.empty()) {
                                        for (size_t tpi = 0; tpi < matchedTpl->defaultProps.size(); ++tpi) {
                                            const auto& dp = matchedTpl->defaultProps[tpi];
                                            if (isParticleCtc && (dp.key == "ParticleTypeName" || dp.key == "ParticleType" || dp.key == "ParticleName" || dp.key == "EffectName")) continue;
                                            if (!ctc.GetProp(dp.key).empty()) continue; // Already shown below in ctc.props
                                            ImGui::PushID(static_cast<int>(tpi) + 8000);
                                            std::string du = dp.value;
                                            for (char& ch : du) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
                                            if (du == "TRUE" || du == "FALSE") {
                                                bool bv = (du == "TRUE");
                                                ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.68f, 0.70f, 0.76f, 1.0f));
                                                if (ImGui::Checkbox(dp.key.c_str(), &bv)) {
                                                    te.PushSnapshotBeforeEdit(objs, "Set " + dp.key);
                                                    ctc.SetProp(dp.key, bv ? "TRUE" : "FALSE");
                                                    objs.SyncThingFromRecord(selIdx);
                                                }
                                                ImGui::PopStyleColor();
                                            }
                                            else {
                                                char vbuf[256];
                                                snprintf(vbuf, sizeof(vbuf), "%s", dp.value.c_str());
                                                ImGui::TextDisabled("%s (default)", dp.key.c_str());
                                                ImGui::SetNextItemWidth(-1.0f);
                                                if (ImGui::InputText("##DefPropV", vbuf, sizeof(vbuf), ImGuiInputTextFlags_EnterReturnsTrue) ||
                                                    (ImGui::IsItemDeactivatedAfterEdit() && dp.value != vbuf)) {
                                                    te.PushSnapshotBeforeEdit(objs, "Set " + dp.key);
                                                    ctc.SetProp(dp.key, vbuf);
                                                    objs.SyncThingFromRecord(selIdx);
                                                }
                                            }
                                            ImGui::PopID();
                                        }
                                    }

                                    // Dedicated CTCDRegionExit panel (Link with loaded entrance markers or world .gtg entrances)
                                    bool isRegionExitCtc = (ctc.name == "CTCDRegionExit");
                                    if (isRegionExitCtc) {
                                        auto exitBool = [&](const char* lbl, const char* key, bool defVal) {
                                            std::string cur = ctc.GetProp(key);
                                            bool bv = cur.empty() ? defVal : tng_detail::ParseBoolVal(cur);
                                            if (ImGui::Checkbox(lbl, &bv)) {
                                                te.PushSnapshotBeforeEdit(objs, std::string("Toggle ") + key);
                                                ctc.SetProp(key, bv ? "TRUE" : "FALSE");
                                                objs.MarkThingMapDirty(selIdx);
                                            }
                                        };
                                        auto exitFloat = [&](const char* lbl, const char* key, float defVal, float minV, float maxV) {
                                            std::string cur = ctc.GetProp(key);
                                            float fv = cur.empty() ? defVal : tng_detail::ParseFloatVal(cur, defVal);
                                            ImGui::SetNextItemWidth(-1.0f);
                                            if (ImGui::DragFloat(lbl, &fv, 0.25f, minV, maxV, "%.2f")) {
                                                char fbuf[32];
                                                snprintf(fbuf, sizeof(fbuf), "%.2f", fv);
                                                ctc.SetProp(key, fbuf);
                                                objs.MarkThingMapDirty(selIdx);
                                            }
                                        };

                                        exitBool("Active##RE_Act", "Active", true);
                                        ImGui::TextDisabled("Exit Radius");
                                        exitFloat("##RE_Rad", "Radius", 3.0f, 0.01f, 22.0f);
                                        ImGui::TextDisabled("Message Radius");
                                        exitFloat("##RE_MRad", "MessageRadius", 8.0f, 0.0f, 30.0f);
                                        exitBool("Reversed On MiniMap##RE_RM", "ReversedOnMiniMap", false);
                                        exitBool("Hidden On MiniMap##RE_HM", "HiddenOnMiniMap", false);

                                        ImGui::Separator();
                                        ImGui::BeginDisabled(!g_State.showOnScreenTooltips);
                                        ImGui::Checkbox("Show Radius Spheres##RE_RadHlp", &te.showRadiusHelpers);
                                        ImGui::EndDisabled();
                                        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                                            ImGui::SetTooltip("Toggle 3D wireframe radius spheres (also requires View -> Display -> Show On-Screen Tooltips & Helpers).");
                                        }
                                        ImGui::Separator();
                                        ImGui::TextColored(ImVec4(0.84f, 0.52f, 1.0f, 1.0f), "Connected Region Entrance");
                                        te.EnsureWorldEntrancesLoaded(g_State.world);

                                        const auto& tngFiles = objs.GetTngFiles();
                                        auto resolveLoadedMapName = [&](int mi) -> std::string {
                                            if (mi >= 0 && mi < static_cast<int>(tngFiles.size()) && !tngFiles[mi].tngPath.empty()) {
                                                return fs::path(tngFiles[mi].tngPath).stem().string();
                                            }
                                            return "Map #" + std::to_string(mi);
                                        };

                                        uint64_t curEntUid = tng_detail::ParseUidVal(ctc.GetProp("EntranceConnectedToUID"));
                                        std::string curEntDesc = "(None)";
                                        if (curEntUid != 0) {
                                            int loadedTargetIdx = objs.FindThingIndexByUID(curEntUid);
                                            if (loadedTargetIdx >= 0 && loadedTargetIdx < static_cast<int>(recs.size())) {
                                                const auto& tr = recs[loadedTargetIdx];
                                                curEntDesc = "[Loaded] " + resolveLoadedMapName(tr.mapIndex) + " / " + tr.defType;
                                                if (!tr.scriptName.empty() && tr.scriptName != "NULL") curEntDesc += " [" + tr.scriptName + "]";
                                                curEntDesc += " (UID " + std::to_string(curEntUid) + ")";
                                            }
                                            else {
                                                uint64_t decodedMapUid = (curEntUid >> 40);
                                                curEntDesc = "UID " + std::to_string(curEntUid) + " (MapUID " + std::to_string(decodedMapUid) + ")";
                                                for (const auto& we : te.worldEntrances) {
                                                    if (we.uid == curEntUid) { curEntDesc = we.displayLabel; break; }
                                                }
                                            }
                                        }
                                        ImGui::TextWrapped("Target: %s", curEntDesc.c_str());

                                        // Direct global UID input
                                        {
                                            char entUidBuf[32];
                                            snprintf(entUidBuf, sizeof(entUidBuf), "%llu", static_cast<unsigned long long>(curEntUid));
                                            ImGui::SetNextItemWidth(-1.0f);
                                            if (ImGui::InputTextWithHint("##RE_RawUid", "Global Entrance UID...", entUidBuf, sizeof(entUidBuf),
                                                    ImGuiInputTextFlags_CharsDecimal | ImGuiInputTextFlags_EnterReturnsTrue)) {
                                                uint64_t uVal = tng_detail::ParseUidVal(entUidBuf);
                                                te.PushSnapshotBeforeEdit(objs, "Set Region Exit Entrance UID");
                                                ctc.SetProp("EntranceConnectedToUID", std::to_string(uVal));
                                                objs.MarkThingMapDirty(selIdx);
                                            }
                                        }

                                        bool linkingExit = (te.isAttaching && te.attachSourceIdx == selIdx && te.attachMode == EThingAttachMode::RegionEntranceToExit);
                                        if (linkingExit) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.48f, 0.24f, 0.78f, 1.0f));
                                        if (ImGui::Button(linkingExit ? "Stop Linking Entrance (ESC)" : "Link Entrance in 3D...", ImVec2(-1.0f, 0.0f))) {
                                            if (linkingExit) te.StopAttaching();
                                            else te.StartAttaching(selIdx, EThingAttachMode::RegionEntranceToExit, false, "Click a REGION_ENTRANCE_POINT in 3D");
                                        }
                                        if (linkingExit) ImGui::PopStyleColor();

                                        bool spawningExitEnt = (te.isAttaching && te.attachSourceIdx == selIdx && te.attachMode == EThingAttachMode::RegionExitSpawnEntrance);
                                        if (spawningExitEnt) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.14f, 0.56f, 0.62f, 1.0f));
                                        if (ImGui::Button(spawningExitEnt ? "Cancel Spawn Entrance (ESC)" : "Spawn & Link Entrance in 3D...", ImVec2(-1.0f, 0.0f))) {
                                            if (spawningExitEnt) te.StopAttaching();
                                            else te.StartAttaching(selIdx, EThingAttachMode::RegionExitSpawnEntrance, false, "Click terrain in loaded maps to spawn REGION_ENTRANCE_POINT");
                                        }
                                        if (spawningExitEnt) ImGui::PopStyleColor();

                                        ImGui::SetNextItemWidth(-1.0f);
                                        if (ImGui::BeginCombo("##RE_EntPick", "Pick Entrance (Loaded Maps / World)...")) {
                                            ImGui::SetNextItemWidth(-1.0f);
                                            ImGui::InputTextWithHint("##RE_EntFlt", "Filter map, region, script...", te.exitEntranceFilter, sizeof(te.exitEntranceFilter));
                                            std::string efLow = detail::ToLowerCopy(te.exitEntranceFilter);
                                            if (ImGui::Selectable("(None / Clear)", curEntUid == 0)) {
                                                te.PushSnapshotBeforeEdit(objs, "Clear Region Exit Entrance");
                                                ctc.SetProp("EntranceConnectedToUID", "0");
                                                objs.MarkThingMapDirty(selIdx);
                                            }

                                            // 1. Entrances on currently loaded maps
                                            bool anyLoadedEnt = false;
                                            for (int ri = 0; ri < static_cast<int>(recs.size()); ++ri) {
                                                if (ri == selIdx) continue;
                                                const auto& lr = recs[ri];
                                                bool isEnt = (lr.defType == "REGION_ENTRANCE_POINT" ||
                                                              lr.FindCtc("CTCDRegionEntrance") != nullptr);
                                                if (!isEnt) continue;
                                                uint64_t targetUid = lr.uid;
                                                if (lr.mapIndex != rec.mapIndex && lr.mapIndex >= 0 && lr.mapIndex < static_cast<int>(tngFiles.size())) {
                                                    targetUid = CalcGlobalThingUID(tngFiles[lr.mapIndex].mapUID, lr.uid);
                                                }
                                                std::string lbl = "[Loaded] " + resolveLoadedMapName(lr.mapIndex) + " / " + lr.defType;
                                                if (!lr.scriptName.empty() && lr.scriptName != "NULL") lbl += " [" + lr.scriptName + "]";
                                                lbl += " (UID " + std::to_string(targetUid) + ")##RE_LE_" + std::to_string(ri);
                                                if (!efLow.empty() && detail::ToLowerCopy(lbl).find(efLow) == std::string::npos) continue;
                                                if (!anyLoadedEnt) {
                                                    ImGui::Separator();
                                                    ImGui::TextDisabled("Loaded Maps");
                                                    anyLoadedEnt = true;
                                                }
                                                bool selEnt = (targetUid == curEntUid);
                                                if (ImGui::Selectable(lbl.c_str(), selEnt)) {
                                                    te.PushSnapshotBeforeEdit(objs, "Link Region Exit Entrance");
                                                    ctc.SetProp("EntranceConnectedToUID", std::to_string(targetUid));
                                                    objs.MarkThingMapDirty(selIdx);
                                                }
                                                if (selEnt) ImGui::SetItemDefaultFocus();
                                            }

                                            // 2. World (.gtg) entrances
                                            if (!te.worldEntrances.empty()) {
                                                ImGui::Separator();
                                                ImGui::TextDisabled("World (.gtg) Entrances");
                                            }
                                            int shownEnt = 0;
                                            for (const auto& we : te.worldEntrances) {
                                                if (!efLow.empty() && detail::ToLowerCopy(we.displayLabel).find(efLow) == std::string::npos) continue;
                                                if (++shownEnt > 300) break;
                                                bool selEnt = (we.uid == curEntUid);
                                                if (ImGui::Selectable(we.displayLabel.c_str(), selEnt)) {
                                                    te.PushSnapshotBeforeEdit(objs, "Link Region Exit Entrance");
                                                    ctc.SetProp("EntranceConnectedToUID", std::to_string(we.uid));
                                                    objs.MarkThingMapDirty(selIdx);
                                                }
                                                if (selEnt) ImGui::SetItemDefaultFocus();
                                            }
                                            ImGui::EndCombo();
                                        }

                                        if (curEntUid != 0) {
                                            int entIdx = objs.FindThingIndexByUID(curEntUid);
                                            if (entIdx >= 0) {
                                                if (ImGui::SmallButton("Go To Entrance##RE_Go")) jumpToThingIdx = entIdx;
                                                ImGui::SameLine();
                                            }
                                            if (ImGui::SmallButton("Clear##RE_Clr")) {
                                                te.PushSnapshotBeforeEdit(objs, "Clear Region Exit Entrance");
                                                ctc.SetProp("EntranceConnectedToUID", "0");
                                                objs.MarkThingMapDirty(selIdx);
                                            }
                                        }
                                        ImGui::Separator();
                                    }

                                    int rmProp = -1;
                                    for (int pi = 0; pi < static_cast<int>(ctc.props.size()); ++pi) {
                                        auto& prop = ctc.props[pi];
                                        if (isLightCtc && (prop.key == "Active" || prop.key == "Overridden" || prop.key == "Colour" ||
                                            prop.key == "InnerRadius" || prop.key == "OuterRadius" || prop.key == "Flicker" ||
                                            prop.key == "Inverted" || prop.key == "Angle" || prop.key == "Width" ||
                                            prop.key == "SpotAngle" || prop.key == "SpotWidth")) {
                                            continue; // Already rendered with dedicated controls above
                                        }
                                        if (isParticleCtc && (prop.key == "ParticleTypeName" || prop.key == "ParticleType" || prop.key == "ParticleName" || prop.key == "EffectName")) {
                                            continue; // Already rendered by Effect Picker combo above
                                        }
                                        if (isContainerRewardCtc && prop.key.rfind("ContainerContents[", 0) == 0) {
                                            continue; // Already rendered by Container Contents picker above
                                        }
                                        if (isCameraCtc && (prop.key == "NumKeyCameras" || prop.key.rfind("KeyCameras[", 0) == 0 ||
                                            prop.key.rfind("LookVector.", 0) == 0 || prop.key.rfind("StartPos.", 0) == 0 ||
                                            prop.key.rfind("EndPos.", 0) == 0 || prop.key.rfind("LookDirection", 0) == 0 ||
                                            prop.key == "TransitionTime" || prop.key == "TrackThing" || prop.key == "FOV")) {
                                            continue; // Already rendered by dedicated Camera CTC controls above
                                        }
                                        if (isScriptedHookCtc && (prop.key == "VersionNumber" || prop.key == "Usable" ||
                                            prop.key == "ForceConfirmation" || prop.key == "TeleportToRegionEntrance" ||
                                            prop.key == "EntranceConnectedToUID" || prop.key == "CameraTrackUID" ||
                                            prop.key == "ReversedOnMiniMap" || prop.key == "HiddenOnMiniMap" ||
                                            prop.key == "SoundName" || prop.key == "AnimationName" || prop.key == "ReplacementObject")) {
                                            continue; // Already rendered by dedicated ScriptedHook controls above
                                        }
                                        if (isRegionExitCtc && (prop.key == "Active" || prop.key == "Radius" ||
                                            prop.key == "MessageRadius" || prop.key == "ReversedOnMiniMap" ||
                                            prop.key == "HiddenOnMiniMap" || prop.key == "EntranceConnectedToUID")) {
                                            continue; // Already rendered by dedicated RegionExit controls above
                                        }
                                        ImGui::PushID(pi);
                                        if (ImGui::SmallButton("-")) rmProp = pi;
                                        ImGui::SameLine();

                                        std::string valUpper = prop.value;
                                        for (char& ch : valUpper) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
                                        if (valUpper == "TRUE" || valUpper == "FALSE") {
                                            bool bv = (valUpper == "TRUE");
                                            if (ImGui::Checkbox(prop.key.c_str(), &bv)) {
                                                te.PushSnapshotBeforeEdit(objs, "Toggle " + prop.key);
                                                prop.value = bv ? "TRUE" : "FALSE";
                                                objs.SyncThingFromRecord(selIdx);
                                            }
                                        }
                                        else {
                                            bool isUidKey = (prop.key.find("UID") != std::string::npos);
                                            ImGui::TextDisabled("%s", prop.key.c_str());
                                            char vbuf[256];
                                            snprintf(vbuf, sizeof(vbuf), "%s", prop.value.c_str());
                                            ImGui::SetNextItemWidth(isUidKey ? (ImGui::GetContentRegionAvail().x - 36.0f) : -1.0f);
                                            if (ImGui::InputText("##CtcPropV", vbuf, sizeof(vbuf))) {
                                                prop.value = vbuf;
                                                objs.SyncThingFromRecord(selIdx);
                                            }
                                            if (isUidKey) {
                                                uint64_t targetU = tng_detail::ParseUidVal(prop.value);
                                                int tIdx = objs.FindThingIndexByUID(targetU);
                                                if (tIdx >= 0) {
                                                    ImGui::SameLine();
                                                    if (ImGui::SmallButton("Go")) jumpToThingIdx = tIdx;
                                                    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Jump to %s", recs[tIdx].defType.c_str());
                                                }
                                            }
                                        }
                                        ImGui::PopID();
                                    }
                                    if (rmProp >= 0) {
                                        te.PushSnapshotBeforeEdit(objs, "Remove CTC Prop");
                                        ctc.props.erase(ctc.props.begin() + rmProp);
                                        objs.SyncThingFromRecord(selIdx);
                                    }
                                }
                                ImGui::PopID();
                            }
                            if (removeCtcIdx >= 0) {
                                te.PushSnapshotBeforeEdit(objs, "Remove CTC");
                                rec.ctcs.erase(rec.ctcs.begin() + removeCtcIdx);
                                objs.SyncThingFromRecord(selIdx);
                            }
                            if (jumpToThingIdx >= 0) {
                                g_State.gizmo.selectedThingIdx = jumpToThingIdx;
                                const auto& p = things[jumpToThingIdx].worldPos;
                                g_State.renderer3D.FrameBox(p.x - 10, p.y - 4, p.z - 10, p.x + 10, p.y + 8, p.z + 10);
                            }
                            ImGui::EndTabItem();
                        }

                        // --- TAB 3: LIVE ANIMATION PLAYBACK (Only shown for animated/skinned meshes #2) ---
                        bool hasSkin = objs.HasSkinnedMesh(selIdx);
                        bool hasDefAnims = (selDef && !selDef->animations.empty());
                        if ((hasSkin || hasDefAnims) && ImGui::BeginTabItem("Animation")) {
                            auto& ap = te.animPlayer;
                            if (!ap.bankLoaded) {
                                ap.EnsureBankLoaded(g_AppConfig.GameRootPath);
                            }
                            if (!ap.bankLoaded) {
                                ImGui::TextColored(ImVec4(1.0f, 0.45f, 0.40f, 1.0f), "%s", ap.lastError.c_str());
                            }
                            else {
                                // Transport controls
                                if (ImGui::Button(ap.playing ? "Pause" : "Play", ImVec2(64.0f, 0.0f))) {
                                    if (ap.parser.Data.IsParsed) ap.playing = !ap.playing;
                                }
                                ImGui::SameLine();
                                if (ImGui::Button("Stop", ImVec2(54.0f, 0.0f))) {
                                    ap.Stop();
                                    objs.ResetAnimationOnMeshes(ap.targetMeshes);
                                }
                                ImGui::SameLine();
                                ImGui::Checkbox("Loop", &ap.looping);
                                ImGui::SliderFloat("Speed", &ap.speed, 0.1f, 3.0f, "%.2fx");

                                if (ap.parser.Data.IsParsed && ap.maxFrames > 0) {
                                    int fIdx = ap.currentFrame;
                                    if (ImGui::SliderInt("Frame", &fIdx, 0, (std::max)(0, ap.maxFrames - 1))) {
                                        ap.playing = false;
                                        ap.currentFrame = fIdx;
                                        ap.currentTime = static_cast<float>(fIdx) / (std::max)(1.0f, ap.sampleFps);
                                        objs.ApplyAnimationToThing(selIdx, ap.parser.Data, ap.activeAnimType, ap.currentTime);
                                    }
                                    ImGui::TextDisabled("Tracks: %zu | FPS: %.0f | Time: %.2fs",
                                        ap.parser.Data.Tracks.size(), ap.sampleFps, ap.currentTime);
                                }

                                ImGui::Separator();
                                if (hasDefAnims) {
                                    ImGui::Checkbox("Show All graphics.big Animations", &te.showAllBankAnims);
                                }
                                ImGui::SetNextItemWidth(-1.0f);
                                ImGui::InputTextWithHint("##AnimFilter",
                                    (hasDefAnims && !te.showAllBankAnims) ? "Filter def animations..." : "Search graphics.big animations...",
                                    te.animFilter, sizeof(te.animFilter));
                                std::string aLow = detail::ToLowerCopy(te.animFilter);

                                if (hasDefAnims && !te.showAllBankAnims) {
                                    ImGui::TextColored(ImVec4(0.95f, 0.82f, 0.45f, 1.0f), "Def Animations (%zu inherited)", selDef->animations.size());
                                    if (ImGui::BeginChild("##WE_DefAnimList", ImVec2(0.0f, (std::max)(160.0f, ImGui::GetContentRegionAvail().y - 4.0f)), true)) {
                                        for (size_t di = 0; di < selDef->animations.size(); ++di) {
                                            const auto& da = selDef->animations[di];
                                            if (!aLow.empty() &&
                                                detail::ToLowerCopy(da.logicalName).find(aLow) == std::string::npos &&
                                                detail::ToLowerCopy(da.bankAnimName).find(aLow) == std::string::npos) {
                                                continue;
                                            }
                                            int bankIdx = ap.FindEntryByName(da.bankAnimName);
                                            bool selA = (bankIdx >= 0 && ap.selectedEntryIdx == bankIdx);
                                            char albl[256];
                                            snprintf(albl, sizeof(albl), "%s  [%s]##da_%zu", da.logicalName.c_str(), da.bankAnimName.c_str(), di);
                                            if (bankIdx < 0) ImGui::BeginDisabled(true);
                                            if (ImGui::Selectable(albl, selA)) {
                                                if (bankIdx >= 0 && ap.LoadAnimationByIndex(bankIdx)) {
                                                    ap.playing = true;
                                                    objs.ApplyAnimationToThing(selIdx, ap.parser.Data, ap.activeAnimType, 0.0f);
                                                }
                                            }
                                            if (bankIdx < 0) ImGui::EndDisabled();
                                        }
                                    }
                                    ImGui::EndChild();
                                }
                                else {
                                    ImGui::TextDisabled("All graphics.big Animations (%zu)", ap.entries.size());
                                    if (ImGui::BeginChild("##WE_AnimList", ImVec2(0.0f, (std::max)(160.0f, ImGui::GetContentRegionAvail().y - 4.0f)), true)) {
                                        int shown = 0;
                                        for (int ai = 0; ai < static_cast<int>(ap.entries.size()) && shown < 300; ++ai) {
                                            const auto& e = ap.entries[ai];
                                            if (!aLow.empty() && detail::ToLowerCopy(e.name).find(aLow) == std::string::npos) continue;
                                            ++shown;
                                            bool sel = (ap.selectedEntryIdx == ai);
                                            if (ImGui::Selectable(e.name.c_str(), sel)) {
                                                if (ap.LoadAnimationByIndex(ai)) {
                                                    ap.playing = true;
                                                    objs.ApplyAnimationToThing(selIdx, ap.parser.Data, ap.activeAnimType, 0.0f);
                                                }
                                            }
                                        }
                                    }
                                    ImGui::EndChild();
                                }
                            }
                            ImGui::EndTabItem();
                        }
                        ImGui::EndTabBar();
                    }
                    }
                    ImGui::EndChild(); // end ##WE_ThingInspBody

                    // Pinned bottom-right Copy & Delete icon buttons at bottom corner of entire Right Window (#6, #7)
                    ImGui::Separator();
                    {
                        const float iconBtnW = 34.0f;
                        const float iconBtnH = 26.0f;
                        const float gap = 6.0f;
                        float totalW = iconBtnW * 2.0f + gap;
                        float availX = ImGui::GetContentRegionAvail().x;
                        if (availX > totalW) ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (availX - totalW));

                        if (drawIconActionBtn("##ThingCopyBtn", g_CopyTexture, g_CopyTexture ? "" : "Dup", ImVec2(iconBtnW, iconBtnH),
                                ImVec4(0.24f, 0.28f, 0.36f, 1.0f), ImVec4(0.34f, 0.40f, 0.52f, 1.0f), ImVec4(0.95f, 0.96f, 0.98f, 1.0f))) {
                            te.PushSnapshotBeforeEdit(objs, "Duplicate Thing");
                            int ni = objs.DuplicateThing(selIdx);
                            if (ni >= 0) g_State.gizmo.selectedThingIdx = ni;
                        }
                        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Duplicate Thing (or hold C + Click in 3D)");

                        ImGui::SameLine(0.0f, gap);
                        if (drawIconActionBtn("##ThingDelBtn", g_DeleteTexture, g_DeleteTexture ? "" : "Del", ImVec2(iconBtnW, iconBtnH),
                                ImVec4(0.55f, 0.16f, 0.16f, 1.0f), ImVec4(0.72f, 0.22f, 0.22f, 1.0f), ImVec4(1.0f, 0.92f, 0.92f, 1.0f))) {
                            te.PushSnapshotBeforeEdit(objs, "Delete Thing");
                            te.StopAndResetAnim(&objs);
                            te.StopAttaching();
                            if (te.camPreviewActive) te.ExitCameraPreview(g_State.renderer3D);
                            objs.DeleteThing(selIdx);
                            g_State.gizmo.ClearSelection();
                        }
                        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Delete Thing (Del)");
                    }
                }
            }
        }
        else if (g_State.activeMode == EEditorMode::Lighting) {
            DrawLightingModeRightPaneLUT(g_State.envSys, g_State.lightingUI, g_State.timeOfDay);
        }
    }
    ImGui::EndChild();
    } // end showRightPanel

    ImVec2 center = ImGui::GetMainViewport()->GetCenter();

    auto modalHoverTip = [](const char* tip) {
        if (tip && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
            ImGui::BeginTooltip();
            ImGui::PushTextWrapPos(ImGui::GetFontSize() * 26.0f);
            ImGui::TextUnformatted(tip);
            ImGui::PopTextWrapPos();
            ImGui::EndTooltip();
        }
    };

    auto pushGoldModalStyle = []() {
        ImGui::PushStyleColor(ImGuiCol_ModalWindowDimBg, ImVec4(0.0f, 0.0f, 0.0f, 0.75f));
        ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.07f, 0.08f, 0.11f, 0.98f));
        ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.85f, 0.70f, 0.30f, 0.35f));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 10.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(20.0f, 18.0f));
    };
    auto popGoldModalStyle = []() {
        ImGui::PopStyleVar(2);
        ImGui::PopStyleColor(3);
    };

    // --- GRAPHICS SETTINGS MODAL (Bank Editor Gold Modal UI) ---
    if (g_State.openGraphicsSettingsModal) {
        ImGui::OpenPopup("Graphics Settings");
        g_State.openGraphicsSettingsModal = false;
    }
    pushGoldModalStyle();
    ImGui::SetNextWindowSize(ImVec2(660.0f, 560.0f), ImGuiCond_Appearing);
    ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (ImGui::BeginPopupModal("Graphics Settings", nullptr, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoTitleBar)) {
        ImVec2 winSize = ImGui::GetWindowSize();
        DrawGoldModalHeader("Graphics Settings");

        bool gfxChanged = false;
        auto& r3d = g_State.renderer3D;

        // Quality Presets (Low / Medium / High)
        ImGui::TextColored(ImVec4(0.95f, 0.82f, 0.45f, 1.0f), "Quality Presets");
        ImGui::Dummy(ImVec2(0, 4));

        const bool isLowPreset = (r3d.msaaSamples == 1 && r3d.shadowResolution <= 512 &&
                                  std::fabs(r3d.shadowDistanceMult - 0.6f) < 0.05f &&
                                  std::fabs(r3d.lodDistanceScale - 0.6f) < 0.05f &&
                                  std::fabs(r3d.floraDistanceScale - 0.5f) < 0.05f);
        const bool isMedPreset = (r3d.msaaSamples == 2 && r3d.shadowResolution == 1024 &&
                                  std::fabs(r3d.shadowDistanceMult - 1.0f) < 0.05f &&
                                  std::fabs(r3d.lodDistanceScale - 1.0f) < 0.05f &&
                                  std::fabs(r3d.floraDistanceScale - 1.0f) < 0.05f);
        const bool isHighPreset = (r3d.msaaSamples >= 4 && r3d.shadowResolution >= 2048 &&
                                   std::fabs(r3d.shadowDistanceMult - 2.0f) < 0.05f &&
                                   std::fabs(r3d.lodDistanceScale - 2.0f) < 0.05f &&
                                   std::fabs(r3d.floraDistanceScale - 3.0f) < 0.05f);

        auto drawPresetBtn = [&](const char* label, bool active, const char* tip, float width) -> bool {
            if (active) {
                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.85f, 0.68f, 0.25f, 0.90f));
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.95f, 0.78f, 0.35f, 1.00f));
                ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.70f, 0.55f, 0.18f, 1.00f));
                ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.05f, 0.05f, 0.05f, 1.0f));
            }
            bool clicked = ImGui::Button(label, ImVec2(width, 28.0f));
            if (active) ImGui::PopStyleColor(4);
            modalHoverTip(tip);
            return clicked;
        };

        float presetBtnW = (ImGui::GetContentRegionAvail().x - 16.0f) / 3.0f;
        if (drawPresetBtn("Low", isLowPreset,
            "Best performance on lower-end GPUs: MSAA Off, 512px Shadows (0.6x dist), aggressive LODs (0.6x), Flora 0.5x, 100m Particles, 32m Terrain Fade.", presetBtnW)) {
            r3d.msaaSamples = 1;
            r3d.shadowResolution = 512;
            r3d.shadowDistanceMult = 0.6f;
            r3d.enableFrustumCulling = true;
            r3d.enableMeshLOD = true;
            r3d.enableTerrainLOD = true;
            r3d.lodDistanceScale = 0.6f;
            r3d.floraDistanceScale = 0.5f;
            r3d.particleRadius = 100.0f;
            r3d.terrainBgFadeStart = 32.0f;
            gfxChanged = true;
        }
        ImGui::SameLine(0.0f, 8.0f);
        if (drawPresetBtn("Medium", isMedPreset,
            "Balanced Fable retail look & smooth frame rate: 2x MSAA, 1024px Shadows (1.0x dist), 1.0x LOD & Flora, 250m Particles, 48m Terrain Fade.", presetBtnW)) {
            r3d.msaaSamples = 2;
            r3d.shadowResolution = 1024;
            r3d.shadowDistanceMult = 1.0f;
            r3d.enableFrustumCulling = true;
            r3d.enableMeshLOD = true;
            r3d.enableTerrainLOD = true;
            r3d.lodDistanceScale = 1.0f;
            r3d.floraDistanceScale = 1.0f;
            r3d.particleRadius = 250.0f;
            r3d.terrainBgFadeStart = 48.0f;
            gfxChanged = true;
        }
        ImGui::SameLine(0.0f, 8.0f);
        if (drawPresetBtn("High", isHighPreset,
            "Crisp modern visuals: 4x MSAA, 2048px Shadows (2.0x dist), extended 2.0x LOD & 3.0x Flora distance, 450m Particles, 120m Terrain Fade.", presetBtnW)) {
            r3d.msaaSamples = 4;
            r3d.shadowResolution = 2048;
            r3d.shadowDistanceMult = 2.0f;
            r3d.enableFrustumCulling = true;
            r3d.enableMeshLOD = true;
            r3d.enableTerrainLOD = true;
            r3d.lodDistanceScale = 2.0f;
            r3d.floraDistanceScale = 3.0f;
            r3d.particleRadius = 450.0f;
            r3d.terrainBgFadeStart = 120.0f;
            gfxChanged = true;
        }

        ImGui::Dummy(ImVec2(0, 8));
        ImGui::Separator();
        ImGui::Dummy(ImVec2(0, 8));

        float footerHeight = 48.0f;
        ImGui::PushStyleColor(ImGuiCol_ScrollbarBg, ImVec4(0.04f, 0.05f, 0.07f, 0.50f));
        ImGui::PushStyleColor(ImGuiCol_ScrollbarGrab, ImVec4(0.30f, 0.35f, 0.45f, 0.60f));
        ImGui::BeginChild("##WE_GfxScroll", ImVec2(0, -footerHeight), false);

        ImGui::Columns(2, "##WE_GfxCols", false);
        ImGui::SetColumnWidth(0, 310.0f);

        // --- Left Column: Core Rendering & Shadows ---
        ImGui::TextColored(ImVec4(0.95f, 0.82f, 0.45f, 1.0f), "Display & Quality");
        ImGui::Dummy(ImVec2(0, 2));

        const char* vsyncItems[] = { "Off (Uncapped)", "1x VSync", "2x VSync", "3x VSync", "4x VSync" };
        int vIdx = std::clamp(g_VSyncInterval, 0, 4);
        ImGui::Text("Frame Cap / VSync");
        ImGui::SetNextItemWidth(-12.0f);
        if (ImGui::Combo("##GfxVsync", &vIdx, vsyncItems, 5)) { g_VSyncInterval = vIdx; gfxChanged = true; }
        modalHoverTip("Limits editor frame pacing to reduce GPU heat and tearing. 1x VSync matches monitor refresh; 2x/3x/4x cap at fractional refresh rates.");

        const char* msaaItems[] = { "Off (1x)", "2x MSAA", "4x MSAA" };
        int msaaIdx = (r3d.msaaSamples >= 4) ? 2 : (r3d.msaaSamples == 2 ? 1 : 0);
        ImGui::Text("Anti-Aliasing");
        ImGui::SetNextItemWidth(-12.0f);
        if (ImGui::Combo("##GfxMsaa", &msaaIdx, msaaItems, 3)) {
            r3d.msaaSamples = (msaaIdx == 2) ? 4 : (msaaIdx == 1 ? 2 : 1);
            gfxChanged = true;
        }
        modalHoverTip("Hardware Multi-Sample Anti-Aliasing for smoother edges on 3D geometry and foliage. Higher values cost more GPU fillrate.");

        const char* shadQualItems[] = { "Low (512)", "Medium (1024)", "High (2048)", "Ultra (4096)" };
        int sqIdx = (r3d.shadowResolution >= 4096) ? 3
                  : (r3d.shadowResolution >= 2048 ? 2
                  : (r3d.shadowResolution >= 1024 ? 1 : 0));
        ImGui::Text("Shadow Quality");
        ImGui::SetNextItemWidth(-12.0f);
        if (ImGui::Combo("##GfxShadQual", &sqIdx, shadQualItems, 4)) {
            static const int kRes[4] = { 512, 1024, 2048, 4096 };
            r3d.shadowResolution = kRes[sqIdx];
            gfxChanged = true;
        }
        modalHoverTip("Resolution of the directional sun/moon shadow map. Higher resolutions produce crisper shadows with less shimmering.");

        ImGui::Text("Shadow Distance");
        ImGui::SetNextItemWidth(-12.0f);
        if (ImGui::SliderFloat("##GfxShadDist", &r3d.shadowDistanceMult, 0.5f, 4.0f, "%.2fx")) gfxChanged = true;
        modalHoverTip("Scales how far from the camera directional shadows are rendered. Increasing distance spreads shadow texels over a wider area.");

        ImGui::Dummy(ImVec2(0, 8));
        ImGui::TextColored(ImVec4(0.95f, 0.82f, 0.45f, 1.0f), "Culling & LODs");
        ImGui::Dummy(ImVec2(0, 2));

        gfxChanged |= ImGui::Checkbox("Frustum & Fade Culling", &r3d.enableFrustumCulling);
        modalHoverTip("Skips rendering terrain patches, meshes, and objects outside the camera view frustum or beyond their draw fade distance.");
        gfxChanged |= ImGui::Checkbox("Native Mesh LODs", &r3d.enableMeshLOD);
        modalHoverTip("Automatically switches distant Fable meshes to lower-polygon LOD levels from graphics.big to boost frame rate.");
        gfxChanged |= ImGui::Checkbox("Terrain Distance LOD", &r3d.enableTerrainLOD);
        modalHoverTip("Simplifies distant live terrain chunks using lower-density heightmap grids.");

        ImGui::NextColumn();

        // --- Right Column: Distances & Camera ---
        ImGui::TextColored(ImVec4(0.95f, 0.82f, 0.45f, 1.0f), "Draw Distances");
        ImGui::Dummy(ImVec2(0, 2));

        ImGui::Text("LOD Scale");
        ImGui::SetNextItemWidth(-6.0f);
        if (ImGui::SliderFloat("##GfxLodScale", &r3d.lodDistanceScale, 0.4f, 3.0f, "%.2fx")) gfxChanged = true;
        modalHoverTip("Multiplier for mesh and terrain LOD transition distances. Higher values keep high-detail models visible farther away.");

        ImGui::Text("Flora Render Distance");
        ImGui::SetNextItemWidth(-6.0f);
        if (ImGui::SliderFloat("##GfxFloraDist", &r3d.floraDistanceScale, 0.25f, 10.0f, "%.2fx")) gfxChanged = true;
        modalHoverTip("Multiplier for local detail grass and plant draw distance. 1.0x matches vanilla Fable; higher values push foliage to the horizon.");

        ImGui::Text("Particle Render Radius");
        ImGui::SetNextItemWidth(-6.0f);
        if (ImGui::SliderFloat("##GfxPartRad", &r3d.particleRadius, 20.0f, 600.0f, "%.0f m")) gfxChanged = true;
        modalHoverTip("Emitters farther than this distance from the camera are neither simulated nor drawn.");

        ImGui::Text("Terrain Detail Fade");
        ImGui::SetNextItemWidth(-6.0f);
        if (ImGui::SliderFloat("##GfxBgFade", &r3d.terrainBgFadeStart, 16.0f, 300.0f, "%.0f m")) gfxChanged = true;
        modalHoverTip("Distance where 8m foreground multi-layered terrain fades into the 64m baked background texture (vanilla Fable = 48m).");

        ImGui::Columns(1);
        ImGui::EndChild();
        ImGui::PopStyleColor(2);

        if (gfxChanged) SaveWorldEditorSettingsToConfig();

        ImGui::Separator();
        ImGui::Dummy(ImVec2(0, 6));
        float closeBtnW = 140.0f;
        ImGui::SetCursorPosX((winSize.x - closeBtnW) * 0.5f);
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.85f, 0.68f, 0.25f, 0.85f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.95f, 0.78f, 0.35f, 1.00f));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.70f, 0.55f, 0.18f, 1.00f));
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.05f, 0.05f, 0.05f, 1.0f));
        if (ImGui::Button("Close", ImVec2(closeBtnW, 28.0f))) {
            ImGui::CloseCurrentPopup();
        }
        ImGui::PopStyleColor(4);
        ImGui::EndPopup();
    }
    popGoldModalStyle();

    // --- CONTROLS & KEYBINDINGS MODAL (Bank Editor Gold Modal UI) ---
    if (g_State.openKeybindingsModal) {
        ImGui::OpenPopup("WorldEditorKeybindings");
        g_State.openKeybindingsModal = false;
        g_State.listeningForRebind = nullptr;
    }
    pushGoldModalStyle();
    ImGui::SetNextWindowSize(ImVec2(620.0f, 650.0f), ImGuiCond_Appearing);
    ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (ImGui::BeginPopupModal("WorldEditorKeybindings", nullptr, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoTitleBar)) {
        ImVec2 winSize = ImGui::GetWindowSize();
        DrawGoldModalHeader("Controls & Keybindings");

        bool kbChanged = false;
        float footerHeight = 52.0f;

        if (ImGui::BeginTabBar("##WE_ControlsTabs")) {
            if (ImGui::BeginTabItem("Keybindings")) {
                ImGui::TextDisabled("Click any key button to rebind. Press ESC to cancel. Right-click a binding to clear.");
                ImGui::Dummy(ImVec2(0, 4));

                auto drawBindRow = [&](const char* label, ShortcutKey& shortcut, const char* tip) {
                    ImGui::AlignTextToFramePadding();
                    ImGui::Text("%s", label);
                    modalHoverTip(tip);
                    ImGui::SameLine(235.0f);

                    std::string btnLabel = shortcut.ToString() + "##WEBind_" + label;
                    bool isListening = (g_State.listeningForRebind == &shortcut);
                    if (isListening) btnLabel = std::string("[ Press any key... ]##WEBind_") + label;

                    if (isListening) {
                        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.65f, 0.50f, 0.16f, 0.95f));
                    }
                    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.85f, 0.70f, 0.30f, 0.85f));
                    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.65f, 0.50f, 0.20f, 1.00f));
                    if (ImGui::Button(btnLabel.c_str(), ImVec2(220.0f, 0.0f))) {
                        g_State.listeningForRebind = &shortcut;
                    }
                    if (ImGui::IsItemClicked(ImGuiMouseButton_Right)) {
                        shortcut.Key = ImGuiKey_None;
                        shortcut.Ctrl = shortcut.Shift = shortcut.Alt = false;
                        if (g_State.listeningForRebind == &shortcut) g_State.listeningForRebind = nullptr;
                        kbChanged = true;
                    }
                    ImGui::PopStyleColor(isListening ? 3 : 2);
                    modalHoverTip(tip);
                };

                ImGui::PushStyleColor(ImGuiCol_ScrollbarBg, ImVec4(0.04f, 0.05f, 0.07f, 0.50f));
                ImGui::PushStyleColor(ImGuiCol_ScrollbarGrab, ImVec4(0.30f, 0.35f, 0.45f, 0.60f));
                ImGui::BeginChild("##WE_KeybindScroll", ImVec2(0, -footerHeight), false);

                ImGui::TextColored(ImVec4(0.95f, 0.82f, 0.45f, 1.0f), "3D Camera Movement");
                ImGui::Separator();
                drawBindRow("Move Forward", g_WEKeybinds.MoveForward, "Fly forward in 3D view (hold Shift for 3x speed, Ctrl for 0.25x precision).");
                drawBindRow("Move Backward", g_WEKeybinds.MoveBackward, "Fly backward in 3D view.");
                drawBindRow("Strafe Left", g_WEKeybinds.StrafeLeft, "Move left relative to the 3D camera.");
                drawBindRow("Strafe Right", g_WEKeybinds.StrafeRight, "Move right relative to the 3D camera.");
                drawBindRow("Move Up", g_WEKeybinds.MoveUp, "Ascend vertically in world space.");
                drawBindRow("Move Down", g_WEKeybinds.MoveDown, "Descend vertically in world space.");
                drawBindRow("Increase Fly Speed", g_WEKeybinds.SpeedUp, "Step up 3D camera fly speed by 25%.");
                drawBindRow("Decrease Fly Speed", g_WEKeybinds.SpeedDown, "Step down 3D camera fly speed by 25%.");

                ImGui::Dummy(ImVec2(0, 8));
                ImGui::TextColored(ImVec4(0.95f, 0.82f, 0.45f, 1.0f), "View & Viewport Shortcuts");
                ImGui::Separator();
                drawBindRow("Toggle 2D / 3D View", g_WEKeybinds.Toggle2D3D, "Switch seamlessly between 2D World Map and 3D Landscape viewport.");
                drawBindRow("Frame Selection / Fit View", g_WEKeybinds.FrameSelection, "Focus the camera on the selected Thing, Map, Region, or fit the world.");
                drawBindRow("Toggle Left Panel", g_Keybinds.ToggleLeftPanel, "Show or hide the left-hand mode tool panel (shared with EgoCore).");
                drawBindRow("Toggle Right Panel", g_Keybinds.ToggleRightPanel, "Show or hide the right-hand inspector panel (shared with EgoCore).");
                drawBindRow("Measure Distance Tool", g_WEKeybinds.MeasureTool, "Toggle the point-to-point distance measurement ruler.");
                drawBindRow("Toggle Wireframe Overlay", g_WEKeybinds.ToggleWireframe, "Toggle terrain wireframe overlay lines in 3D.");
                drawBindRow("Toggle 3D Compass", g_WEKeybinds.ToggleCompass, "Toggle the top-right N/E/S/W compass HUD.");
                drawBindRow("Toggle FPS Counter", g_WEKeybinds.ToggleFpsCounter, "Toggle the top-left FPS and frame-time HUD.");
                drawBindRow("Toggle Flora", g_WEKeybinds.ToggleFlora, "Quickly toggle local detail grass and foliage visibility in 3D.");
                drawBindRow("Toggle Markers & Helpers", g_WEKeybinds.ToggleMarkers, "Quickly hide or reveal invisible editor markers and helper icons.");
                drawBindRow("Toggle Day/Night Cycle", g_WEKeybinds.ToggleDayNight, "Start or pause automatic 24-hour time-of-day cycling.");

                ImGui::Dummy(ImVec2(0, 8));
                ImGui::TextColored(ImVec4(0.95f, 0.82f, 0.45f, 1.0f), "Editing & Actions");
                ImGui::Separator();
                drawBindRow("Save Changes", g_WEKeybinds.Save, "Perform Smart Save for all modified .wld, .lev, .tng, and environment files.");
                drawBindRow("Undo", g_WEKeybinds.Undo, "Undo the last action in the active editor mode.");
                drawBindRow("Redo", g_WEKeybinds.Redo, "Redo the last undone action in the active editor mode.");
                drawBindRow("Delete Selected", g_WEKeybinds.DeleteSelected, "Delete the currently selected Map or Region in World Mode.");

                ImGui::Dummy(ImVec2(0, 8));
                ImGui::TextColored(ImVec4(0.95f, 0.82f, 0.45f, 1.0f), "Editor Modes");
                ImGui::Separator();
                drawBindRow("World Mode", g_WEKeybinds.ModeWorld, "Switch to World Mode (regions, maps, lock/load).");
                drawBindRow("Height Mode", g_WEKeybinds.ModeHeight, "Switch to Height Mode (terrain sculpting).");
                drawBindRow("Water Mode", g_WEKeybinds.ModeWater, "Switch to Water Mode (lakes, seas, rivers).");
                drawBindRow("Theme Mode", g_WEKeybinds.ModeTheme, "Switch to Engine Theme & Flora Mode.");
                drawBindRow("Survey Mode", g_WEKeybinds.ModeSurvey, "Switch to Survey & Navigation Mode.");
                drawBindRow("Thing Mode", g_WEKeybinds.ModeThing, "Switch to Thing placement & CTC editing Mode.");
                drawBindRow("Lighting Mode", g_WEKeybinds.ModeLighting, "Switch to Lighting & Environment Mode.");
                drawBindRow("Cutscene Mode", g_WEKeybinds.ModeCutscene, "Switch to Cutscene Editor & Player Mode.");

                if (g_State.listeningForRebind) {
                    ImGuiIO& io = ImGui::GetIO();
                    for (int i = ImGuiKey_NamedKey_BEGIN; i < ImGuiKey_NamedKey_END; i++) {
                        ImGuiKey key = static_cast<ImGuiKey>(i);
                        bool isModifier = (key == ImGuiKey_LeftCtrl || key == ImGuiKey_RightCtrl ||
                            key == ImGuiKey_LeftShift || key == ImGuiKey_RightShift ||
                            key == ImGuiKey_LeftAlt || key == ImGuiKey_RightAlt ||
                            key == ImGuiKey_LeftSuper || key == ImGuiKey_RightSuper ||
                            key == ImGuiKey_MouseLeft || key == ImGuiKey_MouseRight ||
                            key == ImGuiKey_MouseMiddle || key == ImGuiKey_MouseX1 ||
                            key == ImGuiKey_MouseX2 || key == ImGuiKey_MouseWheelX ||
                            key == ImGuiKey_MouseWheelY);
                        if (ImGui::IsKeyPressed(key) && !isModifier) {
                            if (key == ImGuiKey_Escape) {
                                g_State.listeningForRebind = nullptr;
                            }
                            else {
                                g_State.listeningForRebind->Key = key;
                                g_State.listeningForRebind->Ctrl = io.KeyCtrl;
                                g_State.listeningForRebind->Shift = io.KeyShift;
                                g_State.listeningForRebind->Alt = io.KeyAlt;
                                g_State.listeningForRebind = nullptr;
                                kbChanged = true;
                            }
                            break;
                        }
                    }
                }

                ImGui::EndChild();
                ImGui::PopStyleColor(2);
                ImGui::EndTabItem();
            }

            if (ImGui::BeginTabItem("3D Navigation & Mouse")) {
                auto& r3d = g_State.renderer3D;
                ImGui::PushStyleColor(ImGuiCol_ScrollbarBg, ImVec4(0.04f, 0.05f, 0.07f, 0.50f));
                ImGui::PushStyleColor(ImGuiCol_ScrollbarGrab, ImVec4(0.30f, 0.35f, 0.45f, 0.60f));
                ImGui::BeginChild("##WE_NavScroll", ImVec2(0, -footerHeight), false);

                ImGui::TextColored(ImVec4(0.95f, 0.82f, 0.45f, 1.0f), "3D Camera Navigation Style");
                ImGui::Dummy(ImVec2(0, 4));
                const char* navModes[] = {
                    "Standard (Fable / Free-Fly)",
                    "Unreal / Unity (Hold RMB to Fly)",
                    "Orbit Focus (Blender / Maya Style)"
                };
                ImGui::SetNextItemWidth(320.0f);
                if (ImGui::Combo("Navigation Mode", &r3d.navMode, navModes, 3)) kbChanged = true;
                modalHoverTip("Choose how mouse and keyboard interact in the 3D viewport:\n"
                    "- Standard: WASD/QE always fly when hovered; RMB looks; MMB orbits; Shift+RMB pans.\n"
                    "- Unreal/Unity: Hold RMB to look AND fly with WASD/QE; scroll while holding RMB adjusts speed; MMB pans.\n"
                    "- Orbit Focus: MMB or Alt+LMB orbits; Shift/Alt+MMB pans; Alt+RMB zooms; WASD/QE also fly.");

                ImGui::Dummy(ImVec2(0, 6));
                if (ImGui::Checkbox("Flat Horizontal Movement (XZ Plane)", &r3d.flatMovement)) kbChanged = true;
                modalHoverTip("Moves Forward/Backward strictly horizontally instead of diving/climbing with camera pitch. Use Move Up/Down keys for altitude.");

                if (ImGui::Checkbox("RMB + Scroll Wheel Adjusts Fly Speed", &r3d.rmbWheelSpeed)) kbChanged = true;
                modalHoverTip("While holding the Right Mouse Button, scrolling the mouse wheel smoothly scales 3D Fly Speed up or down (Unreal Engine style).");

                if (ImGui::Checkbox("Invert Mouse Y-Axis", &r3d.invertMouseY)) kbChanged = true;
                modalHoverTip("Inverts vertical pitch direction when looking or orbiting with the mouse.");

                ImGui::Dummy(ImVec2(0, 6));
                ImGui::SetNextItemWidth(240.0f);
                if (ImGui::SliderFloat("Mouse Look Sensitivity", &r3d.mouseSensitivity, 0.25f, 3.0f, "%.2fx")) kbChanged = true;
                modalHoverTip("Scales mouse rotation, orbit, and pan responsiveness in the 3D viewport.");

                ImGui::SetNextItemWidth(240.0f);
                if (ImGui::SliderFloat("Base 3D Fly Speed", &r3d.moveSpeed, 10.0f, 300.0f, "%.0f m/s")) kbChanged = true;
                modalHoverTip("Default flying speed in meters per second. Hold Shift for 3x boost or Ctrl for 0.25x fine control.");

                ImGui::Dummy(ImVec2(0, 12));
                ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.04f, 0.05f, 0.07f, 0.75f));
                ImGui::BeginChild("##WE_MouseRefCard", ImVec2(0.0f, 215.0f), true);
                ImGui::TextColored(ImVec4(0.95f, 0.82f, 0.45f, 1.0f), "ACTIVE MOUSE & MODIFIER REFERENCE");
                ImGui::Separator();
                ImGui::Dummy(ImVec2(0, 4));
                if (r3d.navMode == 0) {
                    ImGui::BulletText("Right-Click Drag: Free-look camera rotation");
                    ImGui::BulletText("Shift + Right-Click Drag: Pan along terrain ground plane");
                    ImGui::BulletText("Middle-Click Drag / Alt + Left-Click Drag: Orbit around cursor target");
                    ImGui::BulletText("Shift + Middle-Click Drag: Screen-space camera pan");
                    ImGui::BulletText("Alt + Right-Click Drag: Smooth dolly zoom");
                    ImGui::BulletText("Mouse Wheel: Dolly forward/back (or Fly Speed while holding RMB)");
                    ImGui::BulletText("Arrow Keys: Smoothly rotate camera yaw & pitch");
                    ImGui::BulletText("Shift (Hold): 3x fast movement  |  Ctrl (Hold): 0.25x precision movement");
                }
                else if (r3d.navMode == 1) {
                    ImGui::BulletText("Hold Right-Click + Move Keys (%s/%s/%s/%s/%s/%s): Free-look & Fly",
                        g_WEKeybinds.MoveForward.ToString().c_str(), g_WEKeybinds.StrafeLeft.ToString().c_str(),
                        g_WEKeybinds.MoveBackward.ToString().c_str(), g_WEKeybinds.StrafeRight.ToString().c_str(),
                        g_WEKeybinds.MoveDown.ToString().c_str(), g_WEKeybinds.MoveUp.ToString().c_str());
                    ImGui::BulletText("Hold Right-Click + Mouse Wheel: Adjust Fly Speed on the fly");
                    ImGui::BulletText("Middle-Click Drag: Screen-space camera pan");
                    ImGui::BulletText("Shift + Middle-Click / Alt + Left-Click Drag: Orbit around target");
                    ImGui::BulletText("Alt + Right-Click Drag / Mouse Wheel: Dolly forward/back");
                    ImGui::BulletText("Shift + Right-Click Drag: Pan along terrain ground plane");
                    ImGui::BulletText("Shift (Hold): 3x fast movement  |  Ctrl (Hold): 0.25x precision movement");
                }
                else {
                    ImGui::BulletText("Middle-Click Drag / Alt + Left-Click Drag: Orbit around cursor target");
                    ImGui::BulletText("Shift + Middle-Click / Alt + Middle-Click Drag: Screen-space pan");
                    ImGui::BulletText("Alt + Right-Click Drag / Mouse Wheel: Smooth dolly zoom");
                    ImGui::BulletText("Right-Click Drag: Free-look camera rotation");
                    ImGui::BulletText("Shift + Right-Click Drag: Ground-plane pan");
                    ImGui::BulletText("Move Keys (%s/%s/%s/%s/%s/%s): Direct 3D fly navigation",
                        g_WEKeybinds.MoveForward.ToString().c_str(), g_WEKeybinds.StrafeLeft.ToString().c_str(),
                        g_WEKeybinds.MoveBackward.ToString().c_str(), g_WEKeybinds.StrafeRight.ToString().c_str(),
                        g_WEKeybinds.MoveDown.ToString().c_str(), g_WEKeybinds.MoveUp.ToString().c_str());
                    ImGui::BulletText("Shift (Hold): 3x fast movement  |  Ctrl (Hold): 0.25x precision movement");
                }
                ImGui::EndChild();
                ImGui::PopStyleColor();

                ImGui::EndChild();
                ImGui::PopStyleColor(2);
                ImGui::EndTabItem();
            }
            ImGui::EndTabBar();
        }

        if (kbChanged) SaveWorldEditorSettingsToConfig();

        ImGui::Separator();
        ImGui::Dummy(ImVec2(0, 6));

        float resetW = 140.0f;
        float closeW = 140.0f;
        float totalW = resetW + 14.0f + closeW;
        ImGui::SetCursorPosX((winSize.x - totalW) * 0.5f);

        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.18f, 0.18f, 0.22f, 1.00f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.35f, 0.30f, 0.20f, 1.00f));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.45f, 0.38f, 0.20f, 1.00f));
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.85f, 0.88f, 0.95f, 1.0f));
        if (ImGui::Button("Reset Defaults", ImVec2(resetW, 28.0f))) {
            g_State.listeningForRebind = nullptr;
            g_WEKeybinds.ResetDefaults();
            g_State.renderer3D.navMode = 0;
            g_State.renderer3D.flatMovement = false;
            g_State.renderer3D.invertMouseY = false;
            g_State.renderer3D.rmbWheelSpeed = true;
            g_State.renderer3D.mouseSensitivity = 1.0f;
            SaveWorldEditorSettingsToConfig();
        }
        ImGui::PopStyleColor(4);
        modalHoverTip("Restore all World Editor shortcuts and 3D navigation settings to their default values.");

        ImGui::SameLine(0.0f, 14.0f);

        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.85f, 0.68f, 0.25f, 0.85f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.95f, 0.78f, 0.35f, 1.00f));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.70f, 0.55f, 0.18f, 1.00f));
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.05f, 0.05f, 0.05f, 1.0f));
        if (ImGui::Button("Close", ImVec2(closeW, 28.0f))) {
            g_State.listeningForRebind = nullptr;
            SaveWorldEditorSettingsToConfig();
            ImGui::CloseCurrentPopup();
        }
        ImGui::PopStyleColor(4);
        ImGui::EndPopup();
    }
    popGoldModalStyle();

    // --- MISSING DEFINITIONS WARNING MODAL ---
    if (g_State.openMissingDefsModal) {
        ImGui::OpenPopup("Missing Definitions Warning");
        g_State.openMissingDefsModal = false;
    }
    pushGoldModalStyle();
    ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(560.0f, 440.0f), ImGuiCond_Appearing);
    if (ImGui::BeginPopupModal("Missing Definitions Warning", nullptr, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoTitleBar)) {
        DrawGoldModalHeader("Missing Definitions");
        ImGui::TextColored(ImVec4(0.95f, 0.78f, 0.32f, 1.0f),
            "Some themes or object definitions referenced by this map were not found in Data/Defs.");
        ImGui::TextWrapped("If you proceed, missing texture themes will use the invalid placeholder texture and missing objects/entities will be skipped.");
        ImGui::Dummy(ImVec2(0, 6));

        if (!g_State.pendingMissingThemes.empty()) {
            ImGui::TextColored(ImVec4(1.0f, 0.55f, 0.45f, 1.0f), "Missing Landscape Themes (%zu):", g_State.pendingMissingThemes.size());
            if (ImGui::BeginChild("##WE_MissThemes", ImVec2(0.0f, 95.0f), true)) {
                for (const auto& s : g_State.pendingMissingThemes) ImGui::BulletText("%s", s.c_str());
            }
            ImGui::EndChild();
        }
        if (!g_State.pendingMissingDefs.empty()) {
            ImGui::TextColored(ImVec4(1.0f, 0.55f, 0.45f, 1.0f), "Missing Object / Entity Definitions (%zu):", g_State.pendingMissingDefs.size());
            if (ImGui::BeginChild("##WE_MissDefs", ImVec2(0.0f, 115.0f), true)) {
                for (const auto& s : g_State.pendingMissingDefs) ImGui::BulletText("%s", s.c_str());
            }
            ImGui::EndChild();
        }

        ImGui::Spacing();
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.85f, 0.68f, 0.25f, 0.85f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.95f, 0.78f, 0.35f, 1.00f));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.70f, 0.55f, 0.18f, 1.00f));
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.05f, 0.05f, 0.05f, 1.0f));
        if (ImGui::Button("Load Anyway (Use Placeholders)", ImVec2(245.0f, 28.0f))) {
            auto kind = g_State.pendingLoadKind;
            int idx = g_State.pendingLoadIndex;
            bool sw = g_State.pendingSwitchTo3D;
            bool addSess = g_State.pendingAddToSession;
            bool frameCam = g_State.pendingFrameCamera;
            std::string levP = g_State.pendingStandaloneLev;
            g_State.pendingLoadKind = WorldEditorState::EPendingLoadKind::None;
            ImGui::CloseCurrentPopup();
            if (kind == WorldEditorState::EPendingLoadKind::SingleMap) ExecuteLoadMapIn3D(idx, sw, addSess, frameCam);
            else if (kind == WorldEditorState::EPendingLoadKind::Region) ExecuteLoadRegionIn3D(idx, sw, addSess, frameCam);
            else if (kind == WorldEditorState::EPendingLoadKind::StandaloneLev) ExecuteLoadStandaloneLevIn3D(levP);
        }
        ImGui::PopStyleColor(4);
        ImGui::SameLine(0.0f, 10.0f);
        if (ImGui::Button("Cancel", ImVec2(110.0f, 28.0f))) {
            g_State.pendingLoadKind = WorldEditorState::EPendingLoadKind::None;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    popGoldModalStyle();

    // --- COPY MAP OPTIONS MODAL (#6) ---
    if (g_State.openCopyModal) {
        ImGui::OpenPopup("Copy Map Options");
        g_State.openCopyModal = false;
    }
    pushGoldModalStyle();
    ImGui::SetNextWindowSize(ImVec2(430.0f, 0.0f), ImGuiCond_Appearing);
    ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (ImGui::BeginPopupModal("Copy Map Options", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoTitleBar)) {
        DrawGoldModalHeader("Copy Map Options");
        ImGui::Checkbox("Copy Things", &g_State.copyThings);
        ImGui::Checkbox("Copy Heightmap", &g_State.copyHeightmap);
        if (g_State.copyHeightmap) {
            ImGui::Indent(18.0f);
            ImGui::Checkbox("Place Height Relatively", &g_State.copyPlaceRelatively);
            if (!g_State.copyPlaceRelatively) {
                ImGui::DragFloat("Relative to Bottom (m)", &g_State.copyRelativeBottom, 0.5f, 0.0f, 2048.0f, "%.2f m");
            }
            ImGui::Unindent(18.0f);
        }
        ImGui::DragFloat("Height Offset (m)", &g_State.copyHeightOffset, 0.5f, -500.0f, 500.0f, "%.2f m");
        modalHoverTip("Shifts the entire copied map (terrain heights and Things) vertically by this offset.");
        ImGui::Checkbox("Copy Themes", &g_State.copyThemes);
        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.85f, 0.68f, 0.25f, 0.85f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.95f, 0.78f, 0.35f, 1.00f));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.70f, 0.55f, 0.18f, 1.00f));
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.05f, 0.05f, 0.05f, 1.0f));
        if (ImGui::Button("Place Copy in 2D", ImVec2(165.0f, 28.0f))) {
            switchTo2DMode();
            g_State.map2DTool = EMap2DTool::DuplicateMap;
            g_State.map2DToolTargetIdx = g_State.copyTargetMapIdx;
            ImGui::CloseCurrentPopup();
        }
        ImGui::PopStyleColor(4);
        ImGui::SameLine(0.0f, 10.0f);
        if (ImGui::Button("Cancel", ImVec2(100.0f, 28.0f))) {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    popGoldModalStyle();

    // --- TRANSFORM MAP MODAL (Resize / Rotate / Flip) (#6) ---
    if (g_State.openTransformModal) {
        ImGui::OpenPopup("Transform Map");
        g_State.openTransformModal = false;
    }
    pushGoldModalStyle();
    ImGui::SetNextWindowSize(ImVec2(440.0f, 0.0f), ImGuiCond_Appearing);
    ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (ImGui::BeginPopupModal("Transform Map", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoTitleBar)) {
        DrawGoldModalHeader("Transform Map");
        int ti = g_State.transformTargetMapIdx;
        if (ti >= 0 && ti < static_cast<int>(g_State.world.maps.size())) {
            const auto& tm = g_State.world.maps[ti];
            ImGui::TextColored(ImVec4(0.95f, 0.82f, 0.45f, 1.0f), "Map: %s (%dx%d m)", tm.shortName.c_str(), tm.sizeX, tm.sizeY);
            ImGui::Separator();

            bool resizeActive = (g_State.map2DTool == EMap2DTool::ResizeMap && g_State.map2DToolTargetIdx == ti);
            if (ImGui::Button(resizeActive ? "Disable 2D Edge Resize Mode" : "Enable 2D Edge Resize Mode", ImVec2(-1.0f, 28.0f))) {
                if (resizeActive) {
                    g_State.map2DTool = EMap2DTool::None;
                    g_State.map2DToolTargetIdx = -1;
                }
                else {
                    switchTo2DMode();
                    g_State.selectedMapIdx = ti;
                    g_State.map2DTool = EMap2DTool::ResizeMap;
                    g_State.map2DToolTargetIdx = ti;
                    ImGui::CloseCurrentPopup();
                }
            }

            ImGui::Spacing();
            ImGui::TextColored(ImVec4(0.95f, 0.82f, 0.45f, 1.0f), "Rotate (Heightmap, Themes & Things)");
            auto runOp = [&](int op, const char* msg) {
                std::string err;
                if (TransformMapInWorld(ti, op, err)) g_State.transformStatus = msg;
                else g_State.transformStatus = "Error: " + err;
            };
            float w3 = (ImGui::GetContentRegionAvail().x - 8.0f) / 3.0f;
            if (ImGui::Button("90° CW", ImVec2(w3, 26.0f))) runOp(0, "Rotated 90° CW.");
            ImGui::SameLine(0, 4);
            if (ImGui::Button("90° CCW", ImVec2(w3, 26.0f))) runOp(1, "Rotated 90° CCW.");
            ImGui::SameLine(0, 4);
            if (ImGui::Button("180°", ImVec2(w3, 26.0f))) runOp(2, "Rotated 180°.");

            ImGui::Spacing();
            ImGui::TextColored(ImVec4(0.95f, 0.82f, 0.45f, 1.0f), "Flip (Heightmap, Themes & Things)");
            float w2 = (ImGui::GetContentRegionAvail().x - 4.0f) * 0.5f;
            if (ImGui::Button("Flip Horizontal (E <-> W)", ImVec2(w2, 26.0f))) runOp(3, "Flipped Horizontally.");
            ImGui::SameLine(0, 4);
            if (ImGui::Button("Flip Vertical (N <-> S)", ImVec2(w2, 26.0f))) runOp(4, "Flipped Vertically.");

            if (!g_State.transformStatus.empty()) {
                ImGui::Spacing();
                ImGui::TextWrapped("%s", g_State.transformStatus.c_str());
            }
        }
        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.85f, 0.68f, 0.25f, 0.85f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.95f, 0.78f, 0.35f, 1.00f));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.70f, 0.55f, 0.18f, 1.00f));
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.05f, 0.05f, 0.05f, 1.0f));
        if (ImGui::Button("Close", ImVec2(-1.0f, 26.0f))) ImGui::CloseCurrentPopup();
        ImGui::PopStyleColor(4);
        ImGui::EndPopup();
    }
    popGoldModalStyle();

    // --- CONTAINER ITEM PICKER MODAL (CTCChest / CTCSearchableContainer / CTCContainerRewardHero) ---
    if (g_State.thingEditor.openContainerItemModal) {
        ImGui::OpenPopup("Select Container Object##WE_ContItemModal");
        g_State.thingEditor.openContainerItemModal = false;
    }
    pushGoldModalStyle();
    ImGui::SetNextWindowSize(ImVec2(460.0f, 500.0f), ImGuiCond_Appearing);
    ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (ImGui::BeginPopupModal("Select Container Object##WE_ContItemModal", nullptr, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoTitleBar)) {
        DrawGoldModalHeader("Select Container Object");
        auto& te = g_State.thingEditor;
        auto& objs = g_State.renderer3D.GetObjects();
        auto& recs = objs.GetTngRecords();
        if (te.containerModalThingIdx >= 0 && te.containerModalThingIdx < static_cast<int>(recs.size()) &&
            te.containerModalCtcIdx >= 0 && te.containerModalCtcIdx < static_cast<int>(recs[te.containerModalThingIdx].ctcs.size())) {
            auto& ctc = recs[te.containerModalThingIdx].ctcs[te.containerModalCtcIdx];
            ImGui::TextColored(ImVec4(0.95f, 0.82f, 0.45f, 1.0f), "%s", ctc.name.c_str());
            ImGui::SetNextItemWidth(-1.0f);
            ImGui::InputTextWithHint("##ContModalFlt", "Filter OBJECT_*...", te.containerRewardFilter, sizeof(te.containerRewardFilter));
            ImGui::Separator();

            g_State.assets.EnsureGameAssetsLoaded(g_AppConfig.GameRootPath);
            std::vector<std::string> objNames;
            for (const auto& kv : g_State.assets.objectDefs.GetAllDefs()) {
                if (kv.second.isTemplate) continue;
                if (kv.second.defCategory == "OBJECT") objNames.push_back(kv.second.defName);
            }
            std::sort(objNames.begin(), objNames.end());
            std::string rfLow = detail::ToLowerCopy(te.containerRewardFilter);

            float listH = (std::max)(120.0f, ImGui::GetContentRegionAvail().y - 38.0f);
            if (ImGui::BeginChild("##ContModalList", ImVec2(0.0f, listH), true)) {
                int shownO = 0;
                for (const auto& on : objNames) {
                    if (!rfLow.empty() && detail::ToLowerCopy(on).find(rfLow) == std::string::npos) continue;
                    if (++shownO > 600) break;
                    if (ImGui::Selectable(on.c_str(), false)) {
                        std::vector<std::string> contents;
                        for (const auto& p : ctc.props) {
                            if (p.key.rfind("ContainerContents[", 0) == 0) {
                                contents.push_back(tng_detail::Unquote(p.value));
                            }
                        }
                        te.PushSnapshotBeforeEdit(objs, te.containerModalItemIdx < 0 ? "Add Container Item" : "Change Container Item");
                        if (te.containerModalItemIdx >= 0 && te.containerModalItemIdx < static_cast<int>(contents.size())) {
                            contents[te.containerModalItemIdx] = on;
                        }
                        else {
                            contents.push_back(on);
                        }
                        ctc.props.erase(std::remove_if(ctc.props.begin(), ctc.props.end(), [](const auto& p) {
                            return p.key.rfind("ContainerContents[", 0) == 0;
                        }), ctc.props.end());
                        for (size_t ri = 0; ri < contents.size(); ++ri) {
                            ctc.SetProp("ContainerContents[" + std::to_string(ri) + "]", "\"" + contents[ri] + "\"");
                        }
                        objs.MarkThingMapDirty(te.containerModalThingIdx);
                        ImGui::CloseCurrentPopup();
                        break;
                    }
                }
            }
            ImGui::EndChild();
        }
        ImGui::Spacing();
        if (ImGui::Button("Cancel", ImVec2(-1.0f, 26.0f))) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    popGoldModalStyle();

    // --- DELETE CONFIRMATION ("Are you sure?") MODAL (#7) ---
    if (g_State.openDeleteConfirmModal) {
        ImGui::OpenPopup("Confirm Delete");
        g_State.openDeleteConfirmModal = false;
    }
    pushGoldModalStyle();
    ImGui::SetNextWindowSize(ImVec2(440.0f, 0.0f), ImGuiCond_Appearing);
    ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (ImGui::BeginPopupModal("Confirm Delete", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoTitleBar)) {
        DrawGoldModalHeader("Confirm Delete");
        if (g_State.deleteConfirmIsRegion && g_State.deleteConfirmIdx >= 0 && g_State.deleteConfirmIdx < static_cast<int>(g_State.world.regions.size())) {
            ImGui::TextWrapped("Are you sure you want to delete region '%s'?", g_State.world.regions[g_State.deleteConfirmIdx].name.c_str());
        }
        else if (!g_State.deleteConfirmIsRegion && g_State.deleteConfirmIdx >= 0 && g_State.deleteConfirmIdx < static_cast<int>(g_State.world.maps.size())) {
            ImGui::TextWrapped("Are you sure you want to delete map '%s' from the world?", g_State.world.maps[g_State.deleteConfirmIdx].shortName.c_str());
        }
        ImGui::Dummy(ImVec2(0, 10));
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.62f, 0.18f, 0.18f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.76f, 0.24f, 0.24f, 1.0f));
        if (ImGui::Button("Yes, Delete", ImVec2(130.0f, 28.0f))) {
            if (g_State.deleteConfirmIsRegion) DeleteRegion(g_State.deleteConfirmIdx);
            else DeleteMapInWorld(g_State.deleteConfirmIdx);
            ImGui::CloseCurrentPopup();
        }
        ImGui::PopStyleColor(2);
        ImGui::SameLine(0.0f, 10.0f);
        if (ImGui::Button("Cancel", ImVec2(100.0f, 28.0f))) {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    popGoldModalStyle();

    // --- UNSAVED CHANGES ON UNLOAD MODAL (#6) ---
    if (g_State.openUnloadConfirmModal) {
        ImGui::OpenPopup("Unsaved Changes");
        g_State.openUnloadConfirmModal = false;
    }
    pushGoldModalStyle();
    ImGui::SetNextWindowSize(ImVec2(480.0f, 0.0f), ImGuiCond_Appearing);
    ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (ImGui::BeginPopupModal("Unsaved Changes", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoTitleBar)) {
        DrawGoldModalHeader("Unsaved Changes");
        ImGui::TextWrapped("There are unsaved changes in this loaded map/region. Would you like to save before unloading?");
        ImGui::Dummy(ImVec2(0, 10));
        auto doUnload = [&](bool forceDirty) {
            if (g_State.unloadConfirmIsRegion && g_State.unloadConfirmIdx >= 0 && g_State.unloadConfirmIdx < static_cast<int>(g_State.world.regions.size())) {
                auto copyIdx = g_State.world.regions[g_State.unloadConfirmIdx].containsMapIndices;
                for (int mi : copyIdx) UnloadEditMap(mi, forceDirty);
            }
            else if (!g_State.unloadConfirmIsRegion) {
                UnloadMapOrParentRegion(g_State.unloadConfirmIdx, forceDirty);
            }
        };
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.85f, 0.68f, 0.25f, 0.85f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.95f, 0.78f, 0.35f, 1.00f));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.70f, 0.55f, 0.18f, 1.00f));
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.05f, 0.05f, 0.05f, 1.0f));
        if (ImGui::Button("Save & Unload", ImVec2(130.0f, 28.0f))) {
            PerformSmartSave();
            doUnload(false);
            ImGui::CloseCurrentPopup();
        }
        ImGui::PopStyleColor(4);
        ImGui::SameLine(0.0f, 8.0f);
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.58f, 0.22f, 0.18f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.72f, 0.28f, 0.24f, 1.0f));
        if (ImGui::Button("Discard & Unload", ImVec2(140.0f, 28.0f))) {
            doUnload(true);
            ImGui::CloseCurrentPopup();
        }
        ImGui::PopStyleColor(2);
        ImGui::SameLine(0.0f, 8.0f);
        if (ImGui::Button("Cancel", ImVec2(90.0f, 28.0f))) {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    popGoldModalStyle();

    // --- ASYNC STB RECOMPILATION PROGRESS MODAL ---
    if (g_State.stbCompiling.load()) {
        ImGui::OpenPopup("Compiling Static Terrain Bank");
    }
    pushGoldModalStyle();
    ImGui::SetNextWindowSize(ImVec2(500.0f, 0.0f), ImGuiCond_Appearing);
    ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (ImGui::BeginPopupModal("Compiling Static Terrain Bank", nullptr,
            ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoTitleBar)) {
        DrawGoldModalHeader("Static Terrain Bank");
        std::string modeLbl, progTxt;
        {
            std::lock_guard<std::mutex> lk(g_State.stbStatusMutex);
            modeLbl = g_State.stbModeLabel;
            progTxt = g_State.stbProgressText;
        }
        float prog = g_State.stbProgress.load();
        double elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - g_State.stbCompileStart).count();

        ImGui::TextColored(ImVec4(0.95f, 0.82f, 0.45f, 1.0f), "%s", modeLbl.c_str());
        ImGui::Spacing();
        ImGui::TextWrapped("%s", progTxt.c_str());
        ImGui::Spacing();

        ImGui::PushStyleColor(ImGuiCol_PlotHistogram, ImVec4(0.92f, 0.74f, 0.24f, 1.0f));
        ImGui::ProgressBar(prog, ImVec2(460.0f, 22.0f));
        ImGui::PopStyleColor();

        ImGui::Spacing();
        ImGui::TextDisabled("Elapsed: %.1f s", elapsed);
        ImGui::SameLine(360.0f);
        bool cancelling = g_State.stbCancelRequested.load();
        ImGui::BeginDisabled(cancelling);
        if (ImGui::Button(cancelling ? "Cancelling..." : "Cancel", ImVec2(100.0f, 26.0f))) {
            g_State.stbCancelRequested.store(true);
        }
        ImGui::EndDisabled();

        if (!g_State.stbCompiling.load()) {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    popGoldModalStyle();

    // Unsaved Flora Builder Close Confirmation Modal (#8)
    if (g_State.floraBuilder.openUnsavedCloseModal) {
        ImGui::OpenPopup("Unsaved Flora Builder Changes##WE_FBClose");
        g_State.floraBuilder.openUnsavedCloseModal = false;
    }
    pushGoldModalStyle();
    ImGui::SetNextWindowSize(ImVec2(460.0f, 0.0f), ImGuiCond_Appearing);
    ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (ImGui::BeginPopupModal("Unsaved Flora Builder Changes##WE_FBClose", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoTitleBar)) {
        DrawGoldModalHeader("Unsaved Flora Changes");
        ImGui::TextWrapped("You have unsaved Engine Theme or Local Detail changes. Save before closing Flora Builder Mode?");
        ImGui::Dummy(ImVec2(0, 10));
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.85f, 0.68f, 0.25f, 0.85f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.95f, 0.78f, 0.35f, 1.00f));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.70f, 0.55f, 0.18f, 1.00f));
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.05f, 0.05f, 0.05f, 1.0f));
        if (ImGui::Button("Save & Close", ImVec2(125, 28))) {
            std::string fbMsg;
            flora_def_io::SaveDirtyFloraBuilderDefs(g_State.floraBuilder, g_AppConfig.GameRootPath, fbMsg);
            g_State.smartSaveStatus = fbMsg;
            CloseFloraBuilderMode();
            ImGui::CloseCurrentPopup();
        }
        ImGui::PopStyleColor(4);
        ImGui::SameLine(0.0f, 8.0f);
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.58f, 0.22f, 0.18f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.72f, 0.28f, 0.24f, 1.0f));
        if (ImGui::Button("Discard & Close", ImVec2(130, 28))) {
            CloseFloraBuilderMode();
            ImGui::CloseCurrentPopup();
        }
        ImGui::PopStyleColor(2);
        ImGui::SameLine(0.0f, 8.0f);
        if (ImGui::Button("Cancel", ImVec2(90, 28))) {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    popGoldModalStyle();

    // Standalone 3D Thing Mesh Preview window (double-click in Things tab #9)
    if (g_State.showThingMeshPreview) {
        ImGui::SetNextWindowSize(ImVec2(520, 480), ImGuiCond_FirstUseEver);
        std::string winTitle = "Mesh Preview: " + g_State.previewThingDefName + "###WE_ThingMeshPreview";
        if (ImGui::Begin(winTitle.c_str(), &g_State.showThingMeshPreview)) {
            ImGui::TextColored(ImVec4(0.95f, 0.82f, 0.45f, 1.0f), "Def: %s", g_State.previewThingDefName.c_str());
            ImGui::Checkbox("Wireframe", &g_State.previewThingWireframe);
            ImGui::SameLine();
            if (ImGui::Button("Select for Placement")) {
                g_State.thingEditor.placeDefType = g_State.previewThingDefName;
            }
            ImGui::Separator();

            if (!g_State.previewThingError.empty()) {
                ImGui::TextColored(ImVec4(1.0f, 0.45f, 0.40f, 1.0f), "%s", g_State.previewThingError.c_str());
            }
            else if (g_pd3dDevice && g_pd3dDeviceContext && !g_State.stbCompiling.load()) {
                ImVec2 avail = ImGui::GetContentRegionAvail();
                float pw = (std::max)(64.0f, avail.x);
                float ph = (std::max)(64.0f, avail.y);

                ID3D11RenderTargetView* prevRTV = nullptr;
                ID3D11DepthStencilView* prevDSV = nullptr;
                g_pd3dDeviceContext->OMGetRenderTargets(1, &prevRTV, &prevDSV);
                D3D11_VIEWPORT prevVP = {};
                UINT numVP = 1;
                g_pd3dDeviceContext->RSGetViewports(&numVP, &prevVP);

                g_State.thingPreviewRenderer.Resize(g_pd3dDevice, pw, ph);
                ID3D11ShaderResourceView* srv = g_State.thingPreviewRenderer.Render(
                    g_pd3dDeviceContext, pw, ph, g_State.previewThingWireframe);

                g_pd3dDeviceContext->OMSetRenderTargets(1, &prevRTV, prevDSV);
                if (numVP > 0) g_pd3dDeviceContext->RSSetViewports(1, &prevVP);
                if (prevRTV) prevRTV->Release();
                if (prevDSV) prevDSV->Release();

                if (srv) {
                    ImGui::Image((ImTextureID)srv, ImVec2(pw, ph));
                }
            }
        }
        ImGui::End();
    }

    PopEgoCoreTheme();

    if (quitToFrontendRequested) {
        SaveWorldEditorSettingsToConfig();
        ShutdownWorldEditor();
        if (onBackToHub) onBackToHub();
    }
}

} // namespace WorldEditor
