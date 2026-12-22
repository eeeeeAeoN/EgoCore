#pragma once
#include <string>
#include <vector>
#include <fstream>
#include <sstream>
#include <filesystem>
#include "InputManager.h"
#include <functional>
#include <regex>

namespace fs = std::filesystem;

struct AppConfig {
    std::string GameRootPath;
    std::vector<std::string> AutoLoadBanks;
    bool IsConfigured = false;
    bool SkipFrontend = false;
    bool ModSystemDirty = false;
    bool DefSystemDirty = false;
    bool TngSystemDirty = false;
    bool FSESystemDirty = false;
    bool ShowDeleteConfirm = true;
    bool ShowAddConfirm = true;
    bool ShowBankDeleteConfirm = true;
    bool ShowUnsavedChangesWarning = true;
    bool EnableLookupGeneration = false;
    bool EnableAutosuggest = true;
    bool DisableWadPrompt = false;
    bool ModEnvironmentSetup = false;
    bool FseSetup = false;
    bool EnableMusic = true;
    float RendererBgColor[4] = { 0.13f, 0.13f, 0.13f, 1.0f };
    bool WorldEditorLeftPanelOpen = false;
    bool WorldEditorRightPanelOpen = false;
    float WorldEditorLeftPanelWidth = 295.0f;
    float WorldEditorRightPanelWidth = 315.0f;
    bool WorldEditorShowCompass = true;
    // Persisted World Editor Options & View settings (#15)
    bool WorldEditorKeepSeesMapsAsStb = true;
    int WorldEditorVSyncInterval = 1;
    int WorldEditorMsaaSamples = 4;
    int WorldEditorShadowResolution = 1024;
    float WorldEditorShadowDistanceMult = 1.0f;
    bool WorldEditorFrustumCulling = true;
    bool WorldEditorMeshLOD = true;
    bool WorldEditorTerrainLOD = true;
    float WorldEditorLodDistanceScale = 1.0f;
    float WorldEditorFloraDistanceScale = 1.0f;
    float WorldEditorParticleRadius = 250.0f;
    float WorldEditorFlySpeed = 60.0f;
    float WorldEditorFovDeg = 45.0f;
    bool WorldEditorAutoDayNight = false;
    float WorldEditorTimeOfDay = 12.0f;
    float WorldEditorTimeOfDaySpeed = 0.125f;
    float WorldEditorSurveyOpacity = 1.8f;
    bool WorldEditorShowGrid = true;
    bool WorldEditorShowLabels = true;
    bool WorldEditorShowRegionOutlines = true;
    int WorldEditorColorMode2D = 0;
    bool WorldEditorShowStbBackdrop = true;
    bool WorldEditorShowSkybox = true;
    bool WorldEditorShowWater = true;
    bool WorldEditorShowFlora = true;
    bool WorldEditorShowObjects = true;
    bool WorldEditorShowCreatures = true;
    bool WorldEditorShowMarkers = true;
    bool WorldEditorShowParticles = true;
    bool WorldEditorShowLights = true;
    bool WorldEditorShowShadows = true;
    bool WorldEditorShowBloom = true;
    bool WorldEditorShowWeather = true;
    bool WorldEditorShowFog = true;
    bool WorldEditorShowSunFlare = true;
    float WorldEditorTerrainBgFadeStart = 48.0f;
    bool WorldEditorOnlyShowActiveSeesMaps = false;
    bool WorldEditorShowOnScreenTooltips = true;
    bool WorldEditorShowWireframe = false;
    bool WorldEditorShowFpsCounter = true;
    int WorldEditorNavMode = 0; // 0 = Standard (Free-Fly), 1 = Unreal (RMB Fly), 2 = Orbit (Alt/MMB Focus)
    bool WorldEditorFlatMovement = false;
    bool WorldEditorInvertMouseY = false;
    bool WorldEditorRmbWheelSpeed = true;
    float WorldEditorMouseSensitivity = 1.0f;
};

inline AppConfig g_AppConfig;
static const std::string CONFIG_FILENAME = "egocore_config.ini";

struct RawMarkedEntry {
    uint32_t    EntryID;
    std::string EntryName;
    int32_t     EntryType;
    int32_t     BankType;
    std::string TypeName;
    std::string BankName;
    std::string SubBankName;
    std::string SourceFullPath;
};
inline std::vector<std::pair<std::string, bool>> g_SavedModOrder;
inline std::vector<RawMarkedEntry>               g_SavedMarkedEntries;
inline float                                      g_SidebarWidth = 300.0f;

inline std::vector<std::string> GetDefaultBanks(const std::string& root) {
    const char* langs[] = { "English", "French", "Italian", "Chinese", "German", "Korean", "Japanese", "Spanish" };
    std::string detectedLang = "English";

    for (const char* l : langs) {
        if (fs::exists(fs::path(root) / "Data" / "Lang" / l)) {
            detectedLang = l;
            break;
        }
    }

    return {
        "\\Data\\graphics\\graphics.big",
        "\\Data\\graphics\\pc\\textures.big",
        "\\Data\\graphics\\pc\\frontend.big",
        "\\Data\\lang\\" + detectedLang + "\\text.big",
        "\\Data\\lang\\" + detectedLang + "\\fonts.big",
        "\\Data\\lang\\" + detectedLang + "\\dialogue.big",
        "\\Data\\misc\\pc\\effects.big",
        "\\Data\\shaders\\pc\\shaders.big"
    };
}

