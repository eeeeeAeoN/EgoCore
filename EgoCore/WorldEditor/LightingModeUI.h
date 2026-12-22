#pragma once
#include <string>
#include <vector>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include "imgui.h"
#include "EnvironmentSystem.h"
#include "TerrainAssets.h"
#include "LandscapeRenderer.h"
#include "egostb/bank_resolver.hpp"

extern ImTextureID g_AddTexture;
extern ImTextureID g_CopyTexture;
extern ImTextureID g_DeleteTexture;
extern ImTextureID g_SaveTexture;
extern ImTextureID g_PlayTexture;
extern ImTextureID g_PauseTexture;
extern ImTextureID g_StopTexture;

namespace WorldEditor {

struct LightingModeUIState {
    int selectedThemeIdx = 0;
    int selectedKfIdx = 0;
    char themeFilter[128] = "";
    char newThemeName[128] = "ENVIRONMENT_CUSTOM_01";
    int draggingKfIdx = -1;
    std::vector<DirectX::XMFLOAT3> copiedLutColumn;
    std::string statusMsg;

    // textures.big Bank Modal state (#3)
    bool openTexModal = false;
    std::string* texModalTarget = nullptr;
    std::string texModalTitle;
    char texModalFilter[128] = "";
    int texModalCategory = 0; // 0=All, 1=Sky, 2=Cloud, 3=Water
    std::string texModalSelected;
    std::vector<std::string> cachedBankTextures;
};

// --- TEXTURES.BIG BANK PICKER MODAL WITH LIVE PREVIEW (#3) ---
inline void DrawLightingTextureBankModal(
    EnvironmentSystem& envSys,
    TerrainAssets& assets,
    LightingModeUIState& ui)
{
    if (ui.openTexModal) {
        ImGui::OpenPopup("Select Texture (textures.big)");
        ui.openTexModal = false;
        if (ui.cachedBankTextures.empty()) {
            ui.cachedBankTextures = egostb::BankResolver::instance().getAllTextureNames();
            std::sort(ui.cachedBankTextures.begin(), ui.cachedBankTextures.end());
            ui.cachedBankTextures.erase(std::unique(ui.cachedBankTextures.begin(), ui.cachedBankTextures.end()), ui.cachedBankTextures.end());
        }
    }

    ImVec2 center = ImGui::GetMainViewport()->GetCenter();
    ImGui::PushStyleColor(ImGuiCol_ModalWindowDimBg, ImVec4(0.0f, 0.0f, 0.0f, 0.75f));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.07f, 0.08f, 0.11f, 0.98f));
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.85f, 0.70f, 0.30f, 0.35f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 10.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(20.0f, 18.0f));
    ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(720.0f, 520.0f), ImGuiCond_Appearing);
    if (ImGui::BeginPopupModal("Select Texture (textures.big)", nullptr, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoTitleBar)) {
        DrawGoldModalHeader(ui.texModalTitle.empty() ? "Select Texture (textures.big)" : ui.texModalTitle.c_str());

        // Filter row + quick category chips
        ImGui::SetNextItemWidth(260.0f);
        ImGui::InputTextWithHint("##TexBankSearch", "Search textures.big...", ui.texModalFilter, sizeof(ui.texModalFilter));
        ImGui::SameLine();
        static const char* kCatNames[4] = { "All", "Sky", "Cloud", "Water" };
        for (int ci = 0; ci < 4; ++ci) {
            if (ci > 0) ImGui::SameLine(0.0f, 4.0f);
            bool active = (ui.texModalCategory == ci);
            if (active) {
                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.62f, 0.48f, 0.20f, 1.0f));
                ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.05f, 0.05f, 0.05f, 1.0f));
            }
            if (ImGui::SmallButton(kCatNames[ci])) ui.texModalCategory = ci;
            if (active) ImGui::PopStyleColor(2);
        }

        std::string flt = ui.texModalFilter;
        std::transform(flt.begin(), flt.end(), flt.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });

        const float bodyH = 355.0f;
        // Left column: searchable texture list
        if (ImGui::BeginChild("##TexBankList", ImVec2(345.0f, bodyH), true)) {
            int shown = 0;
            for (const auto& name : ui.cachedBankTextures) {
                std::string low = name;
                std::transform(low.begin(), low.end(), low.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                if (ui.texModalCategory == 1 && low.find("sky") == std::string::npos && low.find("atmospheric") == std::string::npos) continue;
                if (ui.texModalCategory == 2 && low.find("cloud") == std::string::npos) continue;
                if (ui.texModalCategory == 3 && low.find("water") == std::string::npos && low.find("sea") == std::string::npos && low.find("ice") == std::string::npos) continue;
                if (!flt.empty() && low.find(flt) == std::string::npos) continue;
                if (++shown > 500) {
                    ImGui::TextDisabled("... type to narrow results");
                    break;
                }
                bool sel = (ui.texModalSelected == name);
                if (ImGui::Selectable(name.c_str(), sel, ImGuiSelectableFlags_AllowDoubleClick)) {
                    ui.texModalSelected = name;
                    if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && ui.texModalTarget) {
                        *ui.texModalTarget = ui.texModalSelected;
                        envSys.envDefDirty = true;
                        ImGui::CloseCurrentPopup();
                    }
                }
            }
        }
        ImGui::EndChild();

        ImGui::SameLine();

        // Right column: live GPU texture preview window
        if (ImGui::BeginChild("##TexBankPreview", ImVec2(0.0f, bodyH), true)) {
            ImGui::TextColored(ImVec4(0.95f, 0.82f, 0.45f, 1.0f), "Preview");
            ImGui::Separator();
            const float prevSz = 270.0f;
            float padX = (std::max)(0.0f, (ImGui::GetContentRegionAvail().x - prevSz) * 0.5f);
            if (padX > 0.0f) ImGui::SetCursorPosX(ImGui::GetCursorPosX() + padX);

            ID3D11ShaderResourceView* srv = ui.texModalSelected.empty()
                ? nullptr
                : assets.GetOrCreateStandaloneTextureSRV(ui.texModalSelected);
            if (srv) {
                ImGui::Image((ImTextureID)srv, ImVec2(prevSz, prevSz), ImVec2(0, 0), ImVec2(1, 1),
                    ImVec4(1, 1, 1, 1), ImVec4(0.88f, 0.72f, 0.30f, 0.85f));
            }
            else {
                ImVec2 p0 = ImGui::GetCursorScreenPos();
                ImGui::GetWindowDrawList()->AddRectFilled(p0, ImVec2(p0.x + prevSz, p0.y + prevSz), IM_COL32(28, 28, 34, 255), 4.0f);
                ImGui::GetWindowDrawList()->AddRect(p0, ImVec2(p0.x + prevSz, p0.y + prevSz), IM_COL32(200, 165, 70, 140), 4.0f);
                ImGui::Dummy(ImVec2(prevSz, prevSz));
            }
            ImGui::Spacing();
            ImGui::TextWrapped("%s", ui.texModalSelected.empty() ? "(No texture selected)" : ui.texModalSelected.c_str());
        }
        ImGui::EndChild();

        ImGui::Separator();
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.62f, 0.48f, 0.20f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.05f, 0.05f, 0.05f, 1.0f));
        if (ImGui::Button("Select", ImVec2(110.0f, 0.0f)) && ui.texModalTarget && !ui.texModalSelected.empty()) {
            *ui.texModalTarget = ui.texModalSelected;
            envSys.envDefDirty = true;
            ImGui::CloseCurrentPopup();
        }
        ImGui::PopStyleColor(2);
        ImGui::SameLine();
        if (ImGui::Button("Clear Texture", ImVec2(110.0f, 0.0f)) && ui.texModalTarget) {
            ui.texModalTarget->clear();
            envSys.envDefDirty = true;
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(90.0f, 0.0f))) {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(3);
}

