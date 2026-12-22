#pragma once
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <unordered_set>
#include <vector>
#include "imgui.h"
#include "TerrainAssets.h"
#include "LandscapeRenderer.h"
#include "FloraRenderer.h"
#include "egostb/theme_manager.hpp"
#include "egostb/local_detail_manager.hpp"
#include "egostb/bank_resolver.hpp"

extern ImTextureID g_AddTexture;

namespace WorldEditor {

struct FloraBuilderState {
    bool active = false;
    bool openUnsavedCloseModal = false;
    bool needsPreviewRebuild = true;
    bool previewCameraInitialized = false;
    static constexpr float kLockedHillHeight = 7.5f;

    std::string selectedThemeName;
    std::string selectedGenName;

    // Dirty tracking (wired into main Save button)
    std::unordered_set<std::string> dirtyThemes;
    std::unordered_set<std::string> dirtyGenerators;
    std::string statusMsg;

    // Search filters
    char themeFilter[128] = "";
    char genFilter[128] = "";

    // New Theme / New Generator modal state
    bool openNewThemePopup = false;
    char newThemeName[128] = "";
    bool openNewGenPopup = false;
    char newGenName[128] = "";

    // Texture Picker Modal (same UX as Lighting Mode / Bank Editor)
    bool openTexPicker = false;
    std::string* texPickerTarget = nullptr;
    std::string texPickerTitle;
    char texPickerFilter[128] = "";
    std::string texPickerSelected;
    std::vector<std::string> texBankCache;

    // Mesh Picker Modal (from graphics.big)
    bool openMeshPicker = false;
    std::string* meshPickerTarget = nullptr;
    std::string meshPickerTitle;
    char meshPickerFilter[128] = "";
    std::string meshPickerSelected;
    std::vector<std::string> meshBankCache;