inline void SaveConfig() {
    std::ofstream file(CONFIG_FILENAME);
    if (file.is_open()) {
        file << "Root=" << g_AppConfig.GameRootPath << "\n";
        for (const auto& path : g_AppConfig.AutoLoadBanks) file << "Bank=" << path << "\n";
        file << "ShowDeleteConfirm=" << (g_AppConfig.ShowDeleteConfirm ? "1" : "0") << "\n";
        file << "ShowAddConfirm=" << (g_AppConfig.ShowAddConfirm ? "1" : "0") << "\n";
        file << "ShowBankDeleteConfirm=" << (g_AppConfig.ShowBankDeleteConfirm ? "1" : "0") << "\n";
        file << "ShowUnsavedChangesWarning=" << (g_AppConfig.ShowUnsavedChangesWarning ? "1" : "0") << "\n";
        file << "SkipFrontend=" << (g_AppConfig.SkipFrontend ? "1" : "0") << "\n";
        file << "ModSystemDirty=" << (g_AppConfig.ModSystemDirty ? "1" : "0") << "\n";
        file << "DefSystemDirty=" << (g_AppConfig.DefSystemDirty ? "1" : "0") << "\n";
        file << "TngSystemDirty=" << (g_AppConfig.TngSystemDirty ? "1" : "0") << "\n";
        file << "FSESystemDirty=" << (g_AppConfig.FSESystemDirty ? "1" : "0") << "\n";
        file << "EnableLookupGeneration=" << (g_AppConfig.EnableLookupGeneration ? "1" : "0") << "\n";
        file << "EnableAutosuggest=" << (g_AppConfig.EnableAutosuggest ? "1" : "0") << "\n";
        file << "DisableWadPrompt=" << (g_AppConfig.DisableWadPrompt ? "1" : "0") << "\n";
        file << "ModEnvironmentSetup=" << (g_AppConfig.ModEnvironmentSetup ? "1" : "0") << "\n";
        file << "FseSetup=" << (g_AppConfig.FseSetup ? "1" : "0") << "\n";
        file << "EnableMusic=" << (g_AppConfig.EnableMusic ? "1" : "0") << "\n";
        file << "RendererBgColor=" << g_AppConfig.RendererBgColor[0] << ","
                                   << g_AppConfig.RendererBgColor[1] << ","
                                   << g_AppConfig.RendererBgColor[2] << ","
                                   << g_AppConfig.RendererBgColor[3] << "\n";
        file << "WorldEditorLeftPanelOpen=" << (g_AppConfig.WorldEditorLeftPanelOpen ? "1" : "0") << "\n";
        file << "WorldEditorRightPanelOpen=" << (g_AppConfig.WorldEditorRightPanelOpen ? "1" : "0") << "\n";
        file << "WorldEditorLeftPanelWidth=" << g_AppConfig.WorldEditorLeftPanelWidth << "\n";
        file << "WorldEditorRightPanelWidth=" << g_AppConfig.WorldEditorRightPanelWidth << "\n";
        file << "WorldEditorShowCompass=" << (g_AppConfig.WorldEditorShowCompass ? "1" : "0") << "\n";
        file << "WorldEditorKeepSeesMapsAsStb=" << (g_AppConfig.WorldEditorKeepSeesMapsAsStb ? "1" : "0") << "\n";
        file << "WorldEditorVSyncInterval=" << g_AppConfig.WorldEditorVSyncInterval << "\n";
        file << "WorldEditorMsaaSamples=" << g_AppConfig.WorldEditorMsaaSamples << "\n";
        file << "WorldEditorShadowResolution=" << g_AppConfig.WorldEditorShadowResolution << "\n";
        file << "WorldEditorShadowDistanceMult=" << g_AppConfig.WorldEditorShadowDistanceMult << "\n";
        file << "WorldEditorFrustumCulling=" << (g_AppConfig.WorldEditorFrustumCulling ? "1" : "0") << "\n";
        file << "WorldEditorMeshLOD=" << (g_AppConfig.WorldEditorMeshLOD ? "1" : "0") << "\n";
        file << "WorldEditorTerrainLOD=" << (g_AppConfig.WorldEditorTerrainLOD ? "1" : "0") << "\n";
        file << "WorldEditorLodDistanceScale=" << g_AppConfig.WorldEditorLodDistanceScale << "\n";
        file << "WorldEditorFloraDistanceScale=" << g_AppConfig.WorldEditorFloraDistanceScale << "\n";
        file << "WorldEditorParticleRadius=" << g_AppConfig.WorldEditorParticleRadius << "\n";
        file << "WorldEditorFlySpeed=" << g_AppConfig.WorldEditorFlySpeed << "\n";
        file << "WorldEditorFovDeg=" << g_AppConfig.WorldEditorFovDeg << "\n";
        file << "WorldEditorAutoDayNight=" << (g_AppConfig.WorldEditorAutoDayNight ? "1" : "0") << "\n";
        file << "WorldEditorTimeOfDay=" << g_AppConfig.WorldEditorTimeOfDay << "\n";
        file << "WorldEditorTimeOfDaySpeed=" << g_AppConfig.WorldEditorTimeOfDaySpeed << "\n";
        file << "WorldEditorSurveyOpacity=" << g_AppConfig.WorldEditorSurveyOpacity << "\n";
        file << "WorldEditorShowGrid=" << (g_AppConfig.WorldEditorShowGrid ? "1" : "0") << "\n";
        file << "WorldEditorShowLabels=" << (g_AppConfig.WorldEditorShowLabels ? "1" : "0") << "\n";
        file << "WorldEditorShowRegionOutlines=" << (g_AppConfig.WorldEditorShowRegionOutlines ? "1" : "0") << "\n";
        file << "WorldEditorColorMode2D=" << g_AppConfig.WorldEditorColorMode2D << "\n";
        file << "WorldEditorShowStbBackdrop=" << (g_AppConfig.WorldEditorShowStbBackdrop ? "1" : "0") << "\n";
        file << "WorldEditorShowSkybox=" << (g_AppConfig.WorldEditorShowSkybox ? "1" : "0") << "\n";
        file << "WorldEditorShowWater=" << (g_AppConfig.WorldEditorShowWater ? "1" : "0") << "\n";
        file << "WorldEditorShowFlora=" << (g_AppConfig.WorldEditorShowFlora ? "1" : "0") << "\n";
        file << "WorldEditorShowObjects=" << (g_AppConfig.WorldEditorShowObjects ? "1" : "0") << "\n";
        file << "WorldEditorShowCreatures=" << (g_AppConfig.WorldEditorShowCreatures ? "1" : "0") << "\n";
        file << "WorldEditorShowMarkers=" << (g_AppConfig.WorldEditorShowMarkers ? "1" : "0") << "\n";
        file << "WorldEditorShowParticles=" << (g_AppConfig.WorldEditorShowParticles ? "1" : "0") << "\n";
        file << "WorldEditorShowLights=" << (g_AppConfig.WorldEditorShowLights ? "1" : "0") << "\n";
        file << "WorldEditorShowShadows=" << (g_AppConfig.WorldEditorShowShadows ? "1" : "0") << "\n";
        file << "WorldEditorShowBloom=" << (g_AppConfig.WorldEditorShowBloom ? "1" : "0") << "\n";
        file << "WorldEditorShowWeather=" << (g_AppConfig.WorldEditorShowWeather ? "1" : "0") << "\n";
        file << "WorldEditorShowFog=" << (g_AppConfig.WorldEditorShowFog ? "1" : "0") << "\n";
        file << "WorldEditorShowSunFlare=" << (g_AppConfig.WorldEditorShowSunFlare ? "1" : "0") << "\n";
        file << "WorldEditorTerrainBgFadeStart=" << g_AppConfig.WorldEditorTerrainBgFadeStart << "\n";
        file << "WorldEditorOnlyShowActiveSeesMaps=" << (g_AppConfig.WorldEditorOnlyShowActiveSeesMaps ? "1" : "0") << "\n";
        file << "WorldEditorShowOnScreenTooltips=" << (g_AppConfig.WorldEditorShowOnScreenTooltips ? "1" : "0") << "\n";
        file << "WorldEditorShowWireframe=" << (g_AppConfig.WorldEditorShowWireframe ? "1" : "0") << "\n";
        file << "WorldEditorShowFpsCounter=" << (g_AppConfig.WorldEditorShowFpsCounter ? "1" : "0") << "\n";
        file << "WorldEditorNavMode=" << g_AppConfig.WorldEditorNavMode << "\n";
        file << "WorldEditorFlatMovement=" << (g_AppConfig.WorldEditorFlatMovement ? "1" : "0") << "\n";
        file << "WorldEditorInvertMouseY=" << (g_AppConfig.WorldEditorInvertMouseY ? "1" : "0") << "\n";
        file << "WorldEditorRmbWheelSpeed=" << (g_AppConfig.WorldEditorRmbWheelSpeed ? "1" : "0") << "\n";
        file << "WorldEditorMouseSensitivity=" << g_AppConfig.WorldEditorMouseSensitivity << "\n";

        auto SaveKey = [&](const std::string& name, const ShortcutKey& k) {
            file << name << "=" << (int)k.Key << "," << k.Ctrl << "," << k.Shift << "," << k.Alt << "\n";
            };
        SaveKey("Key_SwitchBankMode", g_Keybinds.SwitchBankMode);
        SaveKey("Key_SwitchDefMode", g_Keybinds.SwitchDefMode);
        SaveKey("Key_SwitchFSEMode", g_Keybinds.SwitchFSEMode);
        SaveKey("Key_SaveEntry", g_Keybinds.SaveEntry);
        SaveKey("Key_Compile", g_Keybinds.Compile);
        SaveKey("Key_NavigateBack", g_Keybinds.NavigateBack);
        SaveKey("Key_NavigateForward", g_Keybinds.NavigateForward);
        SaveKey("Key_DeleteEntry", g_Keybinds.DeleteEntry);
        SaveKey("Key_DuplicateEntry", g_Keybinds.DuplicateEntry);
        SaveKey("Key_MarkForPackaging", g_Keybinds.MarkForPackaging);
        SaveKey("Key_ToggleLeftPanel", g_Keybinds.ToggleLeftPanel);
        SaveKey("Key_ToggleRightPanel", g_Keybinds.ToggleRightPanel);
        SaveKey("Key_LookupDefinition", g_Keybinds.LookupDefinition);

        SaveKey("WEKey_MoveForward", g_WEKeybinds.MoveForward);
        SaveKey("WEKey_MoveBackward", g_WEKeybinds.MoveBackward);
        SaveKey("WEKey_StrafeLeft", g_WEKeybinds.StrafeLeft);
        SaveKey("WEKey_StrafeRight", g_WEKeybinds.StrafeRight);
        SaveKey("WEKey_MoveUp", g_WEKeybinds.MoveUp);
        SaveKey("WEKey_MoveDown", g_WEKeybinds.MoveDown);
        SaveKey("WEKey_SpeedUp", g_WEKeybinds.SpeedUp);
        SaveKey("WEKey_SpeedDown", g_WEKeybinds.SpeedDown);
        SaveKey("WEKey_Toggle2D3D", g_WEKeybinds.Toggle2D3D);
        SaveKey("WEKey_FrameSelection", g_WEKeybinds.FrameSelection);
        SaveKey("WEKey_MeasureTool", g_WEKeybinds.MeasureTool);
        SaveKey("WEKey_ToggleWireframe", g_WEKeybinds.ToggleWireframe);
        SaveKey("WEKey_ToggleCompass", g_WEKeybinds.ToggleCompass);
        SaveKey("WEKey_ToggleFpsCounter", g_WEKeybinds.ToggleFpsCounter);
        SaveKey("WEKey_ToggleFlora", g_WEKeybinds.ToggleFlora);
        SaveKey("WEKey_ToggleMarkers", g_WEKeybinds.ToggleMarkers);
        SaveKey("WEKey_ToggleDayNight", g_WEKeybinds.ToggleDayNight);
        SaveKey("WEKey_Save", g_WEKeybinds.Save);
        SaveKey("WEKey_Undo", g_WEKeybinds.Undo);
        SaveKey("WEKey_Redo", g_WEKeybinds.Redo);
        SaveKey("WEKey_DeleteSelected", g_WEKeybinds.DeleteSelected);
        SaveKey("WEKey_ModeWorld", g_WEKeybinds.ModeWorld);
        SaveKey("WEKey_ModeHeight", g_WEKeybinds.ModeHeight);
        SaveKey("WEKey_ModeWater", g_WEKeybinds.ModeWater);
        SaveKey("WEKey_ModeTheme", g_WEKeybinds.ModeTheme);
        SaveKey("WEKey_ModeSurvey", g_WEKeybinds.ModeSurvey);
        SaveKey("WEKey_ModeThing", g_WEKeybinds.ModeThing);
        SaveKey("WEKey_ModeLighting", g_WEKeybinds.ModeLighting);
        SaveKey("WEKey_ModeCutscene", g_WEKeybinds.ModeCutscene);

        file << "[ModOrder]\n";
        for (const auto& mod : g_SavedModOrder)
            file << mod.first << "|" << (mod.second ? "1" : "0") << "\n";

        file << "[MarkedEntries]\n";
        for (const auto& e : g_SavedMarkedEntries) {
            file << e.EntryID << "|"
                << e.EntryName << "|"
                << e.EntryType << "|"
                << e.BankType << "|"
                << e.TypeName << "|"
                << e.BankName << "|"
                << e.SubBankName << "|"
                << e.SourceFullPath << "\n";
        }

        file.close();
    }
}

