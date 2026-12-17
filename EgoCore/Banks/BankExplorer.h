#pragma once
#include "imgui.h"
#include "FileDialogs.h"
#include "DefExplorer.h"
#include "BankTabUI.h" 
#include "FSEBackend.h"
#include "FSETabUI.h"
#include "InputManager.h"
#include "WADBackend.h"
#include "STBBackend.h"
#include "LargeAddressPatcher.h"
#include <windows.h>
#include <shellapi.h>
#include <filesystem>
#include <algorithm>
#include <unordered_map>
#include <thread>
#include <atomic>
#include <mutex>

namespace fs = std::filesystem;
static bool g_HasInitialized = false;
static bool g_TriggerKeybindPopup = false;
inline bool g_TriggerScalingPopup = false;
inline bool g_TriggerGeneralSettingsPopup = false;
inline bool g_ShowAboutPopup = false;
inline bool g_TriggerModEnvModal = false;
inline bool g_TriggerFSEModal = false;
inline fs::path g_AppBaseDir;
inline float g_UIScale = 1.0f;
inline bool g_TriggerAssetChangesExitPopup = false;
inline bool g_TriggerLaunchDirtyModsPopup = false;
inline bool g_TriggerModsInstalledPopup = false;
inline bool g_PendingRunFableLaunch = false;

inline std::atomic<bool> g_IsEditorLoading = false;
inline std::atomic<bool> g_EditorLoadRequested = false;
inline std::mutex g_EditorLoadStatusMutex;
inline std::string g_EditorLoadStatus = "Loading Editor...";
inline std::atomic<bool> g_IsWorldEditorLoading = false;
inline std::atomic<bool> g_WorldEditorLoadRequested = false;
inline std::string g_WorldEditorLoadStatus = "Loading World Editor...";

inline void SetWorldEditorLoadStatus(const std::string& status) {
    std::lock_guard<std::mutex> lock(g_EditorLoadStatusMutex);
    g_WorldEditorLoadStatus = status;
}
inline std::string GetWorldEditorLoadStatus() {
    std::lock_guard<std::mutex> lock(g_EditorLoadStatusMutex);
    return g_WorldEditorLoadStatus;
}

inline void SetEditorLoadStatus(const std::string& status) {
    std::lock_guard<std::mutex> lock(g_EditorLoadStatusMutex);
    g_EditorLoadStatus = status;
}

inline std::string GetEditorLoadStatus() {
    std::lock_guard<std::mutex> lock(g_EditorLoadStatusMutex);
    return g_EditorLoadStatus;
}

extern ID3D11ShaderResourceView* g_BackgroundTexture;
extern int g_BgWidth;
extern int g_BgHeight;
extern ImFont* g_TitleFont;

extern ID3D11ShaderResourceView* g_CloudTexture;
extern int g_CloudWidth;
extern int g_CloudHeight;

struct MainMenuAudio {
    ma_engine engine;
    ma_sound sound;
    bool isInitialized = false;
    bool isMuted = false;

    void ApplyConfig() {
        isMuted = !g_AppConfig.EnableMusic;
        if (isInitialized) {
            ma_sound_set_volume(&sound, isMuted ? 0.0f : 1.0f);
        }
    }

    void Init() {
        if (isInitialized) return;

        if (ma_engine_init(NULL, &engine) == MA_SUCCESS) {
            if (ma_sound_init_from_file(&engine, "Assets/MainMenuTheme.mp3", MA_SOUND_FLAG_STREAM, NULL, NULL, &sound) == MA_SUCCESS) {
                ma_sound_set_looping(&sound, MA_TRUE);
                isInitialized = true;
                ApplyConfig();
                ma_sound_start(&sound);
            }
            else {
                isInitialized = true;
            }
        }
    }

    void Update(bool isInAllowedMode) {
        if (!isInitialized) return;

        bool shouldPlay = g_AppConfig.EnableMusic && isInAllowedMode;

        if (shouldPlay) {
            if (!ma_sound_is_playing(&sound)) {
                ma_sound_start(&sound);
            }
        }
        else {
            if (ma_sound_is_playing(&sound)) {
                ma_sound_stop(&sound);
            }
        }
    }

    void Toggle() {
        if (!isInitialized) return;

        g_AppConfig.EnableMusic = !g_AppConfig.EnableMusic;
        ApplyConfig();
        SaveConfig();
    }

    void Shutdown() {
        if (!isInitialized) return;
        ma_sound_uninit(&sound);
        ma_engine_uninit(&engine);
        isInitialized = false;
    }
};

extern MainMenuAudio g_MenuAudio;
extern ImTextureID g_MusicOnTexture;
extern ImTextureID g_MusicOffTexture;
extern ImTextureID g_CompileTexture;

enum class EAppState {
    Setup,
    Frontend,
    ModCreator,
    ModsManager,
    WorldEditor
};

inline void DrawGoldModalHeader(const char* title, float headerHeight = 58.0f) {
    ImDrawList* drawList = ImGui::GetWindowDrawList();
    ImVec2 winPos = ImGui::GetWindowPos();
    ImVec2 winSize = ImGui::GetWindowSize();
    ImVec2 winMax = ImVec2(winPos.x + winSize.x, winPos.y + winSize.y);

    // Outer Gold Glow Aura
    for (int i = 3; i >= 1; i--) {
        float expand = (float)i * 1.8f;
        float glowAlpha = (1.0f - (float)i / 4.0f) * 0.25f;
        ImU32 glowCol = IM_COL32(242, 193, 78, (uint32_t)(glowAlpha * 255.0f));
        drawList->AddRect(
            ImVec2(winPos.x - expand, winPos.y - expand),
            ImVec2(winMax.x + expand, winMax.y + expand),
            glowCol, 10.0f + expand, 0, 1.2f
        );
    }

    ImVec2 headerMin = winPos;
    ImVec2 headerMax = ImVec2(winMax.x, winPos.y + headerHeight);
    drawList->AddRectFilledMultiColor(
        headerMin, headerMax,
        IM_COL32(242, 193, 78, 30),
        IM_COL32(110, 140, 175, 15),
        IM_COL32(0, 0, 0, 0),
        IM_COL32(0, 0, 0, 0)
    );

    if (g_TitleFont) ImGui::PushFont(g_TitleFont);
    ImGui::TextColored(ImVec4(0.95f, 0.82f, 0.45f, 1.0f), "%s", title);
    if (g_TitleFont) ImGui::PopFont();

    ImGui::Dummy(ImVec2(0, 4));
    drawList->AddLine(
        ImVec2(winPos.x + 20.0f, ImGui::GetCursorScreenPos().y),
        ImVec2(winMax.x - 20.0f, ImGui::GetCursorScreenPos().y),
        IM_COL32(242, 193, 78, 110), 1.2f
    );
    ImGui::Dummy(ImVec2(0, 12));
}

// --- This must be included here to avoid compiler errors. This is what happens when you make a project out of all headers. 
#include "ModManagerUI.h"
#include "../Definitions/DefDecompilerUI.h"
#include "../WorldEditor/WorldEditorUI.h"

inline EAppState g_CurrentAppState = EAppState::Setup;

static void UpdateUIScale(float scale) {
    ImGuiIO& io = ImGui::GetIO();
    io.FontGlobalScale = scale;

    ImGuiStyle& style = ImGui::GetStyle();
    style = ImGuiStyle();
    style.ScaleAllSizes(scale);
}

inline void ApplyModEnvironmentFix(const std::string& gameRoot) {
    fs::path rootPath(gameRoot);
    fs::path resourcesDir = (g_AppBaseDir.empty() ? fs::current_path() : g_AppBaseDir) / "Resources";

    if (fs::exists(resourcesDir)) {
        std::error_code ec;

        fs::path resourcesData = resourcesDir / "Data";
        if (fs::exists(resourcesData)) {
            fs::copy(resourcesData, rootPath / "Data",
                fs::copy_options::overwrite_existing | fs::copy_options::recursive, ec);
        }

        fs::path srcFseFolder = resourcesDir / "Mods";
        if (fs::exists(srcFseFolder)) {
            fs::copy(srcFseFolder, rootPath / "Mods",
                fs::copy_options::overwrite_existing | fs::copy_options::recursive, ec);
        }

        fs::path srcDinput = resourcesDir / "dinput8.dll";
        fs::path srcAsi = resourcesDir / "FableModLoader.asi";

        if (fs::exists(srcDinput)) {
            fs::copy_file(srcDinput, rootPath / "dinput8.dll",
                fs::copy_options::overwrite_existing, ec);
        }
        if (fs::exists(srcAsi)) {
            fs::copy_file(srcAsi, rootPath / "FableModLoader.asi",
                fs::copy_options::overwrite_existing, ec);
        }
    }

    LargeAddressPatcher::EnsureFableFolder4GB(gameRoot);

    g_AppConfig.ModEnvironmentSetup = true;
    SaveConfig();

    // Reload defs, headers, sound banks, and binaries now that Resources\Data has been deployed
    LoadDefsFromFolder(gameRoot, true);
    LoadSystemBinaries(gameRoot);
}

inline void ApplyFSEInstallation(const std::string& gameRoot, bool useLuaScripts = true) {
    fs::path rootPath(gameRoot);
    fs::path resourcesDir = (g_AppBaseDir.empty() ? fs::current_path() : g_AppBaseDir) / "Resources";
    std::error_code ec;

    if (fs::exists(resourcesDir)) {
        fs::path srcFseDll = resourcesDir / "FableScriptExtender.dll";
        if (fs::exists(srcFseDll)) {
            fs::copy_file(srcFseDll, rootPath / "FableScriptExtender.dll",
                fs::copy_options::overwrite_existing, ec);
        }

        fs::path srcModsIni = resourcesDir / "Mods.ini";
        if (fs::exists(srcModsIni)) {
            fs::copy_file(srcModsIni, rootPath / "Mods.ini",
                fs::copy_options::overwrite_existing, ec);
        }

        fs::path dstFseFolder = rootPath / "FSE";
        if (useLuaScripts) {
            fs::path srcFseFolder = resourcesDir / "FSE";
            if (fs::exists(srcFseFolder)) {
                fs::copy(srcFseFolder, dstFseFolder,
                    fs::copy_options::overwrite_existing | fs::copy_options::recursive, ec);
            }
        }
        else {
            fs::path dstMasterDir = dstFseFolder / "Master";
            fs::create_directories(dstMasterDir, ec);

            fs::path srcMasterLua = resourcesDir / "FSE" / "Master" / "FSE_Master.lua";
            fs::path dstMasterLua = dstMasterDir / "FSE_Master.lua";
            if (fs::exists(srcMasterLua)) {
                fs::copy_file(srcMasterLua, dstMasterLua, fs::copy_options::overwrite_existing, ec);
            }
            else {
                std::ofstream masterOut(dstMasterLua);
                if (masterOut.is_open()) {
                    masterOut << "-- FSE_Master.lua\n"
                              << "-- This script's ONLY job is to persist the global state.\n\n"
                              << "function Init(quest)\n"
                              << "end\n\n"
                              << "function Main(quest)\n"
                              << "end\n\n"
                              << "function OnPersist(quest, context)\n"
                              << "end\n";
                }
            }

            std::ofstream questsOut(dstFseFolder / "quests.lua");
            if (questsOut.is_open()) {
                questsOut << "Quests = {\n\n"
                          << "    FSE_Master = {\n"
                          << "        name = \"FSE_Master\",\n"
                          << "        file = \"Master/FSE_Master\",\n"
                          << "        id = 50000,\n"
                          << "        entity_scripts = {}\n"
                          << "    }\n"
                          << "}\n";
            }
        }
    }

    // Write FableScriptExtender.ini in the game root directory
    {
        std::ofstream iniOut(rootPath / "FableScriptExtender.ini");
        if (iniOut.is_open()) {
            iniOut << "[General]\n";
            iniOut << "UseLuaScripts=" << (useLuaScripts ? "1" : "0") << "\n";
            iniOut << "EnableLogging=0\n";
        }
    }

    CheckFSEInstalled(gameRoot);
    g_FSEWorkspace.IsLoaded = false;
    LoadQuestsLua();

    g_AppConfig.FseSetup = true;
    SaveConfig();
}

inline void CheckModEnvironmentAndFSE(const std::string& gameRoot) {
    if (gameRoot.empty() || !fs::exists(gameRoot)) return;

    fs::path rootPath(gameRoot);
    fs::path miscDir = rootPath / "Data" / "Misc";
    fs::path defsDir = rootPath / "Data" / "Defs";

    if (!g_AppConfig.ModEnvironmentSetup) {
        bool loaderValid = fs::exists(rootPath / "dinput8.dll") &&
            fs::exists(rootPath / "FableModLoader.asi");

        bool miscValid = fs::exists(miscDir / "sound_animation_events.txt") &&
            fs::exists(miscDir / "game_animation_events.txt");

        bool defsValid = fs::exists(defsDir / "building.tpl") &&
            fs::exists(defsDir / "creature.tpl") &&
            fs::exists(defsDir / "objects.tpl");

        if (!loaderValid || !miscValid || !defsValid) {
            g_TriggerModEnvModal = true;
            return;
        }
        else {
            g_AppConfig.ModEnvironmentSetup = true;
            SaveConfig();
        }
    }

    if (!g_AppConfig.FseSetup) {
        bool fseValid = fs::exists(rootPath / "FableScriptExtender.dll");

        if (!fseValid) {
            g_TriggerFSEModal = true;
        }
        else {
            g_AppConfig.FseSetup = true;
            SaveConfig();
        }
    }
}

inline void TriggerStartupChecks(const std::string& gameRoot) {
    if (gameRoot.empty() || !fs::exists(gameRoot)) return;

    WADBackend::g_OnWadPromptCompleted = [](const std::string& root) {
        std::string target = root.empty() ? g_AppConfig.GameRootPath : root;
        CheckModEnvironmentAndFSE(target);
    };

    if (!WADBackend::TriggerPrompt(gameRoot)) {
        CheckModEnvironmentAndFSE(gameRoot);
    }
}

