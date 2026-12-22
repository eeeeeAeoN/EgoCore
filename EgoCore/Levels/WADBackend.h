#pragma once
#include <string>
#include <vector>
#include <filesystem>
#include <fstream>
#include <thread>
#include <atomic>
#include <mutex>
#include <algorithm>
#include <functional>
#include <chrono>
#include <iomanip>
#include <sstream>
#include <unordered_set>
#include <cstring>
#include <windows.h>
#include <shellapi.h>
#include "ConfigBackend.h"
#include "FileDialogs.h"
#include "imgui.h"

namespace fs = std::filesystem;
extern ImFont* g_TitleFont;

namespace WADBackend {
    inline bool g_ShowWadPrompt = false;
    inline bool g_TriggerManualWadModal = false;
    inline std::atomic<bool> g_IsUnpacking{ false };
    inline std::atomic<bool> g_UnpackFinished{ false };
    inline bool g_IsManualUnpack = false;
    inline std::mutex g_UnpackStatusMutex;
    inline std::string g_UnpackStatus = "";
    inline std::string g_TargetGameRoot = "";
    inline std::function<void(const std::string&)> g_OnWadPromptCompleted = nullptr;

    inline void SetUnpackStatus(const std::string& status) {
        std::lock_guard<std::mutex> lock(g_UnpackStatusMutex);
        g_UnpackStatus = status;
    }

    inline std::string GetUnpackStatus() {
        std::lock_guard<std::mutex> lock(g_UnpackStatusMutex);
        return g_UnpackStatus;
    }

    inline bool RequiresUnpack(const std::string& gameRoot) {
        fs::path levelsDir = fs::path(gameRoot) / "Data" / "Levels";
        fs::path finalAlbionDir = levelsDir / "FinalAlbion";
        fs::path wadPath = levelsDir / "FinalAlbion.wad";

        return !fs::exists(finalAlbionDir) && fs::exists(wadPath);
    }

    inline bool TriggerPrompt(const std::string& gameRoot) {
        if (!g_AppConfig.DisableWadPrompt && RequiresUnpack(gameRoot)) {
            g_TargetGameRoot = gameRoot;
            g_ShowWadPrompt = true;
            g_IsManualUnpack = false;
            return true;
        }
        return false;
    }

    inline void PatchUserstIni(const std::string& gameRoot) {
        fs::path iniPath = fs::path(gameRoot) / "userst.ini";
        if (!fs::exists(iniPath)) return;

        std::string iniContent;
        bool foundWad = false;
        bool foundWorld = false;

        std::ifstream iniIn(iniPath);
        if (iniIn.is_open()) {
            std::string line;
            while (std::getline(iniIn, line)) {
                line.erase(std::remove(line.begin(), line.end(), '\r'), line.end());
                if (line.find("UseLevelWAD") != std::string::npos) {
                    foundWad = true;
                    iniContent += "UseLevelWAD FALSE;\n";
                }
                else if (line.find("UseCompiledWorldFiles") != std::string::npos) {
                    foundWorld = true;
                    iniContent += "UseCompiledWorldFiles FALSE;\n";
                }
                else {
                    iniContent += line + "\n";
                }
            }
            iniIn.close();
        }

        if (!foundWad) iniContent += "UseLevelWAD FALSE;\n";
        if (!foundWorld) iniContent += "UseCompiledWorldFiles FALSE;\n";

        std::ofstream iniOut(iniPath);
        if (iniOut.is_open()) iniOut << iniContent;
    }

    inline void UnpackRoutine(std::string wadPathStr, bool isSystemSetup, std::string gameRoot) {
        fs::path wadPath = wadPathStr;
        fs::path outBaseDir = wadPath.parent_path();

        std::ifstream file(wadPath, std::ios::binary);
        if (!file.is_open()) {
            SetUnpackStatus("Failed to open WAD!");
            g_IsUnpacking = false;
            g_UnpackFinished = true;
            return;
        }

        file.seekg(20, std::ios::beg);
        uint32_t entryCount = 0;
        file.read((char*)&entryCount, 4);

        file.seekg(28, std::ios::beg);
        uint32_t footOff = 0;
        file.read((char*)&footOff, 4);

        file.seekg(footOff, std::ios::beg);

        uint32_t statsCount = 0;
        file.read((char*)&statsCount, 4);
        file.seekg(statsCount * 8, std::ios::cur);

        for (uint32_t i = 0; i < entryCount; i++) {
            uint32_t magicE, id, type, eSize, eOffset, crc;
            file.read((char*)&magicE, 4);

            if (magicE != 42) {
                SetUnpackStatus("Warning: Alignment lost at entry " + std::to_string(i));
                break;
            }

            file.read((char*)&id, 4);
            file.read((char*)&type, 4);
            file.read((char*)&eSize, 4);
            file.read((char*)&eOffset, 4);
            file.read((char*)&crc, 4);

            uint32_t nameLen = 0;
            file.read((char*)&nameLen, 4);
            std::string name;
            if (nameLen > 0) {
                name.resize(nameLen);
                file.read(&name[0], nameLen);
                name.erase(std::find(name.begin(), name.end(), '\0'), name.end());
            }

            uint32_t timestamp, depCount;
            file.read((char*)&timestamp, 4);
            file.read((char*)&depCount, 4);
            for (uint32_t d = 0; d < depCount; d++) {
                uint32_t dLen = 0;
                file.read((char*)&dLen, 4);
                if (dLen > 0) file.seekg(dLen, std::ios::cur);
            }

            uint32_t infoSize = 0;
            file.read((char*)&infoSize, 4);
            if (infoSize > 0) file.seekg(infoSize, std::ios::cur);

            if (eSize > 0 && !name.empty()) {
                SetUnpackStatus("Extracting: " + name);

                std::string cleanName = name;
                std::replace(cleanName.begin(), cleanName.end(), '/', '\\');

                size_t dlPos = cleanName.find("Data\\Levels\\");
                if (dlPos != std::string::npos) cleanName = cleanName.substr(dlPos + 12);

                fs::path outPath = outBaseDir / cleanName;
                fs::create_directories(outPath.parent_path());

                size_t tempPos = file.tellg();

                std::vector<uint8_t> buffer(eSize);
                file.seekg(eOffset, std::ios::beg);
                file.read((char*)buffer.data(), eSize);

                std::ofstream outFile(outPath, std::ios::binary);
                if (outFile.is_open()) {
                    outFile.write((char*)buffer.data(), eSize);
                }

                file.seekg(tempPos, std::ios::beg);
            }
        }

        file.close();

        if (isSystemSetup) {
            SetUnpackStatus("Cleaning up WAD and patching userst.ini...");
            std::error_code ec;
            fs::remove(wadPath, ec);

            PatchUserstIni(gameRoot);
        }

        g_IsUnpacking = false;
        g_UnpackFinished = true;
    }