inline void LoadConfig() {
    std::ifstream file(CONFIG_FILENAME);
    g_AppConfig.AutoLoadBanks.clear();
    g_AppConfig.IsConfigured = false;
    g_AppConfig.SkipFrontend = false;
    g_AppConfig.ShowDeleteConfirm = true;
    g_AppConfig.ShowAddConfirm = true;
    g_AppConfig.ShowBankDeleteConfirm = true;
    g_AppConfig.ShowUnsavedChangesWarning = true;
    g_AppConfig.ModSystemDirty = false;
    g_AppConfig.DefSystemDirty = false;
    g_AppConfig.TngSystemDirty = false;
    g_AppConfig.FSESystemDirty = false;
    g_AppConfig.EnableLookupGeneration = false;
    g_AppConfig.DisableWadPrompt = false;
    g_AppConfig.ModEnvironmentSetup = false;
    g_AppConfig.EnableMusic = true;
    g_AppConfig.RendererBgColor[0] = 0.13f;
    g_AppConfig.RendererBgColor[1] = 0.13f;
    g_AppConfig.RendererBgColor[2] = 0.13f;
    g_AppConfig.RendererBgColor[3] = 1.0f;
    g_AppConfig.WorldEditorLeftPanelOpen = false;
    g_AppConfig.WorldEditorRightPanelOpen = false;
    g_AppConfig.WorldEditorLeftPanelWidth = 295.0f;
    g_AppConfig.WorldEditorRightPanelWidth = 315.0f;
    g_AppConfig.WorldEditorShowCompass = true;
    g_SavedModOrder.clear();
    g_SavedMarkedEntries.clear();

    if (file.is_open()) {
        std::string line;
        std::string currentSection = "";

        auto ParseKey = [](const std::string& val, ShortcutKey& k) {
            std::stringstream ss(val);
            std::string item;
            if (std::getline(ss, item, ',')) k.Key = (ImGuiKey)std::stoi(item);
            if (std::getline(ss, item, ',')) k.Ctrl = (item == "1");
            if (std::getline(ss, item, ',')) k.Shift = (item == "1");
            if (std::getline(ss, item, ',')) k.Alt = (item == "1");
            };

        while (std::getline(file, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.empty()) continue;

            if (line.front() == '[') {
                currentSection = line;
                continue;
            }

            if (currentSection == "[ModOrder]") {
                size_t delim = line.find_last_of('|');
                if (delim != std::string::npos)
                    g_SavedModOrder.push_back({ line.substr(0, delim), line.substr(delim + 1) == "1" });
                else
                    g_SavedModOrder.push_back({ line, false });
                continue;
            }

            if (currentSection == "[MarkedEntries]") {
                std::stringstream ss(line);
                std::string token;
                std::vector<std::string> fields;
                while (std::getline(ss, token, '|')) fields.push_back(token);
                if (fields.size() == 8) {
                    RawMarkedEntry e;
                    e.EntryID = std::stoul(fields[0]);
                    e.EntryName = fields[1];
                    e.EntryType = std::stoi(fields[2]);
                    e.BankType = std::stoi(fields[3]);
                    e.TypeName = fields[4];
                    e.BankName = fields[5];
                    e.SubBankName = fields[6];
                    e.SourceFullPath = fields[7];
                    g_SavedMarkedEntries.push_back(e);
                }
                continue;
            }

            if (line.find("Root=") == 0) {
                g_AppConfig.GameRootPath = line.substr(5);
                if (!g_AppConfig.GameRootPath.empty() && fs::exists(g_AppConfig.GameRootPath))
                    g_AppConfig.IsConfigured = true;
            }
            else if (line.find("Bank=") == 0) g_AppConfig.AutoLoadBanks.push_back(line.substr(5));
            else if (line.find("ShowDeleteConfirm=") == 0) g_AppConfig.ShowDeleteConfirm = (line.substr(18) == "1");
            else if (line.find("ShowAddConfirm=") == 0) g_AppConfig.ShowAddConfirm = (line.substr(15) == "1");
            else if (line.find("ShowBankDeleteConfirm=") == 0) g_AppConfig.ShowBankDeleteConfirm = (line.substr(22) == "1");
            else if (line.find("ShowUnsavedChangesWarning=") == 0) g_AppConfig.ShowUnsavedChangesWarning = (line.substr(26) == "1");
            else if (line.find("SkipFrontend=") == 0) g_AppConfig.SkipFrontend = (line.substr(13) == "1");
            else if (line.find("ModSystemDirty=") == 0) g_AppConfig.ModSystemDirty = (line.substr(15) == "1");
            else if (line.find("DefSystemDirty=") == 0) g_AppConfig.DefSystemDirty = (line.substr(15) == "1");
            else if (line.find("TngSystemDirty=") == 0) g_AppConfig.TngSystemDirty = (line.substr(15) == "1");
            else if (line.find("FSESystemDirty=") == 0) g_AppConfig.FSESystemDirty = (line.substr(15) == "1");
            else if (line.find("EnableLookupGeneration=") == 0) g_AppConfig.EnableLookupGeneration = (line.substr(23) == "1");
            else if (line.find("EnableAutosuggest=") == 0) g_AppConfig.EnableAutosuggest = (line.substr(18) == "1");
            else if (line.find("DisableWadPrompt=") == 0) g_AppConfig.DisableWadPrompt = (line.substr(17) == "1");
            else if (line.find("ModEnvironmentSetup=") == 0) g_AppConfig.ModEnvironmentSetup = (line.substr(20) == "1");
            else if (line.find("FseSetup=") == 0) g_AppConfig.FseSetup = (line.substr(9) == "1");
            else if (line.find("EnableMusic=") == 0) g_AppConfig.EnableMusic = (line.substr(12) == "1");
            else if (line.find("WorldEditorLeftPanelOpen=") == 0) g_AppConfig.WorldEditorLeftPanelOpen = (line.substr(25) == "1");
            else if (line.find("WorldEditorRightPanelOpen=") == 0) g_AppConfig.WorldEditorRightPanelOpen = (line.substr(26) == "1");
            else if (line.find("WorldEditorLeftPanelWidth=") == 0) { try { g_AppConfig.WorldEditorLeftPanelWidth = std::clamp(std::stof(line.substr(26)), 200.0f, 520.0f); } catch (...) {} }
            else if (line.find("WorldEditorRightPanelWidth=") == 0) { try { g_AppConfig.WorldEditorRightPanelWidth = std::clamp(std::stof(line.substr(27)), 200.0f, 560.0f); } catch (...) {} }
            else if (line.find("WorldEditorShowCompass=") == 0) g_AppConfig.WorldEditorShowCompass = (line.substr(23) == "1");
            else if (line.find("WorldEditorKeepSeesMapsAsStb=") == 0) g_AppConfig.WorldEditorKeepSeesMapsAsStb = (line.substr(29) == "1");
            else if (line.find("WorldEditorVSyncInterval=") == 0) { try { g_AppConfig.WorldEditorVSyncInterval = std::clamp(std::stoi(line.substr(25)), 0, 4); } catch (...) {} }
            else if (line.find("WorldEditorMsaaSamples=") == 0) { try { int v = std::stoi(line.substr(23)); g_AppConfig.WorldEditorMsaaSamples = (v >= 4) ? 4 : (v == 2 ? 2 : 1); } catch (...) {} }
            else if (line.find("WorldEditorShadowResolution=") == 0) { try { int v = std::stoi(line.substr(28)); g_AppConfig.WorldEditorShadowResolution = std::clamp(v, 512, 4096); } catch (...) {} }
            else if (line.find("WorldEditorShadowDistanceMult=") == 0) { try { g_AppConfig.WorldEditorShadowDistanceMult = std::clamp(std::stof(line.substr(30)), 0.5f, 4.0f); } catch (...) {} }
            else if (line.find("WorldEditorFrustumCulling=") == 0) g_AppConfig.WorldEditorFrustumCulling = (line.substr(26) == "1");
            else if (line.find("WorldEditorMeshLOD=") == 0) g_AppConfig.WorldEditorMeshLOD = (line.substr(19) == "1");
            else if (line.find("WorldEditorTerrainLOD=") == 0) g_AppConfig.WorldEditorTerrainLOD = (line.substr(22) == "1");
            else if (line.find("WorldEditorLodDistanceScale=") == 0) { try { g_AppConfig.WorldEditorLodDistanceScale = std::clamp(std::stof(line.substr(28)), 0.4f, 3.0f); } catch (...) {} }
            else if (line.find("WorldEditorFloraDistanceScale=") == 0) { try { g_AppConfig.WorldEditorFloraDistanceScale = std::clamp(std::stof(line.substr(30)), 0.25f, 10.0f); } catch (...) {} }
            else if (line.find("WorldEditorParticleRadius=") == 0) { try { g_AppConfig.WorldEditorParticleRadius = std::clamp(std::stof(line.substr(26)), 20.0f, 600.0f); } catch (...) {} }
            else if (line.find("WorldEditorFlySpeed=") == 0) { try { g_AppConfig.WorldEditorFlySpeed = std::clamp(std::stof(line.substr(20)), 10.0f, 300.0f); } catch (...) {} }
            else if (line.find("WorldEditorFovDeg=") == 0) { try { g_AppConfig.WorldEditorFovDeg = std::clamp(std::stof(line.substr(18)), 25.0f, 100.0f); } catch (...) {} }
            else if (line.find("WorldEditorAutoDayNight=") == 0) g_AppConfig.WorldEditorAutoDayNight = (line.substr(24) == "1");
            else if (line.find("WorldEditorTimeOfDay=") == 0) { try { g_AppConfig.WorldEditorTimeOfDay = std::clamp(std::stof(line.substr(21)), 0.0f, 23.99f); } catch (...) {} }
            else if (line.find("WorldEditorTimeOfDaySpeed=") == 0) { try { g_AppConfig.WorldEditorTimeOfDaySpeed = std::clamp(std::stof(line.substr(26)), 0.01f, 2.0f); } catch (...) {} }
            else if (line.find("WorldEditorSurveyOpacity=") == 0) { try { g_AppConfig.WorldEditorSurveyOpacity = std::clamp(std::stof(line.substr(25)), 0.25f, 3.0f); } catch (...) {} }
            else if (line.find("WorldEditorShowGrid=") == 0) g_AppConfig.WorldEditorShowGrid = (line.substr(20) == "1");
            else if (line.find("WorldEditorShowLabels=") == 0) g_AppConfig.WorldEditorShowLabels = (line.substr(22) == "1");
            else if (line.find("WorldEditorShowRegionOutlines=") == 0) g_AppConfig.WorldEditorShowRegionOutlines = (line.substr(30) == "1");
            else if (line.find("WorldEditorColorMode2D=") == 0) { try { g_AppConfig.WorldEditorColorMode2D = std::clamp(std::stoi(line.substr(23)), 0, 1); } catch (...) {} }
            else if (line.find("WorldEditorShowStbBackdrop=") == 0) g_AppConfig.WorldEditorShowStbBackdrop = (line.substr(27) == "1");
            else if (line.find("WorldEditorShowSkybox=") == 0) g_AppConfig.WorldEditorShowSkybox = (line.substr(22) == "1");
            else if (line.find("WorldEditorShowWater=") == 0) g_AppConfig.WorldEditorShowWater = (line.substr(21) == "1");
            else if (line.find("WorldEditorShowFlora=") == 0) g_AppConfig.WorldEditorShowFlora = (line.substr(21) == "1");
            else if (line.find("WorldEditorShowObjects=") == 0) g_AppConfig.WorldEditorShowObjects = (line.substr(23) == "1");
            else if (line.find("WorldEditorShowCreatures=") == 0) g_AppConfig.WorldEditorShowCreatures = (line.substr(25) == "1");
            else if (line.find("WorldEditorShowMarkers=") == 0) g_AppConfig.WorldEditorShowMarkers = (line.substr(23) == "1");
            else if (line.find("WorldEditorShowParticles=") == 0) g_AppConfig.WorldEditorShowParticles = (line.substr(25) == "1");
            else if (line.find("WorldEditorShowLights=") == 0) g_AppConfig.WorldEditorShowLights = (line.substr(22) == "1");
            else if (line.find("WorldEditorShowShadows=") == 0) g_AppConfig.WorldEditorShowShadows = (line.substr(23) == "1");
            else if (line.find("WorldEditorShowBloom=") == 0) g_AppConfig.WorldEditorShowBloom = (line.substr(21) == "1");
            else if (line.find("WorldEditorShowWeather=") == 0) g_AppConfig.WorldEditorShowWeather = (line.substr(23) == "1");
            else if (line.find("WorldEditorShowFog=") == 0) g_AppConfig.WorldEditorShowFog = (line.substr(19) == "1");
            else if (line.find("WorldEditorShowSunFlare=") == 0) g_AppConfig.WorldEditorShowSunFlare = (line.substr(24) == "1");
            else if (line.find("WorldEditorTerrainBgFadeStart=") == 0) { try { g_AppConfig.WorldEditorTerrainBgFadeStart = std::clamp(std::stof(line.substr(30)), 16.0f, 400.0f); } catch (...) {} }
            else if (line.find("WorldEditorOnlyShowActiveSeesMaps=") == 0) g_AppConfig.WorldEditorOnlyShowActiveSeesMaps = (line.substr(34) == "1");
            else if (line.find("WorldEditorShowOnScreenTooltips=") == 0) g_AppConfig.WorldEditorShowOnScreenTooltips = (line.substr(32) == "1");
            else if (line.find("WorldEditorShowWireframe=") == 0) g_AppConfig.WorldEditorShowWireframe = (line.substr(25) == "1");
            else if (line.find("WorldEditorShowFpsCounter=") == 0) g_AppConfig.WorldEditorShowFpsCounter = (line.substr(26) == "1");
            else if (line.find("WorldEditorNavMode=") == 0) { try { g_AppConfig.WorldEditorNavMode = std::clamp(std::stoi(line.substr(19)), 0, 2); } catch (...) {} }
            else if (line.find("WorldEditorFlatMovement=") == 0) g_AppConfig.WorldEditorFlatMovement = (line.substr(24) == "1");
            else if (line.find("WorldEditorInvertMouseY=") == 0) g_AppConfig.WorldEditorInvertMouseY = (line.substr(24) == "1");
            else if (line.find("WorldEditorRmbWheelSpeed=") == 0) g_AppConfig.WorldEditorRmbWheelSpeed = (line.substr(25) == "1");
            else if (line.find("WorldEditorMouseSensitivity=") == 0) { try { g_AppConfig.WorldEditorMouseSensitivity = std::clamp(std::stof(line.substr(28)), 0.25f, 3.0f); } catch (...) {} }
            else if (line.find("RendererBgColor=") == 0) {
                std::stringstream ss(line.substr(16));
                std::string item;
                float vals[4] = { 0.13f, 0.13f, 0.13f, 1.0f };
                int count = 0;
                while (count < 4 && std::getline(ss, item, ',')) {
                    try {
                        vals[count++] = std::stof(item);
                    } catch (...) {}
                }
                if (count >= 3) {
                    g_AppConfig.RendererBgColor[0] = vals[0];
                    g_AppConfig.RendererBgColor[1] = vals[1];
                    g_AppConfig.RendererBgColor[2] = vals[2];
                    g_AppConfig.RendererBgColor[3] = (count == 4) ? vals[3] : 1.0f;
                }
            }
            else if (line.find("Key_SwitchBankMode=") == 0) ParseKey(line.substr(19), g_Keybinds.SwitchBankMode);
            else if (line.find("Key_SwitchDefMode=") == 0) ParseKey(line.substr(18), g_Keybinds.SwitchDefMode);
            else if (line.find("Key_SwitchFSEMode=") == 0) ParseKey(line.substr(18), g_Keybinds.SwitchFSEMode);
            else if (line.find("Key_SaveEntry=") == 0) ParseKey(line.substr(14), g_Keybinds.SaveEntry);
            else if (line.find("Key_Compile=") == 0) ParseKey(line.substr(12), g_Keybinds.Compile);
            else if (line.find("Key_NavigateBack=") == 0) ParseKey(line.substr(17), g_Keybinds.NavigateBack);
            else if (line.find("Key_NavigateForward=") == 0) ParseKey(line.substr(20), g_Keybinds.NavigateForward);
            else if (line.find("Key_DeleteEntry=") == 0) ParseKey(line.substr(16), g_Keybinds.DeleteEntry);
            else if (line.find("Key_DuplicateEntry=") == 0) ParseKey(line.substr(19), g_Keybinds.DuplicateEntry);
            else if (line.find("Key_MarkForPackaging=") == 0) ParseKey(line.substr(21), g_Keybinds.MarkForPackaging);
            else if (line.find("Key_ToggleLeftPanel=") == 0) ParseKey(line.substr(20), g_Keybinds.ToggleLeftPanel);
            else if (line.find("Key_ToggleRightPanel=") == 0) ParseKey(line.substr(21), g_Keybinds.ToggleRightPanel);
            else if (line.find("Key_LookupDefinition=") == 0) ParseKey(line.substr(21), g_Keybinds.LookupDefinition);
            else if (line.find("WEKey_MoveForward=") == 0) ParseKey(line.substr(18), g_WEKeybinds.MoveForward);
            else if (line.find("WEKey_MoveBackward=") == 0) ParseKey(line.substr(19), g_WEKeybinds.MoveBackward);
            else if (line.find("WEKey_StrafeLeft=") == 0) ParseKey(line.substr(17), g_WEKeybinds.StrafeLeft);
            else if (line.find("WEKey_StrafeRight=") == 0) ParseKey(line.substr(18), g_WEKeybinds.StrafeRight);
            else if (line.find("WEKey_MoveUp=") == 0) ParseKey(line.substr(13), g_WEKeybinds.MoveUp);
            else if (line.find("WEKey_MoveDown=") == 0) ParseKey(line.substr(15), g_WEKeybinds.MoveDown);
            else if (line.find("WEKey_SpeedUp=") == 0) ParseKey(line.substr(14), g_WEKeybinds.SpeedUp);
            else if (line.find("WEKey_SpeedDown=") == 0) ParseKey(line.substr(16), g_WEKeybinds.SpeedDown);
            else if (line.find("WEKey_Toggle2D3D=") == 0) ParseKey(line.substr(17), g_WEKeybinds.Toggle2D3D);
            else if (line.find("WEKey_FrameSelection=") == 0) ParseKey(line.substr(21), g_WEKeybinds.FrameSelection);
            else if (line.find("WEKey_MeasureTool=") == 0) ParseKey(line.substr(18), g_WEKeybinds.MeasureTool);
            else if (line.find("WEKey_ToggleWireframe=") == 0) ParseKey(line.substr(22), g_WEKeybinds.ToggleWireframe);
            else if (line.find("WEKey_ToggleCompass=") == 0) ParseKey(line.substr(20), g_WEKeybinds.ToggleCompass);
            else if (line.find("WEKey_ToggleFpsCounter=") == 0) ParseKey(line.substr(23), g_WEKeybinds.ToggleFpsCounter);
            else if (line.find("WEKey_ToggleFlora=") == 0) ParseKey(line.substr(18), g_WEKeybinds.ToggleFlora);
            else if (line.find("WEKey_ToggleMarkers=") == 0) ParseKey(line.substr(20), g_WEKeybinds.ToggleMarkers);
            else if (line.find("WEKey_ToggleDayNight=") == 0) ParseKey(line.substr(21), g_WEKeybinds.ToggleDayNight);
            else if (line.find("WEKey_Save=") == 0) ParseKey(line.substr(11), g_WEKeybinds.Save);
            else if (line.find("WEKey_Undo=") == 0) ParseKey(line.substr(11), g_WEKeybinds.Undo);
            else if (line.find("WEKey_Redo=") == 0) ParseKey(line.substr(11), g_WEKeybinds.Redo);
            else if (line.find("WEKey_DeleteSelected=") == 0) ParseKey(line.substr(21), g_WEKeybinds.DeleteSelected);
            else if (line.find("WEKey_ModeWorld=") == 0) ParseKey(line.substr(16), g_WEKeybinds.ModeWorld);
            else if (line.find("WEKey_ModeHeight=") == 0) ParseKey(line.substr(17), g_WEKeybinds.ModeHeight);
            else if (line.find("WEKey_ModeWater=") == 0) ParseKey(line.substr(16), g_WEKeybinds.ModeWater);
            else if (line.find("WEKey_ModeTheme=") == 0) ParseKey(line.substr(16), g_WEKeybinds.ModeTheme);
            else if (line.find("WEKey_ModeSurvey=") == 0) ParseKey(line.substr(17), g_WEKeybinds.ModeSurvey);
            else if (line.find("WEKey_ModeThing=") == 0) ParseKey(line.substr(16), g_WEKeybinds.ModeThing);
            else if (line.find("WEKey_ModeLighting=") == 0) ParseKey(line.substr(19), g_WEKeybinds.ModeLighting);
            else if (line.find("WEKey_ModeCutscene=") == 0) ParseKey(line.substr(19), g_WEKeybinds.ModeCutscene);
        }
        file.close();
    }
}


inline std::string GenerateDuplicateName(const std::string& originalName, const std::function<bool(const std::string&)>& existsFn) {
    std::string base = originalName;
    std::regex copyRegex(R"((.*)_COPY(_\d+)?$)", std::regex::icase);
    std::smatch match;
    if (std::regex_match(originalName, match, copyRegex)) {
        base = match[1].str();
    }

    std::string candidate = base + "_COPY";
    if (!existsFn(candidate)) return candidate;

    for (int i = 2; i < 1000; i++) {
        char buf[32];
        snprintf(buf, sizeof(buf), "_COPY_%02d", i);
        candidate = base + buf;
        if (!existsFn(candidate)) return candidate;
    }
    return base + "_COPY_NEW";
}