inline void DrawEnvironmentModals() {
    if (g_TriggerModEnvModal) {
        ImGui::OpenPopup("Fix Modding Environment");
        g_TriggerModEnvModal = false;
    }
    ImGui::PushStyleColor(ImGuiCol_ModalWindowDimBg, ImVec4(0.0f, 0.0f, 0.0f, 0.75f));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.07f, 0.08f, 0.11f, 0.96f));
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.85f, 0.70f, 0.30f, 0.35f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 10.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(20.0f, 18.0f));

    ImGui::SetNextWindowSize(ImVec2(520, 220), ImGuiCond_Appearing);
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));

    if (ImGui::BeginPopupModal("Fix Modding Environment", NULL, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoTitleBar)) {
        ImDrawList* drawList = ImGui::GetWindowDrawList();
        ImVec2 winPos = ImGui::GetWindowPos();
        ImVec2 winSize = ImGui::GetWindowSize();
        ImVec2 winMax = ImVec2(winPos.x + winSize.x, winPos.y + winSize.y);

        for (int i = 3; i >= 1; i--) {
            float expand = (float)i * 1.8f;
            float glowAlpha = (1.0f - (float)i / 4.0f) * 0.25f;
            ImU32 glowCol = IM_COL32(242, 193, 78, (uint32_t)(glowAlpha * 255.0f));
            drawList->AddRect(
                ImVec2(winPos.x - expand, winPos.y - expand),
                ImVec2(winMax.x + expand, winMax.y + expand),
                glowCol, 10.0f + expand, 0, 1.2f
            );
        }
        ImVec2 headerMin = winPos;
        ImVec2 headerMax = ImVec2(winMax.x, winPos.y + 58.0f);
        drawList->AddRectFilledMultiColor(
            headerMin, headerMax,
            IM_COL32(242, 193, 78, 30),
            IM_COL32(110, 140, 175, 15),
            IM_COL32(0, 0, 0, 0),
            IM_COL32(0, 0, 0, 0)
        );
        if (g_TitleFont) ImGui::PushFont(g_TitleFont);
        ImGui::TextColored(ImVec4(0.95f, 0.82f, 0.45f, 1.0f), "Fix Modding Environment");
        if (g_TitleFont) ImGui::PopFont();

        ImGui::Dummy(ImVec2(0, 4));
        drawList->AddLine(
            ImVec2(winPos.x + 20.0f, ImGui::GetCursorScreenPos().y),
            ImVec2(winMax.x - 20.0f, ImGui::GetCursorScreenPos().y),
            IM_COL32(242, 193, 78, 110), 1.2f
        );
        ImGui::Dummy(ImVec2(0, 12));
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.85f, 0.88f, 0.95f, 0.95f));
        ImGui::TextWrapped("Required modding files or definition templates are missing from your game directory.");
        ImGui::Dummy(ImVec2(0, 4));
        ImGui::TextWrapped("Would you like EgoCore to fix your modding environment now?");
        ImGui::PopStyleColor();

        ImGui::Dummy(ImVec2(0, 16));
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.85f, 0.68f, 0.25f, 0.85f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.95f, 0.78f, 0.35f, 1.00f));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.70f, 0.55f, 0.18f, 1.00f));
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.05f, 0.05f, 0.05f, 1.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 6.0f);

        if (ImGui::Button("Yes, Fix Environment", ImVec2(180, 28))) {
            ApplyModEnvironmentFix(g_AppConfig.GameRootPath);
            LoadSystemBinaries(g_AppConfig.GameRootPath);
            ImGui::CloseCurrentPopup();

            CheckModEnvironmentAndFSE(g_AppConfig.GameRootPath);
        }
        ImGui::PopStyleVar();
        ImGui::PopStyleColor(4);

        ImGui::SameLine(0, 12.0f);
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.16f, 0.18f, 0.24f, 0.90f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.28f, 0.32f, 0.42f, 1.00f));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.12f, 0.14f, 0.18f, 1.00f));
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.85f, 0.88f, 0.95f, 1.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 6.0f);

        if (ImGui::Button("Not Now", ImVec2(110, 28))) {
            ImGui::CloseCurrentPopup();
            if (!g_AppConfig.FseSetup) {
                if (!fs::exists(fs::path(g_AppConfig.GameRootPath) / "FableScriptExtender.dll")) {
                    g_TriggerFSEModal = true;
                }
                else {
                    g_AppConfig.FseSetup = true;
                    SaveConfig();
                }
            }
        }
        ImGui::PopStyleVar();
        ImGui::PopStyleColor(4);

        ImGui::EndPopup();
    }
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(3);

    static bool s_InstallFseUseLuaScripts = true;
    if (g_TriggerFSEModal) {
        s_InstallFseUseLuaScripts = true;
        ImGui::OpenPopup("Install Fable Script Extender");
        g_TriggerFSEModal = false;
    }
    ImGui::PushStyleColor(ImGuiCol_ModalWindowDimBg, ImVec4(0.0f, 0.0f, 0.0f, 0.75f));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.07f, 0.08f, 0.11f, 0.96f));
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.85f, 0.70f, 0.30f, 0.35f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 10.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(20.0f, 18.0f));

    ImGui::SetNextWindowSize(ImVec2(520, 260), ImGuiCond_Appearing);
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));

    if (ImGui::BeginPopupModal("Install Fable Script Extender", NULL, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoTitleBar)) {
        ImDrawList* drawList = ImGui::GetWindowDrawList();
        ImVec2 winPos = ImGui::GetWindowPos();
        ImVec2 winSize = ImGui::GetWindowSize();
        ImVec2 winMax = ImVec2(winPos.x + winSize.x, winPos.y + winSize.y);

        for (int i = 3; i >= 1; i--) {
            float expand = (float)i * 1.8f;
            float glowAlpha = (1.0f - (float)i / 4.0f) * 0.25f;
            ImU32 glowCol = IM_COL32(242, 193, 78, (uint32_t)(glowAlpha * 255.0f));
            drawList->AddRect(
                ImVec2(winPos.x - expand, winPos.y - expand),
                ImVec2(winMax.x + expand, winMax.y + expand),
                glowCol, 10.0f + expand, 0, 1.2f
            );
        }
        ImVec2 headerMin = winPos;
        ImVec2 headerMax = ImVec2(winMax.x, winPos.y + 58.0f);
        drawList->AddRectFilledMultiColor(
            headerMin, headerMax,
            IM_COL32(242, 193, 78, 30),
            IM_COL32(110, 140, 175, 15),
            IM_COL32(0, 0, 0, 0),
            IM_COL32(0, 0, 0, 0)
        );

        if (g_TitleFont) ImGui::PushFont(g_TitleFont);
        ImGui::TextColored(ImVec4(0.95f, 0.82f, 0.45f, 1.0f), "Install Fable Script Extender");
        if (g_TitleFont) ImGui::PopFont();

        ImGui::Dummy(ImVec2(0, 4));

        drawList->AddLine(
            ImVec2(winPos.x + 20.0f, ImGui::GetCursorScreenPos().y),
            ImVec2(winMax.x - 20.0f, ImGui::GetCursorScreenPos().y),
            IM_COL32(242, 193, 78, 110), 1.2f
        );
        ImGui::Dummy(ImVec2(0, 12));
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.85f, 0.88f, 0.95f, 0.95f));
        ImGui::TextWrapped("Fable Script Extender (FSE) is not installed in your game directory.");
        ImGui::Dummy(ImVec2(0, 4));
        ImGui::TextWrapped("Would you like EgoCore to install FSE now?");
        ImGui::Dummy(ImVec2(0, 10));
        ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0.16f, 0.18f, 0.24f, 0.90f));
        ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, ImVec4(0.26f, 0.29f, 0.38f, 1.00f));
        ImGui::PushStyleColor(ImGuiCol_FrameBgActive, ImVec4(0.12f, 0.14f, 0.18f, 1.00f));
        ImGui::PushStyleColor(ImGuiCol_CheckMark, ImVec4(0.90f, 0.75f, 0.35f, 1.00f));
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 5.0f);
        ImGui::Checkbox("Use LUA Scripts", &s_InstallFseUseLuaScripts);
        ImGui::PopStyleVar();
        ImGui::PopStyleColor(4);
        if (ImGui::IsItemHovered()) {
            ImGui::BeginTooltip();
            ImGui::PushTextWrapPos(ImGui::GetFontSize() * 24.0f);
            ImGui::TextUnformatted(
                "Replaces vanilla C++ scripts with FSE's Lua scripts. "
                "Uncheck to keep vanilla scripts and install only the minimal FSE_Master for custom quest mods."
            );
            ImGui::PopTextWrapPos();
            ImGui::EndTooltip();
        }
        ImGui::PopStyleColor();

        ImGui::Dummy(ImVec2(0, 14));

        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.85f, 0.68f, 0.25f, 0.85f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.95f, 0.78f, 0.35f, 1.00f));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.70f, 0.55f, 0.18f, 1.00f));
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.05f, 0.05f, 0.05f, 1.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 6.0f);

        if (ImGui::Button("Yes, Install FSE", ImVec2(160, 28))) {
            ApplyFSEInstallation(g_AppConfig.GameRootPath, s_InstallFseUseLuaScripts);
            ImGui::CloseCurrentPopup();
        }
        ImGui::PopStyleVar();
        ImGui::PopStyleColor(4);

        ImGui::SameLine(0, 12.0f);

        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.16f, 0.18f, 0.24f, 0.90f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.28f, 0.32f, 0.42f, 1.00f));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.12f, 0.14f, 0.18f, 1.00f));
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.85f, 0.88f, 0.95f, 1.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 6.0f);

        if (ImGui::Button("Not Now", ImVec2(110, 28))) {
            ImGui::CloseCurrentPopup();
        }
        ImGui::PopStyleVar();
        ImGui::PopStyleColor(4);

        ImGui::EndPopup();
    }
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(3);
}

static void DrawLaunchPopup() {
    if (g_LaunchState == 1) {
        ImGui::OpenPopup("Launching Fable");
        g_LaunchState = 2;
    }

    ImGui::PushStyleColor(ImGuiCol_ModalWindowDimBg, ImVec4(0.0f, 0.0f, 0.0f, 0.75f));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.07f, 0.08f, 0.11f, 0.96f));
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.85f, 0.70f, 0.30f, 0.35f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 10.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(20.0f, 18.0f));

    ImGui::SetNextWindowSize(ImVec2(500, 200), ImGuiCond_Appearing);
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));

    if (ImGui::BeginPopupModal("Launching Fable", NULL, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoMove)) {
        ImDrawList* drawList = ImGui::GetWindowDrawList();
        ImVec2 winPos = ImGui::GetWindowPos();
        ImVec2 winSize = ImGui::GetWindowSize();
        ImVec2 winMax = ImVec2(winPos.x + winSize.x, winPos.y + winSize.y);

        for (int i = 3; i >= 1; i--) {
            float expand = (float)i * 1.8f;
            float glowAlpha = (1.0f - (float)i / 4.0f) * 0.25f;
            ImU32 glowCol = IM_COL32(242, 193, 78, (uint32_t)(glowAlpha * 255.0f));
            drawList->AddRect(
                ImVec2(winPos.x - expand, winPos.y - expand),
                ImVec2(winMax.x + expand, winMax.y + expand),
                glowCol, 10.0f + expand, 0, 1.2f
            );
        }

        ImVec2 headerMin = winPos;
        ImVec2 headerMax = ImVec2(winMax.x, winPos.y + 58.0f);
        drawList->AddRectFilledMultiColor(
            headerMin, headerMax,
            IM_COL32(242, 193, 78, 30),
            IM_COL32(110, 140, 175, 15),
            IM_COL32(0, 0, 0, 0),
            IM_COL32(0, 0, 0, 0)
        );

        if (g_TitleFont) ImGui::PushFont(g_TitleFont);
        ImGui::TextColored(ImVec4(0.95f, 0.82f, 0.45f, 1.0f), g_LaunchAfterInstall ? "Launching Fable" : "Installing Mods");
        if (g_TitleFont) ImGui::PopFont();

        ImGui::Dummy(ImVec2(0, 4));

        drawList->AddLine(
            ImVec2(winPos.x + 20.0f, ImGui::GetCursorScreenPos().y),
            ImVec2(winMax.x - 20.0f, ImGui::GetCursorScreenPos().y),
            IM_COL32(242, 193, 78, 110), 1.2f
        );
        ImGui::Dummy(ImVec2(0, 12));

        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.85f, 0.88f, 0.95f, 0.95f));
        ImGui::TextWrapped(g_LaunchAfterInstall ? "Preparing to launch Fable..." : "Applying pending mod changes...");
        ImGui::Dummy(ImVec2(0, 4));

        if (g_IsProcessingLaunch) {
            ImGui::TextColored(ImVec4(0.95f, 0.82f, 0.45f, 1.0f), "%s", GetLaunchStatus().c_str());

            static int dots = 0; if (ImGui::GetFrameCount() % 20 == 0) dots = (dots + 1) % 4;
            std::string spinner = "Please wait"; for (int i = 0; i < dots; i++) spinner += ".";
            ImGui::TextDisabled("%s", spinner.c_str());
        }
        else if (ModManagerBackend::HasPendingModChanges()) {
            ImGui::TextColored(ImVec4(0.95f, 0.82f, 0.45f, 1.0f), "Processing modified mods and applying load order...");
            ImGui::TextDisabled(g_LaunchAfterInstall
                ? "Please wait. EgoCore will process mods and launch automatically."
                : "Please wait. EgoCore is installing your mod changes.");
        }
        else {
            ImGui::TextColored(ImVec4(0.35f, 0.90f, 0.50f, 1.0f), g_LaunchAfterInstall ? "Load order clean. Launching directly..." : "All mod changes are up to date.");
        }
        ImGui::PopStyleColor();

        if (g_LaunchState >= 2 && g_LaunchState < 6) {
            g_LaunchState++;
        }
        else if (g_LaunchState == 6) {
            g_LaunchState = 7;
            bool shouldLaunch = g_LaunchAfterInstall;
            SetLaunchStatus("Patching banks and applying load order...");
            g_IsProcessingLaunch = true;
            std::thread([shouldLaunch]() {
                ModManagerBackend::ProcessMods(shouldLaunch);
                g_IsProcessingLaunch = false;
                }).detach();
        }

        if (g_LaunchState == 7 && !g_IsProcessingLaunch) {
            if (g_IsCompiling || g_ShowFallbackLaunchPopup) {
                g_LaunchState = 0;
                ImGui::CloseCurrentPopup();
            }
            else if (g_PendingModInstallComplete || !g_LaunchAfterInstall) {
                g_LaunchState = 0;
                if (g_PendingModInstallComplete) {
                    g_PendingModInstallComplete = false;
                    g_TriggerModsInstalledPopup = true;
                    if (g_CurrentAppState == EAppState::ModCreator && g_OpenBanks.empty()) {
                        PerformAutoLoad();
                    }
                }
                ImGui::CloseCurrentPopup();
            }
        }

        ImGui::EndPopup();
    }
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(3);
}

static bool DrawModalGradientButton(const char* id, const char* label, ImVec2 size, ImU32 accentColor) {
    ImVec2 pos = ImGui::GetCursorScreenPos();
    bool pressed = ImGui::InvisibleButton(id, size);
    bool hovered = ImGui::IsItemHovered();
    bool held = ImGui::IsItemActive();

    float offsetY = (hovered && !held) ? -1.0f : (held ? 1.0f : 0.0f);
    ImVec2 pMin(pos.x, pos.y + offsetY);
    ImVec2 pMax(pos.x + size.x, pos.y + size.y + offsetY);
    float rounding = 7.0f;

    ImDrawList* drawList = ImGui::GetWindowDrawList();

    if (hovered) {
        for (int i = 3; i >= 1; i--) {
            float expand = (float)i * 1.4f;
            float glowAlpha = (1.0f - (float)i / 4.0f) * 0.38f;
            ImU32 glowCol = (accentColor & 0x00FFFFFF) | ((uint32_t)(glowAlpha * 255.0f) << 24);
            drawList->AddRect(
                ImVec2(pMin.x - expand, pMin.y - expand),
                ImVec2(pMax.x + expand, pMax.y + expand),
                glowCol, rounding + expand, 0, 1.2f
            );
        }
    }

    ImU32 bgColor = hovered ? IM_COL32(24, 28, 38, 240) : IM_COL32(14, 16, 22, 220);
    ImU32 borderColor = hovered ? accentColor : ((accentColor & 0x00FFFFFF) | 0x77000000);
    drawList->AddRectFilled(pMin, pMax, bgColor, rounding);

    uint32_t alphaLeft = hovered ? 0x88000000 : 0x48000000;
    ImU32 gradLeft = (accentColor & 0x00FFFFFF) | alphaLeft;
    ImU32 gradRight = IM_COL32(0, 0, 0, 0);
    drawList->AddRectFilledMultiColor(
        ImVec2(pMin.x + 1.0f, pMin.y + 1.0f),
        ImVec2(pMax.x - 1.0f, pMax.y - 1.0f),
        gradLeft, gradRight, gradRight, gradLeft
    );

    drawList->AddRect(pMin, pMax, borderColor, rounding, 0, hovered ? 1.6f : 1.0f);

    ImVec2 textSize = ImGui::CalcTextSize(label);
    ImU32 textCol = hovered ? IM_COL32(255, 255, 255, 255) : IM_COL32(228, 232, 240, 245);
    drawList->AddText(
        ImVec2(pMin.x + (size.x - textSize.x) * 0.5f, pMin.y + (size.y - textSize.y) * 0.5f),
        textCol, label
    );

    return pressed;
}

static bool DrawCardButton(const char* id, const char* title, const char* subtitle, ImVec2 size, ImU32 accentColor) {
    ImGuiID id_hash = ImGui::GetID(id);
    ImVec2 pos = ImGui::GetCursorScreenPos();

    bool pressed = ImGui::InvisibleButton(id, size);
    bool hovered = ImGui::IsItemHovered();
    bool held = ImGui::IsItemActive();

    static std::unordered_map<ImGuiID, float> s_HoverTimers;
    float& hoverTime = s_HoverTimers[id_hash];
    if (hovered) {
        hoverTime += ImGui::GetIO().DeltaTime;
    }
    else {
        hoverTime = 0.0f;
    }

    float subtextAlpha = 0.0f;
    if (hoverTime > 1.0f) {
        subtextAlpha = (std::min)(1.0f, (hoverTime - 1.0f) / 0.25f);
    }

    float offsetY = (hovered && !held) ? -2.0f : (held ? 1.0f : 0.0f);
    ImVec2 pMin = ImVec2(pos.x, pos.y + offsetY);
    ImVec2 pMax = ImVec2(pos.x + size.x, pos.y + size.y + offsetY);

    ImDrawList* drawList = ImGui::GetWindowDrawList();
    float rounding = 8.0f;

    ImU32 bgColor = hovered ? IM_COL32(24, 28, 38, 240) : IM_COL32(14, 16, 22, 215);
    ImU32 borderColor = hovered ? accentColor : IM_COL32(48, 54, 68, 160);

    if (hovered) {
        for (int i = 3; i >= 1; i--) {
            float expand = (float)i * 1.5f;
            float glowAlpha = (1.0f - (float)i / 4.0f) * 0.35f;
            ImU32 glowCol = (accentColor & 0x00FFFFFF) | ((uint32_t)(glowAlpha * 255.0f) << 24);
            drawList->AddRect(
                ImVec2(pMin.x - expand, pMin.y - expand),
                ImVec2(pMax.x + expand, pMax.y + expand),
                glowCol, rounding + expand, 0, 1.2f
            );
        }
    }

    drawList->AddRectFilled(pMin, pMax, bgColor, rounding);
    uint32_t alphaLeft = hovered ? 0x88000000 : 0x44000000;
    ImU32 gradLeft = (accentColor & 0x00FFFFFF) | alphaLeft;
    ImU32 gradRight = IM_COL32(0, 0, 0, 0);

    ImVec2 gradMin = ImVec2(pMin.x + 1.0f, pMin.y + 1.0f);
    ImVec2 gradMax = ImVec2(pMax.x - 1.0f, pMax.y - 1.0f);
    drawList->AddRectFilledMultiColor(gradMin, gradMax, gradLeft, gradRight, gradRight, gradLeft);

    drawList->AddRect(pMin, pMax, borderColor, rounding, 0, hovered ? 1.8f : 1.0f);
    ImFont* font = ImGui::GetFont();
    float titleFontSize = ImGui::GetFontSize() * 1.15f;
    float subFontSize = ImGui::GetFontSize() * 0.90f;

    ImVec2 titleSize = font->CalcTextSizeA(titleFontSize, FLT_MAX, 0.0f, title);
    float centerTitleX = pMin.x + (size.x - titleSize.x) * 0.5f;

    float centerTitleY = pMin.y + (size.y - titleSize.y) * 0.5f;
    float topTitleY = (subtitle && subtitle[0] != '\0') ? (pMin.y + 7.0f) : centerTitleY;
    float titleY = centerTitleY + (topTitleY - centerTitleY) * subtextAlpha;

    ImU32 titleCol = hovered ? IM_COL32(255, 255, 255, 255) : IM_COL32(220, 225, 235, 240);
    drawList->AddText(font, titleFontSize, ImVec2(centerTitleX, titleY), titleCol, title);

    if (subtitle && subtitle[0] != '\0' && subtextAlpha > 0.0f) {
        ImVec2 subSize = font->CalcTextSizeA(subFontSize, FLT_MAX, 0.0f, subtitle);
        float centerSubX = pMin.x + (size.x - subSize.x) * 0.5f;
        float subY = pMin.y + 28.0f;

        ImU32 subCol = IM_COL32(150, 162, 180, (uint32_t)(subtextAlpha * 220.0f));
        drawList->AddText(font, subFontSize, ImVec2(centerSubX, subY), subCol, subtitle);
    }

    return pressed;
}