    inline void StartSystemUnpack(const std::string& gameRoot) {
        g_IsUnpacking = true;
        g_UnpackFinished = false;
        SetUnpackStatus("Reading Table of Contents...");
        fs::path wadPath = fs::path(gameRoot) / "Data" / "Levels" / "FinalAlbion.wad";
        std::thread(UnpackRoutine, wadPath.string(), true, gameRoot).detach();
    }

    inline void StartManualUnpack(const std::string& wadPath) {
        g_IsManualUnpack = true;
        g_IsUnpacking = true;
        g_UnpackFinished = false;
        SetUnpackStatus("Reading Table of Contents...");
        g_TriggerManualWadModal = true;
        std::thread(UnpackRoutine, wadPath, false, "").detach();
    }

    inline void DrawWADModal() {
        if (g_ShowWadPrompt || g_TriggerManualWadModal) {
            ImGui::OpenPopup("Decompile WAD");
            g_ShowWadPrompt = false;
            g_TriggerManualWadModal = false;
        }

        // Modal Styling (Matches EgoCore Suite Theme)
        ImGui::PushStyleColor(ImGuiCol_ModalWindowDimBg, ImVec4(0.0f, 0.0f, 0.0f, 0.75f));
        ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.07f, 0.08f, 0.11f, 0.96f));
        ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.85f, 0.70f, 0.30f, 0.35f));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 10.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(20.0f, 18.0f));

        ImGui::SetNextWindowSize(ImVec2(540, 270), ImGuiCond_Appearing);
        ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));

        if (ImGui::BeginPopupModal("Decompile WAD", NULL, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoTitleBar)) {
            ImDrawList* drawList = ImGui::GetWindowDrawList();
            ImVec2 winPos = ImGui::GetWindowPos();
            ImVec2 winSize = ImGui::GetWindowSize();
            ImVec2 winMax = ImVec2(winPos.x + winSize.x, winPos.y + winSize.y);

            // 1. Outer Gold Glow Aura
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

            // 2. Arcane Header Gradient Banner
            ImVec2 headerMin = winPos;
            ImVec2 headerMax = ImVec2(winMax.x, winPos.y + 58.0f);
            drawList->AddRectFilledMultiColor(
                headerMin, headerMax,
                IM_COL32(242, 193, 78, 30),  // Top-Left Gold
                IM_COL32(110, 140, 175, 15), // Top-Right Slate Blue
                IM_COL32(0, 0, 0, 0),        // Bottom-Right Clear
                IM_COL32(0, 0, 0, 0)         // Bottom-Left Clear
            );

            // Custom Header Title
            if (g_TitleFont) ImGui::PushFont(g_TitleFont);
            ImGui::TextColored(ImVec4(0.95f, 0.82f, 0.45f, 1.0f), "Decompile WAD Archive");
            if (g_TitleFont) ImGui::PopFont();

            ImGui::Dummy(ImVec2(0, 4));

            // Separator Line with Gold Fade
            drawList->AddLine(
                ImVec2(winPos.x + 20.0f, ImGui::GetCursorScreenPos().y),
                ImVec2(winMax.x - 20.0f, ImGui::GetCursorScreenPos().y),
                IM_COL32(242, 193, 78, 110), 1.2f
            );
            ImGui::Dummy(ImVec2(0, 12));

            // --- STATE 1: DECOMPILE PROMPT ---
            if (!g_IsUnpacking && !g_UnpackFinished && !g_IsManualUnpack) {
                ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.85f, 0.88f, 0.95f, 0.95f));
                ImGui::TextWrapped("The FinalAlbion level folder is missing from your game installation.");
                ImGui::TextWrapped("EgoCore needs to decompile 'FinalAlbion.wad' into raw .lev and .tng components.");
                ImGui::Dummy(ImVec2(0, 2));
                ImGui::TextColored(ImVec4(0.95f, 0.82f, 0.45f, 1.0f), "This will delete the redundant WAD file and automatically patch userst.ini.");
                ImGui::PopStyleColor();

                ImGui::Dummy(ImVec2(0, 8));

                static bool dontAskAgain = false;
                ImGui::PushStyleColor(ImGuiCol_CheckMark, ImVec4(0.95f, 0.78f, 0.35f, 1.00f));
                ImGui::Checkbox("Don't ask me again", &dontAskAgain);
                ImGui::PopStyleColor();

                ImGui::Dummy(ImVec2(0, 12));

                // Upgraded Primary Action Button (Gold)
                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.85f, 0.68f, 0.25f, 0.85f));
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.95f, 0.78f, 0.35f, 1.00f));
                ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.70f, 0.55f, 0.18f, 1.00f));
                ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.05f, 0.05f, 0.05f, 1.0f));
                ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 6.0f);

                if (ImGui::Button("Decompile Now", ImVec2(140, 28))) {
                    if (dontAskAgain) {
                        g_AppConfig.DisableWadPrompt = true;
                        SaveConfig();
                    }
                    StartSystemUnpack(g_TargetGameRoot);
                }
                ImGui::PopStyleVar();
                ImGui::PopStyleColor(4);

                ImGui::SameLine(0, 12.0f);

                // Upgraded Secondary Action Button (Slate Dark)
                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.16f, 0.18f, 0.24f, 0.90f));
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.28f, 0.32f, 0.42f, 1.00f));
                ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.12f, 0.14f, 0.18f, 1.00f));
                ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.85f, 0.88f, 0.95f, 1.0f));
                ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 6.0f);

                if (ImGui::Button("Skip", ImVec2(100, 28))) {
                    if (dontAskAgain) {
                        g_AppConfig.DisableWadPrompt = true;
                        SaveConfig();
                    }
                    bool isManual = g_IsManualUnpack;
                    std::string targetRoot = g_TargetGameRoot;
                    ImGui::CloseCurrentPopup();
                    if (!isManual && g_OnWadPromptCompleted) {
                        g_OnWadPromptCompleted(targetRoot);
                    }
                }
                ImGui::PopStyleVar();
                ImGui::PopStyleColor(4);
            }
            // --- STATE 2: IN PROGRESS ---
            else if (g_IsUnpacking) {
                ImGui::TextColored(ImVec4(0.95f, 0.82f, 0.45f, 1.0f), "Decompiling WAD Archive...");
                ImGui::Dummy(ImVec2(0, 4));
                ImGui::TextColored(ImVec4(0.35f, 0.90f, 0.50f, 1.0f), "%s", GetUnpackStatus().c_str());
                ImGui::Dummy(ImVec2(0, 10));

                static int dots = 0;
                if (ImGui::GetFrameCount() % 20 == 0) dots = (dots + 1) % 4;
                std::string spinner = "Extracting levels";
                for (int i = 0; i < dots; i++) spinner += ".";
                ImGui::TextDisabled("%s", spinner.c_str());
            }
            // --- STATE 3: COMPLETE ---
            else if (g_UnpackFinished) {
                ImGui::TextColored(ImVec4(0.35f, 0.90f, 0.50f, 1.0f), "Decompilation Complete!");
                ImGui::Dummy(ImVec2(0, 4));

                ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.85f, 0.88f, 0.95f, 0.95f));
                if (!g_IsManualUnpack) {
                    ImGui::TextWrapped("Original WAD removed and userst.ini successfully patched.");
                }
                else {
                    ImGui::TextWrapped("Files extracted successfully to the WAD's target directory.");
                }
                ImGui::PopStyleColor();

                ImGui::Dummy(ImVec2(0, 16));

                float closeBtnWidth = 120.0f;
                ImGui::SetCursorPosX((winSize.x - closeBtnWidth) * 0.5f);

                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.85f, 0.68f, 0.25f, 0.85f));
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.95f, 0.78f, 0.35f, 1.00f));
                ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.70f, 0.55f, 0.18f, 1.00f));
                ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.05f, 0.05f, 0.05f, 1.0f));
                ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 6.0f);

                if (ImGui::Button("OK", ImVec2(closeBtnWidth, 28))) {
                    g_UnpackFinished = false;
                    bool isManual = g_IsManualUnpack;
                    std::string targetRoot = g_TargetGameRoot;
                    ImGui::CloseCurrentPopup();
                    if (!isManual && g_OnWadPromptCompleted) {
                        g_OnWadPromptCompleted(targetRoot);
                    }
                }
                ImGui::PopStyleVar();
                ImGui::PopStyleColor(4);
            }

            ImGui::EndPopup();
        }
        ImGui::PopStyleVar(2);
        ImGui::PopStyleColor(3);
    }

    // =========================================================================
    // COMPILE WAD (1:1 Retail Fable CWADBank / CWorldMap::CreateWorldLevelWad)
    // =========================================================================
    struct FableDateAndTime {
        int32_t  Year = 0;
        uint32_t Month = 0;
        uint32_t Day = 0;
        uint32_t Hour = 0;
        uint32_t Minute = 0;
        uint32_t Second = 0;
        uint32_t Millisecond = 0;
    };
    struct FableFileInfo {
        FableDateAndTime CreationTime;
        FableDateAndTime LastAccessTime;
        FableDateAndTime LastWriteTime;
        uint8_t ReadOnly = 0;
        uint8_t Pad[3] = { 0, 0, 0 };
    };
    static_assert(sizeof(FableFileInfo) == 88, "Fable CFileInformation must be exactly 88 bytes");

    inline bool g_TriggerCompileWadModal = false;
    inline std::atomic<bool> g_IsCompilingWad{ false };
    inline std::atomic<bool> g_CompileWadFinished{ false };
    inline std::atomic<bool> g_CompileWadCancelRequested{ false };
    inline bool g_CompileWadSuccess = false;
    inline std::mutex g_CompileWadMutex;
    inline float g_CompileWadProgress = 0.0f;
    inline std::string g_CompileWadStatus = "";
    inline std::string g_CompileWadError = "";
    inline std::string g_CompileWadOutputPath = "";
    inline int g_CompileWadPackedFiles = 0;
    inline int g_CompileWadMissingFiles = 0;
    inline uint64_t g_CompileWadOutputSize = 0;
    inline double g_CompileWadDurationSec = 0.0;
    inline std::string g_CompileWadGameRoot = "";
    inline char g_CompileWldBuf[512] = "";
    inline char g_CompileOutBuf[512] = "";
    inline bool g_CompileEnableUseLevelWad = false;
    inline std::vector<std::string> g_CompileDetectedWlds;
    inline int g_CompileSelectedWld = -1;

    inline void SetCompileStatus(float progress, const std::string& status) {
        std::lock_guard<std::mutex> lock(g_CompileWadMutex);
        g_CompileWadProgress = progress;
        g_CompileWadStatus = status;
    }

    inline void GetCompileStatus(float& outProg, std::string& outStatus) {
        std::lock_guard<std::mutex> lock(g_CompileWadMutex);
        outProg = g_CompileWadProgress;
        outStatus = g_CompileWadStatus;
    }

    inline FableDateAndTime FileTimeToFableDate(const FILETIME& ft) {
        FableDateAndTime dt{};
        SYSTEMTIME st{};
        if (FileTimeToSystemTime(&ft, &st)) {
            dt.Year = static_cast<int32_t>(st.wYear);
            dt.Month = st.wMonth;
            dt.Day = st.wDay;
            dt.Hour = st.wHour;
            dt.Minute = st.wMinute;
            dt.Second = st.wSecond;
            dt.Millisecond = st.wMilliseconds;
        }
        return dt;
    }

    inline FableFileInfo ReadFableFileInfo(const fs::path& filePath) {
        FableFileInfo info{};
        WIN32_FILE_ATTRIBUTE_DATA fad{};
        if (GetFileAttributesExW(filePath.wstring().c_str(), GetFileExInfoStandard, &fad)) {
            info.CreationTime = FileTimeToFableDate(fad.ftCreationTime);
            info.LastAccessTime = FileTimeToFableDate(fad.ftLastAccessTime);
            info.LastWriteTime = FileTimeToFableDate(fad.ftLastWriteTime);
            info.ReadOnly = (fad.dwFileAttributes & FILE_ATTRIBUTE_READONLY) ? 1 : 0;
        }
        return info;
    }

    inline void PatchUserstIniSetWad(const std::string& gameRoot, bool useWad) {
        if (gameRoot.empty()) return;
        fs::path iniPath = fs::path(gameRoot) / "userst.ini";
        if (!fs::exists(iniPath)) return;

        std::string iniContent;
        bool foundWad = false;
        std::ifstream iniIn(iniPath);
        if (iniIn.is_open()) {
            std::string line;
            while (std::getline(iniIn, line)) {
                line.erase(std::remove(line.begin(), line.end(), '\r'), line.end());
                if (line.find("UseLevelWAD") != std::string::npos) {
                    foundWad = true;
                    iniContent += std::string("UseLevelWAD ") + (useWad ? "TRUE;\n" : "FALSE;\n");
                }
                else {
                    iniContent += line + "\n";
                }
            }
            iniIn.close();
        }
        if (!foundWad) iniContent += std::string("UseLevelWAD ") + (useWad ? "TRUE;\n" : "FALSE;\n");
        std::ofstream iniOut(iniPath);
        if (iniOut.is_open()) iniOut << iniContent;
    }

    inline void UpdateDefaultWadOutputFromWld() {
        fs::path wldP(g_CompileWldBuf);
        if (wldP.empty()) return;
        fs::path outP = wldP;
        outP.replace_extension(".wad");
        strncpy_s(g_CompileOutBuf, outP.string().c_str(), sizeof(g_CompileOutBuf) - 1);
    }

    inline void ScanCompileWorlds() {
        g_CompileDetectedWlds.clear();
        g_CompileSelectedWld = -1;
        std::string root = g_CompileWadGameRoot.empty() ? g_AppConfig.GameRootPath : g_CompileWadGameRoot;
        if (root.empty()) return;

        fs::path levelsDir = fs::path(root) / "Data" / "Levels";
        if (fs::exists(levelsDir) && fs::is_directory(levelsDir)) {
            std::error_code ec;
            for (const auto& entry : fs::directory_iterator(levelsDir, ec)) {
                if (entry.is_regular_file()) {
                    std::string ext = entry.path().extension().string();
                    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return (char)std::tolower(c); });
                    if (ext == ".wld") {
                        g_CompileDetectedWlds.push_back(entry.path().string());
                    }
                }
            }
        }
        std::sort(g_CompileDetectedWlds.begin(), g_CompileDetectedWlds.end());

        std::string curLow = g_CompileWldBuf;
        std::transform(curLow.begin(), curLow.end(), curLow.begin(), [](unsigned char c) { return (char)std::tolower(c); });
        for (int i = 0; i < (int)g_CompileDetectedWlds.size(); ++i) {
            std::string pLow = g_CompileDetectedWlds[i];
            std::transform(pLow.begin(), pLow.end(), pLow.begin(), [](unsigned char c) { return (char)std::tolower(c); });
            if (pLow == curLow) {
                g_CompileSelectedWld = i;
                break;
            }
        }
        if (g_CompileSelectedWld == -1 && !g_CompileDetectedWlds.empty()) {
            for (int i = 0; i < (int)g_CompileDetectedWlds.size(); ++i) {
                std::string fn = fs::path(g_CompileDetectedWlds[i]).filename().string();
                std::transform(fn.begin(), fn.end(), fn.begin(), [](unsigned char c) { return (char)std::tolower(c); });
                if (fn == "finalalbion.wld") {
                    g_CompileSelectedWld = i;
                    break;
                }
            }
            if (g_CompileSelectedWld == -1) g_CompileSelectedWld = 0;
            if (g_CompileWldBuf[0] == '\0') {
                strncpy_s(g_CompileWldBuf, g_CompileDetectedWlds[g_CompileSelectedWld].c_str(), sizeof(g_CompileWldBuf) - 1);
                UpdateDefaultWadOutputFromWld();
            }
        }
    }

    inline void OpenCompileWadModal(const std::string& gameRoot, const std::string& preferredWldPath = "") {
        g_CompileWadGameRoot = gameRoot.empty() ? g_AppConfig.GameRootPath : gameRoot;
        g_CompileWldBuf[0] = '\0';
        g_CompileOutBuf[0] = '\0';
        if (!preferredWldPath.empty()) {
            strncpy_s(g_CompileWldBuf, preferredWldPath.c_str(), sizeof(g_CompileWldBuf) - 1);
            UpdateDefaultWadOutputFromWld();
        }
        ScanCompileWorlds();
        if (g_CompileOutBuf[0] == '\0' && g_CompileWldBuf[0] != '\0') {
            UpdateDefaultWadOutputFromWld();
        }
        g_CompileEnableUseLevelWad = false;
        g_CompileWadFinished = false;
        g_IsCompilingWad = false;
        g_CompileWadCancelRequested = false;
        g_CompileWadError.clear();
        g_TriggerCompileWadModal = true;
    }

    inline void CompileWadRoutine(std::string wldPathStr, std::string outWadPathStr, std::string gameRoot, bool enableUseLevelWad) {
        auto tStart = std::chrono::steady_clock::now();
        auto fail = [&](const std::string& msg) {
            g_CompileWadError = msg;
            g_CompileWadSuccess = false;
            g_IsCompilingWad = false;
            g_CompileWadFinished = true;
        };

        fs::path wldPath(wldPathStr);
        if (wldPath.empty() || !fs::exists(wldPath)) {
            fail("World file (.wld) does not exist: " + wldPathStr);
            return;
        }

        fs::path outWadPath = outWadPathStr.empty() ? wldPath.parent_path() / (wldPath.stem().string() + ".wad") : fs::path(outWadPathStr);
        fs::path levelsBaseDir = wldPath.parent_path();

        SetCompileStatus(0.02f, "Parsing world file: " + wldPath.filename().string());

        // Parse .wld identically to CWorldMap::GetLevelFilesFromWorldFile (world_map.cpp:3431)
        std::ifstream wldIn(wldPath);
        if (!wldIn.is_open()) {
            fail("Failed to open world file: " + wldPath.string());
            return;
        }

        std::vector<std::string> mapLevelNames;
        int curMapId = 0;
        std::string curLevelName;
        std::string line;
        while (std::getline(wldIn, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            // Trim leading whitespace
            size_t first = line.find_first_not_of(" \t");
            if (first == std::string::npos) continue;
            std::string trimmed = line.substr(first);

            if (trimmed.rfind("NewMap", 0) == 0 && (trimmed.size() == 6 || std::isspace((unsigned char)trimmed[6]))) {
                curMapId = 0;
                curLevelName.clear();
                try {
                    curMapId = std::stoi(trimmed.substr(6));
                } catch (...) { curMapId = 0; }
            }
            else if (trimmed.rfind("LevelName", 0) == 0) {
                size_t q0 = trimmed.find('"');
                size_t q1 = (q0 != std::string::npos) ? trimmed.find('"', q0 + 1) : std::string::npos;
                if (q0 != std::string::npos && q1 != std::string::npos && q1 > q0 + 1) {
                    curLevelName = trimmed.substr(q0 + 1, q1 - q0 - 1);
                }
            }
            else if (trimmed.rfind("EndMap", 0) == 0) {
                if (curMapId > 0 && !curLevelName.empty()) {
                    if ((int)mapLevelNames.size() <= curMapId) mapLevelNames.resize(curMapId + 1);
                    mapLevelNames[curMapId] = curLevelName;
                }
                curMapId = 0;
                curLevelName.clear();
            }
        }
        wldIn.close();

        struct WadPackItem {
            std::string symbol; // e.g. "Data\\Levels\\FinalAlbion\\LookoutPoint.lev"
            fs::path diskPath;
            uint32_t dataSize = 0;
            uint32_t dataOffset = 0;
            FableFileInfo fileInfo{};
        };

        std::vector<WadPackItem> items;
        std::unordered_set<std::string> seenLower;
        int missingCount = 0;

        auto enqueueFile = [&](const std::string& relPath) {
            std::string normRel = relPath;
            std::replace(normRel.begin(), normRel.end(), '/', '\\');
            while (!normRel.empty() && normRel.front() == '\\') normRel.erase(normRel.begin());

            std::string lowerRel = normRel;
            std::transform(lowerRel.begin(), lowerRel.end(), lowerRel.begin(), [](unsigned char c) { return (char)std::tolower(c); });

            std::string symbol;
            fs::path diskPath;
            if (lowerRel.rfind("data\\levels\\", 0) == 0) {
                symbol = normRel;
                std::string subRel = normRel.substr(12);
                diskPath = levelsBaseDir / subRel;
            }
            else {
                symbol = "Data\\Levels\\" + normRel;
                diskPath = levelsBaseDir / normRel;
            }

            std::string symLower = symbol;
            std::transform(symLower.begin(), symLower.end(), symLower.begin(), [](unsigned char c) { return (char)std::tolower(c); });
            if (!seenLower.insert(symLower).second) return;

            if (!fs::exists(diskPath) || !fs::is_regular_file(diskPath)) {
                missingCount++;
                return;
            }

            WadPackItem it;
            it.symbol = symbol;
            it.diskPath = diskPath;
            items.push_back(std::move(it));
        };

        for (size_t id = 1; id < mapLevelNames.size(); ++id) {
            if (mapLevelNames[id].empty()) continue;
            const std::string& levRel = mapLevelNames[id];
            enqueueFile(levRel);

            // Companion .tng (matches CWorldMap::GetThingFilenameFromLevelFilename)
            fs::path tngRelPath(levRel);
            tngRelPath.replace_extension(".tng");
            enqueueFile(tngRelPath.string());
        }

        if (items.empty()) {
            fail("No existing .lev or .tng files referenced by '" + wldPath.filename().string() + "' were found in " + levelsBaseDir.string());
            return;
        }

        // Write to temporary file first so an error or cancellation never corrupts an existing WAD
        fs::path tmpPath = outWadPath;
        tmpPath += ".tmp";
        std::error_code ec;
        if (outWadPath.has_parent_path()) fs::create_directories(outWadPath.parent_path(), ec);

        std::ofstream out(tmpPath, std::ios::binary | std::ios::trunc);
        if (!out.is_open()) {
            fail("Failed to create output WAD file: " + outWadPath.string());
            return;
        }

        constexpr uint32_t kAlignment = 2048; // CAFile::GetSafeSectorSize()
        constexpr uint32_t kBankFormatVersion = 115;
        constexpr uint32_t kWadDataVersion = 2; // CWADBank::GetDataFormatVersion()
        auto alignUp = [](uint32_t v) -> uint32_t {
            return (v + (kAlignment - 1)) & ~(kAlignment - 1);
        };
        std::vector<char> zeroPad(kAlignment, 0);

        // 1. Write 32-byte BBBB header + padding to 2048 bytes
        uint32_t placeholderZero = 0;
        uint32_t isValid = 1;
        uint32_t alignment = kAlignment;
        uint32_t entryCount = static_cast<uint32_t>(items.size());
        out.write("BBBB", 4);
        out.write(reinterpret_cast<const char*>(&kBankFormatVersion), 4);
        out.write(reinterpret_cast<const char*>(&kWadDataVersion), 4);
        out.write(reinterpret_cast<const char*>(&isValid), 4);
        out.write(reinterpret_cast<const char*>(&alignment), 4);
        out.write(reinterpret_cast<const char*>(&entryCount), 4); // max_index (1..N)
        out.write(reinterpret_cast<const char*>(&entryCount), 4); // entry_count
        out.write(reinterpret_cast<const char*>(&placeholderZero), 4); // info_offset patched later
        out.write(zeroPad.data(), kAlignment - 32);

        uint64_t currentOffset = kAlignment;
        std::vector<char> copyBuf(65536);

        // 2. Write each entry's raw data aligned to 2048 bytes
        for (size_t i = 0; i < items.size(); ++i) {
            if (g_CompileWadCancelRequested.load()) {
                out.close();
                fs::remove(tmpPath, ec);
                fail("WAD compilation cancelled by user.");
                return;
            }

            auto& it = items[i];
            float prog = 0.05f + 0.85f * (static_cast<float>(i) / static_cast<float>(items.size()));
            SetCompileStatus(prog, "Packing (" + std::to_string(i + 1) + "/" + std::to_string(items.size()) + "): " + it.symbol);

            std::ifstream in(it.diskPath, std::ios::binary | std::ios::ate);
            if (!in.is_open()) {
                out.close();
                fs::remove(tmpPath, ec);
                fail("Failed to read file: " + it.diskPath.string());
                return;
            }
            std::streamoff fSize = in.tellg();
            in.seekg(0, std::ios::beg);

            if (currentOffset + static_cast<uint64_t>(fSize) > 0xFFFFFFFFull) {
                in.close();
                out.close();
                fs::remove(tmpPath, ec);
                fail("WAD archive exceeded 4GB 32-bit offset limit.");
                return;
            }

            it.dataOffset = static_cast<uint32_t>(currentOffset);
            it.dataSize = static_cast<uint32_t>(fSize);
            it.fileInfo = ReadFableFileInfo(it.diskPath);

            uint32_t remaining = it.dataSize;
            while (remaining > 0) {
                uint32_t chunk = (remaining < copyBuf.size()) ? remaining : static_cast<uint32_t>(copyBuf.size());
                in.read(copyBuf.data(), chunk);
                out.write(copyBuf.data(), chunk);
                remaining -= chunk;
            }
            in.close();

            uint32_t alignedSize = alignUp(it.dataSize);
            uint32_t padBytes = alignedSize - it.dataSize;
            if (padBytes > 0) {
                out.write(zeroPad.data(), padBytes);
            }
            currentOffset += alignedSize;
        }

        if (!out.good()) {
            out.close();
            fs::remove(tmpPath, ec);
            fail("Disk write error while writing WAD data blocks.");
            return;
        }

        // 3. Write footer (CBankFile::InternalWriteEntryList) at 2048-aligned info_offset
        SetCompileStatus(0.93f, "Writing WAD Table of Contents...");
        uint32_t infoOffset = static_cast<uint32_t>(currentOffset);

        uint32_t datatypeCountSize = entryCount > 0 ? 1u : 0u;
        out.write(reinterpret_cast<const char*>(&datatypeCountSize), 4);
        if (entryCount > 0) {
            uint32_t dt = 0;
            out.write(reinterpret_cast<const char*>(&dt), 4);
            out.write(reinterpret_cast<const char*>(&entryCount), 4);
        }

        const uint32_t kEntryMagic = 42;
        const uint32_t kZero = 0;
        const uint32_t kFileCount = 1;
        const uint32_t kInfoSize = sizeof(FableFileInfo); // 88

        for (size_t i = 0; i < items.size(); ++i) {
            const auto& it = items[i];
            uint32_t id = static_cast<uint32_t>(i + 1); // 1-based CBankFile index
            uint32_t symLen = static_cast<uint32_t>(it.symbol.size());

            out.write(reinterpret_cast<const char*>(&kEntryMagic), 4);
            out.write(reinterpret_cast<const char*>(&id), 4);
            out.write(reinterpret_cast<const char*>(&kZero), 4); // dataType = 0
            out.write(reinterpret_cast<const char*>(&it.dataSize), 4);
            out.write(reinterpret_cast<const char*>(&it.dataOffset), 4);
            out.write(reinterpret_cast<const char*>(&kZero), 4); // stateBlockCRC = 0
            out.write(reinterpret_cast<const char*>(&symLen), 4);
            if (symLen > 0) out.write(it.symbol.data(), symLen);
            out.write(reinterpret_cast<const char*>(&kZero), 4); // checksum = 0
            out.write(reinterpret_cast<const char*>(&kFileCount), 4); // 1 empty dependency string
            out.write(reinterpret_cast<const char*>(&kZero), 4); // filename[0].len = 0
            out.write(reinterpret_cast<const char*>(&kInfoSize), 4); // 88
            out.write(reinterpret_cast<const char*>(&it.fileInfo), kInfoSize);
        }

        // 4. Patch header info_offset at byte 28
        out.seekp(28, std::ios::beg);
        out.write(reinterpret_cast<const char*>(&infoOffset), 4);
        out.flush();

        if (!out.good()) {
            out.close();
            fs::remove(tmpPath, ec);
            fail("Disk write error while finalizing WAD header/footer.");
            return;
        }
        out.close();

        // Replace target WAD atomically
        fs::remove(outWadPath, ec);
        ec.clear();
        fs::rename(tmpPath, outWadPath, ec);
        if (ec) {
            fs::remove(tmpPath, ec);
            fail("Failed to move compiled WAD into place: " + ec.message());
            return;
        }

        if (enableUseLevelWad && !gameRoot.empty()) {
            SetCompileStatus(0.98f, "Updating userst.ini (UseLevelWAD TRUE)...");
            PatchUserstIniSetWad(gameRoot, true);
        }

        auto tEnd = std::chrono::steady_clock::now();
        g_CompileWadDurationSec = std::chrono::duration<double>(tEnd - tStart).count();
        g_CompileWadOutputPath = outWadPath.string();
        g_CompileWadPackedFiles = static_cast<int>(items.size());
        g_CompileWadMissingFiles = missingCount;
        g_CompileWadOutputSize = fs::file_size(outWadPath, ec);
        SetCompileStatus(1.0f, "Done!");
        g_CompileWadSuccess = true;
        g_IsCompilingWad = false;
        g_CompileWadFinished = true;
    }

    inline void StartWadCompilation() {
        if (g_IsCompilingWad.load()) return;
        g_IsCompilingWad = true;
        g_CompileWadFinished = false;
        g_CompileWadSuccess = false;
        g_CompileWadCancelRequested = false;
        g_CompileWadError.clear();
        SetCompileStatus(0.0f, "Starting WAD compilation...");

        std::string wld = g_CompileWldBuf;
        std::string outWad = g_CompileOutBuf;
        std::string root = g_CompileWadGameRoot.empty() ? g_AppConfig.GameRootPath : g_CompileWadGameRoot;
        bool patchIni = g_CompileEnableUseLevelWad;
        std::thread(CompileWadRoutine, wld, outWad, root, patchIni).detach();
    }

    inline void DrawCompileWADModal() {
        if (g_TriggerCompileWadModal) {
            ImGui::OpenPopup("Compile WAD Archive");
            g_TriggerCompileWadModal = false;
        }

        ImGui::PushStyleColor(ImGuiCol_ModalWindowDimBg, ImVec4(0.0f, 0.0f, 0.0f, 0.75f));
        ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.07f, 0.08f, 0.11f, 0.98f));
        ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.85f, 0.70f, 0.30f, 0.35f));
        ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0.12f, 0.12f, 0.16f, 1.00f));
        ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, ImVec4(0.20f, 0.20f, 0.26f, 1.00f));
        ImGui::PushStyleColor(ImGuiCol_FrameBgActive, ImVec4(0.26f, 0.26f, 0.32f, 1.00f));
        ImGui::PushStyleColor(ImGuiCol_CheckMark, ImVec4(0.90f, 0.75f, 0.35f, 1.00f));
        ImGui::PushStyleColor(ImGuiCol_Header, ImVec4(0.20f, 0.20f, 0.26f, 1.00f));
        ImGui::PushStyleColor(ImGuiCol_HeaderHovered, ImVec4(0.32f, 0.28f, 0.20f, 1.00f));
        ImGui::PushStyleColor(ImGuiCol_HeaderActive, ImVec4(0.45f, 0.38f, 0.20f, 1.00f));
        ImGui::PushStyleColor(ImGuiCol_PopupBg, ImVec4(0.10f, 0.11f, 0.14f, 0.98f));

        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 10.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(22.0f, 18.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 6.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, 8.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.0f);

        ImVec2 modalSize = (!g_IsCompilingWad && !g_CompileWadFinished) ? ImVec2(640, 390) : ImVec2(580, 310);
        ImGui::SetNextWindowSize(modalSize, ImGuiCond_Always);
        ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));

        if (ImGui::BeginPopupModal("Compile WAD Archive", NULL, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoTitleBar)) {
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
            ImGui::TextColored(ImVec4(0.95f, 0.82f, 0.45f, 1.0f), "Compile WAD Archive");
            if (g_TitleFont) ImGui::PopFont();

            ImGui::Dummy(ImVec2(0, 4));
            drawList->AddLine(
                ImVec2(winPos.x + 22.0f, ImGui::GetCursorScreenPos().y),
                ImVec2(winMax.x - 22.0f, ImGui::GetCursorScreenPos().y),
                IM_COL32(242, 193, 78, 110), 1.2f
            );
            ImGui::Dummy(ImVec2(0, 12));

            // --- STATE 1: CONFIGURE ---
            if (!g_IsCompilingWad && !g_CompileWadFinished) {
                ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.85f, 0.88f, 0.95f, 0.95f));
                ImGui::TextWrapped("Packs all .lev and .tng files referenced by a .wld world into a retail-compatible 2048-byte aligned Fable .WAD archive.");
                ImGui::PopStyleColor();
                ImGui::Dummy(ImVec2(0, 10));

                if (!g_CompileDetectedWlds.empty()) {
                    ImGui::TextColored(ImVec4(0.75f, 0.78f, 0.86f, 1.0f), "Detected World:");
                    ImGui::SameLine(135.0f);
                    ImGui::SetNextItemWidth(-1.0f);
                    std::string preview = (g_CompileSelectedWld >= 0 && g_CompileSelectedWld < (int)g_CompileDetectedWlds.size())
                        ? fs::path(g_CompileDetectedWlds[g_CompileSelectedWld]).filename().string()
                        : "Choose world...";
                    if (ImGui::BeginCombo("##CompileWadWorldCombo", preview.c_str())) {
                        for (int i = 0; i < (int)g_CompileDetectedWlds.size(); ++i) {
                            std::string fn = fs::path(g_CompileDetectedWlds[i]).filename().string();
                            bool sel = (g_CompileSelectedWld == i);
                            if (ImGui::Selectable(fn.c_str(), sel)) {
                                g_CompileSelectedWld = i;
                                strncpy_s(g_CompileWldBuf, g_CompileDetectedWlds[i].c_str(), sizeof(g_CompileWldBuf) - 1);
                                UpdateDefaultWadOutputFromWld();
                            }
                            if (sel) ImGui::SetItemDefaultFocus();
                        }
                        ImGui::EndCombo();
                    }
                    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Select a .wld world discovered in Data\\Levels.");
                }

                const float browseW = 90.0f;
                ImGui::TextColored(ImVec4(0.75f, 0.78f, 0.86f, 1.0f), "World File:");
                ImGui::SameLine(135.0f);
                ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - browseW - ImGui::GetStyle().ItemSpacing.x);
                if (ImGui::InputText("##CompileWadWldPath", g_CompileWldBuf, sizeof(g_CompileWldBuf))) {
                    UpdateDefaultWadOutputFromWld();
                }
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("Path to the source .wld file whose maps will be packed into the WAD.");
                ImGui::SameLine();
                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.18f, 0.18f, 0.22f, 1.00f));
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.35f, 0.30f, 0.20f, 1.00f));
                ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.45f, 0.38f, 0.20f, 1.00f));
                ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.90f, 0.90f, 0.95f, 1.0f));
                if (ImGui::Button("Browse...##CW_Wld", ImVec2(browseW, 0))) {
                    std::string picked = OpenFileDialog("Fable World Files (*.wld)\0*.wld\0All Files (*.*)\0*.*\0");
                    if (!picked.empty()) {
                        strncpy_s(g_CompileWldBuf, picked.c_str(), sizeof(g_CompileWldBuf) - 1);
                        UpdateDefaultWadOutputFromWld();
                    }
                }
                ImGui::PopStyleColor(4);

                ImGui::TextColored(ImVec4(0.75f, 0.78f, 0.86f, 1.0f), "Output WAD:");
                ImGui::SameLine(135.0f);
                ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - browseW - ImGui::GetStyle().ItemSpacing.x);
                ImGui::InputText("##CompileWadOutPath", g_CompileOutBuf, sizeof(g_CompileOutBuf));
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("Destination .wad archive path (defaults next to the .wld file).");
                ImGui::SameLine();
                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.18f, 0.18f, 0.22f, 1.00f));
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.35f, 0.30f, 0.20f, 1.00f));
                ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.45f, 0.38f, 0.20f, 1.00f));
                ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.90f, 0.90f, 0.95f, 1.0f));
                if (ImGui::Button("Browse...##CW_Out", ImVec2(browseW, 0))) {
                    std::string picked = SaveFileDialog("Fable Level WAD (*.wad)\0*.wad\0All Files (*.*)\0*.*\0");
                    if (!picked.empty()) {
                        fs::path p(picked);
                        if (!p.has_extension()) p.replace_extension(".wad");
                        strncpy_s(g_CompileOutBuf, p.string().c_str(), sizeof(g_CompileOutBuf) - 1);
                    }
                }
                ImGui::PopStyleColor(4);

                ImGui::Dummy(ImVec2(0, 8));
                ImGui::Checkbox("Set UseLevelWAD TRUE in userst.ini after compiling", &g_CompileEnableUseLevelWad);
                if (ImGui::IsItemHovered()) {
                    ImGui::SetTooltip("Updates userst.ini so Fable loads levels from the compiled .WAD archive instead of loose files.");
                }

                ImGui::Dummy(ImVec2(0, 18));
                ImGui::Separator();
                ImGui::Dummy(ImVec2(0, 10));

                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.85f, 0.68f, 0.25f, 0.85f));
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.95f, 0.78f, 0.35f, 1.00f));
                ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.70f, 0.55f, 0.18f, 1.00f));
                ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.05f, 0.05f, 0.05f, 1.0f));
                if (ImGui::Button("Compile WAD", ImVec2(145, 30))) {
                    StartWadCompilation();
                }
                ImGui::PopStyleColor(4);

                ImGui::SameLine(0, 12.0f);
                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.18f, 0.18f, 0.22f, 1.00f));
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.35f, 0.30f, 0.20f, 1.00f));
                ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.45f, 0.38f, 0.20f, 1.00f));
                ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.85f, 0.88f, 0.95f, 1.0f));
                if (ImGui::Button("Cancel", ImVec2(100, 30))) {
                    ImGui::CloseCurrentPopup();
                }
                ImGui::PopStyleColor(4);
            }
            // --- STATE 2: IN PROGRESS ---
            else if (g_IsCompilingWad) {
                float curProg = 0.0f;
                std::string curStatus;
                GetCompileStatus(curProg, curStatus);

                ImGui::TextColored(ImVec4(0.95f, 0.82f, 0.45f, 1.0f), "Compiling WAD Archive...");
                ImGui::Dummy(ImVec2(0, 4));
                ImGui::TextColored(ImVec4(0.35f, 0.90f, 0.50f, 1.0f), "%s", curStatus.c_str());
                ImGui::Dummy(ImVec2(0, 10));

                char overlay[64];
                snprintf(overlay, sizeof(overlay), "%.1f%%", curProg * 100.0f);
                ImGui::PushStyleColor(ImGuiCol_PlotHistogram, ImVec4(0.92f, 0.74f, 0.24f, 1.0f));
                ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0.12f, 0.12f, 0.16f, 1.0f));
                ImGui::ProgressBar(curProg, ImVec2(-1.0f, 26.0f), overlay);
                ImGui::PopStyleColor(2);

                ImGui::Dummy(ImVec2(0, 16));
                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.24f, 0.14f, 0.14f, 0.90f));
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.38f, 0.18f, 0.18f, 1.00f));
                ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.18f, 0.10f, 0.10f, 1.00f));
                ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.95f, 0.70f, 0.70f, 1.0f));
                if (ImGui::Button("Cancel Compilation", ImVec2(160, 28))) {
                    g_CompileWadCancelRequested = true;
                }
                ImGui::PopStyleColor(4);
            }
            // --- STATE 3: SUCCESS ---
            else if (g_CompileWadFinished && g_CompileWadSuccess) {
                ImGui::TextColored(ImVec4(0.35f, 0.90f, 0.50f, 1.0f), "WAD Compilation Complete!");
                ImGui::Dummy(ImVec2(0, 6));

                ImGui::TextColored(ImVec4(0.75f, 0.80f, 0.88f, 1.0f), "Output File: %s", g_CompileWadOutputPath.c_str());
                ImGui::TextColored(ImVec4(0.75f, 0.80f, 0.88f, 1.0f), "Packed Files: %d%s",
                    g_CompileWadPackedFiles,
                    g_CompileWadMissingFiles > 0 ? ("  (Skipped missing: " + std::to_string(g_CompileWadMissingFiles) + ")").c_str() : "");

                double mb = static_cast<double>(g_CompileWadOutputSize) / (1024.0 * 1024.0);
                std::stringstream ss;
                ss << std::fixed << std::setprecision(2) << mb << " MB in " << std::setprecision(2) << g_CompileWadDurationSec << "s";
                ImGui::TextColored(ImVec4(0.95f, 0.82f, 0.45f, 1.0f), "Archive Size: %s", ss.str().c_str());

                ImGui::Dummy(ImVec2(0, 18));
                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.18f, 0.18f, 0.22f, 1.00f));
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.35f, 0.30f, 0.20f, 1.00f));
                ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.45f, 0.38f, 0.20f, 1.00f));
                ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.90f, 0.90f, 0.95f, 1.0f));
                if (ImGui::Button("Open in File Explorer", ImVec2(165, 28))) {
                    if (fs::exists(g_CompileWadOutputPath)) {
                        std::string param = "/select,\"" + g_CompileWadOutputPath + "\"";
                        ShellExecuteA(NULL, "open", "explorer.exe", param.c_str(), NULL, SW_SHOWNORMAL);
                    }
                }
                ImGui::PopStyleColor(4);

                ImGui::SameLine(0, 12.0f);
                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.85f, 0.68f, 0.25f, 0.85f));
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.95f, 0.78f, 0.35f, 1.00f));
                ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.70f, 0.55f, 0.18f, 1.00f));
                ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.05f, 0.05f, 0.05f, 1.0f));
                if (ImGui::Button("OK", ImVec2(100, 28))) {
                    g_CompileWadFinished = false;
                    ImGui::CloseCurrentPopup();
                }
                ImGui::PopStyleColor(4);
            }
            // --- STATE 4: ERROR ---
            else if (g_CompileWadFinished && !g_CompileWadSuccess) {
                ImGui::TextColored(ImVec4(0.95f, 0.35f, 0.35f, 1.0f), "WAD Compilation Failed!");
                ImGui::Dummy(ImVec2(0, 6));
                ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.04f, 0.04f, 0.06f, 0.85f));
                ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.80f, 0.25f, 0.25f, 0.50f));
                ImGui::BeginChild("WadCompileErrorBox", ImVec2(-1, 80), true, ImGuiWindowFlags_HorizontalScrollbar);
                ImGui::TextColored(ImVec4(1.0f, 0.45f, 0.45f, 1.0f), "%s", g_CompileWadError.c_str());
                ImGui::EndChild();
                ImGui::PopStyleColor(2);

                ImGui::Dummy(ImVec2(0, 12));
                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.85f, 0.68f, 0.25f, 0.85f));
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.95f, 0.78f, 0.35f, 1.00f));
                ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.70f, 0.55f, 0.18f, 1.00f));
                ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.05f, 0.05f, 0.05f, 1.0f));
                if (ImGui::Button("Close", ImVec2(100, 28))) {
                    g_CompileWadFinished = false;
                    ImGui::CloseCurrentPopup();
                }
                ImGui::PopStyleColor(4);
            }

            ImGui::EndPopup();
        }
        ImGui::PopStyleVar(5);
        ImGui::PopStyleColor(11);
    }
}