    bool IsDirty() const { return !dirtyThemes.empty() || !dirtyGenerators.empty(); }
};

namespace flora_def_io {

inline std::string ResolveDefPath(const std::string& gameRoot, const std::string& filename) {
    namespace fs = std::filesystem;
    fs::path root(gameRoot);
    fs::path p1 = root / "Data" / "Defs" / filename;
    if (fs::exists(p1)) return p1.string();
    fs::path p2 = root / "Resources" / "Data" / "Defs" / filename;
    if (fs::exists(p2)) return p2.string();
    return p1.string();
}

inline std::string FormatEngineThemeBlock(const egostb::EngineThemeDef& d) {
    std::ostringstream ss;
    ss << "#definition ENGINE_THEME " << d.name << "\n";
    if (!d.localDetailGeneratorDef.empty()) ss << "\tLocalDetailGeneratorDef\t" << d.localDetailGeneratorDef << ";\n";
    if (!d.baseTexture.empty())             ss << "\tBaseTexture\t\t" << d.baseTexture << ";\n";
    if (!d.backgroundTexture.empty())       ss << "\tBackgroundTexture\t" << d.backgroundTexture << ";\n";
    if (!d.baseBumpMap.empty())             ss << "\tBaseBumpMap\t\t" << d.baseBumpMap << ";\n";
    if (!d.cliffBaseTexture.empty())        ss << "\tCliffBaseTexture\t" << d.cliffBaseTexture << ";\n";
    if (!d.cliffBackgroundTexture.empty())  ss << "\tCliffBackgroundTexture\t" << d.cliffBackgroundTexture << ";\n";
    if (!d.cliffBumpMap.empty())            ss << "\tCliffBumpMap\t\t" << d.cliffBumpMap << ";\n";
    if (std::fabs(d.baseSelfIllumination) > 1e-4f)  ss << "\tBaseSelfIllumination\t" << d.baseSelfIllumination << ";\n";
    if (std::fabs(d.cliffSelfIllumination) > 1e-4f) ss << "\tCliffSelfIllumination\t" << d.cliffSelfIllumination << ";\n";
    if (d.waterType > 0) {
        static const char* kWaterTypeNames[] = {
            "WATER_TYPE_NONE", "WATER_TYPE_LAKE", "WATER_TYPE_RIVER", "WATER_TYPE_SEA",
            "WATER_TYPE_REFLECTIVE_SEA", "WATER_TYPE_NON_REFLECTIVE_SEA", "WATER_TYPE_OLD", "WATER_TYPE_NONE", "WATER_TYPE_ICE"
        };
        if (d.waterType >= 1 && d.waterType <= 8) ss << "\tWaterType\t\t" << kWaterTypeNames[d.waterType] << ";\n";
        ss << "\tWaterHeight\t\t" << d.waterHeight << ";\n";
    }
    ss << "#end_definition\n";
    return ss.str();
}

inline std::string FormatLocalDetailBlock(const egostb::LocalDetailGeneratorDef& g) {
    std::ostringstream ss;
    ss << "#definition LOCAL_DETAIL_GENERATOR " << g.name << "\n";
    for (size_t li = 0; li < g.layers.size(); ++li) {
        const auto& layer = g.layers[li];
        for (size_t si = 0; si < layer.spacingFromLayer.size(); ++si) {
            ss << "\tLayers[" << li << "].SpacingFromLayer[" << si << "]\t" << layer.spacingFromLayer[si] << ";\n";
        }
        for (size_t oi = 0; oi < layer.objects.size(); ++oi) {
            const auto& o = layer.objects[oi];
            std::string pfx = "\tLayers[" + std::to_string(li) + "].Objects[" + std::to_string(oi) + "].";
            if (!o.mesh.empty())        ss << pfx << "Mesh\t\t\t" << o.mesh << ";\n";
            if (!o.shadowMesh.empty())  ss << pfx << "ShadowMesh\t\t" << o.shadowMesh << ";\n";
            if (!o.zSpriteMesh.empty()) ss << pfx << "ZSpriteMesh\t\t" << o.zSpriteMesh << ";\n";
            ss << pfx << "Scale\t\t\t" << o.scale << ";\n";
            if (o.scaleRandomElement > 0.0f) ss << pfx << "ScaleRandomElement\t" << o.scaleRandomElement << ";\n";
            ss << pfx << "Probability\t\t" << o.probability << ";\n";
            if (o.fadeStart > 0.0f)          ss << pfx << "FadeStart\t\t" << o.fadeStart << ";\n";
            if (o.fadeEnd > 0.0f)            ss << pfx << "FadeEnd\t\t\t" << o.fadeEnd << ";\n";
            if (o.zSpriteFadeStart > 0.0f)   ss << pfx << "ZSpriteFadeStart\t" << o.zSpriteFadeStart << ";\n";
            if (o.zSpriteFadeEnd > 0.0f)     ss << pfx << "ZSpriteFadeEnd\t\t" << o.zSpriteFadeEnd << ";\n";
            if (o.alphaIsBoolean)            ss << pfx << "AlphaIsBoolean\t\tTRUE;\n";
            if (o.alphaRef >= 0)             ss << pfx << "AlphaRef\t\t" << o.alphaRef << ";\n";
            if (o.castShadows)               ss << pfx << "CastShadows\t\tTRUE;\n";
            if (o.receiveShadows)            ss << pfx << "ReceiveShadows\t\tTRUE;\n";
            if (o.isRepeatedMesh)            ss << pfx << "IsRepeatedMesh\t\tTRUE;\n";
            if (o.hasLandscapeNormalLighting)ss << pfx << "HasLandscapeNormalLighting\tTRUE;\n";
            if (std::fabs(o.alphaMipBias) > 1e-4f) ss << pfx << "AlphaMipBias\t\t" << o.alphaMipBias << ";\n";
            if (o.hasWindSkew) {
                ss << pfx << "HasWindSkew\t\tTRUE;\n";
                ss << pfx << "WindSkewConstantFactor\t" << o.windSkewConstantFactor << ";\n";
                ss << pfx << "WindSkewRandomFactor\t" << o.windSkewRandomFactor << ";\n";
                ss << pfx << "WindSkewSpeedFactor\t" << o.windSkewSpeedFactor << ";\n";
            }
            if (o.slopeFadeStart > 0.0f)     ss << pfx << "SlopeFadeStart\t\t" << o.slopeFadeStart << ";\n";
            if (o.slopeFadeEnd > 0.0f)       ss << pfx << "SlopeFadeEnd\t\t" << o.slopeFadeEnd << ";\n";
            if (o.themeBlendThreshold > 0.0f)ss << pfx << "ThemeBlendThreshold\t" << o.themeBlendThreshold << ";\n";
            if (o.tiltToSlope)               ss << pfx << "TiltToSlope\t\tTRUE;\n";
        }
    }
    ss << "#end_definition\n";
    return ss.str();
}

// Upserts a #definition <defKind> <defName> ... #end_definition block in-place while preserving all other defs
inline bool UpsertDefBlockInFile(const std::string& path, const std::string& defKind, const std::string& defName, const std::string& newBlock) {
    std::string content;
    {
        std::ifstream in(path);
        if (in.is_open()) {
            std::ostringstream ss;
            ss << in.rdbuf();
            content = ss.str();
        }
    }

    auto toUpper = [](std::string s) {
        std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
        return s;
    };
    std::string wantKind = toUpper(defKind);
    std::string wantName = toUpper(defName);

    std::istringstream lines(content);
    std::ostringstream out;
    std::string line;
    bool inTarget = false;
    bool replaced = false;

    while (std::getline(lines, line)) {
        std::string trimmed = line;
        if (!trimmed.empty() && trimmed.back() == '\r') trimmed.pop_back();
        if (!inTarget) {
            std::istringstream ls(trimmed);
            std::string tok0, tok1, tok2;
            ls >> tok0 >> tok1 >> tok2;
            if (toUpper(tok0) == "#DEFINITION" && toUpper(tok1) == wantKind && toUpper(tok2) == wantName) {
                inTarget = true;
                replaced = true;
                out << newBlock;
                continue;
            }
            out << trimmed << "\n";
        }
        else {
            std::istringstream ls(trimmed);
            std::string tok0;
            ls >> tok0;
            if (toUpper(tok0) == "#END_DEFINITION") {
                inTarget = false;
            }
        }
    }

    if (!replaced) {
        out << "\n" << newBlock;
    }

    std::ofstream ofs(path, std::ios::binary | std::ios::trunc);
    if (!ofs.is_open()) return false;
    std::string finalStr = out.str();
    ofs.write(finalStr.data(), static_cast<std::streamsize>(finalStr.size()));
    return ofs.good();
}

inline bool SaveDirtyFloraBuilderDefs(FloraBuilderState& st, const std::string& gameRoot, std::string& outMsg) {
    if (!st.IsDirty()) return true;
    int savedThemes = 0, savedGens = 0;
    std::string themePath = ResolveDefPath(gameRoot, "engine_theme.def");
    std::string detailPath = ResolveDefPath(gameRoot, "engine_local_detail.def");

    auto& tm = egostb::ThemeManager::instance();
    for (const auto& tName : st.dirtyThemes) {
        if (const auto* d = tm.getTheme(tName)) {
            if (UpsertDefBlockInFile(themePath, "ENGINE_THEME", tName, FormatEngineThemeBlock(*d))) {
                ++savedThemes;
            }
        }
    }
    auto& ldm = egostb::LocalDetailManager::instance();
    for (const auto& gName : st.dirtyGenerators) {
        if (const auto* g = ldm.getGenerator(gName)) {
            if (UpsertDefBlockInFile(detailPath, "LOCAL_DETAIL_GENERATOR", gName, FormatLocalDetailBlock(*g))) {
                ++savedGens;
            }
        }
    }
    st.dirtyThemes.clear();
    st.dirtyGenerators.clear();
    outMsg = "Saved " + std::to_string(savedThemes) + " theme(s), " + std::to_string(savedGens) + " local detail def(s).";
    return true;
}

} // namespace flora_def_io

inline void DrawFloraBuilderLeftPane(
    FloraBuilderState& st,
    TerrainAssets& assets,
    LandscapeRenderer& previewRenderer,
    const std::string& gameRoot,
    bool& showRightPanel)
{
    auto& tm = egostb::ThemeManager::instance();
    auto& ldm = egostb::LocalDetailManager::instance();

    auto toLower = [](std::string s) {
        std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return s;
    };

    // Ensure a valid theme is selected
    if (st.selectedThemeName.empty() && !assets.allEngineThemes.empty()) {
        st.selectedThemeName = assets.allEngineThemes[0];
        st.needsPreviewRebuild = true;
    }

    auto markThemeDirty = [&]() {
        if (!st.selectedThemeName.empty()) st.dirtyThemes.insert(st.selectedThemeName);
        st.needsPreviewRebuild = true;
    };

    auto drawPlusBtn = [&](const char* id, const char* tip) -> bool {
        bool clicked = false;
        if (g_AddTexture) {
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(3.0f, 3.0f));
            clicked = ImGui::ImageButton(id, g_AddTexture, ImVec2(16, 16));
            ImGui::PopStyleVar();
        }
        else {
            clicked = ImGui::Button((std::string("+##") + id).c_str(), ImVec2(24.0f, 22.0f));
        }
        if (tip && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tip);
        return clicked;
    };