// --- LEFT PANE: Compact environment.def Theme & Time[n] Keyframe Editor ---
inline void DrawLightingModeLeftPane(
    EnvironmentSystem& envSys,
    TerrainAssets& assets,
    LandscapeRenderer& renderer3D,
    LightingModeUIState& ui,
    float& timeOfDay)
{
    if (envSys.themes.empty()) {
        ImGui::TextColored(ImVec4(1.0f, 0.65f, 0.35f, 1.0f), "No environment.def loaded.");
        ImGui::TextWrapped("Ensure your Game Root contains Data/Defs/environment.def and Data/LightingTable/lighting_colours.tga.");
        return;
    }

    ui.selectedThemeIdx = std::clamp(ui.selectedThemeIdx, 0, static_cast<int>(envSys.themes.size()) - 1);

    // 1. Environment Theme Selector (Right-click for Duplicate / Delete #11)
    ImGui::TextColored(ImVec4(0.95f, 0.82f, 0.45f, 1.0f), "Environments (%zu)", envSys.themes.size());
    ImGui::SameLine();
    float rightEdge = ImGui::GetWindowContentRegionMax().x;
    ImGui::SetCursorPosX((std::max)(ImGui::GetCursorPosX(), rightEdge - 24.0f));
    bool addEnvClicked = g_AddTexture
        ? ImGui::ImageButton("##EnvAdd", g_AddTexture, ImVec2(14.0f, 14.0f), ImVec2(0, 0), ImVec2(1, 1), ImVec4(0, 0, 0, 0), ImVec4(0.95f, 0.82f, 0.45f, 1.0f))
        : ImGui::SmallButton("+##EnvAdd");
    if (addEnvClicked) {
        snprintf(ui.newThemeName, sizeof(ui.newThemeName), "ENVIRONMENT_CUSTOM_%02d", static_cast<int>(envSys.themes.size()) + 1);
        ImGui::OpenPopup("##LM_AddThemePopup");
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Add New Environment Theme");

    if (ImGui::BeginPopup("##LM_AddThemePopup")) {
        ImGui::TextColored(ImVec4(0.95f, 0.82f, 0.45f, 1.0f), "New ENVIRONMENT_THEME_DAY");
        ImGui::SetNextItemWidth(220.0f);
        ImGui::InputText("##NewEnvName", ui.newThemeName, sizeof(ui.newThemeName));
        if (ImGui::Button("Create Empty", ImVec2(106.0f, 0.0f)) && ui.newThemeName[0] != '\0') {
            ui.selectedThemeIdx = envSys.AddNewTheme(ui.newThemeName, -1);
            ui.selectedKfIdx = 0;
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Clone Current", ImVec2(106.0f, 0.0f)) && ui.newThemeName[0] != '\0') {
            ui.selectedThemeIdx = envSys.AddNewTheme(ui.newThemeName, ui.selectedThemeIdx);
            ui.selectedKfIdx = 0;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }

    ImGui::SetNextItemWidth(-1.0f);
    ImGui::InputTextWithHint("##EnvSearch", "Filter environments...", ui.themeFilter, sizeof(ui.themeFilter));
    std::string flt = ui.themeFilter;
    std::transform(flt.begin(), flt.end(), flt.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });

    int envToDup = -1, envToDel = -1;
    if (ImGui::BeginChild("##LM_EnvList", ImVec2(0.0f, 128.0f), true)) {
        for (int i = 0; i < static_cast<int>(envSys.themes.size()); ++i) {
            const auto& th = envSys.themes[i];
            if (!flt.empty()) {
                std::string low = th.name;
                std::transform(low.begin(), low.end(), low.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                if (low.find(flt) == std::string::npos) continue;
            }
            bool sel = (ui.selectedThemeIdx == i);
            char lbl[192];
            snprintf(lbl, sizeof(lbl), "%s (%zu)##env_%d", th.name.c_str(), th.keyframes.size(), i);
            if (ImGui::Selectable(lbl, sel)) {
                ui.selectedThemeIdx = i;
                ui.selectedKfIdx = 0;
                if (!th.keyframes.empty()) {
                    float bestD = 99.0f;
                    for (int k = 0; k < static_cast<int>(th.keyframes.size()); ++k) {
                        float d = std::fabs(th.keyframes[k].timeOfDay - timeOfDay);
                        if (d < bestD) { bestD = d; ui.selectedKfIdx = k; }
                    }
                }
            }
            if (ImGui::BeginPopupContextItem()) {
                if (ImGui::MenuItem("Duplicate Environment")) envToDup = i;
                if (ImGui::MenuItem("Delete Environment", nullptr, false, envSys.themes.size() > 1)) envToDel = i;
                ImGui::EndPopup();
            }
        }
    }
    ImGui::EndChild();

    if (envToDup >= 0) {
        std::string dupName = envSys.themes[envToDup].name + "_COPY";
        ui.selectedThemeIdx = envSys.AddNewTheme(dupName, envToDup);
        ui.selectedKfIdx = 0;
    }
    if (envToDel >= 0) {
        if (envSys.DeleteTheme(envToDel)) {
            ui.selectedThemeIdx = std::clamp(ui.selectedThemeIdx, 0, static_cast<int>(envSys.themes.size()) - 1);
            ui.selectedKfIdx = 0;
        }
    }

    auto& theme = envSys.themes[ui.selectedThemeIdx];
    if (theme.keyframes.empty()) {
        envSys.AddKeyframe(ui.selectedThemeIdx, 12.0f, -1);
    }
    ui.selectedKfIdx = std::clamp(ui.selectedKfIdx, 0, static_cast<int>(theme.keyframes.size()) - 1);

    // Compact numeric width for all left-side number fields (#5)
    constexpr float kNumW = 82.0f;

    // 2. Time Keyframes (Collapsible, starts collapsed #13, #14; right-click for Duplicate/Delete #11)
    if (ImGui::CollapsingHeader("Time Keyframes")) {
        if (ImGui::SmallButton("+ Add Keyframe")) {
            float newT = std::fmod(timeOfDay + 1.0f, 24.0f);
            int nk = envSys.AddKeyframe(ui.selectedThemeIdx, newT, ui.selectedKfIdx);
            if (nk >= 0) {
                ui.selectedKfIdx = nk;
                timeOfDay = theme.keyframes[nk].timeOfDay;
            }
        }
        int kfToDup = -1, kfToDel = -1;
        if (ImGui::BeginChild("##LM_KfList", ImVec2(0.0f, 92.0f), true)) {
            for (int k = 0; k < static_cast<int>(theme.keyframes.size()); ++k) {
                const auto& kf = theme.keyframes[k];
                int hh = static_cast<int>(kf.timeOfDay) % 24;
                int mm = static_cast<int>((kf.timeOfDay - std::floor(kf.timeOfDay)) * 60.0f);
                char klbl[128];
                snprintf(klbl, sizeof(klbl), "Time[%d]  %02d:%02d  %s##kf_%d",
                    kf.slotIndex, hh, mm, kf.moonLit ? "[Moon]" : "[Sun]", k);
                if (ImGui::Selectable(klbl, ui.selectedKfIdx == k)) {
                    ui.selectedKfIdx = k;
                    timeOfDay = kf.timeOfDay;
                }
                if (ImGui::BeginPopupContextItem()) {
                    if (ImGui::MenuItem("Duplicate Keyframe")) kfToDup = k;
                    if (ImGui::MenuItem("Delete Keyframe", nullptr, false, theme.keyframes.size() > 1)) kfToDel = k;
                    ImGui::EndPopup();
                }
            }
        }
        ImGui::EndChild();
        if (kfToDup >= 0) {
            float newT = std::fmod(theme.keyframes[kfToDup].timeOfDay + 0.5f, 24.0f);
            int nk = envSys.AddKeyframe(ui.selectedThemeIdx, newT, kfToDup);
            if (nk >= 0) { ui.selectedKfIdx = nk; timeOfDay = theme.keyframes[nk].timeOfDay; }
        }
        if (kfToDel >= 0) {
            if (envSys.DeleteKeyframe(ui.selectedThemeIdx, kfToDel)) {
                ui.selectedKfIdx = std::clamp(ui.selectedKfIdx, 0, static_cast<int>(theme.keyframes.size()) - 1);
                timeOfDay = theme.keyframes[ui.selectedKfIdx].timeOfDay;
            }
        }
    }

    // 3. Theme-Level Settings & Orbit (Starts collapsed #14)
    if (ImGui::CollapsingHeader("Theme Settings & Orbit")) {
        char nameBuf[128];
        snprintf(nameBuf, sizeof(nameBuf), "%s", theme.name.c_str());
        ImGui::SetNextItemWidth(145.0f);
        if (ImGui::InputText("Def Name", nameBuf, sizeof(nameBuf))) {
            theme.name = nameBuf;
            envSys.envDefDirty = true;
        }
        ImGui::PushItemWidth(kNumW);
        if (ImGui::DragInt("LUT Col", &theme.colourLookupColumn, 0.25f, 0, (std::max)(255, envSys.GetLutWidth() + 32))) {
            envSys.envDefDirty = true;
        }
        if (ImGui::DragFloat("Sun Tilt", &theme.sunTilt, 0.02f, -1.57f, 1.57f, "%.2f")) { theme.hasSunTilt = true; envSys.envDefDirty = true; }
        if (ImGui::DragFloat("Sun Rotate", &theme.sunRotate, 0.02f, -3.14f, 3.14f, "%.2f")) { theme.hasSunRotate = true; envSys.envDefDirty = true; }
        if (ImGui::DragFloat("Sun Height", &theme.sunHeight, 0.02f, -1.0f, 1.0f, "%.2f")) { theme.hasSunHeight = true; envSys.envDefDirty = true; }
        if (ImGui::DragFloat("Moon Tilt", &theme.moonTilt, 0.02f, -1.57f, 1.57f, "%.2f")) { theme.hasMoonTilt = true; envSys.envDefDirty = true; }
        if (ImGui::DragFloat("Moon Rotate", &theme.moonRotate, 0.02f, -3.14f, 3.14f, "%.2f")) { theme.hasMoonRotate = true; envSys.envDefDirty = true; }
        if (ImGui::DragFloat("Moon Height", &theme.moonHeight, 0.02f, -1.0f, 1.0f, "%.2f")) { theme.hasMoonHeight = true; envSys.envDefDirty = true; }
        if (ImGui::DragFloat("Fish Mult", &theme.fishWeightMult, 0.05f, 0.0f, 10.0f, "%.2f")) { theme.hasFishWeightMult = true; envSys.envDefDirty = true; }
        ImGui::PopItemWidth();
    }

    // Texture bank modal trigger helper (#3)
    auto drawBankTexField = [&](const char* label, std::string& val, int defaultCat, const char* id) {
        ImGui::PushID(id);
        ImGui::TextDisabled("%s", label);
        float btnW = 26.0f;
        char buf[128];
        snprintf(buf, sizeof(buf), "%s", val.c_str());
        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - btnW - 4.0f);
        if (ImGui::InputText("##tx", buf, sizeof(buf))) {
            val = buf;
            envSys.envDefDirty = true;
        }
        ImGui::SameLine(0.0f, 3.0f);
        if (ImGui::Button("...", ImVec2(btnW, 0.0f))) {
            ui.openTexModal = true;
            ui.texModalTarget = &val;
            ui.texModalTitle = std::string("Select ") + label;
            ui.texModalSelected = val;
            ui.texModalCategory = defaultCat;
            ui.texModalFilter[0] = '\0';
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Browse textures.big with live preview");
        ImGui::PopID();
    };

    // 4. Active Time[n] Settings — ALL start collapsed (#14) with compact numeric fields (#5)
    if (ImGui::CollapsingHeader("Time & Lighting")) {
        auto& kf = theme.keyframes[ui.selectedKfIdx];
        ImGui::PushItemWidth(kNumW);
        if (ImGui::DragFloat("Time (h)", &kf.timeOfDay, 0.05f, 0.0f, 23.95f, "%.2f")) {
            kf.timeOfDay = std::clamp(kf.timeOfDay, 0.0f, 23.95f);
            timeOfDay = kf.timeOfDay;
            envSys.envDefDirty = true;
            int mySlot = kf.slotIndex;
            std::sort(theme.keyframes.begin(), theme.keyframes.end(),
                [](const EnvTimeKeyframe& a, const EnvTimeKeyframe& b) { return a.timeOfDay < b.timeOfDay; });
            for (int i = 0; i < static_cast<int>(theme.keyframes.size()); ++i) {
                if (theme.keyframes[i].slotIndex == mySlot) { ui.selectedKfIdx = i; break; }
            }
        }
        ImGui::PopItemWidth();
        auto& kfCur = theme.keyframes[ui.selectedKfIdx];
        if (ImGui::Checkbox("Moon Lit", &kfCur.moonLit)) envSys.envDefDirty = true;
    }

    auto& kfE = theme.keyframes[ui.selectedKfIdx];

    if (ImGui::CollapsingHeader("Sky & Cloud Textures")) {
        drawBankTexField("Sky Texture 0", kfE.skyTexture0, 1, "Sky0");
        drawBankTexField("Sky Texture 1", kfE.skyTexture1, 1, "Sky1");
        ImGui::PushItemWidth(kNumW);
        if (ImGui::DragFloat("Sky 1 Blend", &kfE.skyTexture1Blend, 0.01f, 0.0f, 1.0f, "%.2f")) envSys.envDefDirty = true;
        ImGui::PopItemWidth();
        ImGui::Separator();
        drawBankTexField("Lower Cloud 0", kfE.cloudLowerTexture, 2, "CL0");
        drawBankTexField("Lower Cloud 1", kfE.cloudLowerTexture1, 2, "CL1");
        ImGui::PushItemWidth(kNumW);
        if (ImGui::DragFloat("Lower Blend", &kfE.cloudLowerBlend, 0.01f, 0.0f, 1.0f, "%.2f")) envSys.envDefDirty = true;
        if (ImGui::DragFloat("Lower Speed", &kfE.cloudLowerSpeed, 0.05f, -10.0f, 10.0f, "%.2f")) envSys.envDefDirty = true;
        ImGui::PopItemWidth();
        ImGui::Separator();
        drawBankTexField("Upper Cloud 0", kfE.cloudUpperTexture, 2, "CU0");
        drawBankTexField("Upper Cloud 1", kfE.cloudUpperTexture1, 2, "CU1");
        ImGui::PushItemWidth(kNumW);
        if (ImGui::DragFloat("Upper Blend", &kfE.cloudUpperBlend, 0.01f, 0.0f, 1.0f, "%.2f")) envSys.envDefDirty = true;
        if (ImGui::DragFloat("Upper Speed", &kfE.cloudUpperSpeed, 0.05f, -10.0f, 10.0f, "%.2f")) envSys.envDefDirty = true;
        ImGui::PopItemWidth();
    }

    if (ImGui::CollapsingHeader("Fog & Shadows")) {
        ImGui::PushItemWidth(kNumW);
        if (ImGui::DragFloat("Fog Start Z", &kfE.fogStartZ, 1.0f, 0.0f, 500.0f, "%.1f m")) envSys.envDefDirty = true;
        if (ImGui::DragFloat("Fog End Z", &kfE.fogEndZ, 1.0f, 5.0f, 1000.0f, "%.1f m")) envSys.envDefDirty = true;
        // Negative values allowed per retail FableWin (#4)
        if (ImGui::DragFloat("Shadow Factor", &kfE.shadowFactor, 0.02f, -2.0f, 2.0f, "%.2f")) envSys.envDefDirty = true;
        if (ImGui::DragFloat("Faded Shadow", &kfE.fadedShadowFactor, 0.02f, -2.0f, 2.0f, "%.2f")) envSys.envDefDirty = true;
        ImGui::PopItemWidth();
    }

    if (ImGui::CollapsingHeader("Bloom / Glow")) {
        ImGui::PushItemWidth(kNumW);
        if (ImGui::DragFloat("Threshold Scale", &kfE.glowThresholdScale, 0.02f, -2.0f, 3.0f, "%.2f")) envSys.envDefDirty = true;
        if (ImGui::DragFloat("Bloom Scale", &kfE.glowBloomScale, 0.02f, 0.0f, 4.0f, "%.2f")) envSys.envDefDirty = true;
        if (ImGui::DragFloat("Motion Blur", &kfE.glowMotionBlur, 0.01f, 0.0f, 0.95f, "%.2f")) envSys.envDefDirty = true;
        ImGui::PopItemWidth();
    }

    if (ImGui::CollapsingHeader("Water Parameters")) {
        ImGui::PushItemWidth(kNumW);
        if (ImGui::DragFloat("Reflect Blend", &kfE.waterReflectionBlend, 0.01f, 0.0f, 1.0f, "%.2f")) envSys.envDefDirty = true;
        if (ImGui::DragFloat("Alpha Factor", &kfE.waterAlphaFactor, 0.01f, 0.0f, 1.0f, "%.2f")) envSys.envDefDirty = true;
        if (ImGui::DragFloat("Spec Factor", &kfE.waterSpecFactor, 0.05f, 0.0f, 10.0f, "%.2f")) envSys.envDefDirty = true;
        if (ImGui::DragFloat("Refract Start", &kfE.waterRefractionBlendStart, 0.25f, 0.0f, 100.0f, "%.1f")) envSys.envDefDirty = true;
        if (ImGui::DragFloat("Refract End", &kfE.waterRefractionBlendEnd, 0.25f, 0.0f, 200.0f, "%.1f")) envSys.envDefDirty = true;
        if (ImGui::DragFloat("Flow Speed", &kfE.waterFlowSpeedFactor, 0.01f, 0.0f, 5.0f, "%.3f")) envSys.envDefDirty = true;
        if (ImGui::DragFloat("Osc Speed", &kfE.waterOscilationSpeed, 0.005f, 0.0f, 2.0f, "%.3f")) envSys.envDefDirty = true;
        if (ImGui::DragFloat("Swell Factor", &kfE.waterSwellFactor, 0.005f, 0.0f, 2.0f, "%.4f")) envSys.envDefDirty = true;
        if (ImGui::DragFloat("Shore Swell", &kfE.waterShoreSwellFactor, 0.005f, 0.0f, 2.0f, "%.4f")) envSys.envDefDirty = true;
        if (ImGui::DragFloat("Reflect Offset", &kfE.waterReflectionOffset, 0.002f, -1.0f, 1.0f, "%.3f")) envSys.envDefDirty = true;
        ImGui::PopItemWidth();
    }

    if (ImGui::CollapsingHeader("Weather")) {
        ImGui::PushItemWidth(kNumW);
        if (ImGui::DragFloat("Rain Strength", &kfE.rainStrength, 0.02f, 0.0f, 1.0f, "%.2f")) envSys.envDefDirty = true;
        if (ImGui::DragFloat("Snow Strength", &kfE.snowStrength, 0.02f, 0.0f, 1.0f, "%.2f")) envSys.envDefDirty = true;
        if (ImGui::DragFloat("Mist Alpha", &kfE.mistMaxAlpha, 0.02f, 0.0f, 1.0f, "%.2f")) envSys.envDefDirty = true;
        if (ImGui::DragFloat("Lightning Freq", &kfE.lightningFrequency, 0.02f, 0.0f, 1.0f, "%.2f")) envSys.envDefDirty = true;
        ImGui::PopItemWidth();
    }

    // Render the textures.big modal whenever opened (#3)
    DrawLightingTextureBankModal(envSys, assets, ui);
}

// --- RIGHT PANE: Live LUT Colour Matrix & Per-Row Pixel Editor ---
inline void DrawLightingModeRightPaneLUT(
    EnvironmentSystem& envSys,
    LightingModeUIState& ui,
    float& timeOfDay)
{
    if (envSys.themes.empty()) return;
    ui.selectedThemeIdx = std::clamp(ui.selectedThemeIdx, 0, static_cast<int>(envSys.themes.size()) - 1);
    const auto& theme = envSys.themes[ui.selectedThemeIdx];
    if (theme.keyframes.empty()) return;
    ui.selectedKfIdx = std::clamp(ui.selectedKfIdx, 0, static_cast<int>(theme.keyframes.size()) - 1);

    const auto& kf = theme.keyframes[ui.selectedKfIdx];
    const int activeCol = theme.colourLookupColumn + kf.slotIndex;
    auto rows = envSys.GetLutRowTable();

    ImGui::TextColored(ImVec4(0.95f, 0.82f, 0.45f, 1.0f), "%s", theme.name.c_str());

    // Compact Visual LUT Strip (Left-click selects column; Right-click opens Copy / Paste / Blend menu #11)
    if (ImGui::CollapsingHeader("Theme LUT Strip", ImGuiTreeNodeFlags_DefaultOpen)) {
        const int nCols = static_cast<int>(theme.keyframes.size());
        const float cellH = 7.0f;
        const float availW = ImGui::GetContentRegionAvail().x;
        const float cellW = std::clamp(availW / (std::max)(1, nCols), 10.0f, 36.0f);
        const float stripW = cellW * nCols;
        const float stripH = cellH * static_cast<float>(rows.size());

        ImVec2 p0 = ImGui::GetCursorScreenPos();
        ImDrawList* dl = ImGui::GetWindowDrawList();
        ImGui::InvisibleButton("##LM_LutStrip", ImVec2(stripW, stripH));
        bool hovered = ImGui::IsItemHovered();
        ImVec2 mp = ImGui::GetIO().MousePos;

        for (int ci = 0; ci < nCols; ++ci) {
            int lutCol = theme.colourLookupColumn + theme.keyframes[ci].slotIndex;
            float x0 = p0.x + ci * cellW;
            for (int ri = 0; ri < static_cast<int>(rows.size()); ++ri) {
                auto px = envSys.SamplePixel(lutCol, rows[ri].rowIndex, { 0, 0, 0 });
                ImU32 col32 = IM_COL32(
                    static_cast<int>(std::clamp(px.x * 255.0f, 0.0f, 255.0f)),
                    static_cast<int>(std::clamp(px.y * 255.0f, 0.0f, 255.0f)),
                    static_cast<int>(std::clamp(px.z * 255.0f, 0.0f, 255.0f)),
                    255);
                dl->AddRectFilled(ImVec2(x0, p0.y + ri * cellH), ImVec2(x0 + cellW - 1.0f, p0.y + (ri + 1) * cellH), col32);
            }
            if (ci == ui.selectedKfIdx) {
                dl->AddRect(ImVec2(x0 - 1.0f, p0.y - 1.0f), ImVec2(x0 + cellW, p0.y + stripH + 1.0f),
                    IM_COL32(255, 220, 90, 255), 0.0f, 0, 2.0f);
            }
        }
        if (hovered) {
            int hCol = std::clamp(static_cast<int>((mp.x - p0.x) / cellW), 0, nCols - 1);
            int hRow = std::clamp(static_cast<int>((mp.y - p0.y) / cellH), 0, static_cast<int>(rows.size()) - 1);
            ImGui::SetTooltip("Time[%d] (%.1fh) | %s (Right-click: Copy/Paste)",
                theme.keyframes[hCol].slotIndex, theme.keyframes[hCol].timeOfDay, rows[hRow].label);
            if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) || ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
                ui.selectedKfIdx = hCol;
                timeOfDay = theme.keyframes[hCol].timeOfDay;
            }
        }
        if (ImGui::BeginPopupContextItem("##LM_LutStripCtx")) {
            int curCol = theme.colourLookupColumn + theme.keyframes[ui.selectedKfIdx].slotIndex;
            if (ImGui::MenuItem("Copy LUT Column")) {
                ui.copiedLutColumn.clear();
                for (const auto& r : rows) ui.copiedLutColumn.push_back(envSys.SamplePixel(curCol, r.rowIndex, { 1, 1, 1 }));
            }
            if (ImGui::MenuItem("Paste LUT Column", nullptr, false, ui.copiedLutColumn.size() == rows.size())) {
                envSys.PushUndoSnapshot();
                for (size_t i = 0; i < rows.size(); ++i) {
                    envSys.SetPixelRGB(curCol, rows[i].rowIndex, ui.copiedLutColumn[i].x, ui.copiedLutColumn[i].y, ui.copiedLutColumn[i].z);
                }
            }
            if (ImGui::MenuItem("Blend Between Neighbors", nullptr, false, theme.keyframes.size() >= 3)) {
                envSys.PushUndoSnapshot();
                int n = static_cast<int>(theme.keyframes.size());
                int cPrev = theme.colourLookupColumn + theme.keyframes[(ui.selectedKfIdx - 1 + n) % n].slotIndex;
                int cNext = theme.colourLookupColumn + theme.keyframes[(ui.selectedKfIdx + 1) % n].slotIndex;
                for (const auto& r : rows) {
                    auto a = envSys.SamplePixel(cPrev, r.rowIndex, { 0.5f, 0.5f, 0.5f });
                    auto b = envSys.SamplePixel(cNext, r.rowIndex, { 0.5f, 0.5f, 0.5f });
                    envSys.SetPixelRGB(curCol, r.rowIndex, (a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f, (a.z + b.z) * 0.5f);
                }
            }
            ImGui::EndPopup();
        }
    }

    ImGui::Separator();

    // Per-Row Live Colour Pickers grouped by category
    static const char* kCats[] = { "Lighting", "Sky", "Fog/Mist", "Water", "Bloom" };
    for (const char* cat : kCats) {
        char hdr[64];
        snprintf(hdr, sizeof(hdr), "%s Colours##LutCat_%s", cat, cat);
        if (ImGui::CollapsingHeader(hdr, ImGuiTreeNodeFlags_DefaultOpen)) {
            for (const auto& r : rows) {
                if (std::strcmp(r.category, cat) != 0) continue;
                ImGui::PushID(r.rowIndex * 100 + activeCol);
                auto px = envSys.SamplePixel(activeCol, r.rowIndex, { 1.0f, 1.0f, 1.0f });
                if (r.isScalarAlpha) {
                    float aVal = px.x;
                    ImGui::SetNextItemWidth(92.0f);
                    if (ImGui::SliderFloat(r.label, &aVal, 0.0f, 1.0f, "%.2f")) {
                        if (ImGui::IsItemActivated()) envSys.PushUndoSnapshot();
                        envSys.SetPixelRGB(activeCol, r.rowIndex, aVal, aVal, aVal);
                    }
                }
                else {
                    float rgb[3] = { px.x, px.y, px.z };
                    if (ImGui::ColorEdit3(r.label, rgb, ImGuiColorEditFlags_NoInputs)) {
                        envSys.SetPixelRGB(activeCol, r.rowIndex, rgb[0], rgb[1], rgb[2]);
                    }
                    if (ImGui::IsItemActivated()) envSys.PushUndoSnapshot();
                }
                ImGui::PopID();
            }
        }
    }
}

// --- BOTTOM OF 3D RENDERER: Transparent 24-Hour Time-of-Day Toolbar ---
inline void DrawLightingModeBottomBar(
    EnvironmentSystem& envSys,
    LandscapeRenderer& renderer3D,
    LightingModeUIState& ui,
    float& timeOfDay,
    bool& dayNightCycle,
    float& timeOfDaySpeed,
    const ImVec2& canvasPos,
    const ImVec2& canvasSize)
{
    if (envSys.themes.empty() || canvasSize.x < 340.0f || canvasSize.y < 120.0f) return;
    ui.selectedThemeIdx = std::clamp(ui.selectedThemeIdx, 0, static_cast<int>(envSys.themes.size()) - 1);
    auto& theme = envSys.themes[ui.selectedThemeIdx];
    if (!theme.keyframes.empty()) {
        ui.selectedKfIdx = std::clamp(ui.selectedKfIdx, 0, static_cast<int>(theme.keyframes.size()) - 1);
    }

    const float barH = 56.0f;
    const float marginX = 20.0f;
    const float barW = std::clamp(canvasSize.x - marginX * 2.0f, 340.0f, 920.0f);
    const ImVec2 barPos(canvasPos.x + (canvasSize.x - barW) * 0.5f, canvasPos.y + canvasSize.y - barH - 12.0f);

    ImGui::SetNextWindowPos(barPos, ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(barW, barH), ImGuiCond_Always);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.10f, 0.10f, 0.13f, 0.78f));
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.88f, 0.72f, 0.30f, 0.55f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 10.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12.0f, 6.0f));

    ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                             ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollbar |
                             ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing;

    if (ImGui::Begin("##WE_LightingBottomBar", nullptr, flags)) {
        // Row 1: Play/Stop icon (#15) | Manual Clock & Keyframe Time Input (#15) | Active Theme | Toggles
        ImTextureID playIcon = dayNightCycle ? (g_StopTexture ? g_StopTexture : g_PauseTexture) : g_PlayTexture;
        bool playClicked = playIcon
            ? ImGui::ImageButton("##LM_PlayBtn", playIcon, ImVec2(14.0f, 14.0f), ImVec2(0, 0), ImVec2(1, 1), ImVec4(0, 0, 0, 0), ImVec4(0.98f, 0.85f, 0.42f, 1.0f))
            : ImGui::Button(dayNightCycle ? "[]" : ">", ImVec2(24.0f, 20.0f));
        if (playClicked) dayNightCycle = !dayNightCycle;
        if (ImGui::IsItemHovered()) ImGui::SetTooltip(dayNightCycle ? "Stop Day/Night Cycle" : "Play Day/Night Cycle");

        ImGui::SameLine(0.0f, 8.0f);
        int hh = static_cast<int>(std::fmod(timeOfDay, 24.0f));
        int mm = static_cast<int>((timeOfDay - std::floor(timeOfDay)) * 60.0f);
        ImGui::TextColored(ImVec4(0.98f, 0.85f, 0.42f, 1.0f), "%02d:%02d", hh, mm);

        // Manual Keyframe Time input (#15)
        if (!theme.keyframes.empty()) {
            ImGui::SameLine(0.0f, 10.0f);
            ImGui::TextDisabled("KF:");
            ImGui::SameLine(0.0f, 4.0f);
            ImGui::SetNextItemWidth(54.0f);
            auto& selKf = theme.keyframes[ui.selectedKfIdx];
            if (ImGui::DragFloat("##LM_KfTimeInput", &selKf.timeOfDay, 0.05f, 0.0f, 23.95f, "%.2fh")) {
                selKf.timeOfDay = std::clamp(selKf.timeOfDay, 0.0f, 23.95f);
                timeOfDay = selKf.timeOfDay;
                dayNightCycle = false;
                envSys.envDefDirty = true;
                int mySlot = selKf.slotIndex;
                std::sort(theme.keyframes.begin(), theme.keyframes.end(),
                    [](const EnvTimeKeyframe& a, const EnvTimeKeyframe& b) { return a.timeOfDay < b.timeOfDay; });
                for (int i = 0; i < static_cast<int>(theme.keyframes.size()); ++i) {
                    if (theme.keyframes[i].slotIndex == mySlot) { ui.selectedKfIdx = i; break; }
                }
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Double-click to type exact hour for selected keyframe");
        }

        ImGui::SameLine(0.0f, 10.0f);
        ImGui::TextDisabled("%s", theme.name.c_str());

        // Row 2: Interactive 24-Hour Timeline Track (Click once to select KF; click+drag an ALREADY-selected KF to move it #15)
        ImVec2 trackPos = ImGui::GetCursorScreenPos();
        float trackW = ImGui::GetContentRegionAvail().x;
        float trackH = 18.0f;
        ImDrawList* dl = ImGui::GetWindowDrawList();

        const int segs = 48;
        float segW = trackW / static_cast<float>(segs);
        for (int s = 0; s < segs; ++s) {
            float t0 = (static_cast<float>(s) / segs) * 24.0f;
            float t1 = (static_cast<float>(s + 1) / segs) * 24.0f;
            auto e0 = envSys.Evaluate(ui.selectedThemeIdx, t0);
            auto e1 = envSys.Evaluate(ui.selectedThemeIdx, t1);
            ImU32 c0 = IM_COL32(static_cast<int>(e0.skyGradBottom.x * 255), static_cast<int>(e0.skyGradBottom.y * 255), static_cast<int>(e0.skyGradBottom.z * 255), 220);
            ImU32 c1 = IM_COL32(static_cast<int>(e1.skyGradBottom.x * 255), static_cast<int>(e1.skyGradBottom.y * 255), static_cast<int>(e1.skyGradBottom.z * 255), 220);
            dl->AddRectFilledMultiColor(
                ImVec2(trackPos.x + s * segW, trackPos.y + 4.0f),
                ImVec2(trackPos.x + (s + 1) * segW + 0.5f, trackPos.y + trackH - 4.0f),
                c0, c1, c1, c0);
        }
        dl->AddRect(ImVec2(trackPos.x, trackPos.y + 4.0f), ImVec2(trackPos.x + trackW, trackPos.y + trackH - 4.0f),
            IM_COL32(220, 185, 90, 140), 3.0f);

        for (int h = 0; h <= 24; h += 6) {
            float hx = trackPos.x + (static_cast<float>(h) / 24.0f) * trackW;
            dl->AddLine(ImVec2(hx, trackPos.y + 2.0f), ImVec2(hx, trackPos.y + trackH - 2.0f), IM_COL32(255, 255, 255, 80), 1.0f);
        }

        ImGui::InvisibleButton("##LM_TimeTrack", ImVec2(trackW, trackH));
        ImVec2 mp = ImGui::GetIO().MousePos;
        bool trackHovered = ImGui::IsItemHovered();
        bool trackActive = ImGui::IsItemActive();

        int hoveredKf = -1;
        if (trackHovered) {
            for (int k = 0; k < static_cast<int>(theme.keyframes.size()); ++k) {
                float kx = trackPos.x + (theme.keyframes[k].timeOfDay / 24.0f) * trackW;
                if (std::fabs(mp.x - kx) < 8.0f) { hoveredKf = k; break; }
            }
        }
        if (trackHovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
            if (hoveredKf >= 0) {
                if (hoveredKf == ui.selectedKfIdx) {
                    // Extra-click protection (#15): only start dragging if this keyframe was ALREADY selected!
                    ui.draggingKfIdx = hoveredKf;
                    envSys.PushUndoSnapshot();
                }
                else {
                    ui.selectedKfIdx = hoveredKf;
                    ui.draggingKfIdx = -1;
                }
                timeOfDay = theme.keyframes[hoveredKf].timeOfDay;
                dayNightCycle = false;
            }
            else {
                ui.draggingKfIdx = -1;
                timeOfDay = std::clamp(((mp.x - trackPos.x) / trackW) * 24.0f, 0.0f, 23.99f);
                dayNightCycle = false;
            }
        }
        if (trackActive && ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            float newT = std::clamp(((mp.x - trackPos.x) / trackW) * 24.0f, 0.0f, 23.95f);
            if (ui.draggingKfIdx >= 0 && ui.draggingKfIdx < static_cast<int>(theme.keyframes.size())) {
                theme.keyframes[ui.draggingKfIdx].timeOfDay = newT;
                timeOfDay = newT;
                envSys.envDefDirty = true;
            }
            else if (hoveredKf < 0) {
                timeOfDay = newT;
            }
        }
        else if (ui.draggingKfIdx >= 0) {
            int mySlot = (ui.draggingKfIdx < static_cast<int>(theme.keyframes.size())) ? theme.keyframes[ui.draggingKfIdx].slotIndex : -1;
            std::sort(theme.keyframes.begin(), theme.keyframes.end(),
                [](const EnvTimeKeyframe& a, const EnvTimeKeyframe& b) { return a.timeOfDay < b.timeOfDay; });
            for (int i = 0; i < static_cast<int>(theme.keyframes.size()); ++i) {
                if (theme.keyframes[i].slotIndex == mySlot) { ui.selectedKfIdx = i; break; }
            }
            ui.draggingKfIdx = -1;
        }

        for (int k = 0; k < static_cast<int>(theme.keyframes.size()); ++k) {
            float kx = trackPos.x + (theme.keyframes[k].timeOfDay / 24.0f) * trackW;
            float ky = trackPos.y + trackH * 0.5f;
            bool sel = (k == ui.selectedKfIdx);
            float r = sel ? 6.0f : 4.5f;
            ImU32 fill = sel ? IM_COL32(255, 220, 85, 255) : IM_COL32(220, 220, 230, 230);
            ImVec2 pts[4] = { { kx, ky - r }, { kx + r, ky }, { kx, ky + r }, { kx - r, ky } };
            dl->AddConvexPolyFilled(pts, 4, fill);
            dl->AddPolyline(pts, 4, IM_COL32(20, 20, 24, 255), ImDrawFlags_Closed, 1.4f);
        }

        float curX = trackPos.x + (std::fmod(timeOfDay, 24.0f) / 24.0f) * trackW;
        dl->AddLine(ImVec2(curX, trackPos.y), ImVec2(curX, trackPos.y + trackH), IM_COL32(255, 255, 255, 255), 2.2f);
    }
    ImGui::End();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(2);
}

} // namespace WorldEditor