// Compact "pill" tab button for the top bar mode switcher (Banks / Defs / FSE).
// Same visual language as DrawCardButton (glow, gradient fill, accent border) but
// sized to sit inside a normal menu-bar row instead of a big hub tile.
//
// ---------------------------------------------------------------------------
static void AddRectFilledGradientRounded(ImDrawList* drawList, const ImVec2& pMin, const ImVec2& pMax, ImU32 colTop, ImU32 colBottom, float rounding) {
    if (rounding < 0.5f) {
        drawList->AddRectFilledMultiColor(pMin, pMax, colTop, colTop, colBottom, colBottom);
        return;
    }

    drawList->PathRect(pMin, pMax, rounding);
    int count = drawList->_Path.Size;
    if (count < 3) {
        drawList->_Path.Size = 0;
        return;
    }

    int vtx_count = count + 1;
    int idx_count = count * 3;
    drawList->PrimReserve(idx_count, vtx_count);

    float height = pMax.y - pMin.y;
    if (height <= 0.0f) height = 1.0f;

    ImVec4 cTop = ImGui::ColorConvertU32ToFloat4(colTop);
    ImVec4 cBot = ImGui::ColorConvertU32ToFloat4(colBottom);

    ImVec2 uv = ImGui::GetFontTexUvWhitePixel();
    ImDrawIdx center_idx = (ImDrawIdx)drawList->_VtxCurrentIdx;

    ImVec2 center = ImVec2((pMin.x + pMax.x) * 0.5f, (pMin.y + pMax.y) * 0.5f);
    ImVec4 cMid = ImVec4((cTop.x + cBot.x) * 0.5f, (cTop.y + cBot.y) * 0.5f, (cTop.z + cBot.z) * 0.5f, (cTop.w + cBot.w) * 0.5f);
    drawList->PrimWriteVtx(center, uv, ImGui::ColorConvertFloat4ToU32(cMid));

    for (int i = 0; i < count; i++) {
        ImVec2 pos = drawList->_Path[i];
        float t = (pos.y - pMin.y) / height;
        if (t < 0.0f) t = 0.0f; else if (t > 1.0f) t = 1.0f;
        ImVec4 c = ImVec4(
            cTop.x + (cBot.x - cTop.x) * t,
            cTop.y + (cBot.y - cTop.y) * t,
            cTop.z + (cBot.z - cTop.z) * t,
            cTop.w + (cBot.w - cTop.w) * t
        );
        drawList->PrimWriteVtx(pos, uv, ImGui::ColorConvertFloat4ToU32(c));
    }

    for (int i = 0; i < count; i++) {
        ImDrawIdx next_idx = (ImDrawIdx)(center_idx + 1 + ((i + 1) % count));
        drawList->PrimWriteIdx(center_idx);
        drawList->PrimWriteIdx((ImDrawIdx)(center_idx + 1 + i));
        drawList->PrimWriteIdx(next_idx);
    }

    drawList->_Path.Size = 0;
}

static bool DrawModeSquareButton(const char* id, bool active, 
                                ImU32 baseTop, ImU32 baseBot, 
                                ImU32 hoverTop, ImU32 hoverBot, 
                                float size, const char* tooltip) {
    ImVec2 pos = ImGui::GetCursorScreenPos();
    bool pressed = ImGui::InvisibleButton(id, ImVec2(size, size));
    bool hovered = ImGui::IsItemHovered();
    bool held = ImGui::IsItemActive();

    ImDrawList* drawList = ImGui::GetWindowDrawList();
    const float rounding = 6.0f;
    ImVec2 pMin = pos;
    ImVec2 pMax = ImVec2(pos.x + size, pos.y + size);

    ImU32 colTop, colBot, borderColor;
    if (active) {
        colTop = hoverTop;
        colBot = hoverBot;
        borderColor = IM_COL32(255, 255, 255, 240);
        for (int i = 2; i >= 1; i--) {
            float expand = (float)i * 1.2f;
            float glowAlpha = (1.0f - (float)i / 3.0f) * 0.45f;
            ImU32 glowCol = (hoverTop & 0x00FFFFFF) | ((uint32_t)(glowAlpha * 255.0f) << 24);
            drawList->AddRect(ImVec2(pMin.x - expand, pMin.y - expand), ImVec2(pMax.x + expand, pMax.y + expand), glowCol, rounding + expand, 0, 1.2f);
        }
    }
    else if (hovered) {
        colTop = hoverTop;
        colBot = hoverBot;
        borderColor = IM_COL32(255, 255, 255, 200);
        for (int i = 2; i >= 1; i--) {
            float expand = (float)i * 1.0f;
            float glowAlpha = (1.0f - (float)i / 3.0f) * 0.35f;
            ImU32 glowCol = (hoverTop & 0x00FFFFFF) | ((uint32_t)(glowAlpha * 255.0f) << 24);
            drawList->AddRect(ImVec2(pMin.x - expand, pMin.y - expand), ImVec2(pMax.x + expand, pMax.y + expand), glowCol, rounding + expand, 0, 1.0f);
        }
    }
    else {
        colTop = baseTop;
        colBot = baseBot;
        borderColor = (baseTop & 0x00FFFFFF) | 0x55000000;
    }

    AddRectFilledGradientRounded(drawList, pMin, pMax, colTop, colBot, rounding);
    drawList->AddRect(pMin, pMax, borderColor, rounding, 0, active ? 1.5f : 1.0f);

    if (hovered && tooltip && tooltip[0] != '\0') {
        ImGui::SetTooltip("%s", tooltip);
    }

    return pressed;
}

// DrawModeTabButton: pill-style toggle button designed to sit inside the
// menu bar, pixel-aligned with the menu titles and centered vertically.
// ---------------------------------------------------------------------------
static bool DrawModeTabButton(const char* id, const char* label, bool active, ImU32 accentColor, float rowHeight) {
    ImGui::SetCursorPosY(0.0f);
    ImVec2 textSize = ImGui::CalcTextSize(label);
    const float paddingX = 14.0f;
    ImVec2 size = ImVec2(textSize.x + paddingX * 2.0f, rowHeight);

    ImVec2 pos = ImGui::GetCursorScreenPos();
    bool pressed = ImGui::InvisibleButton(id, size);
    bool hovered = ImGui::IsItemHovered();
    bool held = ImGui::IsItemActive();

    ImDrawList* drawList = ImGui::GetWindowDrawList();

    // Cosmetic-only inset: shrinks the drawn pill within the reserved bounds so
    // it reads as a tab, perfectly centered vertically in the row.
    const float inset = 3.0f;
    ImVec2 pMin = ImVec2(pos.x, pos.y + inset);
    ImVec2 pMax = ImVec2(pos.x + size.x, pos.y + size.y - inset);
    float rounding = (pMax.y - pMin.y) * 0.30f;

    ImU32 bgColor, borderColor, textColor;
    if (active) {
        bgColor = (accentColor & 0x00FFFFFF) | 0xB4000000;
        borderColor = accentColor;
        textColor = IM_COL32(255, 255, 255, 255);
    }
    else if (hovered) {
        bgColor = (accentColor & 0x00FFFFFF) | (held ? 0x33000000 : 0x55000000);
        borderColor = (accentColor & 0x00FFFFFF) | 0x99000000;
        textColor = IM_COL32(230, 232, 238, 255);
    }
    else {
        bgColor = IM_COL32(255, 255, 255, 12);
        borderColor = IM_COL32(255, 255, 255, 24);
        textColor = IM_COL32(160, 165, 175, 255);
    }

    if (active) {
        for (int i = 2; i >= 1; i--) {
            float expand = (float)i * 1.0f;
            float glowAlpha = (1.0f - (float)i / 3.0f) * 0.30f;
            ImU32 glowCol = (accentColor & 0x00FFFFFF) | ((uint32_t)(glowAlpha * 255.0f) << 24);
            drawList->AddRect(ImVec2(pMin.x - expand, pMin.y - expand), ImVec2(pMax.x + expand, pMax.y + expand), glowCol, rounding + expand, 0, 1.2f);
        }
    }

    drawList->AddRectFilled(pMin, pMax, bgColor, rounding);
    drawList->AddRect(pMin, pMax, borderColor, rounding, 0, active ? 1.4f : 1.0f);

    ImVec2 textPos = ImVec2(pMin.x + (size.x - textSize.x) * 0.5f, pMin.y + ((pMax.y - pMin.y) - textSize.y) * 0.5f);
    drawList->AddText(textPos, textColor, label);

    return pressed;
}