    // 1. ENGINE THEME SELECTOR + '+' ICON BUTTON (#2)
    ImGui::TextColored(ImVec4(0.95f, 0.82f, 0.45f, 1.0f), "Engine Theme");
    {
        float availW = ImGui::GetContentRegionAvail().x;
        ImGui::SetNextItemWidth(availW - 28.0f);
        if (ImGui::BeginCombo("##FB_ThemeSel", st.selectedThemeName.empty() ? "(None)" : st.selectedThemeName.c_str())) {
            ImGui::SetNextItemWidth(-1.0f);
            ImGui::InputTextWithHint("##FB_ThemeFlt", "Search themes...", st.themeFilter, sizeof(st.themeFilter));
            std::string fLow = toLower(st.themeFilter);
            auto allNames = tm.getAllThemeNames();
            std::sort(allNames.begin(), allNames.end());
            for (const auto& tn : allNames) {
                if (!fLow.empty() && toLower(tn).find(fLow) == std::string::npos) continue;
                bool sel = (tn == st.selectedThemeName);
                if (ImGui::Selectable(tn.c_str(), sel)) {
                    st.selectedThemeName = tn;
                    st.needsPreviewRebuild = true;
                    if (const auto* td = tm.getTheme(tn)) {
                        if (!td->localDetailGeneratorDef.empty()) showRightPanel = true;
                    }
                }
            }
            ImGui::EndCombo();
        }
        ImGui::SameLine(0.0f, 4.0f);
        if (drawPlusBtn("##FB_NewTh", "Create New Engine Theme")) {
            snprintf(st.newThemeName, sizeof(st.newThemeName), "GROUND_CUSTOM_THEME");
            st.openNewThemePopup = true;
        }
    }