static void DrawFrontendHub() {
    static float s_ScrollY = 0.0f;
    static EAppState s_LastAppState = EAppState::Setup;
    static bool s_StatusCollapsed = true;
    static bool s_AudioInitialized = false;

    if (s_LastAppState != EAppState::Frontend && g_CurrentAppState == EAppState::Frontend) {
        s_ScrollY = 0.0f;
    }
    s_LastAppState = g_CurrentAppState;

    if (g_BackgroundTexture && g_BgWidth > 0 && g_BgHeight > 0) {
        ImVec2 displaySize = ImGui::GetIO().DisplaySize;

        float scaledWidth = displaySize.x;
        float aspect = (float)g_BgHeight / (float)g_BgWidth;
        float scaledHeight = scaledWidth * aspect;
        float maxScroll = scaledHeight - displaySize.y;

        if (maxScroll > 0.0f) {
            s_ScrollY += 2.0f * ImGui::GetIO().DeltaTime;
            if (s_ScrollY > maxScroll) s_ScrollY = maxScroll;
        }
        else {
            s_ScrollY = 0.0f;
        }

        ImDrawList* bgDrawList = ImGui::GetBackgroundDrawList();
        ImVec2 pMin = ImVec2(0.0f, -s_ScrollY);
        ImVec2 pMax = ImVec2(scaledWidth, scaledHeight - s_ScrollY);

        bgDrawList->AddImage((ImTextureID)g_BackgroundTexture, pMin, pMax);

        if (g_CloudTexture && g_CloudWidth > 0 && g_CloudHeight > 0) {
            static float s_CloudTime = 0.0f;
            s_CloudTime += ImGui::GetIO().DeltaTime;
            struct CloudPuff { float xFrac, yFrac, radius, speed, alpha; bool flip; };
            static const CloudPuff puffs[] = {
                { 0.05f, 0.15f, 260.0f, 6.0f, 235.0f, false },
                { 0.50f, 0.08f, 340.0f, 4.0f, 190.0f, true  },
                { 0.80f, 0.30f, 220.0f, 8.0f, 210.0f, false },
                { 0.25f, 0.50f, 300.0f, 5.0f, 170.0f, true  },
                { 0.65f, 0.62f, 240.0f, 7.0f, 200.0f, false },
            };

            for (const auto& p : puffs) {
                float period = scaledWidth + p.radius * 2.0f;
                float baseX = p.xFrac * scaledWidth;
                float x = fmodf(baseX + s_CloudTime * p.speed, period) - p.radius;
                float y = p.yFrac * scaledHeight - s_ScrollY;

                float halfW = p.radius;
                float halfH = p.radius * 0.55f;
                ImVec2 spriteMin(x - halfW, y - halfH);
                ImVec2 spriteMax(x + halfW, y + halfH);

                ImVec2 uv0 = p.flip ? ImVec2(1.0f, 0.0f) : ImVec2(0.0f, 0.0f);
                ImVec2 uv1 = p.flip ? ImVec2(0.0f, 1.0f) : ImVec2(1.0f, 1.0f);

                ImU32 tint = IM_COL32(255, 255, 255, (int)p.alpha);
                bgDrawList->AddImage((ImTextureID)g_CloudTexture, spriteMin, spriteMax, uv0, uv1, tint);
            }
        }

        float vignetteSize = 120.0f;
        ImU32 colDark = IM_COL32(0, 0, 0, 200);
        ImU32 colClear = IM_COL32(0, 0, 0, 0);

        bgDrawList->AddRectFilledMultiColor(ImVec2(0, 0), ImVec2(displaySize.x, vignetteSize), colDark, colDark, colClear, colClear);
        bgDrawList->AddRectFilledMultiColor(ImVec2(0, displaySize.y - vignetteSize), ImVec2(displaySize.x, displaySize.y), colClear, colClear, colDark, colDark);
        bgDrawList->AddRectFilledMultiColor(ImVec2(0, 0), ImVec2(vignetteSize, displaySize.y), colDark, colClear, colClear, colDark);
        bgDrawList->AddRectFilledMultiColor(ImVec2(displaySize.x - vignetteSize, 0), ImVec2(displaySize.x, displaySize.y), colClear, colDark, colDark, colClear);
    }

    bool wadDecompiled = false;
    if (!g_AppConfig.GameRootPath.empty()) {
        fs::path finalAlbionPath = fs::path(g_AppConfig.GameRootPath) / "Data" / "Levels" / "FinalAlbion";
        wadDecompiled = fs::exists(finalAlbionPath);
    }

    bool fseDetected = g_AppConfig.FseSetup || fs::exists("fse.dll") || fs::exists("dinput8.dll") ||
        (!g_AppConfig.GameRootPath.empty() && (fs::exists(fs::path(g_AppConfig.GameRootPath) / "fse.dll") || fs::exists(fs::path(g_AppConfig.GameRootPath) / "dinput8.dll")));

    bool modEnvOk = g_AppConfig.ModEnvironmentSetup ||
        (g_AppConfig.IsConfigured && !g_AppConfig.GameRootPath.empty() && fs::exists(g_AppConfig.GameRootPath));

    int activeModsCount = 0;
    if (!ModManagerBackend::g_LoadedMods.empty()) {
        for (const auto& m : ModManagerBackend::g_LoadedMods) {
            if (m.IsEnabled) activeModsCount++;
        }
    }
    else {
        for (const auto& item : g_SavedModOrder) {
            if (item.second) activeModsCount++;
        }
    }

    if (!s_AudioInitialized) {
        g_MenuAudio.Init();
        s_AudioInitialized = true;
    }

    ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(viewport->Pos.x + 16.0f, viewport->Pos.y + viewport->Size.y - 16.0f), ImGuiCond_Always, ImVec2(0.0f, 1.0f));

    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.04f, 0.05f, 0.07f, 0.82f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 6.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(6.0f, 6.0f));

    if (ImGui::Begin("##MusicToggleOverlay", nullptr,
        ImGuiWindowFlags_NoDecoration |
        ImGuiWindowFlags_AlwaysAutoResize |
        ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoFocusOnAppearing))
    {
        float buttonSize = 24.0f;
        ImTextureID currentTexture = g_MenuAudio.isMuted ? g_MusicOffTexture : g_MusicOnTexture;

        if (currentTexture != 0) {
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(1.0f, 1.0f, 1.0f, 0.15f));
            ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(1.0f, 1.0f, 1.0f, 0.30f));

            if (ImGui::ImageButton("##MusicToggleBtn", currentTexture, ImVec2(buttonSize, buttonSize), ImVec2(0, 0), ImVec2(1, 1), ImVec4(0, 0, 0, 0))) {
                g_MenuAudio.Toggle();
            }

            ImGui::PopStyleColor(3);
        }
        else {
            if (ImGui::Button(g_MenuAudio.isMuted ? "Unmute" : "Mute")) {
                g_MenuAudio.Toggle();
            }
        }

        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip(g_MenuAudio.isMuted ? "Unmute Music" : "Mute Music");
        }
    }
    ImGui::End();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor();

    ImGui::SetNextWindowPos(ImVec2(viewport->Pos.x + 60.0f, viewport->Pos.y + viewport->Size.y - 16.0f), ImGuiCond_Always, ImVec2(0.0f, 1.0f));

    float labelOffset = 165.0f;
    float pathWidth = g_AppConfig.GameRootPath.empty() ? 70.0f : ImGui::CalcTextSize(g_AppConfig.GameRootPath.c_str()).x;
    float minStatusTrayWidth = (std::max)(240.0f, labelOffset + pathWidth + 24.0f);

    ImGui::SetNextWindowSizeConstraints(ImVec2(minStatusTrayWidth, -1.0f), ImVec2(FLT_MAX, -1.0f));

    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.04f, 0.05f, 0.07f, 0.82f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 6.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10.0f, 8.0f));

    if (ImGui::Begin("##SystemStatusOverlay", nullptr,
        ImGuiWindowFlags_NoDecoration |
        ImGuiWindowFlags_AlwaysAutoResize |
        ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoFocusOnAppearing))
    {
        ImGui::TextDisabled("SYSTEM STATUS");

        float btnWidth = 20.0f;
        float btnHeight = 20.0f;
        ImGui::SameLine(ImGui::GetWindowWidth() - btnWidth - ImGui::GetStyle().WindowPadding.x);

        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 5.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(0.0f, 0.0f));
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.20f, 0.22f, 0.27f, 0.85f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.35f, 0.38f, 0.46f, 1.00f));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.15f, 0.17f, 0.20f, 1.00f));

        if (ImGui::Button(s_StatusCollapsed ? "+" : "-", ImVec2(btnWidth, btnHeight))) {
            s_StatusCollapsed = !s_StatusCollapsed;
        }

        ImGui::PopStyleColor(3);
        ImGui::PopStyleVar(2);

        if (!s_StatusCollapsed) {
            ImGui::Separator();
            ImGui::Dummy(ImVec2(0, 2));

            ImGui::Text("Game Root:");
            ImGui::SameLine(labelOffset);
            if (!g_AppConfig.GameRootPath.empty()) {
                ImGui::TextColored(ImVec4(0.8f, 0.8f, 0.8f, 1.0f), "%s", g_AppConfig.GameRootPath.c_str());
            }
            else {
                ImGui::TextColored(ImVec4(0.9f, 0.3f, 0.3f, 1.0f), "Not Set");
            }

            ImGui::Text("WAD decompiled:");
            ImGui::SameLine(labelOffset);
            if (wadDecompiled) ImGui::TextColored(ImVec4(0.3f, 0.9f, 0.4f, 1.0f), "Yes");
            else               ImGui::TextColored(ImVec4(0.9f, 0.3f, 0.3f, 1.0f), "No");

            ImGui::Text("FSE detected:");
            ImGui::SameLine(labelOffset);
            if (fseDetected)   ImGui::TextColored(ImVec4(0.3f, 0.9f, 0.4f, 1.0f), "Yes");
            else               ImGui::TextColored(ImVec4(0.7f, 0.7f, 0.7f, 1.0f), "No");

            ImGui::Text("Modding environment:");
            ImGui::SameLine(labelOffset);
            if (modEnvOk)      ImGui::TextColored(ImVec4(0.3f, 0.9f, 0.4f, 1.0f), "OK");
            else               ImGui::TextColored(ImVec4(0.9f, 0.3f, 0.3f, 1.0f), "Not OK");

            ImGui::Text("Mods loaded:");
            ImGui::SameLine(labelOffset);
            ImGui::TextColored(ImVec4(0.4f, 0.8f, 1.0f, 1.0f), "%d Active", activeModsCount);
        }
    }
    ImGui::End();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor();

    ImGui::SetNextWindowPos(ImVec2(viewport->Pos.x + viewport->Size.x - 16.0f, viewport->Pos.y + viewport->Size.y - 16.0f), ImGuiCond_Always, ImVec2(1.0f, 1.0f));

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));

    if (ImGui::Begin("##WatermarkOverlay", nullptr,
        ImGuiWindowFlags_NoDecoration |
        ImGuiWindowFlags_AlwaysAutoResize |
        ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoFocusOnAppearing |
        ImGuiWindowFlags_NoBackground))
    {
        if (g_TitleFont) ImGui::PushFont(g_TitleFont);
        ImGui::TextColored(ImVec4(0.95f, 0.82f, 0.45f, 0.90f), "AlbionSecrets");
        if (g_TitleFont) ImGui::PopFont();

        const char* verStr = "16.12.26";
        float verWidth = ImGui::CalcTextSize(verStr).x;
        float winWidth = ImGui::GetWindowWidth();

        ImGui::SetCursorPosX(winWidth - verWidth);
        ImGui::TextDisabled("%s", verStr);
    }
    ImGui::End();
    ImGui::PopStyleVar();

    if (g_WorldEditorLoadRequested && !g_IsWorldEditorLoading) {
        g_WorldEditorLoadRequested = false;
        g_CurrentAppState = EAppState::WorldEditor;
        return;
    }

    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.08f, 0.09f, 0.12f, 0.80f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 10.0f);

    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(390, 515));

    ImGuiWindowFlags hubFlags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings;
    if (g_IsWorldEditorLoading) hubFlags |= ImGuiWindowFlags_NoInputs;
    if (ImGui::Begin("EgoCore Hub", nullptr, hubFlags)) {

        ImGui::Dummy(ImVec2(0, 4));

        if (g_TitleFont) ImGui::PushFont(g_TitleFont);

        ImGui::SetWindowFontScale(2.0f);

        float titleWidth = ImGui::CalcTextSize("EgoCore").x;
        ImGui::SetCursorPosX((ImGui::GetWindowWidth() - titleWidth) * 0.5f);
        ImGui::TextColored(ImVec4(0.95f, 0.82f, 0.45f, 1.0f), "EgoCore");

        ImGui::SetWindowFontScale(1.0f);

        if (g_TitleFont) ImGui::PopFont();

        ImGui::Dummy(ImVec2(0, 4));
        ImGui::Separator();
        ImGui::Dummy(ImVec2(0, 12));

        float cardWidth = ImGui::GetContentRegionAvail().x;
        ImVec2 fullCardSize(cardWidth, 50.0f);

        if (DrawCardButton("##BtnLaunch", "Launch Fable", "Hook mods and start game", fullCardSize, IM_COL32(242, 193, 78, 255))) {
            if (ModManagerBackend::HasPendingModChanges()) {
                g_TriggerLaunchDirtyModsPopup = true;
            }
            else {
                g_LaunchAfterInstall = true;
                g_LaunchState = 1;
            }
        }
        ImGui::Dummy(ImVec2(0, 6));

        char modSubtext[64];
        snprintf(modSubtext, sizeof(modSubtext), "Manage DLLs & mod packages (%d active)", activeModsCount);
        if (DrawCardButton("##BtnModMgr", "Mod Manager", modSubtext, fullCardSize, IM_COL32(138, 79, 255, 255))) {
            if (ModManagerBackend::g_LoadedMods.empty() || !ModManagerBackend::HasPendingModChanges()) {
                ModManagerBackend::InitializeAndLoad();
            }
            g_CurrentAppState = EAppState::ModsManager;
        }
        ImGui::Dummy(ImVec2(0, 6));

        if (!g_IsEditorLoading) {
            if (DrawCardButton("##BtnEditor", "Bank Editor", "Decompile banks, edit defs & assets", fullCardSize, IM_COL32(32, 178, 170, 255))) {
                if (!g_MenuAudio.isMuted) {
                    g_MenuAudio.Toggle();
                }
                SetEditorLoadStatus("Loading definitions and banks...");
                g_EditorLoadRequested = true;
                g_IsEditorLoading = true;

                std::thread([]() {
                    PerformAutoLoad();
                    g_IsEditorLoading = false;
                    }).detach();
            }
        }
        else {
            ImGui::BeginDisabled();
            DrawCardButton("##BtnEditor", "Bank Editor", "Loading...", fullCardSize, IM_COL32(32, 178, 170, 255));
            ImGui::EndDisabled();
        }
        ImGui::Dummy(ImVec2(0, 6));

        if (!g_IsWorldEditorLoading) {
            if (DrawCardButton("##BtnWorldEditor", "World Editor", "2D & 3D Fable world, terrain & level editor", fullCardSize, IM_COL32(72, 168, 96, 255))) {
                if (!g_MenuAudio.isMuted) {
                    g_MenuAudio.Toggle();
                }
                SetWorldEditorLoadStatus("Loading terrain themes, banks & object definitions...");
                g_WorldEditorLoadRequested = true;
                g_IsWorldEditorLoading = true;

                std::thread([]() {
                    WorldEditor::PreloadWorldEditorAssets([](const std::string& s) {
                        SetWorldEditorLoadStatus(s);
                    });
                    g_IsWorldEditorLoading = false;
                }).detach();
            }
        }
        else {
            ImGui::BeginDisabled();
            DrawCardButton("##BtnWorldEditor", "World Editor", "Loading...", fullCardSize, IM_COL32(72, 168, 96, 255));
            ImGui::EndDisabled();
        }

        ImGui::Dummy(ImVec2(0, 14));
        ImGui::Separator();
        ImGui::Dummy(ImVec2(0, 10));

        float halfWidth = (cardWidth - 8.0f) * 0.5f;
        ImVec2 halfCardSize(halfWidth, 50.0f);

        if (DrawCardButton("##BtnAbout", "About", "Hub & app details", halfCardSize, IM_COL32(110, 140, 175, 255))) {
            g_ShowAboutPopup = true;
        }

        ImGui::SameLine();

        if (DrawCardButton("##BtnExit", "Exit", "Close EgoCore", halfCardSize, IM_COL32(220, 65, 65, 255))) {
            if (ModManagerBackend::HasPendingModChanges()) {
                g_TriggerAssetChangesExitPopup = true;
            }
            else {
                exit(0);
            }
        }
    }
    ImGui::End();

    ImGui::PopStyleVar();
    ImGui::PopStyleColor();

    if (g_IsEditorLoading) { ImGui::OpenPopup("Loading Editor..."); }

    ImGui::PushStyleColor(ImGuiCol_ModalWindowDimBg, ImVec4(0.0f, 0.0f, 0.0f, 0.75f));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.07f, 0.08f, 0.11f, 0.96f));
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.32f, 0.70f, 0.67f, 0.35f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 10.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(20.0f, 18.0f));

    ImGui::SetNextWindowSize(ImVec2(480, 190), ImGuiCond_Appearing);
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));

    if (ImGui::BeginPopupModal("Loading Editor...", NULL, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoMove)) {
        ImDrawList* drawList = ImGui::GetWindowDrawList();
        ImVec2 winPos = ImGui::GetWindowPos();
        ImVec2 winSize = ImGui::GetWindowSize();
        ImVec2 winMax = ImVec2(winPos.x + winSize.x, winPos.y + winSize.y);

        for (int i = 3; i >= 1; i--) {
            float expand = (float)i * 1.8f;
            float glowAlpha = (1.0f - (float)i / 4.0f) * 0.25f;
            ImU32 glowCol = IM_COL32(32, 178, 170, (uint32_t)(glowAlpha * 255.0f));
            drawList->AddRect(
                ImVec2(winPos.x - expand, winPos.y - expand),
                ImVec2(winMax.x + expand, winMax.y + expand),
                glowCol, 10.0f + expand, 0, 1.2f
            );
        }

        ImVec2 headerMin = winPos;
        ImVec2 headerMax = ImVec2(winMax.x, winPos.y + 58.0f);
        drawList->AddRectFilledMultiColor(
            headerMin, headerMax,
            IM_COL32(32, 178, 170, 30), IM_COL32(110, 140, 175, 15),
            IM_COL32(0, 0, 0, 0), IM_COL32(0, 0, 0, 0)
        );

        if (g_TitleFont) ImGui::PushFont(g_TitleFont);
        ImGui::TextColored(ImVec4(0.35f, 0.78f, 0.75f, 1.0f), "Loading Editor");
        if (g_TitleFont) ImGui::PopFont();

        ImGui::Dummy(ImVec2(0, 4));
        drawList->AddLine(
            ImVec2(winPos.x + 20.0f, ImGui::GetCursorScreenPos().y),
            ImVec2(winMax.x - 20.0f, ImGui::GetCursorScreenPos().y),
            IM_COL32(32, 178, 170, 110), 1.2f
        );
        ImGui::Dummy(ImVec2(0, 12));

        ImGui::TextColored(ImVec4(0.85f, 0.88f, 0.95f, 1.0f), "%s", GetEditorLoadStatus().c_str());
        ImGui::Dummy(ImVec2(0, 6));

        static int dots = 0; if (ImGui::GetFrameCount() % 20 == 0) dots = (dots + 1) % 4;
        std::string spinner = "Please wait"; for (int i = 0; i < dots; i++) spinner += ".";
        ImGui::TextDisabled("%s", spinner.c_str());

        if (!g_IsEditorLoading) {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }

    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(3);

    if (g_EditorLoadRequested && !g_IsEditorLoading) {
        g_EditorLoadRequested = false;
        g_CurrentAppState = EAppState::ModCreator;
    }

    if (g_IsWorldEditorLoading) {
        // Render strictly on the foreground draw list so it NEVER drops behind EgoCore Hub or flickers as a grey box
        ImGuiViewport* vp = ImGui::GetMainViewport();
        ImDrawList* fg = ImGui::GetForegroundDrawList();
        ImVec2 vpMin = vp->Pos;
        ImVec2 vpMax = ImVec2(vp->Pos.x + vp->Size.x, vp->Pos.y + vp->Size.y);
        fg->AddRectFilled(vpMin, vpMax, IM_COL32(0, 0, 0, 190));

        ImVec2 cardSz(480.0f, 180.0f);
        ImVec2 center = vp->GetCenter();
        ImVec2 winPos(center.x - cardSz.x * 0.5f, center.y - cardSz.y * 0.5f);
        ImVec2 winMax(center.x + cardSz.x * 0.5f, center.y + cardSz.y * 0.5f);

        for (int i = 3; i >= 1; i--) {
            float expand = (float)i * 1.8f;
            float glowAlpha = (1.0f - (float)i / 4.0f) * 0.25f;
            ImU32 glowCol = IM_COL32(72, 168, 96, (uint32_t)(glowAlpha * 255.0f));
            fg->AddRect(
                ImVec2(winPos.x - expand, winPos.y - expand),
                ImVec2(winMax.x + expand, winMax.y + expand),
                glowCol, 10.0f + expand, 0, 1.2f
            );
        }
        fg->AddRectFilled(winPos, winMax, IM_COL32(18, 20, 28, 248), 10.0f);
        fg->AddRect(winPos, winMax, IM_COL32(82, 178, 170, 110), 10.0f, 0, 1.2f);

        ImVec2 headerMax(winMax.x, winPos.y + 58.0f);
        fg->AddRectFilledMultiColor(
            winPos, headerMax,
            IM_COL32(72, 168, 96, 36), IM_COL32(110, 140, 175, 18),
            IM_COL32(0, 0, 0, 0), IM_COL32(0, 0, 0, 0)
        );

        ImFont* titleFont = g_TitleFont ? g_TitleFont : ImGui::GetFont();
        float titleSize = ImGui::GetFontSize() * 1.45f;
        fg->AddText(titleFont, titleSize, ImVec2(winPos.x + 20.0f, winPos.y + 18.0f), IM_COL32(115, 217, 140, 255), "Loading World Editor");

        fg->AddLine(
            ImVec2(winPos.x + 20.0f, winPos.y + 58.0f),
            ImVec2(winMax.x - 20.0f, winPos.y + 58.0f),
            IM_COL32(72, 168, 96, 110), 1.2f
        );

        std::string st = GetWorldEditorLoadStatus();
        fg->AddText(ImVec2(winPos.x + 20.0f, winPos.y + 76.0f), IM_COL32(217, 224, 242, 255), st.c_str());

        static int weDots = 0; if (ImGui::GetFrameCount() % 20 == 0) weDots = (weDots + 1) % 4;
        std::string spinner = "Please wait"; for (int i = 0; i < weDots; i++) spinner += ".";
        fg->AddText(ImVec2(winPos.x + 20.0f, winPos.y + 106.0f), IM_COL32(140, 148, 165, 220), spinner.c_str());
    }
}