    egostb::EngineThemeDef* themeDef = tm.getThemeMutable(st.selectedThemeName);
    if (themeDef) {
        if (st.selectedGenName != themeDef->localDetailGeneratorDef) {
            st.selectedGenName = themeDef->localDetailGeneratorDef;
            if (!st.selectedGenName.empty()) showRightPanel = true;
        }

        // Texture field helper with textures.big modal + thumbnail preview
        auto drawTexField = [&](const char* label, std::string& texField) {
            ImGui::PushID(label);
            ImGui::TextDisabled("%s", label);
            ID3D11ShaderResourceView* thumb = (!texField.empty()) ? assets.GetOrCreateStandaloneTextureSRV(texField) : nullptr;
            if (thumb) {
                ImGui::Image((ImTextureID)thumb, ImVec2(24, 24));
                ImGui::SameLine(0.0f, 6.0f);
            }
            float btnW = ImGui::GetContentRegionAvail().x - 24.0f;
            std::string btnLbl = (texField.empty() ? "(None)" : texField) + "##texBtn";
            if (ImGui::Button(btnLbl.c_str(), ImVec2((std::max)(40.0f, btnW), 22.0f))) {
                st.texPickerTarget = &texField;
                st.texPickerTitle = std::string("Select ") + label;
                st.texPickerSelected = texField;
                st.texPickerFilter[0] = '\0';
                if (st.texBankCache.empty()) {
                    st.texBankCache = egostb::BankResolver::instance().getAllTextureNames();
                    std::sort(st.texBankCache.begin(), st.texBankCache.end());
                }
                st.openTexPicker = true;
            }
            ImGui::SameLine(0.0f, 3.0f);
            if (ImGui::Button("X##clrTex", ImVec2(21.0f, 22.0f))) {
                texField.clear();
                markThemeDirty();
            }
            ImGui::PopID();
        };

        if (ImGui::CollapsingHeader("Theme Textures & Shading", ImGuiTreeNodeFlags_DefaultOpen)) {
            drawTexField("BaseTexture", themeDef->baseTexture);
            drawTexField("BackgroundTexture (64m)", themeDef->backgroundTexture);
            drawTexField("BaseBumpMap", themeDef->baseBumpMap);
            drawTexField("CliffBaseTexture", themeDef->cliffBaseTexture);
            drawTexField("CliffBackgroundTexture (64m)", themeDef->cliffBackgroundTexture);
            drawTexField("CliffBumpMap", themeDef->cliffBumpMap);
            ImGui::SetNextItemWidth(90.0f);
            if (ImGui::DragFloat("Base Self-Illum", &themeDef->baseSelfIllumination, 0.01f, 0.0f, 2.0f, "%.2f")) markThemeDirty();
            ImGui::SetNextItemWidth(90.0f);
            if (ImGui::DragFloat("Cliff Self-Illum", &themeDef->cliffSelfIllumination, 0.01f, 0.0f, 2.0f, "%.2f")) markThemeDirty();
            static const char* kWaterTypes[] = { "None (0)", "Lake (1)", "River (2)", "Sea (3)", "Reflective Sea (4)", "Non-Refl Sea (5)", "Old (6)", "Unused (7)", "Ice (8)" };
            ImGui::SetNextItemWidth(140.0f);
            if (ImGui::Combo("WaterType", &themeDef->waterType, kWaterTypes, 9)) markThemeDirty();
            if (themeDef->waterType > 0) {
                ImGui::SetNextItemWidth(90.0f);
                if (ImGui::DragFloat("WaterHeight", &themeDef->waterHeight, 0.05f, 0.0f, 32.0f, "%.2f m")) markThemeDirty();
            }
        }

        ImGui::Separator();
        // 2. LOCAL DETAIL GENERATOR SELECTOR + '+' ICON BUTTON (opens Right Inspector #5)
        ImGui::TextColored(ImVec4(0.95f, 0.82f, 0.45f, 1.0f), "Local Detail Generator");
        {
            float availW = ImGui::GetContentRegionAvail().x;
            ImGui::SetNextItemWidth(availW - 28.0f);
            if (ImGui::BeginCombo("##FB_GenSel", themeDef->localDetailGeneratorDef.empty() ? "(None)" : themeDef->localDetailGeneratorDef.c_str())) {
                ImGui::SetNextItemWidth(-1.0f);
                ImGui::InputTextWithHint("##FB_GenFlt", "Search local detail...", st.genFilter, sizeof(st.genFilter));
                std::string fLow = toLower(st.genFilter);
                if (ImGui::Selectable("(None)", themeDef->localDetailGeneratorDef.empty())) {
                    themeDef->localDetailGeneratorDef.clear();
                    st.selectedGenName.clear();
                    markThemeDirty();
                }
                auto allGens = ldm.getAllGeneratorNames();
                std::sort(allGens.begin(), allGens.end());
                for (const auto& gn : allGens) {
                    if (!fLow.empty() && toLower(gn).find(fLow) == std::string::npos) continue;
                    bool sel = (gn == themeDef->localDetailGeneratorDef);
                    if (ImGui::Selectable(gn.c_str(), sel)) {
                        themeDef->localDetailGeneratorDef = gn;
                        st.selectedGenName = gn;
                        showRightPanel = true;
                        markThemeDirty();
                    }
                }
                ImGui::EndCombo();
            }
            ImGui::SameLine(0.0f, 4.0f);
            if (drawPlusBtn("##FB_NewGen", "Create New Local Detail Generator")) {
                snprintf(st.newGenName, sizeof(st.newGenName), "LOCAL_DETAIL_CUSTOM");
                st.openNewGenPopup = true;
            }
        }
    }

    if (!st.statusMsg.empty()) {
        ImGui::Separator();
        ImGui::TextColored(ImVec4(0.65f, 0.92f, 0.65f, 1.0f), "%s", st.statusMsg.c_str());
    }

    // ---- MODALS ----
    if (st.openNewThemePopup) { ImGui::OpenPopup("New Engine Theme##FB_NT"); st.openNewThemePopup = false; }
    if (ImGui::BeginPopupModal("New Engine Theme##FB_NT", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::Text("New Engine Theme Name:");
        ImGui::SetNextItemWidth(260.0f);
        ImGui::InputText("##FB_NewThName", st.newThemeName, sizeof(st.newThemeName));
        if (ImGui::Button("Create", ImVec2(120, 0))) {
            std::string nm = st.newThemeName;
            if (!nm.empty()) {
                egostb::EngineThemeDef nd;
                nd.name = nm;
                if (const auto* cur = tm.getTheme(st.selectedThemeName)) {
                    nd = *cur;
                    nd.name = nm;
                }
                tm.upsertTheme(nd);
                if (std::find(assets.allEngineThemes.begin(), assets.allEngineThemes.end(), nm) == assets.allEngineThemes.end()) {
                    assets.allEngineThemes.push_back(nm);
                }
                st.selectedThemeName = nm;
                st.dirtyThemes.insert(nm);
                st.needsPreviewRebuild = true;
            }
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(120, 0))) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }

    if (st.openNewGenPopup) { ImGui::OpenPopup("New Local Detail Generator##FB_NG"); st.openNewGenPopup = false; }
    if (ImGui::BeginPopupModal("New Local Detail Generator##FB_NG", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::Text("New Local Detail Generator Name:");
        ImGui::SetNextItemWidth(260.0f);
        ImGui::InputText("##FB_NewGenName", st.newGenName, sizeof(st.newGenName));
        if (ImGui::Button("Create", ImVec2(120, 0))) {
            std::string nm = st.newGenName;
            if (!nm.empty()) {
                egostb::LocalDetailGeneratorDef ng;
                ng.name = nm;
                egostb::LocalDetailLayerDef l0;
                l0.spacingFromLayer.push_back(2.5f);
                ng.layers.push_back(std::move(l0));
                ldm.upsertGenerator(ng);
                if (themeDef) {
                    themeDef->localDetailGeneratorDef = nm;
                    st.dirtyThemes.insert(themeDef->name);
                }
                st.selectedGenName = nm;
                st.dirtyGenerators.insert(nm);
                showRightPanel = true;
                FloraRenderer::ClearPlacementGridCache(nm);
                st.needsPreviewRebuild = true;
            }
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(120, 0))) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }

    // Texture Picker Modal (matching textures.big preview modal from Lighting Mode)
    if (st.openTexPicker) { ImGui::OpenPopup("Select Texture##FB_TexPick"); st.openTexPicker = false; }
    ImGui::SetNextWindowSize(ImVec2(660, 480), ImGuiCond_Appearing);
    if (ImGui::BeginPopupModal("Select Texture##FB_TexPick", nullptr)) {
        ImGui::TextColored(ImVec4(0.95f, 0.82f, 0.45f, 1.0f), "%s", st.texPickerTitle.c_str());
        ImGui::SetNextItemWidth(-1.0f);
        ImGui::InputTextWithHint("##FB_TexFlt", "Search textures.big...", st.texPickerFilter, sizeof(st.texPickerFilter));
        std::string fLow = toLower(st.texPickerFilter);

        float bodyH = ImGui::GetContentRegionAvail().y - 36.0f;
        if (ImGui::BeginChild("##FB_TexList", ImVec2(320.0f, bodyH), true)) {
            int shown = 0;
            for (const auto& tn : st.texBankCache) {
                if (!fLow.empty() && toLower(tn).find(fLow) == std::string::npos) continue;
                bool sel = (tn == st.texPickerSelected);
                if (ImGui::Selectable(tn.c_str(), sel)) st.texPickerSelected = tn;
                if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && st.texPickerTarget) {
                    *st.texPickerTarget = tn;
                    markThemeDirty();
                    ImGui::CloseCurrentPopup();
                }
                if (++shown >= 500) break;
            }
        }
        ImGui::EndChild();
        ImGui::SameLine();
        if (ImGui::BeginChild("##FB_TexPrev", ImVec2(0.0f, bodyH), true)) {
            if (!st.texPickerSelected.empty()) {
                ImGui::TextWrapped("%s", st.texPickerSelected.c_str());
                ImGui::Separator();
                if (ID3D11ShaderResourceView* srv = assets.GetOrCreateStandaloneTextureSRV(st.texPickerSelected)) {
                    float sz = (std::min)(ImGui::GetContentRegionAvail().x, ImGui::GetContentRegionAvail().y) - 8.0f;
                    sz = (std::max)(64.0f, sz);
                    ImGui::Image((ImTextureID)srv, ImVec2(sz, sz));
                }
            }
        }
        ImGui::EndChild();

        if (ImGui::Button("Apply", ImVec2(120, 0))) {
            if (st.texPickerTarget && !st.texPickerSelected.empty()) {
                *st.texPickerTarget = st.texPickerSelected;
                markThemeDirty();
            }
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(120, 0))) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }

    // Trigger live preview map rebuild whenever any theme/local detail parameter changed (hill locked at 7.5m #1)
    if (st.needsPreviewRebuild && !st.selectedThemeName.empty()) {
        st.needsPreviewRebuild = false;
        previewRenderer.LoadSyntheticPreviewMap(st.selectedThemeName, FloraBuilderState::kLockedHillHeight, &assets, !st.previewCameraInitialized);
        st.previewCameraInitialized = true;
    }
}