static void DrawBankExplorer() {
    if (!g_HasInitialized) {
        g_AppBaseDir = fs::current_path();
        LoadConfig();

        ModPackageTracker::LoadMarkedState();

        if (g_AppConfig.IsConfigured) {
            TriggerStartupChecks(g_AppConfig.GameRootPath);
            LoadSystemBinaries(g_AppConfig.GameRootPath);
            CheckFSEInstalled(g_AppConfig.GameRootPath);

            PerformAutoLoad();

            if (g_AppConfig.SkipFrontend) {
                g_CurrentAppState = EAppState::ModCreator;
                PerformAutoLoad();
            }
            else {
                g_CurrentAppState = EAppState::Frontend;
            }
        }
        else {
            g_CurrentAppState = EAppState::Setup;
        }
        g_HasInitialized = true;
    }

    DrawEnvironmentModals();
    DrawLaunchPopup();
    WADBackend::DrawWADModal();
    STBBackend::DrawSTBModal();
    DefDecompilerUI::DrawAllModals();

    if (g_IsCompiling) { ImGui::OpenPopup("Compiling..."); }

    ImGui::PushStyleColor(ImGuiCol_ModalWindowDimBg, ImVec4(0.0f, 0.0f, 0.0f, 0.75f));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.07f, 0.08f, 0.11f, 0.96f));
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.85f, 0.70f, 0.30f, 0.35f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 10.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(20.0f, 18.0f));

    ImGui::SetNextWindowSize(ImVec2(480, 190), ImGuiCond_Appearing);
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));

    if (ImGui::BeginPopupModal("Compiling...", NULL, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoMove)) {
        ImDrawList* drawList = ImGui::GetWindowDrawList();
        ImVec2 winPos = ImGui::GetWindowPos();
        ImVec2 winSize = ImGui::GetWindowSize();
        ImVec2 winMax = ImVec2(winPos.x + winSize.x, winPos.y + winSize.y);

        for (int i = 3; i >= 1; i--) {
            float expand = (float)i * 1.8f;
            float glowAlpha = (1.0f - (float)i / 4.0f) * 0.25f;
            ImU32 glowCol = IM_COL32(242, 193, 78, (uint32_t)(glowAlpha * 255.0f));
            drawList->AddRect(
                ImVec2(winPos.x - expand, winPos.y - expand),
                ImVec2(winMax.x + expand, winMax.y + expand),
                glowCol, 10.0f + expand, 0, 1.2f
            );
        }

        ImVec2 headerMin = winPos;
        ImVec2 headerMax = ImVec2(winMax.x, winPos.y + 58.0f);
        drawList->AddRectFilledMultiColor(
            headerMin, headerMax,
            IM_COL32(242, 193, 78, 30), IM_COL32(110, 140, 175, 15),
            IM_COL32(0, 0, 0, 0), IM_COL32(0, 0, 0, 0)
        );

        if (g_TitleFont) ImGui::PushFont(g_TitleFont);
        ImGui::TextColored(ImVec4(0.95f, 0.82f, 0.45f, 1.0f), "Compiling Assets & Definitions");
        if (g_TitleFont) ImGui::PopFont();

        ImGui::Dummy(ImVec2(0, 4));
        drawList->AddLine(
            ImVec2(winPos.x + 20.0f, ImGui::GetCursorScreenPos().y),
            ImVec2(winMax.x - 20.0f, ImGui::GetCursorScreenPos().y),
            IM_COL32(242, 193, 78, 110), 1.2f
        );
        ImGui::Dummy(ImVec2(0, 12));

        ImGui::TextColored(ImVec4(0.85f, 0.88f, 0.95f, 1.0f), "%s", GetCompileStatus().c_str());
        ImGui::Dummy(ImVec2(0, 6));

        static int dots = 0; if (ImGui::GetFrameCount() % 20 == 0) dots = (dots + 1) % 4;
        std::string spinner = "Please wait"; for (int i = 0; i < dots; i++) spinner += ".";
        ImGui::TextDisabled("%s", spinner.c_str());

        if (!g_IsCompiling) {
            ImGui::CloseCurrentPopup();
            const bool launch = g_PendingGameLaunch && g_DefCompileSuccess;
            const bool modInstallOnly = g_PendingModInstallComplete;
            g_PendingGameLaunch = false;
            g_PendingModInstallComplete = false;
            if (launch) {
                ModManagerBackend::LaunchGame();
            }
            else if (modInstallOnly) {
                if (g_DefCompileSuccess) {
                    g_TriggerModsInstalledPopup = true;
                    if (g_CurrentAppState == EAppState::ModCreator) PerformAutoLoad();
                }
                else {
                    g_TriggerCompileSuccess = true; // Opens Compile Error
                }
            }
            else {
                g_TriggerCompileSuccess = true;
                PerformAutoLoad();
            }
        }
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(3);


    if (g_TriggerCompileSuccess) {
        if (g_DefCompileSuccess) {
            ImGui::OpenPopup("Compile Complete");
        }
        else {
            ImGui::OpenPopup("Compile Error");
        }
        g_TriggerCompileSuccess = false;
    }

    // --- 1. COMPILE COMPLETE ---
    ImGui::PushStyleColor(ImGuiCol_ModalWindowDimBg, ImVec4(0.0f, 0.0f, 0.0f, 0.75f));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.07f, 0.08f, 0.11f, 0.96f));
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.85f, 0.70f, 0.30f, 0.35f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 10.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(20.0f, 18.0f));

    ImGui::SetNextWindowSize(ImVec2(480, 210), ImGuiCond_Appearing);
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));

    if (ImGui::BeginPopupModal("Compile Complete", NULL, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoTitleBar)) {
        ImDrawList* drawList = ImGui::GetWindowDrawList();
        ImVec2 winPos = ImGui::GetWindowPos();
        ImVec2 winSize = ImGui::GetWindowSize();
        ImVec2 winMax = ImVec2(winPos.x + winSize.x, winPos.y + winSize.y);

        for (int i = 3; i >= 1; i--) {
            float expand = (float)i * 1.8f;
            float glowAlpha = (1.0f - (float)i / 4.0f) * 0.25f;
            ImU32 glowCol = IM_COL32(242, 193, 78, (uint32_t)(glowAlpha * 255.0f));
            drawList->AddRect(ImVec2(winPos.x - expand, winPos.y - expand), ImVec2(winMax.x + expand, winMax.y + expand), glowCol, 10.0f + expand, 0, 1.2f);
        }

        ImVec2 headerMin = winPos;
        ImVec2 headerMax = ImVec2(winMax.x, winPos.y + 58.0f);
        drawList->AddRectFilledMultiColor(headerMin, headerMax, IM_COL32(242, 193, 78, 30), IM_COL32(110, 140, 175, 15), IM_COL32(0, 0, 0, 0), IM_COL32(0, 0, 0, 0));

        if (g_TitleFont) ImGui::PushFont(g_TitleFont);
        ImGui::TextColored(ImVec4(0.95f, 0.82f, 0.45f, 1.0f), "Compile Complete");
        if (g_TitleFont) ImGui::PopFont();

        ImGui::Dummy(ImVec2(0, 4));
        drawList->AddLine(
            ImVec2(winPos.x + 20.0f, ImGui::GetCursorScreenPos().y),
            ImVec2(winMax.x - 20.0f, ImGui::GetCursorScreenPos().y),
            IM_COL32(242, 193, 78, 110), 1.2f
        );
        ImGui::Dummy(ImVec2(0, 12));

        ImGui::TextColored(ImVec4(0.35f, 0.90f, 0.50f, 1.0f), "Successfully compiled definitions!");
        ImGui::TextDisabled("Generated: frontend.bin, game.bin, names.bin, script.bin");
        ImGui::Dummy(ImVec2(0, 14));

        float closeBtnWidth = 120.0f;
        ImGui::SetCursorPosX((winSize.x - closeBtnWidth) * 0.5f);

        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.85f, 0.68f, 0.25f, 0.85f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.95f, 0.78f, 0.35f, 1.00f));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.70f, 0.55f, 0.18f, 1.00f));
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.05f, 0.05f, 0.05f, 1.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 6.0f);

        if (ImGui::Button("OK", ImVec2(closeBtnWidth, 26.0f))) {
            ImGui::CloseCurrentPopup();
        }

        ImGui::PopStyleVar();
        ImGui::PopStyleColor(4);

        ImGui::EndPopup();
    }
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(3);


    // --- 2. COMPILE ERROR ---
    ImGui::PushStyleColor(ImGuiCol_ModalWindowDimBg, ImVec4(0.0f, 0.0f, 0.0f, 0.75f));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.07f, 0.08f, 0.11f, 0.96f));
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.85f, 0.70f, 0.30f, 0.35f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 10.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(20.0f, 18.0f));

    ImGui::SetNextWindowSize(ImVec2(880, 480), ImGuiCond_Appearing);
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));

    if (ImGui::BeginPopupModal("Compile Error", NULL, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoTitleBar)) {
        ImDrawList* drawList = ImGui::GetWindowDrawList();
        ImVec2 winPos = ImGui::GetWindowPos();
        ImVec2 winSize = ImGui::GetWindowSize();
        ImVec2 winMax = ImVec2(winPos.x + winSize.x, winPos.y + winSize.y);

        for (int i = 3; i >= 1; i--) {
            float expand = (float)i * 1.8f;
            float glowAlpha = (1.0f - (float)i / 4.0f) * 0.25f;
            ImU32 glowCol = IM_COL32(242, 193, 78, (uint32_t)(glowAlpha * 255.0f));
            drawList->AddRect(ImVec2(winPos.x - expand, winPos.y - expand), ImVec2(winMax.x + expand, winMax.y + expand), glowCol, 10.0f + expand, 0, 1.2f);
        }

        ImVec2 headerMin = winPos;
        ImVec2 headerMax = ImVec2(winMax.x, winPos.y + 58.0f);
        drawList->AddRectFilledMultiColor(headerMin, headerMax, IM_COL32(220, 65, 65, 30), IM_COL32(110, 140, 175, 15), IM_COL32(0, 0, 0, 0), IM_COL32(0, 0, 0, 0));

        if (g_TitleFont) ImGui::PushFont(g_TitleFont);
        ImGui::TextColored(ImVec4(0.95f, 0.35f, 0.35f, 1.0f), "Compilation Error");
        if (g_TitleFont) ImGui::PopFont();

        ImGui::Dummy(ImVec2(0, 4));
        drawList->AddLine(
            ImVec2(winPos.x + 20.0f, ImGui::GetCursorScreenPos().y),
            ImVec2(winMax.x - 20.0f, ImGui::GetCursorScreenPos().y),
            IM_COL32(242, 193, 78, 110), 1.2f
        );
        ImGui::Dummy(ImVec2(0, 12));

        if (!g_DefCompileLog.empty()) {
            ImGui::TextColored(ImVec4(0.85f, 0.88f, 0.95f, 1.0f), "The definition compiler reported the following diagnostic output:");
            ImGui::Dummy(ImVec2(0, 4));

            ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0.04f, 0.05f, 0.07f, 0.80f));
            extern ImFont* g_CodeFont;
            if (g_CodeFont) ImGui::PushFont(g_CodeFont);
            ImGui::InputTextMultiline("##defcompilelog", g_DefCompileLog.data(),
                g_DefCompileLog.size() + 1, ImVec2(ImGui::GetContentRegionAvail().x, 300),
                ImGuiInputTextFlags_ReadOnly);
            if (g_CodeFont) ImGui::PopFont();
            ImGui::PopStyleColor();

            ImGui::Dummy(ImVec2(0, 10));
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.16f, 0.18f, 0.24f, 0.90f));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.28f, 0.32f, 0.42f, 1.00f));
            ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.12f, 0.14f, 0.18f, 1.00f));
            ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.85f, 0.88f, 0.95f, 1.0f));
            ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 6.0f);

            if (ImGui::Button("Copy Log to Clipboard", ImVec2(180, 28))) {
                ImGui::SetClipboardText(g_DefCompileLog.c_str());
            }
            ImGui::PopStyleVar();
            ImGui::PopStyleColor(4);

            ImGui::SameLine(0, 12.0f);
        }
        else {
            ImGui::TextColored(ImVec4(0.85f, 0.88f, 0.95f, 1.0f), "Please check your defs for syntax or linking errors.");
            ImGui::Dummy(ImVec2(0, 10));
        }
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.85f, 0.68f, 0.25f, 0.85f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.95f, 0.78f, 0.35f, 1.00f));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.70f, 0.55f, 0.18f, 1.00f));
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.05f, 0.05f, 0.05f, 1.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 6.0f);

        if (ImGui::Button("OK", ImVec2(120, 28))) {
            ImGui::CloseCurrentPopup();
        }

        ImGui::PopStyleVar();
        ImGui::PopStyleColor(4);

        ImGui::EndPopup();
    }
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(3);

    if (g_ShowAboutPopup) {
        ImGui::OpenPopup("About EgoCore");
        g_ShowAboutPopup = false;
    }

    ImGui::PushStyleColor(ImGuiCol_ModalWindowDimBg, ImVec4(0.0f, 0.0f, 0.0f, 0.75f));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.07f, 0.08f, 0.11f, 0.96f));
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.85f, 0.70f, 0.30f, 0.35f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 10.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(20.0f, 18.0f));

    ImGui::SetNextWindowSize(ImVec2(560, 540), ImGuiCond_Appearing);
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));

    if (ImGui::BeginPopupModal("About EgoCore", NULL, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoTitleBar)) {

        ImDrawList* drawList = ImGui::GetWindowDrawList();
        ImVec2 winPos = ImGui::GetWindowPos();
        ImVec2 winSize = ImGui::GetWindowSize();
        ImVec2 winMax = ImVec2(winPos.x + winSize.x, winPos.y + winSize.y);

        for (int i = 3; i >= 1; i--) {
            float expand = (float)i * 1.8f;
            float glowAlpha = (1.0f - (float)i / 4.0f) * 0.25f;
            ImU32 glowCol = IM_COL32(242, 193, 78, (uint32_t)(glowAlpha * 255.0f));
            drawList->AddRect(
                ImVec2(winPos.x - expand, winPos.y - expand),
                ImVec2(winMax.x + expand, winMax.y + expand),
                glowCol, 10.0f + expand, 0, 1.2f
            );
        }

        ImVec2 headerMin = winPos;
        ImVec2 headerMax = ImVec2(winMax.x, winPos.y + 70.0f);
        drawList->AddRectFilledMultiColor(
            headerMin, headerMax,
            IM_COL32(242, 193, 78, 30),
            IM_COL32(110, 140, 175, 15),
            IM_COL32(0, 0, 0, 0),
            IM_COL32(0, 0, 0, 0)
        );
        if (g_TitleFont) ImGui::PushFont(g_TitleFont);
        ImGui::TextColored(ImVec4(0.95f, 0.82f, 0.45f, 1.0f), "EgoCore");
        if (g_TitleFont) ImGui::PopFont();
        ImGui::TextColored(ImVec4(0.4f, 0.8f, 1.0f, 0.9f), "Asset Bank Editor and Mod Manager for Fable");

        ImGui::TextDisabled("Version: 16.12.26");
        ImGui::SameLine();
        ImGui::TextDisabled("|");
        ImGui::SameLine();
        ImGui::TextColored(ImVec4(0.85f, 0.88f, 0.95f, 0.8f), "Creator: AlbionSecrets");
        ImGui::SameLine();
        ImGui::TextDisabled("|");
        ImGui::SameLine();
        ImGui::TextColored(ImVec4(0.85f, 0.88f, 0.95f, 0.8f), "Co-developer: jamen");

        ImGui::Dummy(ImVec2(0, 6));

        drawList->AddLine(
            ImVec2(winPos.x + 20.0f, ImGui::GetCursorScreenPos().y),
            ImVec2(winMax.x - 20.0f, ImGui::GetCursorScreenPos().y),
            IM_COL32(242, 193, 78, 110), 1.2f
        );
        ImGui::Dummy(ImVec2(0, 10));

        float footerHeight = 42.0f;
        ImGui::PushStyleColor(ImGuiCol_ScrollbarBg, ImVec4(0.04f, 0.05f, 0.07f, 0.50f));
        ImGui::PushStyleColor(ImGuiCol_ScrollbarGrab, ImVec4(0.30f, 0.35f, 0.45f, 0.60f));

        ImGui::BeginChild("##about_scroll_content", ImVec2(0, -footerHeight), false);

        ImGui::TextWrapped("EgoCore is the culmination of over twenty years of obsession with the inner workings of Fable. What began as programming related curiosity has evolved into a six-month intensive development journey to provide the community with a modern, robust, and versatile modding framework.");
        ImGui::Dummy(ImVec2(0, 8));

        ImGui::TextWrapped("I believe the tools to keep this game alive should be accessible to everyone. That is why EgoCore is, and will always be, Free and Open Source.");
        ImGui::Dummy(ImVec2(0, 8));

        ImGui::TextWrapped("Developing a tool of this scale involves hundreds of hours of reverse engineering, debugging, and refinement. If EgoCore has saved you time or helped you bring a new vision to life, please consider supporting the project.");

        ImGui::Dummy(ImVec2(0, 12));

        ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.04f, 0.05f, 0.07f, 0.70f));
        ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 6.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12.0f, 10.0f));

        if (ImGui::BeginChild("##links_card", ImVec2(0, 110), true, ImGuiWindowFlags_NoScrollbar)) {
            ImGui::TextColored(ImVec4(0.95f, 0.82f, 0.45f, 0.9f), "RESOURCE LINKS");
            ImGui::Separator();
            ImGui::Dummy(ImVec2(0, 4));

            auto DrawLink = [](const char* label, const char* url) {
                ImVec2 pos = ImGui::GetCursorScreenPos();
                ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.4f, 0.75f, 1.0f, 1.0f));
                ImGui::Text("  > %s", label);
                ImGui::PopStyleColor();

                if (ImGui::IsItemHovered()) {
                    ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                    ImVec2 textSize = ImGui::CalcTextSize(label);
                    ImGui::GetWindowDrawList()->AddLine(
                        ImVec2(pos.x + 20.0f, pos.y + textSize.y + 2.0f),
                        ImVec2(pos.x + 20.0f + textSize.x, pos.y + textSize.y + 2.0f),
                        IM_COL32(100, 190, 255, 255), 1.0f
                    );
                    if (ImGui::IsItemClicked()) {
                        ShellExecuteA(NULL, "open", url, NULL, NULL, SW_SHOWNORMAL);
                    }
                }
                };

            DrawLink("EgoCore Source Code", "https://github.com/eeeeeAeoN/EgoCore");
            DrawLink("Fable Definition Compiler Source Code", "https://github.com/jamen/fable-defs");
            DrawLink("FableLauncher Source Code", "https://github.com/eeeeeAeoN/FableLauncher");
            DrawLink("FableScriptExtender Source Code", "https://github.com/eeeeeAeoN/FableScriptExtender");
            DrawLink("EgoCore Discord", "https://discord.gg/Rw4as5ar3S");
        }
        ImGui::EndChild();
        ImGui::PopStyleVar(2);
        ImGui::PopStyleColor();

        ImGui::Dummy(ImVec2(0, 8));

        ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.04f, 0.05f, 0.07f, 0.70f));
        ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 6.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12.0f, 10.0f));

        if (ImGui::BeginChild("##credits_card", ImVec2(0, 110), true, ImGuiWindowFlags_NoScrollbar)) {
            ImGui::TextColored(ImVec4(0.95f, 0.82f, 0.45f, 0.9f), "SPECIAL THANKS TO");
            ImGui::Separator();
            ImGui::Dummy(ImVec2(0, 4));

            ImGui::TextColored(ImVec4(0.70f, 0.85f, 1.0f, 1.0f), "jamen");
            ImGui::SameLine(); ImGui::TextDisabled("- created the Fable Definition Compiler, used by EgoCore.");

            ImGui::TextColored(ImVec4(0.70f, 0.85f, 1.0f, 1.0f), "Odarenkoas");
            ImGui::SameLine(); ImGui::TextDisabled("- parsed and worked out most of the audio banks format.");

            ImGui::TextColored(ImVec4(0.70f, 0.85f, 1.0f, 1.0f), "MahknoBlazed");
            ImGui::SameLine(); ImGui::TextDisabled("- main tester of EgoCore.");
        }
        ImGui::EndChild();
        ImGui::PopStyleVar(2);
        ImGui::PopStyleColor();

        ImGui::EndChild();
        ImGui::PopStyleColor(2);
        ImGui::Separator();
        ImGui::Dummy(ImVec2(0, 4));

        float closeBtnWidth = 140.0f;
        ImGui::SetCursorPosX((winSize.x - closeBtnWidth) * 0.5f);

        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.16f, 0.18f, 0.24f, 0.90f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.85f, 0.70f, 0.30f, 0.85f));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.65f, 0.50f, 0.20f, 1.00f));
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 6.0f);

        if (ImGui::Button("Close", ImVec2(closeBtnWidth, 26.0f))) {
            ImGui::CloseCurrentPopup();
        }

        ImGui::PopStyleVar();
        ImGui::PopStyleColor(3);

        ImGui::EndPopup();
    }
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(3);


    if (g_TriggerAssetChangesExitPopup) {
        ImGui::OpenPopup("AssetChangesPending");
        g_TriggerAssetChangesExitPopup = false;
    }

    ImGui::PushStyleColor(ImGuiCol_ModalWindowDimBg, ImVec4(0.0f, 0.0f, 0.0f, 0.75f));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.07f, 0.08f, 0.11f, 0.96f));
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.85f, 0.70f, 0.30f, 0.35f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 10.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(20.0f, 18.0f));

    ImGui::SetNextWindowSize(ImVec2(550, 230), ImGuiCond_Appearing);
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));

    if (ImGui::BeginPopupModal("AssetChangesPending", NULL,
        ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoTitleBar))
    {
        ImDrawList* drawList = ImGui::GetWindowDrawList();
        ImVec2 winPos = ImGui::GetWindowPos();
        ImVec2 winSize = ImGui::GetWindowSize();
        ImVec2 winMax = ImVec2(winPos.x + winSize.x, winPos.y + winSize.y);

        for (int i = 3; i >= 1; i--) {
            float expand = (float)i * 1.8f;
            float glowAlpha = (1.0f - (float)i / 4.0f) * 0.25f;
            ImU32 glowCol = IM_COL32(242, 193, 78, (uint32_t)(glowAlpha * 255.0f));
            drawList->AddRect(
                ImVec2(winPos.x - expand, winPos.y - expand),
                ImVec2(winMax.x + expand, winMax.y + expand),
                glowCol, 10.0f + expand, 0, 1.2f
            );
        }

        ImVec2 headerMin = winPos;
        ImVec2 headerMax = ImVec2(winMax.x, winPos.y + 58.0f);
        drawList->AddRectFilledMultiColor(
            headerMin, headerMax,
            IM_COL32(242, 193, 78, 30),
            IM_COL32(110, 140, 175, 15),
            IM_COL32(0, 0, 0, 0),
            IM_COL32(0, 0, 0, 0)
        );

        if (g_TitleFont) ImGui::PushFont(g_TitleFont);
        ImGui::TextColored(ImVec4(0.95f, 0.82f, 0.45f, 1.0f), "Pending Mod Changes");
        if (g_TitleFont) ImGui::PopFont();

        ImGui::Dummy(ImVec2(0, 4));
        drawList->AddLine(
            ImVec2(winPos.x + 20.0f, ImGui::GetCursorScreenPos().y),
            ImVec2(winMax.x - 20.0f, ImGui::GetCursorScreenPos().y),
            IM_COL32(242, 193, 78, 110), 1.2f
        );
        ImGui::Dummy(ImVec2(0, 12));

        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.85f, 0.88f, 0.95f, 0.95f));
        ImGui::TextWrapped("You have unsaved mod changes (reordered, enabled/disabled, or modified configs).");
        ImGui::TextWrapped("Install your changes now, or exit without applying them.");
        ImGui::PopStyleColor();

        ImGui::Dummy(ImVec2(0, 18));
        {
            const float btnGap = 10.0f;
            float availW = ImGui::GetContentRegionAvail().x;
            float btnW = (availW - btnGap * 2.0f) / 3.0f;
            ImVec2 btnSz(btnW, 34.0f);

            if (DrawModalGradientButton("##ExitInstallLaunch", "Install & Launch", btnSz, IM_COL32(242, 193, 78, 255))) {
                ImGui::CloseCurrentPopup();
                g_LaunchAfterInstall = true;
                g_LaunchState = 1;
            }
            ImGui::SameLine(0, btnGap);
            if (DrawModalGradientButton("##ExitInstallOnly", "Install Mods", btnSz, IM_COL32(32, 178, 170, 255))) {
                ImGui::CloseCurrentPopup();
                g_LaunchAfterInstall = false;
                g_LaunchState = 1;
            }
            ImGui::SameLine(0, btnGap);
            if (DrawModalGradientButton("##ExitDiscard", "Exit", btnSz, IM_COL32(220, 65, 65, 255))) {
                ImGui::CloseCurrentPopup();
                exit(0);
            }
        }

        ImGui::EndPopup();
    }
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(3);

    // --- LAUNCH WITH UNSAVED MOD CHANGES MODAL ---
    if (g_TriggerLaunchDirtyModsPopup) {
        ImGui::OpenPopup("LaunchDirtyModsPopup");
        g_TriggerLaunchDirtyModsPopup = false;
    }

    ImGui::PushStyleColor(ImGuiCol_ModalWindowDimBg, ImVec4(0.0f, 0.0f, 0.0f, 0.75f));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.07f, 0.08f, 0.11f, 0.96f));
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.85f, 0.70f, 0.30f, 0.35f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 10.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(20.0f, 18.0f));

    ImGui::SetNextWindowSize(ImVec2(550, 230), ImGuiCond_Appearing);
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));

    if (ImGui::BeginPopupModal("LaunchDirtyModsPopup", NULL,
        ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoTitleBar))
    {
        ImDrawList* drawList = ImGui::GetWindowDrawList();
        ImVec2 winPos = ImGui::GetWindowPos();
        ImVec2 winSize = ImGui::GetWindowSize();
        ImVec2 winMax = ImVec2(winPos.x + winSize.x, winPos.y + winSize.y);

        for (int i = 3; i >= 1; i--) {
            float expand = (float)i * 1.8f;
            float glowAlpha = (1.0f - (float)i / 4.0f) * 0.25f;
            ImU32 glowCol = IM_COL32(242, 193, 78, (uint32_t)(glowAlpha * 255.0f));
            drawList->AddRect(
                ImVec2(winPos.x - expand, winPos.y - expand),
                ImVec2(winMax.x + expand, winMax.y + expand),
                glowCol, 10.0f + expand, 0, 1.2f
            );
        }

        ImVec2 headerMin = winPos;
        ImVec2 headerMax = ImVec2(winMax.x, winPos.y + 58.0f);
        drawList->AddRectFilledMultiColor(
            headerMin, headerMax,
            IM_COL32(242, 193, 78, 30),
            IM_COL32(110, 140, 175, 15),
            IM_COL32(0, 0, 0, 0),
            IM_COL32(0, 0, 0, 0)
        );

        if (g_TitleFont) ImGui::PushFont(g_TitleFont);
        ImGui::TextColored(ImVec4(0.95f, 0.82f, 0.45f, 1.0f), "Unsaved Mod Changes");
        if (g_TitleFont) ImGui::PopFont();

        ImGui::Dummy(ImVec2(0, 4));
        drawList->AddLine(
            ImVec2(winPos.x + 20.0f, ImGui::GetCursorScreenPos().y),
            ImVec2(winMax.x - 20.0f, ImGui::GetCursorScreenPos().y),
            IM_COL32(242, 193, 78, 110), 1.2f
        );
        ImGui::Dummy(ImVec2(0, 12));

        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.85f, 0.88f, 0.95f, 0.95f));
        ImGui::TextWrapped("You have unsaved mod changes that have not been installed yet.");
        ImGui::TextWrapped("Would you like to install them before launching, or discard your changes and launch Fable as-is?");
        ImGui::PopStyleColor();

        ImGui::Dummy(ImVec2(0, 18));
        {
            const float btnGap = 10.0f;
            float availW = ImGui::GetContentRegionAvail().x;
            float btnW = (availW - btnGap * 2.0f) / 3.0f;
            ImVec2 btnSz(btnW, 34.0f);

            if (DrawModalGradientButton("##LaunchInstall", "Install & Launch", btnSz, IM_COL32(242, 193, 78, 255))) {
                ImGui::CloseCurrentPopup();
                g_LaunchAfterInstall = true;
                g_LaunchState = 1;
            }
            ImGui::SameLine(0, btnGap);
            if (DrawModalGradientButton("##LaunchDiscard", "Launch & Discard", btnSz, IM_COL32(220, 65, 65, 255))) {
                ImGui::CloseCurrentPopup();
                ModManagerBackend::DiscardPendingChanges();
                g_LaunchAfterInstall = true;
                g_LaunchState = 1;
            }
            ImGui::SameLine(0, btnGap);
            if (DrawModalGradientButton("##LaunchCancel", "Cancel", btnSz, IM_COL32(110, 140, 175, 255))) {
                ImGui::CloseCurrentPopup();
            }
        }

        ImGui::EndPopup();
    }
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(3);

    // --- MODS INSTALLED COMPLETE MODAL ---
    if (g_TriggerModsInstalledPopup) {
        ImGui::OpenPopup("ModsInstalledPopup");
        g_TriggerModsInstalledPopup = false;
    }

    ImGui::PushStyleColor(ImGuiCol_ModalWindowDimBg, ImVec4(0.0f, 0.0f, 0.0f, 0.75f));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.07f, 0.08f, 0.11f, 0.96f));
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.85f, 0.70f, 0.30f, 0.35f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 10.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(20.0f, 18.0f));

    ImGui::SetNextWindowSize(ImVec2(480, 210), ImGuiCond_Appearing);
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));

    if (ImGui::BeginPopupModal("ModsInstalledPopup", NULL,
        ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoTitleBar))
    {
        ImDrawList* drawList = ImGui::GetWindowDrawList();
        ImVec2 winPos = ImGui::GetWindowPos();
        ImVec2 winSize = ImGui::GetWindowSize();
        ImVec2 winMax = ImVec2(winPos.x + winSize.x, winPos.y + winSize.y);

        for (int i = 3; i >= 1; i--) {
            float expand = (float)i * 1.8f;
            float glowAlpha = (1.0f - (float)i / 4.0f) * 0.25f;
            ImU32 glowCol = IM_COL32(242, 193, 78, (uint32_t)(glowAlpha * 255.0f));
            drawList->AddRect(
                ImVec2(winPos.x - expand, winPos.y - expand),
                ImVec2(winMax.x + expand, winMax.y + expand),
                glowCol, 10.0f + expand, 0, 1.2f
            );
        }

        ImVec2 headerMin = winPos;
        ImVec2 headerMax = ImVec2(winMax.x, winPos.y + 58.0f);
        drawList->AddRectFilledMultiColor(
            headerMin, headerMax,
            IM_COL32(242, 193, 78, 30),
            IM_COL32(110, 140, 175, 15),
            IM_COL32(0, 0, 0, 0),
            IM_COL32(0, 0, 0, 0)
        );

        if (g_TitleFont) ImGui::PushFont(g_TitleFont);
        ImGui::TextColored(ImVec4(0.95f, 0.82f, 0.45f, 1.0f), "Mods Installed");
        if (g_TitleFont) ImGui::PopFont();

        ImGui::Dummy(ImVec2(0, 4));
        drawList->AddLine(
            ImVec2(winPos.x + 20.0f, ImGui::GetCursorScreenPos().y),
            ImVec2(winMax.x - 20.0f, ImGui::GetCursorScreenPos().y),
            IM_COL32(242, 193, 78, 110), 1.2f
        );
        ImGui::Dummy(ImVec2(0, 12));

        ImGui::TextColored(ImVec4(0.35f, 0.90f, 0.50f, 1.0f), "All mod changes have been installed!");
        ImGui::TextDisabled("Banks, definitions, DLLs, and mod configs are up to date.");
        ImGui::Dummy(ImVec2(0, 16));

        float okWidth = 140.0f;
        ImGui::SetCursorPosX((winSize.x - okWidth) * 0.5f);
        if (DrawModalGradientButton("##ModsInstalledOk", "OK", ImVec2(okWidth, 34.0f), IM_COL32(242, 193, 78, 255))) {
            ImGui::CloseCurrentPopup();
        }

        ImGui::EndPopup();
    }
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(3);


    if (g_CurrentAppState == EAppState::Setup) {
        if (g_BackgroundTexture && g_BgWidth > 0 && g_BgHeight > 0) {
            ImVec2 displaySize = ImGui::GetIO().DisplaySize;
            float scaledWidth = displaySize.x;
            float aspect = (float)g_BgHeight / (float)g_BgWidth;
            float scaledHeight = scaledWidth * aspect;

            ImDrawList* bgDrawList = ImGui::GetBackgroundDrawList();
            bgDrawList->AddImage((ImTextureID)g_BackgroundTexture, ImVec2(0.0f, 0.0f), ImVec2(scaledWidth, scaledHeight));
            bgDrawList->AddRectFilled(ImVec2(0, 0), displaySize, IM_COL32(0, 0, 0, 140));
            float vignetteSize = 280.0f;
            ImU32 colDark = IM_COL32(0, 0, 0, 255);
            ImU32 colClear = IM_COL32(0, 0, 0, 0);

            bgDrawList->AddRectFilledMultiColor(ImVec2(0, 0), ImVec2(displaySize.x, vignetteSize), colDark, colDark, colClear, colClear);
            bgDrawList->AddRectFilledMultiColor(ImVec2(0, displaySize.y - vignetteSize), ImVec2(displaySize.x, displaySize.y), colClear, colClear, colDark, colDark);
            bgDrawList->AddRectFilledMultiColor(ImVec2(0, 0), ImVec2(vignetteSize, displaySize.y), colDark, colClear, colClear, colDark);
            bgDrawList->AddRectFilledMultiColor(ImVec2(displaySize.x - vignetteSize, 0), ImVec2(displaySize.x, displaySize.y), colClear, colDark, colDark, colClear);
        }
        ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.08f, 0.09f, 0.12f, 0.96f));
        ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.85f, 0.70f, 0.30f, 0.45f));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 10.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(22.0f, 20.0f));

        ImGuiViewport* viewport = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(viewport->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
        ImGui::SetNextWindowSize(ImVec2(460, 260));
        ImGui::SetNextWindowFocus();

        if (ImGui::Begin("Welcome to EgoCore", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings)) {
            ImDrawList* drawList = ImGui::GetWindowDrawList();
            ImVec2 winPos = ImGui::GetWindowPos();
            ImVec2 winSize = ImGui::GetWindowSize();
            ImVec2 winMax = ImVec2(winPos.x + winSize.x, winPos.y + winSize.y);

            for (int i = 3; i >= 1; i--) {
                float expand = (float)i * 1.5f;
                float glowAlpha = (1.0f - (float)i / 4.0f) * 0.30f;
                ImU32 glowCol = IM_COL32(242, 193, 78, (uint32_t)(glowAlpha * 255.0f));
                drawList->AddRect(
                    ImVec2(winPos.x - expand, winPos.y - expand),
                    ImVec2(winMax.x + expand, winMax.y + expand),
                    glowCol, 10.0f + expand, 0, 1.2f
                );
            }

            if (g_TitleFont) ImGui::PushFont(g_TitleFont);
            ImGui::SetWindowFontScale(1.30f);

            float titleWidth = ImGui::CalcTextSize("Welcome to EgoCore").x;
            ImGui::SetCursorPosX((winSize.x - titleWidth) * 0.5f);
            ImGui::TextColored(ImVec4(0.95f, 0.82f, 0.45f, 1.0f), "Welcome to EgoCore");

            ImGui::SetWindowFontScale(1.0f);
            if (g_TitleFont) ImGui::PopFont();

            ImGui::Dummy(ImVec2(0, 4));

            drawList->AddLine(
                ImVec2(winPos.x + 20.0f, ImGui::GetCursorScreenPos().y),
                ImVec2(winMax.x - 20.0f, ImGui::GetCursorScreenPos().y),
                IM_COL32(242, 193, 78, 125), 1.2f
            );
            ImGui::Dummy(ImVec2(0, 12));

            ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.85f, 0.88f, 0.92f, 0.90f));
            ImGui::TextWrapped("To get started, please select your main Fable game directory (the folder containing Fable.exe and the Data directory).");
            ImGui::PopStyleColor();

            ImGui::Dummy(ImVec2(0, 18));

            float cardWidth = ImGui::GetContentRegionAvail().x;
            if (DrawCardButton("##BtnSelectFolder", "Select Game Folder", "Browse to Fable root folder", ImVec2(cardWidth, 54.0f), IM_COL32(242, 193, 78, 255))) {
                std::string root = OpenFolderDialog();
                if (!root.empty()) {
                    InitializeSetup(root);

                    g_AppConfig.ModEnvironmentSetup = false;
                    g_AppConfig.FseSetup = false;
                    SaveConfig();

                    TriggerStartupChecks(root);
                    LoadSystemBinaries(root);
                    CheckFSEInstalled(root);

                    PerformAutoLoad();

                    g_CurrentAppState = EAppState::Frontend;
                }
            }
        }
        ImGui::End();

        ImGui::PopStyleVar(2);
        ImGui::PopStyleColor(2);
        return;
    }

    if (g_CurrentAppState == EAppState::Frontend) {
        DrawFrontendHub();
        return;
    }

    if (g_CurrentAppState == EAppState::ModsManager) {
        DrawModManagerWindow();
        return;
    }

    if (g_CurrentAppState == EAppState::WorldEditor) {
        WorldEditor::DrawWorldEditorWindow([]() {
            g_CurrentAppState = EAppState::Frontend;
        });
        return;
    }
    ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0.12f, 0.12f, 0.16f, 1.00f));
    ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, ImVec4(0.22f, 0.20f, 0.18f, 1.00f));
    ImGui::PushStyleColor(ImGuiCol_FrameBgActive, ImVec4(0.30f, 0.27f, 0.18f, 1.00f));
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.18f, 0.18f, 0.22f, 1.00f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.35f, 0.30f, 0.20f, 1.00f));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.45f, 0.38f, 0.20f, 1.00f));
    ImGui::PushStyleColor(ImGuiCol_CheckMark, ImVec4(0.90f, 0.75f, 0.35f, 1.00f));
    ImGui::PushStyleColor(ImGuiCol_SliderGrab, ImVec4(0.70f, 0.58f, 0.28f, 1.00f));
    ImGui::PushStyleColor(ImGuiCol_SliderGrabActive, ImVec4(0.90f, 0.75f, 0.35f, 1.00f));
    ImGui::PushStyleColor(ImGuiCol_Header, ImVec4(0.20f, 0.20f, 0.26f, 1.00f));
    ImGui::PushStyleColor(ImGuiCol_HeaderHovered, ImVec4(0.32f, 0.28f, 0.20f, 1.00f));
    ImGui::PushStyleColor(ImGuiCol_HeaderActive, ImVec4(0.42f, 0.36f, 0.20f, 1.00f));
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.85f, 0.70f, 0.30f, 0.25f));
    ImGui::PushStyleColor(ImGuiCol_Separator, ImVec4(0.85f, 0.70f, 0.30f, 0.30f));
    // ----- Tab colors (new) -----
    ImGui::PushStyleColor(ImGuiCol_Tab, ImVec4(0.18f, 0.18f, 0.22f, 1.00f));
    ImGui::PushStyleColor(ImGuiCol_TabHovered, ImVec4(0.35f, 0.30f, 0.20f, 1.00f));
    ImGui::PushStyleColor(ImGuiCol_TabActive, ImVec4(0.60f, 0.48f, 0.22f, 1.00f));
    ImGui::PushStyleColor(ImGuiCol_TabUnfocused, ImVec4(0.15f, 0.15f, 0.18f, 1.00f));
    ImGui::PushStyleColor(ImGuiCol_TabUnfocusedActive, ImVec4(0.40f, 0.35f, 0.20f, 1.00f));
    // ----- style vars (same) -----
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 6.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_GrabRounding, 6.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, 8.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 6.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarRounding, 6.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.2f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 10.0f);
    ImGui::PushStyleColor(ImGuiCol_TitleBg, ImVec4(0.10f, 0.11f, 0.15f, 1.00f));
    ImGui::PushStyleColor(ImGuiCol_TitleBgActive, ImVec4(0.15f, 0.16f, 0.22f, 1.00f));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.07f, 0.08f, 0.11f, 0.96f));

    if (!ImGui::GetIO().WantTextInput && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel)) {

        if (g_Keybinds.SwitchBankMode.IsPressed()) g_CurrentMode = EAppMode::Banks;
        if (g_Keybinds.SwitchDefMode.IsPressed())  g_CurrentMode = EAppMode::Defs;
        if (g_FSEWorkspace.IsInstalled && g_Keybinds.SwitchFSEMode.IsPressed()) g_CurrentMode = EAppMode::FSE;

        if (g_Keybinds.NavigateBack.IsPressed()) {
            g_IsNavigating = true;
            if (g_CurrentMode == EAppMode::Banks && !g_BankHistory.empty()) {
                if (g_ActiveBankIndex >= 0 && g_ActiveBankIndex < g_OpenBanks.size()) {
                    g_BankForwardHistory.push_back({ g_ActiveBankIndex, g_OpenBanks[g_ActiveBankIndex].ActiveSubBankIndex, g_OpenBanks[g_ActiveBankIndex].SelectedEntryIndex });
                }

                auto node = g_BankHistory.back();
                g_BankHistory.pop_back();

                if (node.BankIndex >= 0 && node.BankIndex < g_OpenBanks.size()) {
                    g_ActiveBankIndex = node.BankIndex;
                    auto& bank = g_OpenBanks[g_ActiveBankIndex];

                    if (bank.ActiveSubBankIndex != node.SubBankIndex && node.SubBankIndex >= 0) {
                        LoadSubBankEntries(&bank, node.SubBankIndex);
                    }

                    if (node.EntryIndex >= 0 && node.EntryIndex < bank.Entries.size()) {
                        SelectEntry(&bank, node.EntryIndex);
                        g_ScrollToSelected = true;
                    }
                    else {
                        bank.SelectedEntryIndex = -1;
                    }
                }
            }
            else if (g_CurrentMode == EAppMode::Defs && !g_DefHistory.empty()) {
                if (g_CurrentDefView == EDefViewType::Defs) g_DefForwardHistory.push_back({ g_CurrentDefView, g_DefWorkspace.ActiveContextIndex, g_DefWorkspace.SelectedType, g_DefWorkspace.SelectedEntryIndex });
                else if (g_CurrentDefView == EDefViewType::Headers) g_DefForwardHistory.push_back({ g_CurrentDefView, 0, "", g_DefWorkspace.SelectedEnumIndex });
                else if (g_CurrentDefView == EDefViewType::Events) g_DefForwardHistory.push_back({ g_CurrentDefView, g_EventWorkspace.SelectedFileType, "", g_EventWorkspace.SelectedEventIndex });

                auto node = g_DefHistory.back();
                g_DefHistory.pop_back();
                g_CurrentDefView = node.View;

                if (node.View == EDefViewType::Defs) {
                    if (g_DefWorkspace.ActiveContextIndex != node.ContextIndex) {
                        g_DefWorkspace.ActiveContextIndex = node.ContextIndex;
                        LoadDefsFromFolder(g_DefWorkspace.RootPath);
                    }
                    g_DefWorkspace.SelectedType = node.Category;
                    g_DefWorkspace.SelectedEntryIndex = node.Index;
                    if (g_DefWorkspace.CategorizedDefs.count(node.Category) && node.Index >= 0 && node.Index < (int)g_DefWorkspace.CategorizedDefs[node.Category].size()) {
                        LoadDefContent(g_DefWorkspace.CategorizedDefs[node.Category][node.Index]);
                    }
                    else {
                        g_DefWorkspace.SelectedEntryIndex = -1;
                        g_DefWorkspace.Editor.SetText("");
                    }
                }
                else if (node.View == EDefViewType::Headers) {
                    g_DefWorkspace.SelectedEnumIndex = node.Index;
                    if (node.Index >= 0 && node.Index < (int)g_DefWorkspace.AllEnums.size()) LoadHeaderContent(g_DefWorkspace.AllEnums[node.Index]);
                }
                else if (node.View == EDefViewType::Events) {
                    g_EventWorkspace.SelectedFileType = node.ContextIndex;
                    g_EventWorkspace.SelectedEventIndex = node.Index;
                    EventFile* activeFile = g_EventWorkspace.GetActiveFile();
                    if (!activeFile->IsLoaded) {
                        g_EventWorkspace.LoadAll(g_DefWorkspace.RootPath);
                        activeFile = g_EventWorkspace.GetActiveFile();
                    }
                    if (node.Index >= 0 && node.Index < (int)activeFile->Events.size()) {
                        g_EventWorkspace.Editor.SetText(activeFile->Events[node.Index].Content);
                        g_EventWorkspace.OriginalContent = g_EventWorkspace.Editor.GetText();
                        g_EventWorkspace.SavedUndoIndex = g_EventWorkspace.Editor.GetUndoIndex();
                    }
                }
            }
            g_IsNavigating = false;
        }

        if (g_Keybinds.NavigateForward.IsPressed()) {
            g_IsNavigating = true;
            if (g_CurrentMode == EAppMode::Banks && !g_BankForwardHistory.empty()) {
                if (g_ActiveBankIndex >= 0 && g_ActiveBankIndex < g_OpenBanks.size()) {
                    g_BankHistory.push_back({ g_ActiveBankIndex, g_OpenBanks[g_ActiveBankIndex].ActiveSubBankIndex, g_OpenBanks[g_ActiveBankIndex].SelectedEntryIndex });
                }

                auto node = g_BankForwardHistory.back();
                g_BankForwardHistory.pop_back();

                if (node.BankIndex >= 0 && node.BankIndex < g_OpenBanks.size()) {
                    g_ActiveBankIndex = node.BankIndex;
                    auto& bank = g_OpenBanks[g_ActiveBankIndex];

                    if (bank.ActiveSubBankIndex != node.SubBankIndex && node.SubBankIndex >= 0) {
                        LoadSubBankEntries(&bank, node.SubBankIndex);
                    }

                    if (node.EntryIndex >= 0 && node.EntryIndex < bank.Entries.size()) {
                        SelectEntry(&bank, node.EntryIndex);
                        g_ScrollToSelected = true;
                    }
                    else {
                        bank.SelectedEntryIndex = -1;
                    }
                }
            }
            else if (g_CurrentMode == EAppMode::Defs && !g_DefForwardHistory.empty()) {
                if (g_CurrentDefView == EDefViewType::Defs) g_DefHistory.push_back({ g_CurrentDefView, g_DefWorkspace.ActiveContextIndex, g_DefWorkspace.SelectedType, g_DefWorkspace.SelectedEntryIndex });
                else if (g_CurrentDefView == EDefViewType::Headers) g_DefHistory.push_back({ g_CurrentDefView, 0, "", g_DefWorkspace.SelectedEnumIndex });
                else if (g_CurrentDefView == EDefViewType::Events) g_DefHistory.push_back({ g_CurrentDefView, g_EventWorkspace.SelectedFileType, "", g_EventWorkspace.SelectedEventIndex });

                auto node = g_DefForwardHistory.back();
                g_DefForwardHistory.pop_back();
                g_CurrentDefView = node.View;

                if (node.View == EDefViewType::Defs) {
                    if (g_DefWorkspace.ActiveContextIndex != node.ContextIndex) {
                        g_DefWorkspace.ActiveContextIndex = node.ContextIndex;
                        LoadDefsFromFolder(g_DefWorkspace.RootPath);
                    }
                    g_DefWorkspace.SelectedType = node.Category;
                    g_DefWorkspace.SelectedEntryIndex = node.Index;
                    if (g_DefWorkspace.CategorizedDefs.count(node.Category) && node.Index >= 0 && node.Index < (int)g_DefWorkspace.CategorizedDefs[node.Category].size()) {
                        LoadDefContent(g_DefWorkspace.CategorizedDefs[node.Category][node.Index]);
                    }
                    else {
                        g_DefWorkspace.SelectedEntryIndex = -1;
                        g_DefWorkspace.Editor.SetText("");
                    }
                }
                else if (node.View == EDefViewType::Headers) {
                    g_DefWorkspace.SelectedEnumIndex = node.Index;
                    if (node.Index >= 0 && node.Index < (int)g_DefWorkspace.AllEnums.size()) LoadHeaderContent(g_DefWorkspace.AllEnums[node.Index]);
                }
                else if (node.View == EDefViewType::Events) {
                    g_EventWorkspace.SelectedFileType = node.ContextIndex;
                    g_EventWorkspace.SelectedEventIndex = node.Index;
                    EventFile* activeFile = g_EventWorkspace.GetActiveFile();
                    if (!activeFile->IsLoaded) {
                        g_EventWorkspace.LoadAll(g_DefWorkspace.RootPath);
                        activeFile = g_EventWorkspace.GetActiveFile();
                    }
                    if (node.Index >= 0 && node.Index < (int)activeFile->Events.size()) {
                        g_EventWorkspace.Editor.SetText(activeFile->Events[node.Index].Content);
                        g_EventWorkspace.OriginalContent = g_EventWorkspace.Editor.GetText();
                        g_EventWorkspace.SavedUndoIndex = g_EventWorkspace.Editor.GetUndoIndex();
                    }
                }
            }
            g_IsNavigating = false;
        }
    }

    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.15f, 0.15f, 0.15f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_MenuBarBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);

    ImGui::BeginChild("LocalMenuBarChild", ImVec2(0, ImGui::GetFrameHeight()), false, ImGuiWindowFlags_MenuBar | ImGuiWindowFlags_NoScrollbar);

    if (ImGui::BeginMenuBar()) {
        if (ImGui::BeginMenu("File")) {
            if (ImGui::MenuItem("Return to Main Menu")) {
                g_CurrentAppState = EAppState::Frontend;
            }
            if (ImGui::MenuItem("Load Bank (.BIG / .LUT / .LUG)")) {
                std::string path = OpenFileDialog("Fable Banks\0*.big;*.lut;*.lug\0All Files\0*.*\0");
                if (!path.empty()) LoadBank(path);
            }
            if (ImGui::MenuItem("Decompile WAD (.WAD)")) {
                std::string path = OpenFileDialog("WAD Files\0*.wad\0All Files\0*.*\0");
                if (!path.empty()) WADBackend::StartManualUnpack(path);
            }
            if (ImGui::MenuItem("Recompile Static Terrain Bank")) {
                STBBackend::OpenRecompilePrompt(g_AppConfig.GameRootPath);
            }
            if (ImGui::MenuItem("Decompile CompiledDefs")) {
                DefDecompilerUI::OpenFolderModal();
            }
            ImGui::Separator();
            if (ImGui::MenuItem("Create Mod Package")) {
                g_ShowModPackageWindow = true;
            }
            if (ImGui::MenuItem("Run Fable")) {
                if ((g_DefWorkspace.IsDirty() || HasUnsavedBankChanges()) && g_AppConfig.ShowUnsavedChangesWarning) {
                    g_PendingRunFableLaunch = true;
                    g_DefWorkspace.TriggerUnsavedPopup = true;
                }
                else {
                    ModManagerBackend::LaunchGame();
                }
            }
            if (ImGui::MenuItem("Change Game Folder")) {
                std::string root = OpenFolderDialog();
                if (!root.empty()) {
                    ResetWorkspaceForCompile();

                    InitializeSetup(root);
                    g_AppConfig.ModEnvironmentSetup = false;
                    g_AppConfig.FseSetup = false;
                    SaveConfig();

                    TriggerStartupChecks(root);
                    LoadSystemBinaries(root);
                    CheckFSEInstalled(root);
                    PerformAutoLoad();
                }
            }
            ImGui::Separator();
            if (ImGui::MenuItem("Exit")) {
                if ((g_DefWorkspace.IsDirty() || HasUnsavedBankChanges()) && g_AppConfig.ShowUnsavedChangesWarning) {
                    g_DefWorkspace.PendingNav = { DefAction::ExitProgram, "", -1 };
                    g_DefWorkspace.TriggerUnsavedPopup = true;
                }
                else exit(0);
            }
            ImGui::EndMenu();
        }

        if (ImGui::BeginMenu("Settings")) {
            if (ImGui::MenuItem("General")) {
                g_TriggerGeneralSettingsPopup = true;
            }
            if (ImGui::MenuItem("Keybindings")) {
                g_TriggerKeybindPopup = true;
            }
            ImGui::EndMenu();
        }

        if (ImGui::BeginMenu("View")) {
            if (ImGui::MenuItem("Scaling")) {
                g_TriggerScalingPopup = true;
            }
            ImGui::EndMenu();
        }

        if (ImGui::BeginMenu("About")) {
            if (ImGui::MenuItem("About EgoCore")) {
                g_ShowAboutPopup = true;
            }
            ImGui::EndMenu();
        }

        // ---- Right-side mode switcher: Banks (Yellow) / Defs (Red) / FSE (Green)
        const float btnHeight = ImGui::GetFrameHeight();
        const float squareSize = 18.0f;
        const float tabSpacing = 7.0f;

        float groupWidth = squareSize + tabSpacing + squareSize;
        if (g_FSEWorkspace.IsInstalled) groupWidth += tabSpacing + squareSize;

        float rightAlign = ImGui::GetWindowWidth() - groupWidth - 12.0f;
        if (rightAlign > 0) ImGui::SameLine(rightAlign);

        ImGui::SetCursorPosY((btnHeight - squareSize) * 0.5f);

        std::string bankTip = "Bank Editing Mode - " + g_Keybinds.SwitchBankMode.ToString();
        if (DrawModeSquareButton("##mode_banks", g_CurrentMode == EAppMode::Banks, 
            IM_COL32(135, 110, 45, 190), IM_COL32(75, 58, 20, 210), 
            IM_COL32(255, 235, 75, 255), IM_COL32(230, 165, 15, 255), 
            squareSize, bankTip.c_str())) {
            g_CurrentMode = EAppMode::Banks;
        }

        ImGui::SameLine(0, tabSpacing);
        ImGui::SetCursorPosY((btnHeight - squareSize) * 0.5f);
        std::string defTip = "Defs Editing Mode - " + g_Keybinds.SwitchDefMode.ToString();
        if (DrawModeSquareButton("##mode_defs", g_CurrentMode == EAppMode::Defs, 
            IM_COL32(135, 48, 58, 190), IM_COL32(75, 22, 28, 210), 
            IM_COL32(255, 75, 95, 255), IM_COL32(215, 25, 45, 255), 
            squareSize, defTip.c_str())) {
            g_CurrentMode = EAppMode::Defs;
        }

        if (g_FSEWorkspace.IsInstalled) {
            ImGui::SameLine(0, tabSpacing);
            ImGui::SetCursorPosY((btnHeight - squareSize) * 0.5f);
            std::string fseTip = "FSE Editing Mode - " + g_Keybinds.SwitchFSEMode.ToString();
            if (DrawModeSquareButton("##mode_fse", g_CurrentMode == EAppMode::FSE, 
                IM_COL32(45, 115, 65, 190), IM_COL32(20, 65, 32, 210), 
                IM_COL32(50, 245, 110, 255), IM_COL32(25, 185, 75, 255), 
                squareSize, fseTip.c_str())) {
                g_CurrentMode = EAppMode::FSE;
            }
        }

        ImGui::EndMenuBar();
    }

    ImGui::EndChild();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(3);

    if (g_TriggerGeneralSettingsPopup) {
        ImGui::OpenPopup("General Settings");
        g_TriggerGeneralSettingsPopup = false;
    }

    ImGui::PushStyleColor(ImGuiCol_ModalWindowDimBg, ImVec4(0.0f, 0.0f, 0.0f, 0.75f));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.07f, 0.08f, 0.11f, 0.98f));
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.85f, 0.70f, 0.30f, 0.35f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 10.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(20.0f, 18.0f));

    ImGui::SetNextWindowSize(ImVec2(480, 450), ImGuiCond_Appearing);
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));

    if (ImGui::BeginPopupModal("General Settings", NULL, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoTitleBar)) {
        ImVec2 winSize = ImGui::GetWindowSize();
        DrawGoldModalHeader("General Settings");

        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.85f, 0.88f, 0.95f, 0.95f));
        ImGui::TextWrapped("Options that apply across all of EgoCore's Frontend, Editor, and Mod Manager screens.");
        ImGui::PopStyleColor();
        ImGui::Dummy(ImVec2(0, 10));

        if (ImGui::Checkbox("Skip Frontend Menu", &g_AppConfig.SkipFrontend)) {
            SaveConfig();
        }
        ImGui::Dummy(ImVec2(0, 4));

        if (ImGui::Checkbox("Generate Lookup Dictionary", &g_AppConfig.EnableLookupGeneration)) {
            SaveConfig();
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Enables the 'Ctrl+Click' Go to Definition feature.\nChanges will take effect the next time you load.");
        ImGui::Dummy(ImVec2(0, 4));

        if (ImGui::Checkbox("Enable Autosuggest", &g_AppConfig.EnableAutosuggest)) {
            SaveConfig();
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Shows the smart dropdown list when typing functions in FSE.");

        ImGui::Dummy(ImVec2(0, 6));
        ImGui::Text("Renderer Background Color:");
        ImGui::SetNextItemWidth(180.0f);
        if (ImGui::ColorEdit3("##RendererBgColor", g_AppConfig.RendererBgColor, ImGuiColorEditFlags_NoAlpha)) {
            SaveConfig();
        }
        ImGui::SameLine();
        if (ImGui::Button("Reset##RendererBgColor", ImVec2(60.0f, 0.0f))) {
            g_AppConfig.RendererBgColor[0] = 0.13f;
            g_AppConfig.RendererBgColor[1] = 0.13f;
            g_AppConfig.RendererBgColor[2] = 0.13f;
            g_AppConfig.RendererBgColor[3] = 1.0f;
            SaveConfig();
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Reset viewport background color to default (#212121)");

        ImGui::Dummy(ImVec2(0, 8));
        {
            static std::string s_LaaStatusMsg;
            auto laaStatus = LargeAddressPatcher::CheckFableFolder(g_AppConfig.GameRootPath);
            ImGui::Text("Fable.exe 4GB Memory Patch:");
            ImGui::SameLine();
            if (laaStatus == LargeAddressPatcher::Status::AlreadyPatched) {
                ImGui::TextColored(ImVec4(0.45f, 0.90f, 0.45f, 1.0f), "Enabled (4GB LAA)");
            } else if (laaStatus == LargeAddressPatcher::Status::NeedsPatch) {
                ImGui::TextColored(ImVec4(0.95f, 0.72f, 0.30f, 1.0f), "Not Applied (2GB limit)");
                ImGui::SameLine();
                if (ImGui::Button("Apply 4GB Patch")) {
                    LargeAddressPatcher::EnsureFableFolder4GB(g_AppConfig.GameRootPath, &s_LaaStatusMsg);
                }
            } else {
                ImGui::TextColored(ImVec4(0.70f, 0.70f, 0.75f, 1.0f), "Fable.exe not found");
            }
            if (!s_LaaStatusMsg.empty()) {
                ImGui::TextWrapped("%s", s_LaaStatusMsg.c_str());
            }
        }

        ImGui::Dummy(ImVec2(0, 14));
        ImGui::Separator();
        ImGui::Dummy(ImVec2(0, 8));

        float closeBtnWidth = 140.0f;
        ImGui::SetCursorPosX((winSize.x - closeBtnWidth) * 0.5f);

        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.85f, 0.68f, 0.25f, 0.85f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.95f, 0.78f, 0.35f, 1.00f));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.70f, 0.55f, 0.18f, 1.00f));
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.05f, 0.05f, 0.05f, 1.0f));
        if (ImGui::Button("Close", ImVec2(closeBtnWidth, 26.0f))) {
            ImGui::CloseCurrentPopup();
        }
        ImGui::PopStyleColor(4);
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(3);

    if (g_TriggerKeybindPopup) {
        ImGui::OpenPopup("KeybindingsConfig");
        g_TriggerKeybindPopup = false;
    }

    static ShortcutKey* g_ListeningForRebind = nullptr;

    ImGui::PushStyleColor(ImGuiCol_ModalWindowDimBg, ImVec4(0.0f, 0.0f, 0.0f, 0.75f));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.07f, 0.08f, 0.11f, 0.98f));
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.85f, 0.70f, 0.30f, 0.35f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 10.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(20.0f, 18.0f));

    ImGui::SetNextWindowSize(ImVec2(560, 640), ImGuiCond_Appearing);
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));

    if (ImGui::BeginPopupModal("KeybindingsConfig", NULL, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoTitleBar)) {
        ImVec2 winSize = ImGui::GetWindowSize();
        DrawGoldModalHeader("Configure Shortcuts");

        auto DrawBindRow = [](const char* label, ShortcutKey& shortcut) {
            ImGui::AlignTextToFramePadding();
            ImGui::Text("%s", label);
            ImGui::SameLine(170);
            std::string btnLabel = shortcut.ToString() + "##" + label;
            if (g_ListeningForRebind == &shortcut) btnLabel = "[ Press any key... ]";

            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.85f, 0.70f, 0.30f, 0.85f));
            ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.65f, 0.50f, 0.20f, 1.00f));
            if (ImGui::Button(btnLabel.c_str(), ImVec2(200, 0))) {
                g_ListeningForRebind = &shortcut;
            }
            ImGui::PopStyleColor(2);
            };

        float footerHeight = 52.0f;
        ImGui::PushStyleColor(ImGuiCol_ScrollbarBg, ImVec4(0.04f, 0.05f, 0.07f, 0.50f));
        ImGui::PushStyleColor(ImGuiCol_ScrollbarGrab, ImVec4(0.30f, 0.35f, 0.45f, 0.60f));
        ImGui::BeginChild("##keybind_scroll_content", ImVec2(0, -footerHeight), false);

        DrawBindRow("Switch to Banks", g_Keybinds.SwitchBankMode);
        DrawBindRow("Switch to Defs", g_Keybinds.SwitchDefMode);
        DrawBindRow("Switch to FSE", g_Keybinds.SwitchFSEMode);
        DrawBindRow("Save Entry", g_Keybinds.SaveEntry);
        DrawBindRow("Compile Active", g_Keybinds.Compile);
        DrawBindRow("Navigate Back", g_Keybinds.NavigateBack);
        DrawBindRow("Navigate Forward", g_Keybinds.NavigateForward);
        DrawBindRow("Delete Entry", g_Keybinds.DeleteEntry);
        DrawBindRow("Duplicate Entry", g_Keybinds.DuplicateEntry);
        DrawBindRow("Mark for Packaging", g_Keybinds.MarkForPackaging);
        DrawBindRow("Toggle Left Panel", g_Keybinds.ToggleLeftPanel);
        DrawBindRow("Toggle Right Panel", g_Keybinds.ToggleRightPanel);
        DrawBindRow("Lookup Definition", g_Keybinds.LookupDefinition);

        if (g_ListeningForRebind) {
            ImGui::Dummy(ImVec2(0, 8));
            ImGui::TextColored(ImVec4(0.95f, 0.82f, 0.45f, 1.0f), "Press desired key combination. Press ESC to cancel.");
            ImGuiIO& io = ImGui::GetIO();
            for (int i = ImGuiKey_NamedKey_BEGIN; i < ImGuiKey_NamedKey_END; i++) {
                ImGuiKey key = (ImGuiKey)i;
                bool isModifier = (key == ImGuiKey_LeftCtrl || key == ImGuiKey_RightCtrl ||
                    key == ImGuiKey_LeftShift || key == ImGuiKey_RightShift ||
                    key == ImGuiKey_LeftAlt || key == ImGuiKey_RightAlt ||
                    key == ImGuiKey_LeftSuper || key == ImGuiKey_RightSuper);

                if (ImGui::IsKeyPressed(key) && !isModifier) {
                    if (key == ImGuiKey_Escape) {
                        g_ListeningForRebind = nullptr;
                    }
                    else {
                        g_ListeningForRebind->Key = key;
                        g_ListeningForRebind->Ctrl = io.KeyCtrl;
                        g_ListeningForRebind->Shift = io.KeyShift;
                        g_ListeningForRebind->Alt = io.KeyAlt;
                        g_ListeningForRebind = nullptr;
                    }
                    break;
                }
            }
        }

        ImGui::EndChild();
        ImGui::PopStyleColor(2);

        ImGui::Separator();
        ImGui::Dummy(ImVec2(0, 6));

        float closeBtnWidth = 140.0f;
        ImGui::SetCursorPosX((winSize.x - closeBtnWidth) * 0.5f);

        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.85f, 0.68f, 0.25f, 0.85f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.95f, 0.78f, 0.35f, 1.00f));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.70f, 0.55f, 0.18f, 1.00f));
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.05f, 0.05f, 0.05f, 1.0f));
        if (ImGui::Button("Close", ImVec2(closeBtnWidth, 26.0f))) {
            g_ListeningForRebind = nullptr;
            ImGui::CloseCurrentPopup();
        }
        ImGui::PopStyleColor(4);
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(3);

    if (g_TriggerScalingPopup) {
        ImGui::OpenPopup("ScalingConfig");
        g_TriggerScalingPopup = false;
    }

    ImGui::PushStyleColor(ImGuiCol_ModalWindowDimBg, ImVec4(0.0f, 0.0f, 0.0f, 0.75f));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.07f, 0.08f, 0.11f, 0.98f));
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.85f, 0.70f, 0.30f, 0.35f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 10.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(20.0f, 18.0f));

    ImGui::SetNextWindowSize(ImVec2(480, 250), ImGuiCond_Appearing);
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));

    if (ImGui::BeginPopupModal("ScalingConfig", NULL, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoTitleBar)) {
        ImVec2 winSize = ImGui::GetWindowSize();
        DrawGoldModalHeader("Interface Scaling");

        ImGui::AlignTextToFramePadding();
        ImGui::Text("Global Scale");
        ImGui::SameLine(150);

        ImGui::SetNextItemWidth(180);
        if (ImGui::SliderFloat("##UIScaleSlider", &g_UIScale, 0.5f, 1.5f, "%.1f")) {
            UpdateUIScale(g_UIScale);
        }

        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("Adjusts font size and UI padding. Default is 1.00.");
        }

        ImGui::Dummy(ImVec2(0, 10));
        ImGui::Separator();
        ImGui::Dummy(ImVec2(0, 8));

        float closeBtnWidth = 140.0f;
        ImGui::SetCursorPosX((winSize.x - closeBtnWidth) * 0.5f);

        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.85f, 0.68f, 0.25f, 0.85f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.95f, 0.78f, 0.35f, 1.00f));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.70f, 0.55f, 0.18f, 1.00f));
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.05f, 0.05f, 0.05f, 1.0f));
        if (ImGui::Button("Close", ImVec2(closeBtnWidth, 26.0f))) {
            ImGui::CloseCurrentPopup();
        }
        ImGui::PopStyleColor(4);
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(3);

    if (g_CurrentMode == EAppMode::Banks) {
        DrawBankTab();
    }
    else if (g_CurrentMode == EAppMode::Defs) {
        DrawDefTab();
    }
    else if (g_CurrentMode == EAppMode::FSE) {
        DrawFSETab();
    }

    if (g_DefWorkspace.TriggerUnsavedPopup) {
        ImGui::OpenPopup("UnsavedChangesGlobal");
        g_DefWorkspace.TriggerUnsavedPopup = false;
    }

    ImGui::PushStyleColor(ImGuiCol_ModalWindowDimBg, ImVec4(0.0f, 0.0f, 0.0f, 0.75f));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.07f, 0.08f, 0.11f, 0.98f));
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.85f, 0.70f, 0.30f, 0.35f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 10.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(20.0f, 18.0f));

    ImGui::SetNextWindowSize(ImVec2(520, 240), ImGuiCond_Appearing);
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));

    if (ImGui::BeginPopupModal("UnsavedChangesGlobal", NULL, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoTitleBar)) {
        DrawGoldModalHeader("Unsaved Changes");

        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.85f, 0.88f, 0.95f, 0.95f));
        ImGui::TextWrapped("You have unsaved changes in your Definitions or Banks. What would you like to do?");
        ImGui::PopStyleColor();
        ImGui::Dummy(ImVec2(0, 8));

        static bool dontShowUnsaved = false;
        ImGui::Checkbox("Don't show this message again", &dontShowUnsaved);
        ImGui::Dummy(ImVec2(0, 10));

        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.85f, 0.68f, 0.25f, 0.85f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.95f, 0.78f, 0.35f, 1.00f));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.70f, 0.55f, 0.18f, 1.00f));
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.05f, 0.05f, 0.05f, 1.0f));
        if (ImGui::Button("Save & Continue", ImVec2(140, 0))) {
            if (g_DefWorkspace.ShowDefsMode) {
                if (!g_DefWorkspace.SelectedType.empty() && g_DefWorkspace.SelectedEntryIndex != -1)
                    SaveDefEntry(g_DefWorkspace.CategorizedDefs[g_DefWorkspace.SelectedType][g_DefWorkspace.SelectedEntryIndex]);
            }
            else {
                if (g_DefWorkspace.SelectedEnumIndex != -1)
                    SaveHeaderEntry(g_DefWorkspace.AllEnums[g_DefWorkspace.SelectedEnumIndex]);
            }
            for (auto& b : g_OpenBanks) {
                if (b.Type == EBankType::Audio && b.LugParserPtr && b.LugParserPtr->IsDirty) {
                    SaveAudioBank(&b);
                }
            }

            if (dontShowUnsaved) {
                g_AppConfig.ShowUnsavedChangesWarning = false;
                SaveConfig();
            }

            if (g_PendingRunFableLaunch) {
                g_PendingRunFableLaunch = false;
                ModManagerBackend::LaunchGame();
            }
            else if (g_DefWorkspace.PendingNav.Action == DefAction::ExitProgram) exit(0);
            ImGui::CloseCurrentPopup();
        }
        ImGui::PopStyleColor(4);

        ImGui::SameLine();

        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.45f, 0.20f, 0.18f, 0.90f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.62f, 0.28f, 0.24f, 1.00f));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.35f, 0.15f, 0.13f, 1.00f));
        if (ImGui::Button("Discard & Continue", ImVec2(140, 0))) {
            if (dontShowUnsaved) {
                g_AppConfig.ShowUnsavedChangesWarning = false;
                SaveConfig();
            }

            if (g_PendingRunFableLaunch) {
                g_PendingRunFableLaunch = false;
                ModManagerBackend::LaunchGame();
            }
            else if (g_DefWorkspace.PendingNav.Action == DefAction::ExitProgram) exit(0);
            ImGui::CloseCurrentPopup();
        }
        ImGui::PopStyleColor(3);

        ImGui::SameLine();

        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.20f, 0.20f, 0.23f, 1.00f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.34f, 0.31f, 0.22f, 1.00f));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.42f, 0.36f, 0.20f, 1.00f));
        if (ImGui::Button("Cancel", ImVec2(80, 0))) {
            g_PendingRunFableLaunch = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::PopStyleColor(3);
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(3);

    if (g_CurrentAppState == EAppState::ModCreator) {
        DrawModPackageWindow();
    }
    ImGui::PopStyleColor(22);
    ImGui::PopStyleVar(7);
}