// Right Inspector for Flora Builder Mode: Local Detail Layers & Objects editor (#5)
inline void DrawFloraBuilderRightPane(FloraBuilderState& st) {
    auto& ldm = egostb::LocalDetailManager::instance();
    auto toLower = [](std::string s) {
        std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return s;
    };
    auto markGenDirty = [&]() {
        if (!st.selectedGenName.empty()) {
            st.dirtyGenerators.insert(st.selectedGenName);
            FloraRenderer::ClearPlacementGridCache(st.selectedGenName);
        }
        st.needsPreviewRebuild = true;
    };

    egostb::LocalDetailGeneratorDef* genDef = ldm.getGeneratorMutable(st.selectedGenName);
    if (!genDef) {
        ImGui::TextDisabled("Select a Local Detail Generator on the left.");
        return;
    }

    ImGui::TextColored(ImVec4(0.95f, 0.82f, 0.45f, 1.0f), "%s", genDef->name.c_str());
    ImGui::SameLine(ImGui::GetContentRegionAvail().x + ImGui::GetCursorPosX() - 24.0f);
    bool addLayer = false;
    if (g_AddTexture) {
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(3.0f, 3.0f));
        addLayer = ImGui::ImageButton("##FB_AddLayerBtn", g_AddTexture, ImVec2(16, 16));
        ImGui::PopStyleVar();
    }
    else {
        addLayer = ImGui::SmallButton("+##FB_AddLayerBtn");
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Add Local Detail Layer");
    if (addLayer) {
        egostb::LocalDetailLayerDef nl;
        nl.spacingFromLayer.assign(genDef->layers.size() + 1, 2.5f);
        genDef->layers.push_back(std::move(nl));
        markGenDirty();
    }
    ImGui::Separator();

    int removeLayerIdx = -1;
    for (size_t li = 0; li < genDef->layers.size(); ++li) {
        auto& layer = genDef->layers[li];
        ImGui::PushID(static_cast<int>(li) + 5000);
        char lHdr[64];
        snprintf(lHdr, sizeof(lHdr), "Layer %zu (%zu objects)###FBL_%zu", li, layer.objects.size(), li);
        bool openL = ImGui::CollapsingHeader(lHdr, li == 0 ? ImGuiTreeNodeFlags_DefaultOpen : 0);
        ImGui::SameLine(ImGui::GetContentRegionAvail().x + ImGui::GetCursorPosX() - 22.0f);
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.55f, 0.16f, 0.16f, 0.9f));
        if (ImGui::SmallButton("-##rmL")) removeLayerIdx = static_cast<int>(li);
        ImGui::PopStyleColor();

        if (openL) {
            if (layer.spacingFromLayer.size() <= li) layer.spacingFromLayer.resize(li + 1, 2.0f);
            for (size_t si = 0; si < layer.spacingFromLayer.size(); ++si) {
                char slbl[48];
                snprintf(slbl, sizeof(slbl), "Spacing[%zu] (m)", si);
                ImGui::SetNextItemWidth(95.0f);
                if (ImGui::DragFloat(slbl, &layer.spacingFromLayer[si], 0.05f, 0.25f, 32.0f, "%.2f")) {
                    markGenDirty();
                }
            }

            bool addObj = false;
            if (g_AddTexture) {
                ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(2.0f, 2.0f));
                addObj = ImGui::ImageButton("##FB_AddObjBtn", g_AddTexture, ImVec2(14, 14));
                ImGui::PopStyleVar();
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("Add Flora Object to Layer");
            }
            else {
                addObj = ImGui::SmallButton("+##FB_AddObjBtn");
            }
            if (addObj) {
                egostb::LocalDetailObjectDef no;
                no.scale = 1.0f;
                no.probability = 0.5f;
                no.fadeStart = 20.0f;
                no.fadeEnd = 26.0f;
                no.alphaRef = 128;
                no.alphaIsBoolean = true;
                no.hasLandscapeNormalLighting = true;
                layer.objects.push_back(std::move(no));
                markGenDirty();
            }

            int removeObjIdx = -1;
            for (size_t oi = 0; oi < layer.objects.size(); ++oi) {
                auto& obj = layer.objects[oi];
                ImGui::PushID(static_cast<int>(oi) + 100);
                char oHdr[128];
                snprintf(oHdr, sizeof(oHdr), "[%zu] %s###FBO_%zu", oi, obj.mesh.empty() ? "(No Mesh)" : obj.mesh.c_str(), oi);
                bool openO = ImGui::TreeNodeEx(oHdr, ImGuiTreeNodeFlags_SpanAvailWidth);
                ImGui::SameLine(ImGui::GetContentRegionAvail().x + ImGui::GetCursorPosX() - 22.0f);
                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.55f, 0.16f, 0.16f, 0.9f));
                if (ImGui::SmallButton("-##rmO")) removeObjIdx = static_cast<int>(oi);
                ImGui::PopStyleColor();

                if (openO) {
                    auto drawMeshPick = [&](const char* mLbl, std::string& field) {
                        ImGui::PushID(mLbl);
                        ImGui::TextDisabled("%s", mLbl);
                        float bw = ImGui::GetContentRegionAvail().x - 24.0f;
                        std::string bTxt = (field.empty() ? "(None)" : field) + "##mPick";
                        if (ImGui::Button(bTxt.c_str(), ImVec2((std::max)(40.0f, bw), 20.0f))) {
                            st.meshPickerTarget = &field;
                            st.meshPickerTitle = std::string("Select ") + mLbl;
                            st.meshPickerSelected = field;
                            st.meshPickerFilter[0] = '\0';
                            if (st.meshBankCache.empty()) {
                                st.meshBankCache = egostb::BankResolver::instance().getAllMeshNames();
                                std::sort(st.meshBankCache.begin(), st.meshBankCache.end());
                            }
                            st.openMeshPicker = true;
                        }
                        ImGui::SameLine(0.0f, 3.0f);
                        if (ImGui::Button("X##clrM", ImVec2(21.0f, 20.0f))) {
                            field.clear();
                            markGenDirty();
                        }
                        ImGui::PopID();
                    };

                    drawMeshPick("Mesh", obj.mesh);
                    drawMeshPick("ShadowMesh", obj.shadowMesh);
                    ImGui::SetNextItemWidth(85.0f);
                    if (ImGui::DragFloat("Scale", &obj.scale, 0.02f, 0.05f, 10.0f, "%.2f")) markGenDirty();
                    ImGui::SetNextItemWidth(85.0f);
                    if (ImGui::DragFloat("Scale Rand", &obj.scaleRandomElement, 0.02f, 0.0f, 5.0f, "%.2f")) markGenDirty();
                    ImGui::SetNextItemWidth(85.0f);
                    if (ImGui::DragFloat("Probability", &obj.probability, 0.02f, 0.0f, 1.0f, "%.2f")) markGenDirty();
                    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Relative weight vs other objects in this layer (1 object > 0 fills 100%% of layer slots, matching vanilla Fable).");
                    ImGui::SetNextItemWidth(85.0f);
                    if (ImGui::DragFloat("Blend Thresh", &obj.themeBlendThreshold, 0.01f, 0.0f, 1.0f, "%.2f")) markGenDirty();
                    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Minimum theme blend weight (0..1) required to spawn (visible on the left blend strip).");
                    ImGui::SetNextItemWidth(85.0f);
                    if (ImGui::DragFloat("Slope Start", &obj.slopeFadeStart, 0.01f, 0.0f, 1.0f, "%.2f")) markGenDirty();
                    if (ImGui::IsItemHovered()) ImGui::SetTooltip("cos(slope): 0% spawn below this value (0 = vertical cliff, 1 = flat). Requires Slope End > Slope Start.");
                    ImGui::SetNextItemWidth(85.0f);
                    if (ImGui::DragFloat("Slope End", &obj.slopeFadeEnd, 0.01f, 0.0f, 1.0f, "%.2f")) markGenDirty();
                    if (ImGui::IsItemHovered()) ImGui::SetTooltip("cos(slope): 100% spawn above this value (must be > Slope Start).");
                    ImGui::SetNextItemWidth(85.0f);
                    if (ImGui::DragFloat("Fade Start", &obj.fadeStart, 0.5f, 0.0f, 250.0f, "%.1f m")) markGenDirty();
                    ImGui::SetNextItemWidth(85.0f);
                    if (ImGui::DragFloat("Fade End", &obj.fadeEnd, 0.5f, 0.0f, 300.0f, "%.1f m")) markGenDirty();
                    ImGui::SetNextItemWidth(85.0f);
                    if (ImGui::DragInt("AlphaRef", &obj.alphaRef, 1, -1, 255)) markGenDirty();

                    if (ImGui::Checkbox("Tilt To Slope", &obj.tiltToSlope)) markGenDirty();
                    if (ImGui::Checkbox("Cast Shadows", &obj.castShadows)) markGenDirty();
                    if (ImGui::Checkbox("Receive Shadows", &obj.receiveShadows)) markGenDirty();
                    if (ImGui::Checkbox("Is Repeated Mesh", &obj.isRepeatedMesh)) markGenDirty();
                    if (ImGui::Checkbox("Landscape Normal Lighting", &obj.hasLandscapeNormalLighting)) markGenDirty();
                    if (ImGui::Checkbox("Alpha Is Boolean", &obj.alphaIsBoolean)) markGenDirty();
                    if (ImGui::Checkbox("Has Wind Skew", &obj.hasWindSkew)) markGenDirty();
                    if (obj.hasWindSkew) {
                        ImGui::SetNextItemWidth(85.0f);
                        if (ImGui::DragFloat("Wind Const", &obj.windSkewConstantFactor, 0.02f, 0.0f, 5.0f, "%.2f")) markGenDirty();
                        ImGui::SetNextItemWidth(85.0f);
                        if (ImGui::DragFloat("Wind Rand", &obj.windSkewRandomFactor, 0.02f, 0.0f, 5.0f, "%.2f")) markGenDirty();
                        ImGui::SetNextItemWidth(85.0f);
                        if (ImGui::DragFloat("Wind Speed", &obj.windSkewSpeedFactor, 0.02f, 0.0f, 5.0f, "%.2f")) markGenDirty();
                    }
                    ImGui::TreePop();
                }
                ImGui::PopID();
            }
            if (removeObjIdx >= 0 && removeObjIdx < static_cast<int>(layer.objects.size())) {
                layer.objects.erase(layer.objects.begin() + removeObjIdx);
                markGenDirty();
            }
        }
        ImGui::PopID();
    }
    if (removeLayerIdx >= 0 && removeLayerIdx < static_cast<int>(genDef->layers.size())) {
        genDef->layers.erase(genDef->layers.begin() + removeLayerIdx);
        markGenDirty();
    }

    // Mesh Picker Modal (from graphics.big)
    if (st.openMeshPicker) { ImGui::OpenPopup("Select Flora Mesh##FB_MeshPick"); st.openMeshPicker = false; }
    ImGui::SetNextWindowSize(ImVec2(520, 440), ImGuiCond_Appearing);
    if (ImGui::BeginPopupModal("Select Flora Mesh##FB_MeshPick", nullptr)) {
        ImGui::TextColored(ImVec4(0.95f, 0.82f, 0.45f, 1.0f), "%s", st.meshPickerTitle.c_str());
        ImGui::SetNextItemWidth(-1.0f);
        ImGui::InputTextWithHint("##FB_MeshFlt", "Search graphics.big meshes...", st.meshPickerFilter, sizeof(st.meshPickerFilter));
        std::string fLow = toLower(st.meshPickerFilter);

        float bodyH = ImGui::GetContentRegionAvail().y - 36.0f;
        if (ImGui::BeginChild("##FB_MeshList", ImVec2(0.0f, bodyH), true)) {
            int shown = 0;
            for (const auto& mn : st.meshBankCache) {
                if (!fLow.empty() && toLower(mn).find(fLow) == std::string::npos) continue;
                bool sel = (mn == st.meshPickerSelected);
                if (ImGui::Selectable(mn.c_str(), sel)) st.meshPickerSelected = mn;
                if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && st.meshPickerTarget) {
                    *st.meshPickerTarget = mn;
                    markGenDirty();
                    ImGui::CloseCurrentPopup();
                }
                if (++shown >= 500) break;
            }
        }
        ImGui::EndChild();

        if (ImGui::Button("Apply", ImVec2(120, 0))) {
            if (st.meshPickerTarget && !st.meshPickerSelected.empty()) {
                *st.meshPickerTarget = st.meshPickerSelected;
                markGenDirty();
            }
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(120, 0))) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
}

} // namespace WorldEditor
