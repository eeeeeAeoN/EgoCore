#pragma once
#include "imgui.h"
#include <atomic>
#include <thread>
#include <mutex>
#include <vector>
#include <string>
#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <filesystem>
#include "ModManagerBackend.h"
#include "ModManagerCompiler.h"

enum class EAppState;
extern EAppState g_CurrentAppState;
extern std::string g_SuccessMessage;
extern bool g_ShowSuccessPopup;
extern ImFont* g_TitleFont;
inline int g_ModToDeleteIndex = -1;
inline bool g_TriggerDeleteModPopup = false;
inline bool g_ShowModPackageWindow = false;
inline char g_ModNameBuffer[128] = "";

extern ImTextureID g_SearchTexture;
static bool s_SearchActive = false;
static char s_SearchText[256] = "";

// Dedicated background for the Mod Manager screen (night forest concept art).
// Load this the same way g_BackgroundTexture is loaded elsewhere (e.g. on startup
// or when entering ModsManager state), pointing at "Assets/ModManagerBackground.png".
extern ID3D11ShaderResourceView* g_ModManagerBgTexture;
extern int g_ModManagerBgWidth;
extern int g_ModManagerBgHeight;

static std::unordered_map<ImGuiID, float> s_CardHoverTimers;

// ModEntry has no single "type" field - it's expressed as a set of booleans
// (IsCoreMod / HasDll / IsAssetMod / IsDefMod / IsTngMod / IsFSEMod). Build a short display tag from them.
static std::string BuildModTypeString(const ModEntry& mod) {
    std::vector<std::string> tags;
    if (mod.IsCoreMod) tags.push_back("Core Utility");
    if (mod.HasDll) tags.push_back("DLL Hook");
    if (mod.IsFSEMod) tags.push_back("Script Extender");
    if (mod.IsAssetMod) tags.push_back("Asset Mod");
    if (mod.IsDefMod) tags.push_back("Definition Mod");
    if (mod.IsTngMod) tags.push_back("World Edit");
    if (tags.empty()) return "Unknown";

    std::string out;
    for (size_t i = 0; i < tags.size(); i++) {
        out += tags[i];
        if (i + 1 < tags.size()) out += ", ";
    }
    return out;
}

// Per-tag label + color pairs for drawing individual colored pill badges.
struct ModTagInfo { const char* Label; ImU32 Color; };

static std::vector<ModTagInfo> GetModTags(const ModEntry& mod) {
    std::vector<ModTagInfo> tags;
    if (mod.IsCoreMod)  tags.push_back({"Core Utility",     IM_COL32(219, 68, 68, 255)});
    if (mod.HasDll)     tags.push_back({"DLL Hook",          IM_COL32(151, 79, 255, 255)});
    if (mod.IsFSEMod)   tags.push_back({"Script Extender",   IM_COL32(255, 140, 50, 255)});
    if (mod.IsAssetMod) tags.push_back({"Asset Mod",         IM_COL32(70, 140, 230, 255)});
    if (mod.IsDefMod)   tags.push_back({"Definition Mod",    IM_COL32(224, 196, 60, 255)});
    if (mod.IsTngMod)   tags.push_back({"World Edit",        IM_COL32(90, 200, 120, 255)});
    if (tags.empty())   tags.push_back({"Unknown",           IM_COL32(140, 145, 155, 255)});
    return tags;
}

// Draw colored pill badges on mod cards
static void DrawModCardBadges(ImDrawList* dl, ImVec2 startPos, const ModEntry& mod, float maxWidth) {
    ImFont* font = ImGui::GetFont();
    float fontSize = ImGui::GetFontSize() * 0.78f;
    auto tags = GetModTags(mod);

    float padX = 6.0f;
    float padY = 2.0f;
    float rounding = 3.0f;
    ImVec2 curPos = startPos;

    for (const auto& tag : tags) {
        ImVec2 txtSize = font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, tag.Label);
        float pillW = txtSize.x + padX * 2.0f;
        float pillH = txtSize.y + padY * 2.0f;

        if (curPos.x + pillW > maxWidth) break;

        ImVec2 bMin = curPos;
        ImVec2 bMax = ImVec2(curPos.x + pillW, curPos.y + pillH);

        float alphaMult = mod.IsEnabled ? 1.0f : 0.65f;
        uint32_t bgA = (uint32_t)(0x2C * alphaMult);
        uint32_t borderA = (uint32_t)(0x99 * alphaMult);
        uint32_t textA = (uint32_t)(0xF0 * alphaMult);

        ImU32 bgCol = (tag.Color & 0x00FFFFFF) | (bgA << 24);
        ImU32 borderCol = (tag.Color & 0x00FFFFFF) | (borderA << 24);
        ImU32 textCol = (tag.Color & 0x00FFFFFF) | (textA << 24);

        dl->AddRectFilled(bMin, bMax, bgCol, rounding);
        dl->AddRect(bMin, bMax, borderCol, rounding, 0, 1.0f);
        dl->AddText(font, fontSize, ImVec2(bMin.x + padX, bMin.y + padY), textCol, tag.Label);

        curPos.x = bMax.x + 5.0f;
    }
}

// The type color regardless of enabled state - used to preview what the toggle
// switches "on" to, since GetModAccentColor() below collapses disabled mods to gray.
static ImU32 GetModTypeColor(const ModEntry& mod) {
    if (mod.IsCoreMod)  return IM_COL32(219, 68, 68, 255);     // Core - red (highest)
    if (mod.HasDll)     return IM_COL32(151, 79, 255, 255);    // DLL - purple
    if (mod.IsFSEMod)   return IM_COL32(255, 140, 50, 255);    // FSE - orange
    if (mod.IsTngMod)   return IM_COL32(90, 200, 120, 255);    // Tng - green
    if (mod.IsAssetMod) return IM_COL32(70, 140, 230, 255);    // Asset - blue
    if (mod.IsDefMod)   return IM_COL32(224, 196, 60, 255);    // Def - yellow
    return IM_COL32(140, 145, 155, 255);                       // Fallback
}

// Card accent color by mod type. Ties resolve by priority: Core > DLL > FSE > Tng > Asset > Def.
// Disabled always overrides to neutral gray regardless of type.
static ImU32 GetModAccentColor(const ModEntry& mod) {
    if (!mod.IsEnabled) return IM_COL32(100, 104, 114, 255);   // Disabled - neutral gray
    return GetModTypeColor(mod);
}

// ============================================================================
//  VISUAL HELPERS
// ============================================================================

// Low-level helper for drawing an arbitrary (possibly rotated) gradient quad,
// used by the god ray effect since ImDrawList's built-in rect gradient can't rotate.
static void AddGradientQuad(ImDrawList* dl, ImVec2 p1, ImVec2 p2, ImVec2 p3, ImVec2 p4,
    ImU32 col1, ImU32 col2, ImU32 col3, ImU32 col4) {
    dl->PrimReserve(6, 4);
    ImDrawIdx idx = (ImDrawIdx)dl->_VtxCurrentIdx;
    dl->PrimWriteIdx(idx); dl->PrimWriteIdx(idx + 1); dl->PrimWriteIdx(idx + 2);
    dl->PrimWriteIdx(idx); dl->PrimWriteIdx(idx + 2); dl->PrimWriteIdx(idx + 3);
    ImVec2 uv = ImGui::GetFontTexUvWhitePixel();
    dl->PrimWriteVtx(p1, uv, col1);
    dl->PrimWriteVtx(p2, uv, col2);
    dl->PrimWriteVtx(p3, uv, col3);
    dl->PrimWriteVtx(p4, uv, col4);
}

// Soft moonlit god rays, anchored at the top-right corner, traveling toward the
// bottom-left at a shallow ~30 degree angle. Drawn behind the vignette so the
// screen edges still darken naturally.
static void DrawGodRays(ImVec2 displaySize) {
    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    float time = (float)ImGui::GetTime();

    // Origin sits just outside the top-right corner so the rays feel like they're
    // coming from an off-screen moon rather than a hard point on the canvas.
    ImVec2 origin = ImVec2(displaySize.x * 1.08f, -displaySize.y * 0.10f);

    // 30 degrees measured down from horizontal, traveling toward the bottom-left.
    const float angleRad = 30.0f * (3.14159265f / 180.0f);
    ImVec2 dir = ImVec2(-cosf(angleRad), sinf(angleRad));
    ImVec2 perp = ImVec2(-dir.y, dir.x);

    float rayLength = sqrtf(displaySize.x * displaySize.x + displaySize.y * displaySize.y) * 1.15f;
    float breathe = 0.80f + 0.20f * sinf(time * 0.30f); // slow, subtle opacity breathing

    struct RayDef { float offsetPerp; float startWidth; float endWidth; float baseAlpha; };
    RayDef rays[3] = {
        { -90.0f,  14.0f, 300.0f, 0.15f },
        {  30.0f,   8.0f, 190.0f, 0.10f },
        { 150.0f,   6.0f, 130.0f, 0.07f },
    };

    const int segments = 8;
    for (const auto& ray : rays) {
        ImVec2 rayOrigin = ImVec2(origin.x + perp.x * ray.offsetPerp, origin.y + perp.y * ray.offsetPerp);

        for (int s = 0; s < segments; s++) {
            float t0 = (float)s / segments;
            float t1 = (float)(s + 1) / segments;

            float w0 = ray.startWidth + (ray.endWidth - ray.startWidth) * t0;
            float w1 = ray.startWidth + (ray.endWidth - ray.startWidth) * t1;

            float a0 = ray.baseAlpha * breathe * (1.0f - t0) * (1.0f - t0);
            float a1 = ray.baseAlpha * breathe * (1.0f - t1) * (1.0f - t1);
            if (s == 0) a0 *= 0.35f; // soften the origin so it isn't a hard edge

            ImVec2 c0 = ImVec2(rayOrigin.x + dir.x * rayLength * t0, rayOrigin.y + dir.y * rayLength * t0);
            ImVec2 c1 = ImVec2(rayOrigin.x + dir.x * rayLength * t1, rayOrigin.y + dir.y * rayLength * t1);

            ImVec2 p1 = ImVec2(c0.x + perp.x * w0 * 0.5f, c0.y + perp.y * w0 * 0.5f);
            ImVec2 p2 = ImVec2(c1.x + perp.x * w1 * 0.5f, c1.y + perp.y * w1 * 0.5f);
            ImVec2 p3 = ImVec2(c1.x - perp.x * w1 * 0.5f, c1.y - perp.y * w1 * 0.5f);
            ImVec2 p4 = ImVec2(c0.x - perp.x * w0 * 0.5f, c0.y - perp.y * w0 * 0.5f);

            // Cool pale moonlight tint to suit a night forest scene.
            ImU32 col0 = IM_COL32(210, 224, 255, (int)(a0 * 255.0f));
            ImU32 col1c = IM_COL32(210, 224, 255, (int)(a1 * 255.0f));

            AddGradientQuad(dl, p1, p2, p3, p4, col0, col1c, col1c, col0);
        }
    }
}

// Small ImVec4 lerp helper (ImLerp lives in imgui_internal.h, which we don't include)
static ImVec4 LerpColor(const ImVec4& a, const ImVec4& b, float t) {
    return ImVec4(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t, a.w + (b.w - a.w) * t);
}

// Hand-drawn pill toggle switch, styled to match the card system rather than
// looking like a default ImGui checkbox dropped into a stylized card.
static bool DrawModToggle(const char* id, bool* value, ImU32 onColorU32) {
    ImGuiID id_hash = ImGui::GetID(id);
    ImVec2 pos = ImGui::GetCursorScreenPos();
    ImVec2 size(38.0f, 20.0f);

    bool clicked = ImGui::InvisibleButton(id, size);
    bool hovered = ImGui::IsItemHovered();
    if (clicked) *value = !*value;

    static std::unordered_map<ImGuiID, float> s_AnimT;
    float& t = s_AnimT[id_hash];
    float target = *value ? 1.0f : 0.0f;
    t += (target - t) * (std::min)(1.0f, ImGui::GetIO().DeltaTime * 14.0f);
    if (fabsf(t - target) < 0.001f) t = target;

    ImDrawList* dl = ImGui::GetWindowDrawList();
    float rounding = size.y * 0.5f;

    ImVec4 offColF(0.20f, 0.21f, 0.25f, 1.0f);
    ImVec4 onColF = ImGui::ColorConvertU32ToFloat4(onColorU32);
    ImVec4 trackColF = LerpColor(offColF, onColF, t);
    if (hovered) { trackColF.x += 0.06f; trackColF.y += 0.06f; trackColF.z += 0.06f; }
    ImU32 trackCol = ImGui::ColorConvertFloat4ToU32(trackColF);

    dl->AddRectFilled(pos, ImVec2(pos.x + size.x, pos.y + size.y), trackCol, rounding);
    dl->AddRect(pos, ImVec2(pos.x + size.x, pos.y + size.y), IM_COL32(0, 0, 0, 130), rounding);

    // Soft glow once mostly "on"
    if (t > 0.05f) {
        ImU32 glowCol = (onColorU32 & 0x00FFFFFF) | ((uint32_t)(t * 90.0f) << 24);
        dl->AddRect(ImVec2(pos.x - 1.5f, pos.y - 1.5f), ImVec2(pos.x + size.x + 1.5f, pos.y + size.y + 1.5f),
            glowCol, rounding + 1.5f, 0, 1.5f);
    }

    float knobR = (size.y * 0.5f) - 2.5f;
    float knobX = pos.x + 2.5f + knobR + (size.x - size.y) * t;
    float knobY = pos.y + size.y * 0.5f;
    dl->AddCircleFilled(ImVec2(knobX, knobY), knobR, IM_COL32(245, 247, 250, 255), 16);

    return clicked;
}

// Small hand-drawn drag grip (2x3 dot grid) to replace the plain ":::" text.
static void DrawDragGrip(ImDrawList* dl, ImVec2 topLeft, ImU32 col) {
    for (int row = 0; row < 3; row++) {
        for (int col_i = 0; col_i < 2; col_i++) {
            ImVec2 c(topLeft.x + col_i * 6.0f, topLeft.y + row * 6.0f);
            dl->AddCircleFilled(c, 1.4f, col, 8);
        }
    }
}

// Accent-colored button matching the card system, used for header actions
// instead of default ImGui button coloring.
static bool DrawAccentButton(const char* label, ImVec2 size, ImVec4 baseCol, ImVec4 hoverCol) {
    ImGui::PushStyleColor(ImGuiCol_Button, baseCol);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, hoverCol);
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, hoverCol);
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 6.0f);
    bool pressed = ImGui::Button(label, size);
    ImGui::PopStyleVar();
    ImGui::PopStyleColor(3);
    return pressed;
}

inline void DrawModManagerWindow() {
    static int s_SelectedModIndex = -1;
    ImGuiIO& io = ImGui::GetIO();

    // Reset layout viewport
    ImGui::SetNextWindowPos(ImVec2(0, 0));
    ImGui::SetNextWindowSize(io.DisplaySize);

    ImVec2 displaySize = io.DisplaySize;

    // --- 1. STATIC BACKGROUND, GOD RAYS & VIGNETTE ---
    if (g_ModManagerBgTexture && g_ModManagerBgWidth > 0 && g_ModManagerBgHeight > 0) {
        ImDrawList* bgDrawList = ImGui::GetBackgroundDrawList();

        float scaledWidth = displaySize.x;
        float aspect = (float)g_ModManagerBgHeight / (float)g_ModManagerBgWidth;
        float scaledHeight = scaledWidth * aspect;

        bgDrawList->AddImage((ImTextureID)g_ModManagerBgTexture, ImVec2(0.0f, 0.0f), ImVec2(scaledWidth, scaledHeight));
        bgDrawList->AddRectFilled(ImVec2(0, 0), displaySize, IM_COL32(10, 12, 16, 130));
        DrawGodRays(displaySize);

        float vignetteSize = 220.0f;
        ImU32 colDark = IM_COL32(0, 0, 0, 240);
        ImU32 colClear = IM_COL32(0, 0, 0, 0);

        bgDrawList->AddRectFilledMultiColor(ImVec2(0, 0), ImVec2(displaySize.x, vignetteSize), colDark, colDark, colClear, colClear);
        bgDrawList->AddRectFilledMultiColor(ImVec2(0, displaySize.y - vignetteSize), displaySize, colClear, colClear, colDark, colDark);
        bgDrawList->AddRectFilledMultiColor(ImVec2(0, 0), ImVec2(vignetteSize, displaySize.y), colDark, colClear, colClear, colDark);
        bgDrawList->AddRectFilledMultiColor(ImVec2(displaySize.x - vignetteSize, 0), displaySize, colClear, colDark, colDark, colClear);
    }

    // --- 2. MAIN WINDOW CONTAINER ---
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.00f, 0.00f, 0.00f, 0.00f));
    if (ImGui::Begin("Mod Manager UI", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings)) {

        // HEADER BAR (unchanged)
        ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.07f, 0.08f, 0.11f, 0.85f));
        ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 8.0f);
        ImGui::BeginChild("##ModManagerHeader", ImVec2(0, 56.0f), true);

        ImDrawList* drawList = ImGui::GetWindowDrawList();
        ImVec2 headerPos = ImGui::GetWindowPos();
        ImVec2 headerSize = ImGui::GetWindowSize();

        drawList->AddRectFilledMultiColor(
            headerPos, ImVec2(headerPos.x + headerSize.x, headerPos.y + 3.0f),
            IM_COL32(242, 193, 78, 255), IM_COL32(138, 79, 255, 255),
            IM_COL32(138, 79, 255, 255), IM_COL32(242, 193, 78, 255)
        );

        ImGui::SetCursorPosY(12.0f);
        ImGui::Indent(16.0f);

        if (g_TitleFont) ImGui::PushFont(g_TitleFont);
        ImGui::TextColored(ImVec4(0.95f, 0.82f, 0.45f, 1.0f), "MOD MANAGER");
        if (g_TitleFont) ImGui::PopFont();

        ImGui::SameLine();
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 4.0f);
        ImGui::TextDisabled("| Drag mods to adjust priority load order");
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() - 4.0f);

        const float btnSize = 24.0f;
        const float inputWidth = 180.0f;
        const float spacing = 8.0f;

        float searchAreaWidth = 0.0f;
        if (g_SearchTexture) searchAreaWidth += btnSize + spacing;
        else searchAreaWidth += ImGui::CalcTextSize("Search").x + spacing;

        if (s_SearchActive) {
            searchAreaWidth += inputWidth + spacing;
        }

        bool hasPendingChanges = ModManagerBackend::HasPendingModChanges();
        float returnBtnWidth = 140.0f;
        float installBtnWidth = 136.0f;
        float returnBtnX = headerSize.x - returnBtnWidth - 16.0f;
        float installBtnX = returnBtnX - installBtnWidth - 10.0f;
        float rightAnchorX = hasPendingChanges ? installBtnX : returnBtnX;
        float searchAreaX = rightAnchorX - searchAreaWidth - 8.0f;
        if (searchAreaX < 20.0f) searchAreaX = 20.0f;

        ImGui::SameLine(searchAreaX);

        if (g_SearchTexture) {
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(1.0f, 1.0f, 1.0f, 0.15f));
            ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(1.0f, 1.0f, 1.0f, 0.30f));
            if (ImGui::ImageButton("##SearchBtn", g_SearchTexture, ImVec2(btnSize, btnSize))) {
                s_SearchActive = !s_SearchActive;
                if (!s_SearchActive) s_SearchText[0] = '\0';
            }
            ImGui::PopStyleColor(3);
        }
        else {
            if (ImGui::Button("Search")) {
                s_SearchActive = !s_SearchActive;
                if (!s_SearchActive) s_SearchText[0] = '\0';
            }
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip(s_SearchActive ? "Hide search" : "Search mods");
        }

        if (s_SearchActive) {
            ImGui::SameLine(0, spacing);
            ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0.12f, 0.13f, 0.16f, 0.80f));
            ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, ImVec4(0.18f, 0.19f, 0.23f, 0.85f));
            ImGui::PushStyleColor(ImGuiCol_FrameBgActive, ImVec4(0.22f, 0.23f, 0.28f, 0.90f));
            ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.20f, 0.22f, 0.28f, 0.50f));
            ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 6.0f);
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(6, 4));
            ImGui::SetNextItemWidth(inputWidth);
            ImGui::InputText("##SearchInput", s_SearchText, sizeof(s_SearchText));
            ImGui::PopStyleVar(2);
            ImGui::PopStyleColor(4);
            if (ImGui::IsItemFocused() && ImGui::IsKeyPressed(ImGuiKey_Escape)) {
                s_SearchActive = false;
                s_SearchText[0] = '\0';
            }
        }

        auto DrawHeaderGradientBtn = [&](const char* id, const char* label, ImVec2 size, ImU32 accentCol, bool pulseGlow) -> bool {
            ImVec2 pos = ImGui::GetCursorScreenPos();
            bool pressed = ImGui::InvisibleButton(id, size);
            bool hovered = ImGui::IsItemHovered();
            bool held = ImGui::IsItemActive();

            float offsetY = (hovered && !held) ? -1.0f : (held ? 1.0f : 0.0f);
            ImVec2 pMin(pos.x, pos.y + offsetY);
            ImVec2 pMax(pos.x + size.x, pos.y + size.y + offsetY);
            float rounding = 7.0f;

            if (hovered || pulseGlow) {
                float pulse = 0.55f + 0.45f * sinf((float)ImGui::GetTime() * 3.5f);
                float baseGlow = hovered ? 0.42f : (0.16f + 0.16f * pulse);
                for (int g = 3; g >= 1; g--) {
                    float expand = (float)g * 1.5f;
                    float glowAlpha = (1.0f - (float)g / 4.0f) * baseGlow;
                    ImU32 glowCol = (accentCol & 0x00FFFFFF) | ((uint32_t)(glowAlpha * 255.0f) << 24);
                    drawList->AddRect(
                        ImVec2(pMin.x - expand, pMin.y - expand),
                        ImVec2(pMax.x + expand, pMax.y + expand),
                        glowCol, rounding + expand, 0, 1.2f
                    );
                }
            }

            ImU32 bgCol = hovered ? IM_COL32(24, 28, 38, 240) : IM_COL32(14, 16, 22, 220);
            ImU32 borderCol = hovered ? accentCol : (pulseGlow ? ((accentCol & 0x00FFFFFF) | 0xBB000000) : IM_COL32(58, 64, 80, 180));
            drawList->AddRectFilled(pMin, pMax, bgCol, rounding);

            uint32_t alphaLeft = hovered ? 0x99000000 : (pulseGlow ? 0x66000000 : 0x48000000);
            ImU32 gradLeft = (accentCol & 0x00FFFFFF) | alphaLeft;
            ImU32 gradRight = IM_COL32(0, 0, 0, 0);
            drawList->AddRectFilledMultiColor(
                ImVec2(pMin.x + 1.0f, pMin.y + 1.0f),
                ImVec2(pMax.x - 1.0f, pMax.y - 1.0f),
                gradLeft, gradRight, gradRight, gradLeft
            );

            drawList->AddRect(pMin, pMax, borderCol, rounding, 0, hovered ? 1.6f : 1.0f);

            ImVec2 textSize = ImGui::CalcTextSize(label);
            ImU32 textCol = hovered ? IM_COL32(255, 255, 255, 255) : IM_COL32(228, 232, 240, 245);
            drawList->AddText(
                ImVec2(pMin.x + (size.x - textSize.x) * 0.5f, pMin.y + (size.y - textSize.y) * 0.5f),
                textCol, label
            );
            return pressed;
        };

        if (hasPendingChanges) {
            ImGui::SameLine(installBtnX);
            if (DrawHeaderGradientBtn("##InstallMods", "Install Mods", ImVec2(installBtnWidth, 32.0f), IM_COL32(242, 193, 78, 255), true)) {
                g_LaunchAfterInstall = false;
                g_LaunchState = 1;
            }
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("Apply pending mod, DLL, and config changes without launching the game");
            }
        }

        ImGui::SameLine(returnBtnX);
        if (DrawHeaderGradientBtn("##ReturnToHub", "Main Menu", ImVec2(returnBtnWidth, 32.0f), IM_COL32(138, 79, 255, 255), false)) {
            g_CurrentAppState = EAppState::Frontend;
        }

        ImGui::Unindent(16.0f);
        ImGui::EndChild();
        ImGui::PopStyleVar();
        ImGui::PopStyleColor();

        ImGui::Dummy(ImVec2(0, 6.0f));

        // --- 3. TWO-COLUMN LAYOUT (LEFT: MOD CARDS, RIGHT: INSPECTOR) ---
        float availWidth = ImGui::GetContentRegionAvail().x;

        // Determine left width and margin based on current selection state.
        // We recompute each frame; if selection changes during the frame, layout might be off,
        // but that's fine as next frame will correct it.
        bool hasSelection = (s_SelectedModIndex >= 0 && s_SelectedModIndex < (int)ModManagerBackend::g_LoadedMods.size());
        float leftWidth = hasSelection ? (availWidth * 0.58f) : (availWidth * 0.70f);
        float leftMargin = hasSelection ? 0.0f : ((availWidth - leftWidth) * 0.5f);

        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + leftMargin);

        // --- LEFT COLUMN: CARD-BASED LOAD ORDER LIST ---
        ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.05f, 0.06f, 0.08f, 0.85f));
        ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 8.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12.0f, 12.0f));

        ImGui::BeginChild("##ModCardsList", ImVec2(leftWidth, 0), true);

        if (ModManagerBackend::g_LoadedMods.empty()) {
            // empty state drawing (unchanged)
            ImVec2 emptyPos = ImGui::GetCursorScreenPos();
            ImVec2 emptySize(ImGui::GetContentRegionAvail().x, 70.0f);
            ImGui::SetCursorScreenPos(ImVec2(emptyPos.x, emptyPos.y + ImGui::GetWindowHeight() * 0.35f));
            emptyPos = ImGui::GetCursorScreenPos();

            ImDrawList* emptyDraw = ImGui::GetWindowDrawList();
            ImU32 dashCol = IM_COL32(90, 95, 108, 140);
            ImVec2 pMin = emptyPos, pMax = ImVec2(emptyPos.x + emptySize.x, emptyPos.y + emptySize.y);

            float dashLen = 8.0f, gapLen = 5.0f;
            for (float x = pMin.x; x < pMax.x; x += dashLen + gapLen) {
                float xEnd = (std::min)(x + dashLen, pMax.x);
                emptyDraw->AddLine(ImVec2(x, pMin.y), ImVec2(xEnd, pMin.y), dashCol, 1.5f);
                emptyDraw->AddLine(ImVec2(x, pMax.y), ImVec2(xEnd, pMax.y), dashCol, 1.5f);
            }
            for (float y = pMin.y; y < pMax.y; y += dashLen + gapLen) {
                float yEnd = (std::min)(y + dashLen, pMax.y);
                emptyDraw->AddLine(ImVec2(pMin.x, y), ImVec2(pMin.x, yEnd), dashCol, 1.5f);
                emptyDraw->AddLine(ImVec2(pMax.x, y), ImVec2(pMax.x, yEnd), dashCol, 1.5f);
            }

            const char* msg = "No mods detected in Mods folder.";
            ImVec2 txtSize = ImGui::CalcTextSize(msg);
            ImGui::SetCursorScreenPos(ImVec2(pMin.x + (emptySize.x - txtSize.x) * 0.5f, pMin.y + (emptySize.y - txtSize.y) * 0.5f));
            ImGui::TextDisabled("%s", msg);
        }

        std::string searchLower = s_SearchText;
        std::transform(searchLower.begin(), searchLower.end(), searchLower.begin(), ::tolower);

        int displayedIndex = 0;
        for (int i = 0; i < (int)ModManagerBackend::g_LoadedMods.size(); ++i) {
            auto& mod = ModManagerBackend::g_LoadedMods[i];

            std::string modNameLower = mod.Name;
            std::transform(modNameLower.begin(), modNameLower.end(), modNameLower.begin(), ::tolower);
            if (!searchLower.empty() && modNameLower.find(searchLower) == std::string::npos) {
                continue;
            }

            ImGui::PushID(i);

            ImVec2 cardPos = ImGui::GetCursorScreenPos();
            float cardWidth = ImGui::GetContentRegionAvail().x;
            ImVec2 cardSize(cardWidth, 56.0f);

            bool isSelected = (s_SelectedModIndex == i);
            bool isBeingDragged = false;

            ImGui::SetNextItemAllowOverlap();

            bool clicked = ImGui::InvisibleButton("##CardSelect", cardSize);
            bool hovered = ImGui::IsItemHovered();
            bool held = ImGui::IsItemActive();

            ImGuiID cardId = ImGui::GetItemID();
            float& hoverTime = s_CardHoverTimers[cardId];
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

            if (clicked) {
                // Toggle selection: if already selected, deselect; else select this one.
                s_SelectedModIndex = (s_SelectedModIndex == i) ? -1 : i;
            }

            // Drag & drop (unchanged)
            if (ImGui::BeginDragDropSource(ImGuiDragDropFlags_SourceAllowNullID)) {
                isBeingDragged = true;
                ImGui::SetDragDropPayload("DND_MOD_ORDER", &i, sizeof(int));
                ImGui::Text("Moving %s", mod.Name.c_str());
                ImGui::EndDragDropSource();
            }

            bool showInsertAbove = false, showInsertBelow = false;
            if (ImGui::IsItemActive() && hovered) {
                const ImGuiPayload* activePayload = ImGui::GetDragDropPayload();
                if (activePayload && activePayload->IsDataType("DND_MOD_ORDER")) {
                    int draggedIdx = *(const int*)activePayload->Data;
                    if (draggedIdx != -1 && draggedIdx != i) {
                        float relY = (ImGui::GetMousePos().y - cardPos.y) / cardSize.y;
                        if (relY < 0.5f) showInsertAbove = true; else showInsertBelow = true;
                    }
                }
            }

            if (ImGui::BeginDragDropTarget()) {
                if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("DND_MOD_ORDER")) {
                    int sourceIdx = *(const int*)payload->Data;
                    if (sourceIdx != i && sourceIdx >= 0 && sourceIdx < (int)ModManagerBackend::g_LoadedMods.size()) {
                        const auto& modA = ModManagerBackend::g_LoadedMods[sourceIdx];
                        const auto& modB = ModManagerBackend::g_LoadedMods[i];
                        bool anyAsset = modA.IsAssetMod || modB.IsAssetMod;
                        bool anyDef = modA.IsDefMod || modB.IsDefMod;
                        bool anyTng = modA.IsTngMod || modB.IsTngMod;
                        bool anyFSE = modA.IsFSEMod || modB.IsFSEMod;
                        bool anyDll = modA.HasDll || modA.IsCoreMod || modB.HasDll || modB.IsCoreMod;

                        std::swap(ModManagerBackend::g_LoadedMods[sourceIdx], ModManagerBackend::g_LoadedMods[i]);

                        ModManagerBackend::g_PendingModOrderChanges = true;
                        if (anyDll) ModManagerBackend::g_PendingDllOrConfigChanges = true;
                        if (anyAsset) g_AppConfig.ModSystemDirty = true;
                        if (anyDef) { g_AppConfig.DefSystemDirty = true; g_AppConfig.ModSystemDirty = true; }
                        if (anyTng) g_AppConfig.TngSystemDirty = true;
                        if (anyFSE) g_AppConfig.FSESystemDirty = true;
                    }
                }
                ImGui::EndDragDropTarget();
            }

            // Drawing of card (unchanged)
            float offsetY = (hovered && !held && !isBeingDragged) ? -2.0f : (held ? 1.0f : 0.0f);
            ImVec2 pMin = ImVec2(cardPos.x, cardPos.y + offsetY);
            ImVec2 pMax = ImVec2(cardPos.x + cardSize.x, cardPos.y + cardSize.y + offsetY);
            float rounding = 8.0f;

            ImDrawList* cardDraw = ImGui::GetWindowDrawList();
            ImU32 accentCol = GetModAccentColor(mod);
            ImU32 bgCol = isSelected ? IM_COL32(24, 28, 38, 240) : (hovered ? IM_COL32(18, 21, 29, 230) : IM_COL32(12, 14, 19, 210));
            ImU32 borderCol = isSelected ? IM_COL32(242, 193, 78, 220) : (hovered ? accentCol : IM_COL32(40, 45, 58, 160));

            if (isBeingDragged) {
                bgCol = (bgCol & 0x00FFFFFF) | 0x55000000;
                borderCol = (borderCol & 0x00FFFFFF) | 0x55000000;
            }

            if ((hovered || isSelected) && !isBeingDragged) {
                for (int g = 3; g >= 1; g--) {
                    float expand = (float)g * 1.5f;
                    float glowAlpha = (1.0f - (float)g / 4.0f) * 0.35f;
                    ImU32 glowCol = (borderCol & 0x00FFFFFF) | ((uint32_t)(glowAlpha * 255.0f) << 24);
                    cardDraw->AddRect(
                        ImVec2(pMin.x - expand, pMin.y - expand),
                        ImVec2(pMax.x + expand, pMax.y + expand),
                        glowCol, rounding + expand, 0, 1.2f
                    );
                }
            }

            cardDraw->AddRectFilled(pMin, pMax, bgCol, rounding);

            uint32_t alphaLeft = hovered ? 0x66000000 : 0x33000000;
            ImU32 gradLeft = (accentCol & 0x00FFFFFF) | alphaLeft;
            ImU32 gradRight = IM_COL32(0, 0, 0, 0);
            ImVec2 gradMin = ImVec2(pMin.x + 1.0f, pMin.y + 1.0f);
            ImVec2 gradMax = ImVec2(pMax.x - 1.0f, pMax.y - 1.0f);
            cardDraw->AddRectFilledMultiColor(gradMin, gradMax, gradLeft, gradRight, gradRight, gradLeft);

            cardDraw->AddRect(pMin, pMax, borderCol, rounding, 0, isSelected ? 1.8f : 1.0f);

            DrawDragGrip(cardDraw, ImVec2(pMin.x + 14.0f, pMin.y + 20.0f), IM_COL32(150, 155, 165, 200));

            ImGui::SetCursorScreenPos(ImVec2(pMin.x + 34.0f, pMin.y + 18.0f));
            ImGui::TextColored(ImVec4(0.85f, 0.70f, 0.30f, 0.90f), "#%d", displayedIndex + 1);

            ImFont* font = ImGui::GetFont();
            float nameFontSize = ImGui::GetFontSize();
            float subFontSize = ImGui::GetFontSize() * 0.9f;

            std::string nameStr = mod.Name;
            std::string typeStr = "Type: " + BuildModTypeString(mod);

            ImVec2 namePos = ImVec2(pMin.x + 78.0f, pMin.y + 8.0f);
            ImU32 nameColor = mod.IsEnabled ? IM_COL32(243, 243, 250, 255) : IM_COL32(140, 148, 166, 255);
            cardDraw->AddText(font, nameFontSize, namePos, nameColor, nameStr.c_str());

            // Always render color-coded pill tags on the mod card
            DrawModCardBadges(cardDraw, ImVec2(pMin.x + 78.0f, pMin.y + 30.0f), mod, pMax.x - 65.0f);

            ImGui::SetCursorScreenPos(ImVec2(pMax.x - 54.0f, pMin.y + (cardSize.y - 20.0f) * 0.5f));
            bool wasEnabled = mod.IsEnabled;
            if (DrawModToggle("##ActiveToggle", &mod.IsEnabled, GetModTypeColor(mod)) && wasEnabled != mod.IsEnabled) {
                ModManagerBackend::g_PendingModOrderChanges = true;
                if (mod.HasDll || mod.IsCoreMod) ModManagerBackend::g_PendingDllOrConfigChanges = true;
                if (mod.IsAssetMod) g_AppConfig.ModSystemDirty = true;
                if (mod.IsDefMod) { g_AppConfig.DefSystemDirty = true; g_AppConfig.ModSystemDirty = true; }
                if (mod.IsTngMod)   g_AppConfig.TngSystemDirty = true;
                if (mod.IsFSEMod)   g_AppConfig.FSESystemDirty = true;
            }

            if (showInsertAbove || showInsertBelow) {
                float lineY = showInsertAbove ? (pMin.y - 3.0f) : (pMax.y + 3.0f);
                ImU32 lineCol = IM_COL32(242, 193, 78, 230);
                ImU32 lineGlow = IM_COL32(242, 193, 78, 60);
                cardDraw->AddRectFilled(ImVec2(pMin.x, lineY - 4.0f), ImVec2(pMax.x, lineY + 4.0f), lineGlow, 3.0f);
                cardDraw->AddRectFilled(ImVec2(pMin.x, lineY - 1.5f), ImVec2(pMax.x, lineY + 1.5f), lineCol, 2.0f);
            }

            ImGui::SetCursorScreenPos(ImVec2(cardPos.x, cardPos.y + cardSize.y));
            ImGui::Dummy(ImVec2(0, 6.0f));
            ImGui::PopID();

            displayedIndex++;
        }

        // If selection is out of bounds (e.g., mod deleted), reset it.
        if (s_SelectedModIndex != -1 && s_SelectedModIndex >= (int)ModManagerBackend::g_LoadedMods.size()) {
            s_SelectedModIndex = -1;
        }

        ImGui::EndChild();
        ImGui::PopStyleVar(2);
        ImGui::PopStyleColor();

        // --- RIGHT COLUMN: MOD SETTINGS INSPECTOR ("detail card") ---
        // **FIX:** Re-evaluate selection here instead of using cached `hasSelection`.
        if (s_SelectedModIndex >= 0 && s_SelectedModIndex < (int)ModManagerBackend::g_LoadedMods.size()) {
            ImGui::SameLine(0, 10.0f);

            ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.06f, 0.07f, 0.10f, 0.90f));
            ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 8.0f);
            ImGui::BeginChild("##ModInspector", ImVec2(0, 0), true);

            auto& mod = ModManagerBackend::g_LoadedMods[s_SelectedModIndex];

            // Gradient header strip
            ImDrawList* inspDraw = ImGui::GetWindowDrawList();
            ImVec2 inspPos = ImGui::GetWindowPos();
            ImVec2 inspSize = ImGui::GetWindowSize();
            inspDraw->AddRectFilledMultiColor(
                inspPos, ImVec2(inspPos.x + inspSize.x, inspPos.y + 3.0f),
                IM_COL32(138, 79, 255, 255), IM_COL32(242, 193, 78, 255),
                IM_COL32(242, 193, 78, 255), IM_COL32(138, 79, 255, 255)
            );
            ImGui::Dummy(ImVec2(0, 4.0f));

            // Inspector contents (unchanged)
            ImGui::TextColored(ImVec4(0.95f, 0.82f, 0.45f, 1.0f), "MOD DETAILS");
            ImGui::Separator();
            ImGui::Dummy(ImVec2(0, 6.0f));

            ImGui::Text("Name:"); ImGui::SameLine(100.0f);
            ImGui::TextColored(ImVec4(0.9f, 0.9f, 0.95f, 1.0f), "%s", mod.Name.c_str());

            ImGui::Text("Type:"); ImGui::SameLine(100.0f);
            auto inspectorTags = GetModTags(mod);
            for (size_t tIdx = 0; tIdx < inspectorTags.size(); ++tIdx) {
                const auto& tag = inspectorTags[tIdx];
                if (tIdx > 0) ImGui::SameLine(0, 5.0f);
                ImVec4 col = ImGui::ColorConvertU32ToFloat4(tag.Color);
                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(col.x, col.y, col.z, 0.20f));
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(col.x, col.y, col.z, 0.20f));
                ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(col.x, col.y, col.z, 0.20f));
                ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(col.x, col.y, col.z, 0.70f));
                ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(col.x, col.y, col.z, 1.00f));
                ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 4.0f);
                ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.0f);
                ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(7, 2));
                ImGui::SmallButton(tag.Label);
                ImGui::PopStyleVar(3);
                ImGui::PopStyleColor(5);
            }

            ImGui::Text("Path:"); ImGui::SameLine(100.0f);
            ImGui::TextDisabled("%s", mod.ModFolderPath.c_str());

            ImGui::Dummy(ImVec2(0, 10.0f));
            ImGui::TextColored(ImVec4(0.95f, 0.82f, 0.45f, 0.9f), "DESCRIPTION");
            ImGui::Separator();
            ImGui::Dummy(ImVec2(0, 6.0f));
            ImGui::TextWrapped("%s", mod.Description.empty() ? "No description provided." : mod.Description.c_str());

            ImGui::Dummy(ImVec2(0, 10.0f));
            ImGui::TextColored(ImVec4(0.95f, 0.82f, 0.45f, 0.9f), "SETTINGS OVERRIDES");
            ImGui::Separator();
            ImGui::Dummy(ImVec2(0, 6.0f));

            bool hasSettingsIni = !mod.SettingsIniPath.empty() && std::filesystem::exists(mod.SettingsIniPath);
            if (hasSettingsIni) {
                ImGui::TextColored(ImVec4(0.95f, 0.82f, 0.45f, 0.9f), "CONFIGURATION");
                ImGui::Separator();
                ImGui::Dummy(ImVec2(0, 8));

                struct IniSection {
                    std::string Name;
                    std::unordered_map<std::string, std::string> KeyValues;
                };

                static std::unordered_map<std::string, std::vector<IniSection>> s_IniData;
                static std::unordered_map<std::string, bool> s_IniLoaded;
                static std::unordered_map<std::string, std::array<char, 256>> s_EditBuffers;

                if (g_ResetModIniCache) {
                    s_IniData.clear();
                    s_IniLoaded.clear();
                    s_EditBuffers.clear();
                    g_ResetModIniCache = false;
                }

                std::string modKey = mod.ModFolderPath;

                if (!s_IniLoaded[modKey]) {
                    std::ifstream file(mod.SettingsIniPath);
                    std::vector<IniSection> sections;
                    IniSection current;
                    current.Name = "General";

                    if (file) {
                        std::string line;
                        while (std::getline(file, line)) {
                            size_t start = line.find_first_not_of(" \t\r\n");
                            if (start == std::string::npos) continue;
                            line.erase(0, start);
                            size_t end = line.find_last_not_of(" \t\r\n");
                            if (end != std::string::npos) line.erase(end + 1);

                            if (line.empty() || line[0] == ';' || line[0] == '#') continue;

                            if (line[0] == '[' && line.back() == ']') {
                                std::string sectionName = line.substr(1, line.size() - 2);
                                sectionName.erase(0, sectionName.find_first_not_of(" \t"));
                                sectionName.erase(sectionName.find_last_not_of(" \t") + 1);

                                if (!current.KeyValues.empty()) {
                                    sections.push_back(current);
                                }
                                current.Name = sectionName;
                                current.KeyValues.clear();
                            }
                            else {
                                size_t eq = line.find('=');
                                if (eq != std::string::npos) {
                                    std::string key = line.substr(0, eq);
                                    std::string value = line.substr(eq + 1);
                                    key.erase(key.find_last_not_of(" \t") + 1);
                                    value.erase(0, value.find_first_not_of(" \t"));
                                    current.KeyValues[key] = value;
                                }
                            }
                        }
                        if (!current.KeyValues.empty()) {
                            sections.push_back(current);
                        }
                    }
                    s_IniData[modKey] = sections;
                    s_IniLoaded[modKey] = true;
                    s_EditBuffers.clear();
                }

                auto& sections = s_IniData[modKey];
                bool changed = false;

                for (auto& section : sections) {
                    ImGui::SetWindowFontScale(1.15f);
                    ImGui::TextColored(ImVec4(0.95f, 0.82f, 0.45f, 1.0f), "%s", section.Name.c_str());
                    ImGui::SetWindowFontScale(1.0f);

                    ImDrawList* dl = ImGui::GetWindowDrawList();
                    ImVec2 pos = ImGui::GetCursorScreenPos();
                    float width = ImGui::GetContentRegionAvail().x;
                    dl->AddLine(pos, ImVec2(pos.x + width, pos.y), IM_COL32(242, 193, 78, 60), 1.0f);
                    ImGui::Dummy(ImVec2(0, 8));

                    ImGui::Indent(20.0f);
                    for (auto& kv : section.KeyValues) {
                        const std::string& key = kv.first;
                        std::string& value = kv.second;

                        std::string bufKey = section.Name + "|" + key;
                        auto& buf = s_EditBuffers[bufKey];
                        if (buf[0] == '\0') {
                            strncpy_s(buf.data(), buf.size(), value.c_str(), buf.size() - 1);
                        }

                        ImGui::AlignTextToFramePadding();
                        ImGui::Text("%s", key.c_str());
                        ImGui::SameLine(150.0f);
                        ImGui::SetNextItemWidth(-1);

                        ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0.12f, 0.13f, 0.16f, 0.90f));
                        ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, ImVec4(0.18f, 0.19f, 0.23f, 0.95f));
                        ImGui::PushStyleColor(ImGuiCol_FrameBgActive, ImVec4(0.22f, 0.23f, 0.28f, 1.0f));
                        ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.20f, 0.22f, 0.28f, 0.50f));
                        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 4.0f);
                        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(6, 4));

                        if (ImGui::InputText(("##" + bufKey).c_str(), buf.data(), buf.size())) {
                            value = buf.data();
                            changed = true;
                        }

                        ImGui::PopStyleVar(2);
                        ImGui::PopStyleColor(4);

                        ImGui::Dummy(ImVec2(0, 2));
                    }
                    ImGui::Unindent(20.0f);
                    ImGui::Dummy(ImVec2(0, 6));
                }

                if (changed) {
                    std::string newContent;
                    for (const auto& section : sections) {
                        newContent += "[" + section.Name + "]\n";
                        for (const auto& kv : section.KeyValues) {
                            newContent += kv.first + "=" + kv.second + "\n";
                        }
                        newContent += "\n";
                    }

                    // Stage config edit in memory; only flush to disk when user presses Install Mods
                    ModManagerBackend::g_PendingIniWrites[mod.SettingsIniPath] = newContent;
                    ModManagerBackend::g_PendingDllOrConfigChanges = true;
                    if (mod.IsAssetMod) g_AppConfig.ModSystemDirty = true;
                    if (mod.IsDefMod) { g_AppConfig.DefSystemDirty = true; g_AppConfig.ModSystemDirty = true; }
                    if (mod.IsTngMod)   g_AppConfig.TngSystemDirty = true;
                }
            }
            else {
                ImGui::TextDisabled("No configurable .ini settings file found for this mod.");
            }

            ImGui::Dummy(ImVec2(0, 20.0f));
            ImGui::Separator();
            ImGui::Dummy(ImVec2(0, 6.0f));

            ImGui::BeginDisabled(mod.IsCoreMod);
            if (DrawAccentButton(mod.IsCoreMod ? "Delete Mod (unavailable for core mods)" : "Delete Mod", ImVec2(-1, 30),
                ImVec4(0.55f, 0.14f, 0.14f, 0.85f), ImVec4(0.80f, 0.22f, 0.22f, 1.00f))) {
                g_ModToDeleteIndex = s_SelectedModIndex;
                g_TriggerDeleteModPopup = true;
            }
            ImGui::EndDisabled();

            ImGui::EndChild();
            ImGui::PopStyleVar();
            ImGui::PopStyleColor();
        }
    } // end ImGui::Begin

    // --- DELETE CONFIRMATION (unchanged) ---
    if (g_TriggerDeleteModPopup) {
        ImGui::OpenPopup("ConfirmDeleteMod");
        g_TriggerDeleteModPopup = false;
    }

    ImGui::PushStyleColor(ImGuiCol_ModalWindowDimBg, ImVec4(0.0f, 0.0f, 0.0f, 0.75f));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.07f, 0.08f, 0.11f, 0.96f));
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.95f, 0.76f, 0.31f, 0.35f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 10.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(20.0f, 18.0f));

    ImGui::SetNextWindowSize(ImVec2(400, 0), ImGuiCond_Appearing);
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));

    if (ImGui::BeginPopupModal("ConfirmDeleteMod", NULL, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoTitleBar)) {
        bool validTarget = g_ModToDeleteIndex >= 0 && g_ModToDeleteIndex < (int)ModManagerBackend::g_LoadedMods.size();

        ImDrawList* modalDraw = ImGui::GetWindowDrawList();
        ImVec2 winPos = ImGui::GetWindowPos();
        ImVec2 winSize = ImGui::GetWindowSize();
        ImVec2 winMax = ImVec2(winPos.x + winSize.x, winPos.y + winSize.y);

        for (int i = 3; i >= 1; i--) {
            float expand = (float)i * 1.8f;
            float glowAlpha = (1.0f - (float)i / 4.0f) * 0.25f;
            ImU32 glowCol = IM_COL32(242, 193, 78, (uint32_t)(glowAlpha * 255.0f));
            modalDraw->AddRect(
                ImVec2(winPos.x - expand, winPos.y - expand),
                ImVec2(winMax.x + expand, winMax.y + expand),
                glowCol, 10.0f + expand, 0, 1.2f
            );
        }

        ImVec2 headerMin = winPos;
        ImVec2 headerMax = ImVec2(winMax.x, winPos.y + 58.0f);
        modalDraw->AddRectFilledMultiColor(
            headerMin, headerMax,
            IM_COL32(219, 68, 68, 40),
            IM_COL32(242, 193, 78, 20),
            IM_COL32(0, 0, 0, 0),
            IM_COL32(0, 0, 0, 0)
        );

        if (g_TitleFont) ImGui::PushFont(g_TitleFont);
        ImGui::TextColored(ImVec4(0.92f, 0.40f, 0.40f, 1.0f), "DELETE MOD");
        if (g_TitleFont) ImGui::PopFont();

        ImGui::Dummy(ImVec2(0, 4.0f));

        modalDraw->AddLine(
            ImVec2(winPos.x + 20.0f, ImGui::GetCursorScreenPos().y),
            ImVec2(winMax.x - 20.0f, ImGui::GetCursorScreenPos().y),
            IM_COL32(242, 193, 78, 110), 1.2f
        );
        ImGui::Dummy(ImVec2(0, 12.0f));

        if (validTarget) {
            ImGui::TextWrapped("Delete \"%s\" permanently?", ModManagerBackend::g_LoadedMods[g_ModToDeleteIndex].Name.c_str());
            ImGui::Dummy(ImVec2(0, 4.0f));
            ImGui::TextColored(ImVec4(0.95f, 0.65f, 0.30f, 1.0f), "This removes the mod's folder from disk.\nThis cannot be undone.");
        }
        else {
            ImGui::TextDisabled("Nothing selected to delete.");
        }

        ImGui::Dummy(ImVec2(0, 16.0f));

        ImGui::BeginDisabled(!validTarget);
        if (DrawAccentButton("Delete", ImVec2(150, 32), ImVec4(0.55f, 0.14f, 0.14f, 0.85f), ImVec4(0.80f, 0.22f, 0.22f, 1.00f))) {
            bool wasDef = ModManagerBackend::g_LoadedMods[g_ModToDeleteIndex].IsDefMod;
            bool wasFSE = ModManagerBackend::g_LoadedMods[g_ModToDeleteIndex].IsFSEMod;
            bool wasTng = ModManagerBackend::g_LoadedMods[g_ModToDeleteIndex].IsTngMod;
            ModManagerBackend::DeleteMod(g_ModToDeleteIndex);
            g_AppConfig.ModSystemDirty = true;
            if (wasDef) g_AppConfig.DefSystemDirty = true;
            if (wasFSE) g_AppConfig.FSESystemDirty = true;
            if (wasTng) g_AppConfig.TngSystemDirty = true;

            if (s_SelectedModIndex == g_ModToDeleteIndex) s_SelectedModIndex = -1;
            else if (s_SelectedModIndex > g_ModToDeleteIndex) s_SelectedModIndex -= 1;

            g_ModToDeleteIndex = -1;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndDisabled();

        ImGui::SameLine(0, 10.0f);
        if (DrawAccentButton("Cancel", ImVec2(120, 32), ImVec4(0.18f, 0.19f, 0.24f, 0.90f), ImVec4(0.28f, 0.30f, 0.38f, 1.00f))) {
            g_ModToDeleteIndex = -1;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }

    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(3);

    ImGui::End();
    ImGui::PopStyleColor(); // pop initial WindowBg
}

static void DrawAssetCategoryBadge(EModAssetCategory cat) {
    const char* label = "BANK";
    ImU32 col = IM_COL32(70, 140, 230, 255);

    switch (cat) {
    case EModAssetCategory::BankEntry:
        label = "BANK";
        col = IM_COL32(70, 140, 230, 255);
        break;
    case EModAssetCategory::Definition:
        label = "DEF";
        col = IM_COL32(224, 196, 60, 255);
        break;
    case EModAssetCategory::Header:
        label = "HDR";
        col = IM_COL32(90, 200, 120, 255);
        break;
    case EModAssetCategory::AnimationEvent:
        label = "EVT";
        col = IM_COL32(151, 79, 255, 255);
        break;
    case EModAssetCategory::FSEScript:
        label = "FSE";
        col = IM_COL32(255, 140, 50, 255);
        break;
    }

    ImVec2 p = ImGui::GetCursorScreenPos();
    float h = ImGui::GetTextLineHeight();
    float w = 46.0f;
    ImDrawList* dl = ImGui::GetWindowDrawList();

    ImU32 bgCol = (col & 0x00FFFFFF) | (0x28 << 24);
    ImU32 borderCol = (col & 0x00FFFFFF) | (0xAA << 24);
    ImU32 textCol = (col & 0x00FFFFFF) | (0xF5 << 24);

    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h + 2.0f), bgCol, 3.0f);
    dl->AddRect(p, ImVec2(p.x + w, p.y + h + 2.0f), borderCol, 3.0f, 0, 1.0f);

    ImVec2 txtSz = ImGui::CalcTextSize(label);
    ImVec2 txtPos = ImVec2(p.x + (w - txtSz.x) * 0.5f, p.y + 1.0f);
    dl->AddText(txtPos, textCol, label);

    ImGui::Dummy(ImVec2(w, h + 2.0f));
}

struct ModPackageBuildState {
    std::atomic<bool> IsBuilding{false};
    std::atomic<bool> Finished{false};
    std::atomic<bool> Success{false};
    std::atomic<float> Progress{0.0f};
    std::atomic<int> CurrentItem{0};
    std::atomic<int> TotalItems{0};
    std::mutex Mutex;
    std::string StageText;
    std::string ItemText;
    std::string ErrorMessage;
    std::string OutputPath;
    std::string ModName;
};

inline ModPackageBuildState s_ModBuildState;
inline bool s_TriggerBuildProgressModal = false;
static bool s_ShowModPackagePopup = false;
static std::string s_ModPackagePopupMsg = "";
static std::string s_LastExportedModPath = "";

inline void DrawModPackageWindow() {
    if (!g_ShowModPackageWindow) return;

    ImGui::SetNextWindowSize(ImVec2(800, 580), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSizeConstraints(ImVec2(700, 480), ImVec2(1920, 1200));

    if (ImGui::Begin("Create Mod Package", &g_ShowModPackageWindow)) {

        // Arcane Header Bar
        ImVec2 winPos = ImGui::GetWindowPos();
        ImVec2 winSize = ImGui::GetWindowSize();
        ImDrawList* dl = ImGui::GetWindowDrawList();

        ImGui::TextColored(ImVec4(0.95f, 0.78f, 0.35f, 1.0f), "MOD PACKAGE BUILDER");
        ImGui::SameLine();
        ImGui::TextDisabled("|");
        ImGui::SameLine();
        ImGui::TextColored(ImVec4(0.70f, 0.75f, 0.85f, 1.0f), "%zu Staged Assets", g_ModPackageEntries.size());

        float curY = ImGui::GetCursorScreenPos().y;
        dl->AddRectFilledMultiColor(
            ImVec2(winPos.x + 10.0f, curY),
            ImVec2(winPos.x + winSize.x - 10.0f, curY + 2.0f),
            IM_COL32(242, 193, 78, 160),
            IM_COL32(151, 79, 255, 120),
            IM_COL32(151, 79, 255, 120),
            IM_COL32(242, 193, 78, 160)
        );
        ImGui::Dummy(ImVec2(0, 6.0f));

        // Mod Name input row
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(ImVec4(0.95f, 0.78f, 0.35f, 1.0f), "Mod Name:");
        ImGui::SameLine();
        ImGui::SetNextItemWidth(260.0f);
        ImGui::InputTextWithHint("##modname", "Enter mod package name...", g_ModNameBuffer, 128);

        ImGui::SameLine();
        if (!g_ModPackageEntries.empty()) {
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.35f, 0.12f, 0.12f, 0.65f));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.55f, 0.18f, 0.18f, 0.90f));
            if (ImGui::Button("Clear Staged", ImVec2(95, 0))) {
                g_ModPackageEntries.clear();
            }
            ImGui::PopStyleColor(2);
        }

        ImGui::Dummy(ImVec2(0, 4.0f));

        // Quick Auto-Add buttons
        int changedCount = 0;
        for (const auto& bank : g_OpenBanks) {
            changedCount += (int)(bank.StagedEntries.size() + bank.ModifiedEntryData.size());
        }
        int markedCount = (int)ModPackageTracker::g_MarkedEntries.size();

        char changedLabel[64];
        snprintf(changedLabel, sizeof(changedLabel), "Auto-Add Changed (%d)", changedCount);
        char markedLabel[64];
        snprintf(markedLabel, sizeof(markedLabel), "Auto-Add Marked (%d)", markedCount);

        float btnW = (ImGui::GetContentRegionAvail().x - 10.0f) * 0.5f;

        if (ImGui::Button(changedLabel, ImVec2(btnW, 28))) {
            for (const auto& bank : g_OpenBanks) {
                for (int i = 0; i < (int)bank.Entries.size(); ++i) {
                    if (bank.StagedEntries.count(i) || bank.ModifiedEntryData.count(i)) {

                        std::string currentSubBank = (bank.ActiveSubBankIndex >= 0 && bank.ActiveSubBankIndex < bank.SubBanks.size()) ? bank.SubBanks[bank.ActiveSubBankIndex].Name : std::string("N/A");

                        bool exists = false;
                        for (const auto& existing : g_ModPackageEntries) {
                            if (existing.EntryID == bank.Entries[i].ID && existing.BankName == bank.FileName && existing.SubBankName == currentSubBank) {
                                exists = true; break;
                            }
                        }
                        if (!exists) {
                            StagedModPackageEntry staged;
                            staged.Category = EModAssetCategory::BankEntry;
                            staged.EntryID = bank.Entries[i].ID;
                            staged.EntryName = bank.Entries[i].Name;
                            staged.EntryType = bank.Entries[i].Type;
                            staged.TypeName = GetEntryTypeName(bank.Type, bank.Entries[i].Type, bank.FileName);
                            staged.BankName = bank.FileName;
                            staged.SourceFullPath = bank.FullPath;
                            staged.SubBankName = (bank.ActiveSubBankIndex >= 0 && bank.ActiveSubBankIndex < bank.SubBanks.size()) ? bank.SubBanks[bank.ActiveSubBankIndex].Name : std::string("N/A");

                            g_ModPackageEntries.push_back(staged);
                        }
                    }
                }
            }
        }

        ImGui::SameLine(0, 10.0f);

        if (ImGui::Button(markedLabel, ImVec2(btnW, 28))) {
            for (const auto& tracked : ModPackageTracker::g_MarkedEntries) {
                bool exists = false;
                for (const auto& existing : g_ModPackageEntries) {
                    if (existing.EntryName == tracked.EntryName && existing.BankName == tracked.BankName) {
                        exists = true; break;
                    }
                }
                if (!exists) g_ModPackageEntries.push_back(tracked);
            }
        }

        ImGui::Dummy(ImVec2(0, 4.0f));

        const float footerHeight = 110.0f;
        int toDeleteIndex = -1;

        if (ImGui::BeginTable("ModPackageTable", 7, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_Resizable, ImVec2(0, -footerHeight))) {
            ImGui::TableSetupColumn("Type", ImGuiTableColumnFlags_WidthFixed, 52.0f);
            ImGui::TableSetupColumn("ID", ImGuiTableColumnFlags_WidthFixed, 52.0f);
            ImGui::TableSetupColumn("Asset Name", ImGuiTableColumnFlags_WidthStretch);
            ImGui::TableSetupColumn("Class", ImGuiTableColumnFlags_WidthFixed, 130.0f);
            ImGui::TableSetupColumn("Bank / Source", ImGuiTableColumnFlags_WidthFixed, 115.0f);
            ImGui::TableSetupColumn("Sub-Bank / Dir", ImGuiTableColumnFlags_WidthFixed, 120.0f);
            ImGui::TableSetupColumn("Del", ImGuiTableColumnFlags_WidthFixed, 32.0f);
            ImGui::TableHeadersRow();

            for (size_t i = 0; i < g_ModPackageEntries.size(); i++) {
                    auto& e = g_ModPackageEntries[i];
                    ImGui::TableNextRow();

                    ImGui::TableSetColumnIndex(0);
                    DrawAssetCategoryBadge(e.Category);

                    ImGui::TableSetColumnIndex(1);
                    if (e.Category == EModAssetCategory::BankEntry) ImGui::Text("%u", e.EntryID);
                    else if (e.Category == EModAssetCategory::FSEScript && e.EntryID > 0) ImGui::Text("%u", e.EntryID);
                    else ImGui::TextDisabled("-");

                    ImGui::TableSetColumnIndex(2); ImGui::TextUnformatted(e.EntryName.c_str());
                    ImGui::TableSetColumnIndex(3); ImGui::TextUnformatted(e.TypeName.c_str());
                    ImGui::TableSetColumnIndex(4); ImGui::TextUnformatted(e.BankName.c_str());
                    ImGui::TableSetColumnIndex(5); ImGui::TextUnformatted(e.SubBankName.c_str());

                    ImGui::TableSetColumnIndex(6);
                    ImGui::PushID((int)i);
                    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.35f, 0.12f, 0.12f, 0.50f));
                    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.70f, 0.20f, 0.20f, 0.90f));
                    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.85f, 0.25f, 0.25f, 1.00f));
                    if (ImGui::Button("X", ImVec2(22, 19))) {
                        toDeleteIndex = (int)i;
                    }
                    ImGui::PopStyleColor(3);
                    ImGui::PopID();
            }
            ImGui::EndTable();
        }

        if (toDeleteIndex >= 0 && toDeleteIndex < (int)g_ModPackageEntries.size()) {
            g_ModPackageEntries.erase(g_ModPackageEntries.begin() + toDeleteIndex);
        }

        if (ImGui::BeginDragDropTarget()) {

            // --- 1. HANDLE BANK ENTRIES (Existing) ---
            if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("BANK_ENTRY_PAYLOAD")) {

                // 0. COMPILER TRIGGER: Force all unsaved entries to recompile to update definitions before pulling
                for (auto& b : g_OpenBanks) {
                    if (!b.StagedEntries.empty() || !b.ModifiedEntryData.empty()) {
                        if (b.Type == EBankType::Audio) SaveAudioBank(&b);
                        else SaveBigBank(&b);
                    }
                }

                int* data = (int*)payload->Data;
                int bIdx = data[0];
                int eIdx = data[1];

                if (bIdx >= 0 && bIdx < (int)g_OpenBanks.size()) {
                    auto& bank = g_OpenBanks[bIdx];
                    if (eIdx >= 0 && eIdx < (int)bank.Entries.size()) {
                        auto& entry = bank.Entries[eIdx];

                        std::string currentSubBank = (bank.ActiveSubBankIndex >= 0 && bank.ActiveSubBankIndex < bank.SubBanks.size()) ? bank.SubBanks[bank.ActiveSubBankIndex].Name : std::string("N/A");

                        // 1. THE LOGIC GATES: Prevent RAW Dependency Injection
                        std::string lowerBank = bank.FileName;
                        std::transform(lowerBank.begin(), lowerBank.end(), lowerBank.begin(), ::tolower);
                        std::string lowerSubBank = currentSubBank;
                        std::transform(lowerSubBank.begin(), lowerSubBank.end(), lowerSubBank.begin(), ::tolower);

                        // Gate A: Audio/LipSync Lock
                        bool isDisallowedNewAudio = false;
                        if (lowerBank == "dialogue.lut" || (lowerSubBank.find("lipsync_") != std::string::npos && lowerSubBank.find("_main") != std::string::npos && lowerSubBank.find("_2") == std::string::npos)) {
                            if (entry.ID > 12134) isDisallowedNewAudio = true;
                        }
                        else if (lowerBank == "dialogue2.lut" || lowerSubBank.find("_main_2") != std::string::npos) {
                            if (entry.ID > 1) isDisallowedNewAudio = true;
                        }
                        else if (lowerBank == "scriptdialogue.lut" || (lowerSubBank.find("_script") != std::string::npos && lowerSubBank.find("_2") == std::string::npos)) {
                            if (entry.ID > 5310) isDisallowedNewAudio = true;
                        }
                        else if (lowerBank == "scriptdialogue2.lut" || lowerSubBank.find("_script_2") != std::string::npos) {
                            if (entry.ID > 3060) isDisallowedNewAudio = true;
                        }

                        if (isDisallowedNewAudio) {
                            s_ModPackagePopupMsg = "Directly adding new audio/lipsync entries is locked!\nDrag the matching Text.big entry instead to auto-link dependencies.";
                            s_LastExportedModPath = "";
                            s_ShowModPackagePopup = true;
                            goto EndOfBankDropLogic;
                        }

                        // Gate B: Streaming Font GlyphData Lock
                        if (bank.Type == EBankType::Fonts && entry.Type == 2) {
                            s_ModPackagePopupMsg = "GlyphData cannot be added manually!\nDrag a Streaming Font entry instead to auto-link its GlyphData.";
                            s_LastExportedModPath = "";
                            s_ShowModPackagePopup = true;
                            goto EndOfBankDropLogic;
                        }

                        // Helper lambda to add entries to avoid duplicate code
                        auto addEntryToPackage = [&](uint32_t id, const std::string& name, int32_t type, EBankType bType, const std::string& bName, const std::string& sbName, const std::string& fullPath) {
                            bool exists = false;
                            for (const auto& existing : g_ModPackageEntries) {
                                if (existing.EntryID == id && existing.BankName == bName && existing.SubBankName == sbName) {
                                    exists = true; break;
                                }
                            }
                            if (!exists) {
                                StagedModPackageEntry staged;
                                staged.Category = EModAssetCategory::BankEntry; // Ensure it tracks as a binary asset
                                staged.EntryID = id; staged.EntryName = name; staged.EntryType = type;
                                staged.BankType = bType; staged.BankName = bName; staged.SubBankName = sbName;
                                staged.SourceFullPath = fullPath;
                                staged.TypeName = GetEntryTypeName(bType, type, bName);
                                g_ModPackageEntries.push_back(staged);
                            }
                        };

                        // Add the primary dragged entry (for .lut audio entries, prefer the SND_ FriendlyName over "Sound ID N")
                        std::string primaryEntryName = entry.Name;
                        if (bank.Type == EBankType::Audio && !entry.FriendlyName.empty() && entry.FriendlyName.rfind("Sound ID ", 0) != 0) {
                            primaryEntryName = entry.FriendlyName;
                        }
                        addEntryToPackage(entry.ID, primaryEntryName, entry.Type, bank.Type, bank.FileName, currentSubBank, bank.FullPath);

                        // 2. THE AUDIO CASCADE: Auto-Pull Linked Audio using Text Entry's SpeechBank
                        if (bank.Type == EBankType::Text && entry.Type == 0) {
                            std::string expectedSND = "SND_" + entry.Name;
                            std::transform(expectedSND.begin(), expectedSND.end(), expectedSND.begin(), ::toupper);

                            // --- Fetch the SpeechBank directly from the Text Entry Data ---
                            std::string speechBank = "";
                            if (bank.ModifiedEntryData.count(eIdx)) {
                                CTextParser p; p.Parse(bank.ModifiedEntryData[eIdx], 0);
                                if (p.IsParsed) speechBank = p.TextData.SpeechBank;
                            }
                            else {
                                bank.Stream->clear();
                                bank.Stream->seekg(entry.Offset, std::ios::beg);
                                std::vector<uint8_t> buf(entry.Size);
                                bank.Stream->read((char*)buf.data(), entry.Size);
                                CTextParser p; p.Parse(buf, 0);
                                if (p.IsParsed) speechBank = p.TextData.SpeechBank;
                            }

                            std::transform(speechBank.begin(), speechBank.end(), speechBank.begin(), ::tolower);

                            if (!speechBank.empty()) {
                                std::string targetHeader = "";
                                std::string targetLutName = "";
                                std::string targetSubBankKeyword = "";

                                // Map the specific .lug declaration to the true engine files
                                if (speechBank == "dialogue.lug") { targetHeader = "dialoguesnds.h"; targetLutName = "dialogue.lut"; targetSubBankKeyword = "_main"; }
                                else if (speechBank == "dialogue2.lug") { targetHeader = "dialoguesnds2.h"; targetLutName = "dialogue2.lut"; targetSubBankKeyword = "_main_2"; }
                                else if (speechBank == "scriptdialogue.lug") { targetHeader = "scriptdialoguesnds.h"; targetLutName = "scriptdialogue.lut"; targetSubBankKeyword = "_script"; }
                                else if (speechBank == "scriptdialogue2.lug") { targetHeader = "scriptdialoguesnds2.h"; targetLutName = "scriptdialogue2.lut"; targetSubBankKeyword = "_script_2"; }

                                if (!targetHeader.empty()) {
                                    uint32_t targetAudioID = 0;
                                    std::regex idRegex(expectedSND + R"(\s*=\s*(\d+))");

                                    // Fast targeted scan - we only look inside the specific header now
                                    for (const auto& enumEntry : g_DefWorkspace.AllEnums) {
                                        if (fs::path(enumEntry.FilePath).filename().string() == targetHeader) {
                                            std::smatch match;
                                            if (std::regex_search(enumEntry.FullContent, match, idRegex)) {
                                                targetAudioID = std::stoul(match[1].str());
                                            }
                                            break;
                                        }
                                    }

                                    if (targetAudioID > 0) {
                                        auto loadMissingMediaBank = [&](const std::string& bName) {
                                            bool found = false;
                                            for (auto& b : g_OpenBanks) {
                                                std::string lowerB = b.FileName;
                                                std::transform(lowerB.begin(), lowerB.end(), lowerB.begin(), ::tolower);
                                                if (lowerB == bName) { found = true; break; }
                                            }
                                            if (!found) {
                                                const char* langs[] = { "English", "French", "Italian", "Chinese", "German", "Korean", "Japanese", "Spanish" };
                                                for (const char* l : langs) {
                                                    std::string p = g_AppConfig.GameRootPath + "\\Data\\Lang\\" + std::string(l) + "\\" + bName;
                                                    if (fs::exists(p)) { LoadBank(p); break; }
                                                }
                                            }
                                        };

                                        loadMissingMediaBank(targetLutName);
                                        loadMissingMediaBank("dialogue.big");

                                        for (auto& openBank : g_OpenBanks) {
                                            // Stage the .lut Audio Entry
                                            if (openBank.Type == EBankType::Audio && openBank.FileName.find(".lut") != std::string::npos) {
                                                std::string lowerB = openBank.FileName;
                                                std::transform(lowerB.begin(), lowerB.end(), lowerB.begin(), ::tolower);
                                                if (lowerB == targetLutName) {
                                                    for (auto& depEntry : openBank.Entries) {
                                                        if (depEntry.ID == targetAudioID) {
                                                            std::string lutStageName = expectedSND;
                                                            if (!depEntry.FriendlyName.empty() && depEntry.FriendlyName.rfind("Sound ID ", 0) != 0) {
                                                                lutStageName = depEntry.FriendlyName;
                                                            }
                                                            addEntryToPackage(depEntry.ID, lutStageName, depEntry.Type, openBank.Type, openBank.FileName, "N/A", openBank.FullPath);
                                                        }
                                                    }
                                                }
                                            }
                                            // Stage the dialogue.big LipSync Entry
                                            else if (openBank.Type == EBankType::Dialogue) {
                                                int targetSbIdx = -1;
                                                for (int s = 0; s < openBank.SubBanks.size(); s++) {
                                                    std::string lowerSub = openBank.SubBanks[s].Name;
                                                    std::transform(lowerSub.begin(), lowerSub.end(), lowerSub.begin(), ::tolower);

                                                    // Ensure strict matching so _MAIN doesn't accidentally trigger _MAIN_2
                                                    if (targetSubBankKeyword == "_main" && lowerSub.find("_main_2") != std::string::npos) continue;
                                                    if (targetSubBankKeyword == "_script" && lowerSub.find("_script_2") != std::string::npos) continue;

                                                    if (lowerSub.find(targetSubBankKeyword) != std::string::npos) {
                                                        targetSbIdx = s; break;
                                                    }
                                                }

                                                if (targetSbIdx != -1) {
                                                    // CRITICAL: Force load the correct sub-bank into RAM before we scan it for packaging
                                                    if (openBank.ActiveSubBankIndex != targetSbIdx) {
                                                        LoadSubBankEntries(&openBank, targetSbIdx);
                                                    }

                                                    std::string depSubBank = openBank.SubBanks[openBank.ActiveSubBankIndex].Name;
                                                    for (auto& depEntry : openBank.Entries) {
                                                        if (depEntry.ID == targetAudioID) {
                                                            addEntryToPackage(depEntry.ID, depEntry.Name, depEntry.Type, openBank.Type, openBank.FileName, depSubBank, openBank.FullPath);
                                                        }
                                                    }
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                        }

                        // 3. THE FONT CASCADE: Auto-Pull GlyphData for Streaming Fonts
                        if (bank.Type == EBankType::Fonts && lowerSubBank.find("streaming") != std::string::npos && entry.Type != 2) {
                            // Find the matching GlyphData (Type 2) in this exact subbank
                            for (auto& depEntry : bank.Entries) {
                                if (depEntry.Type == 2) {
                                    addEntryToPackage(depEntry.ID, depEntry.Name, depEntry.Type, bank.Type, bank.FileName, currentSubBank, bank.FullPath);
                                }
                            }
                        }
                    }
                }
            EndOfBankDropLogic:;
            }

            // --- 2. HANDLE DEFINITION ENTRIES ---
            if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("DEF_ENTRY_PAYLOAD")) {
                DefDragPayload* data = (DefDragPayload*)payload->Data;
                auto& entry = g_DefWorkspace.CategorizedDefs[data->Category][data->EntryIndex];

                bool exists = false;
                for (const auto& existing : g_ModPackageEntries) {
                    if (existing.EntryName == entry.Name && existing.Category == EModAssetCategory::Definition) {
                        exists = true; break;
                    }
                }
                if (!exists) {
                    StagedModPackageEntry staged;
                    staged.Category = EModAssetCategory::Definition;
                    staged.EntryName = entry.Name;
                    staged.TypeName = "Definition";
                    staged.BankName = std::filesystem::path(entry.SourceFile).filename().string();
                    staged.SubBankName = data->Category;
                    staged.SourceFullPath = entry.SourceFile;
                    g_ModPackageEntries.push_back(staged);
                }
            }

            // --- 3. HANDLE HEADER ENTRIES ---
            if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("HEADER_ENTRY_PAYLOAD")) {
                HeaderDragPayload* data = (HeaderDragPayload*)payload->Data;
                auto& entry = g_DefWorkspace.AllEnums[data->EnumIndex];

                std::vector<std::string> blockedEnums = {
                    "SNDS", "ESNDS", "EMeshType2", "EAnimType2", "ELipSync", "ELipSync2",
                    "ELipSync3", "ELipSync4", "EGuiGraphicBank", "EParticleEmitter",
                    "EFrontEndGraphicBank", "EEngineGraphic"
                };

                if (std::find(blockedEnums.begin(), blockedEnums.end(), entry.Name) != blockedEnums.end()) {
                    s_ModPackagePopupMsg = "This header is auto-generated by the asset builder and cannot be staged manually!";
                    s_LastExportedModPath = "";
                    s_ShowModPackagePopup = true;
                }
                else {

                    bool exists = false;
                    for (const auto& existing : g_ModPackageEntries) {
                        if (existing.EntryName == entry.Name && existing.Category == EModAssetCategory::Header) {
                            exists = true; break;
                        }
                    }
                    if (!exists) {
                        StagedModPackageEntry staged;
                        staged.Category = EModAssetCategory::Header;
                        staged.EntryName = entry.Name;
                        staged.TypeName = "C++ Header";
                        staged.BankName = std::filesystem::path(entry.FilePath).filename().string();
                        staged.SubBankName = "Defs";
                        staged.SourceFullPath = entry.FilePath;
                        g_ModPackageEntries.push_back(staged);
                    }
                }
            }

            // --- 4. HANDLE ANIMATION EVENT ENTRIES ---
            if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("EVENT_ENTRY_PAYLOAD")) {
                EventDragPayload* data = (EventDragPayload*)payload->Data;
                EventFile* file = (data->FileType == 0) ? &g_EventWorkspace.SoundEvents : &g_EventWorkspace.GameEvents;
                auto& ev = file->Events[data->EventIndex];

                bool exists = false;
                for (const auto& existing : g_ModPackageEntries) {
                    if (existing.EntryName == ev.AnimName && existing.Category == EModAssetCategory::AnimationEvent) {
                        exists = true; break;
                    }
                }
                if (!exists) {
                    StagedModPackageEntry staged;
                    staged.Category = EModAssetCategory::AnimationEvent;
                    staged.EntryName = ev.AnimName;
                    staged.TypeName = (data->FileType == 0) ? "Sound Event" : "Game Event";
                    staged.BankName = file->FileName;
                    staged.SubBankName = "Misc";
                    staged.SourceFullPath = file->FilePath;
                    g_ModPackageEntries.push_back(staged);
                }
            }

            // --- 5. HANDLE FSE SCRIPT ENTRIES ---
            if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("FSE_SCRIPT_PAYLOAD")) {
                FSEDragPayload* data = (FSEDragPayload*)payload->Data;
                if (data->QuestIndex >= 0 && data->QuestIndex < (int)g_FSEWorkspace.Quests.size()) {
                    auto& quest = g_FSEWorkspace.Quests[data->QuestIndex];

                    auto addFSEScript = [&](const std::string& entryName, const std::string& typeName, const std::string& subBank, const std::string& srcPath, uint32_t id) {
                        bool exists = false;
                        for (const auto& existing : g_ModPackageEntries) {
                            if (existing.Category == EModAssetCategory::FSEScript && existing.EntryName == entryName && existing.SubBankName == subBank) {
                                exists = true;
                                break;
                            }
                        }
                        if (!exists) {
                            StagedModPackageEntry staged;
                            staged.Category = EModAssetCategory::FSEScript;
                            staged.EntryID = id;
                            staged.EntryName = entryName;
                            staged.TypeName = typeName;
                            staged.BankName = "FSE";
                            staged.SubBankName = subBank;
                            staged.SourceFullPath = srcPath;
                            g_ModPackageEntries.push_back(staged);
                        }
                    };

                    if (data->ScriptType == 0) {
                        // Entire Quest: Add main script, all extra scripts, all entity scripts
                        std::string mainFileName = fs::path(quest.File).filename().string() + ".lua";
                        std::string mainSrc = (fs::path(g_FSEWorkspace.FSERoot) / (quest.File + ".lua")).string();
                        addFSEScript(mainFileName, "FSE Quest", quest.Name, mainSrc, (uint32_t)quest.ID);

                        for (const auto& extra : quest.ExtraScripts) {
                            std::string extraFile = extra + ".lua";
                            std::string extraSrc = (fs::path(g_FSEWorkspace.FSERoot) / quest.Name / extraFile).string();
                            addFSEScript(extraFile, "FSE Extra Script", quest.Name, extraSrc, 0);
                        }

                        for (const auto& ent : quest.Entities) {
                            std::string entFile = ent.Name + ".lua";
                            std::string entSrc = (fs::path(g_FSEWorkspace.FSERoot) / (ent.File + ".lua")).string();
                            addFSEScript(entFile, "FSE Entity Script", quest.Name + "\\Entities", entSrc, (uint32_t)ent.ID);
                        }
                    }
                    else if (data->ScriptType == 1) {
                        // Main quest script only
                        std::string mainFileName = fs::path(quest.File).filename().string() + ".lua";
                        std::string mainSrc = (fs::path(g_FSEWorkspace.FSERoot) / (quest.File + ".lua")).string();
                        addFSEScript(mainFileName, "FSE Quest Script", quest.Name, mainSrc, (uint32_t)quest.ID);
                    }
                    else if (data->ScriptType == 2) {
                        // Extra script
                        std::string extraName = std::string(data->ExtraScriptName);
                        if (!extraName.empty()) {
                            std::string extraFile = extraName + ".lua";
                            std::string extraSrc = (fs::path(g_FSEWorkspace.FSERoot) / quest.Name / extraFile).string();
                            addFSEScript(extraFile, "FSE Extra Script", quest.Name, extraSrc, 0);
                        }
                    }
                    else if (data->ScriptType == 3) {
                        // Entity script
                        if (data->EntityIndex >= 0 && data->EntityIndex < (int)quest.Entities.size()) {
                            auto& ent = quest.Entities[data->EntityIndex];
                            std::string entFile = ent.Name + ".lua";
                            std::string entSrc = (fs::path(g_FSEWorkspace.FSERoot) / (ent.File + ".lua")).string();
                            addFSEScript(entFile, "FSE Entity Script", quest.Name + "\\Entities", entSrc, (uint32_t)ent.ID);
                        }
                    }
                }
            }

            ImGui::EndDragDropTarget();
        }

        ImGui::Dummy(ImVec2(0, 4.0f));

        // Alert / Notice Card
        ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.12f, 0.10f, 0.06f, 0.70f));
        ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.85f, 0.65f, 0.20f, 0.40f));
        ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 5.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10.0f, 7.0f));
        if (ImGui::BeginChild("##ModBuildNotice", ImVec2(0, 44.0f), true, ImGuiWindowFlags_NoScrollbar)) {
            ImGui::TextColored(ImVec4(1.0f, 0.78f, 0.32f, 1.0f), "[!] Notice:");
            ImGui::SameLine(0, 6.0f);
            ImGui::PushTextWrapPos(0.0f);
            ImGui::TextColored(ImVec4(0.85f, 0.85f, 0.88f, 1.0f),
                "Building exports all staged assets into ExportedMods/<ModName>. Any unsaved modifications in active banks will be compiled.");
            ImGui::PopTextWrapPos();
        }
        ImGui::EndChild();
        ImGui::PopStyleVar(2);
        ImGui::PopStyleColor(2);

        ImGui::Dummy(ImVec2(0, 5.0f));

        // Bottom Controls Row
        bool hasName = (strlen(g_ModNameBuffer) > 0);
        bool hasEntries = !g_ModPackageEntries.empty();
        bool isBuilding = s_ModBuildState.IsBuilding.load();
        bool canBuild = hasName && hasEntries && !isBuilding;

        ImGui::AlignTextToFramePadding();
        if (isBuilding) {
            ImGui::TextColored(ImVec4(0.95f, 0.78f, 0.35f, 1.0f), "Packaging in progress...");
        }
        else if (!hasName && !hasEntries) {
            ImGui::TextColored(ImVec4(0.60f, 0.62f, 0.68f, 1.0f), "Enter a mod name and stage at least one asset to build.");
        }
        else if (!hasName) {
            ImGui::TextColored(ImVec4(0.92f, 0.50f, 0.35f, 1.0f), "Enter a mod name above to enable packaging.");
        }
        else if (!hasEntries) {
            ImGui::TextColored(ImVec4(0.60f, 0.62f, 0.68f, 1.0f), "Stage at least one asset to build the package.");
        }
        else {
            ImGui::TextColored(ImVec4(0.40f, 0.88f, 0.55f, 1.0f), "%zu assets staged ready for packaging.", g_ModPackageEntries.size());
        }

        float buildBtnWidth = 210.0f;
        float availX = ImGui::GetContentRegionAvail().x;
        if (availX > buildBtnWidth) {
            ImGui::SameLine(ImGui::GetWindowWidth() - buildBtnWidth - ImGui::GetStyle().WindowPadding.x);
        }

        ImGui::BeginDisabled(!canBuild);
        if (DrawAccentButton("Build Mod Package", ImVec2(buildBtnWidth, 32.0f),
            canBuild ? ImVec4(0.18f, 0.48f, 0.28f, 0.90f) : ImVec4(0.20f, 0.22f, 0.25f, 0.50f),
            ImVec4(0.24f, 0.65f, 0.36f, 1.00f)))
        {
            std::string modName = g_ModNameBuffer;
            std::vector<StagedModPackageEntry> entries = g_ModPackageEntries;

            s_ModBuildState.IsBuilding = true;
            s_ModBuildState.Finished = false;
            s_ModBuildState.Success = false;
            s_ModBuildState.Progress = 0.0f;
            s_ModBuildState.CurrentItem = 0;
            s_ModBuildState.TotalItems = (int)entries.size();
            {
                std::lock_guard<std::mutex> lock(s_ModBuildState.Mutex);
                s_ModBuildState.ModName = modName;
                s_ModBuildState.StageText = "Initializing...";
                s_ModBuildState.ItemText = "Preparing staged assets";
                s_ModBuildState.ErrorMessage = "";
                s_ModBuildState.OutputPath = fs::current_path().string() + "\\ExportedMods\\" + modName;
            }

            s_TriggerBuildProgressModal = true;

            std::thread([modName, entries]() {
                try {
                    ModManagerCompiler::BuildPackageStructure(modName, entries, [](float p, const std::string& stage, const std::string& item, int cur, int tot) {
                        s_ModBuildState.Progress = p;
                        s_ModBuildState.CurrentItem = cur;
                        s_ModBuildState.TotalItems = tot;
                        {
                            std::lock_guard<std::mutex> lock(s_ModBuildState.Mutex);
                            s_ModBuildState.StageText = stage;
                            s_ModBuildState.ItemText = item;
                        }
                    });

                    s_ModBuildState.Progress = 1.0f;
                    s_ModBuildState.Success = true;
                    {
                        std::lock_guard<std::mutex> lock(s_ModBuildState.Mutex);
                        s_ModBuildState.StageText = "Package build complete!";
                        s_ModBuildState.ItemText = "All staged assets compiled and written.";
                    }
                }
                catch (const std::exception& e) {
                    s_ModBuildState.Success = false;
                    std::lock_guard<std::mutex> lock(s_ModBuildState.Mutex);
                    s_ModBuildState.ErrorMessage = e.what();
                    s_ModBuildState.StageText = "Build failed";
                }
                catch (...) {
                    s_ModBuildState.Success = false;
                    std::lock_guard<std::mutex> lock(s_ModBuildState.Mutex);
                    s_ModBuildState.ErrorMessage = "An unknown error occurred during packaging.";
                    s_ModBuildState.StageText = "Build failed";
                }

                s_ModBuildState.Finished = true;
                s_ModBuildState.IsBuilding = false;
            }).detach();
        }
        ImGui::EndDisabled();

        // Async Build Progress Modal Popup
        if (s_TriggerBuildProgressModal) {
            ImGui::OpenPopup("ModPackageBuildProgressModal");
            s_TriggerBuildProgressModal = false;
        }

        ImGui::PushStyleColor(ImGuiCol_ModalWindowDimBg, ImVec4(0.0f, 0.0f, 0.0f, 0.75f));
        ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.07f, 0.08f, 0.11f, 0.98f));
        ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.85f, 0.70f, 0.30f, 0.35f));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 10.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(20.0f, 18.0f));

        ImGui::SetNextWindowSize(ImVec2(520, 0), ImGuiCond_Appearing);
        ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));

        if (ImGui::BeginPopupModal("ModPackageBuildProgressModal", NULL, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoSavedSettings)) {
            bool building = s_ModBuildState.IsBuilding.load();
            bool finished = s_ModBuildState.Finished.load();
            bool success = s_ModBuildState.Success.load();
            float progress = s_ModBuildState.Progress.load();
            int curItem = s_ModBuildState.CurrentItem.load();
            int totalItems = s_ModBuildState.TotalItems.load();

            std::string modName, stageText, itemText, errorMsg, outputPath;
            {
                std::lock_guard<std::mutex> lock(s_ModBuildState.Mutex);
                modName = s_ModBuildState.ModName;
                stageText = s_ModBuildState.StageText;
                itemText = s_ModBuildState.ItemText;
                errorMsg = s_ModBuildState.ErrorMessage;
                outputPath = s_ModBuildState.OutputPath;
            }

            const char* title = finished ? (success ? "PACKAGE COMPLETE" : "BUILD FAILED") : "BUILDING MOD PACKAGE";
            DrawGoldModalHeader(title);

            ImGui::TextColored(ImVec4(0.95f, 0.78f, 0.35f, 1.0f), "Mod Package:");
            ImGui::SameLine();
            ImGui::TextColored(ImVec4(0.90f, 0.92f, 0.96f, 1.0f), "%s", modName.c_str());

            ImGui::Dummy(ImVec2(0, 4.0f));

            if (building) {
                static const char* dots[] = { "", ".", "..", "..." };
                int dotIdx = (int)(ImGui::GetTime() * 3.0) % 4;
                ImGui::TextColored(ImVec4(0.70f, 0.85f, 0.95f, 1.0f), "%s%s", stageText.c_str(), dots[dotIdx]);
            }
            else if (success) {
                ImGui::TextColored(ImVec4(0.40f, 0.88f, 0.55f, 1.0f), "[SUCCESS] Mod package created successfully!");
            }
            else {
                ImGui::TextColored(ImVec4(0.92f, 0.40f, 0.40f, 1.0f), "[ERROR] Build failed:");
            }

            ImGui::Dummy(ImVec2(0, 4.0f));

            // Progress Bar
            char overlayBuf[128];
            if (finished) {
                if (success) {
                    snprintf(overlayBuf, sizeof(overlayBuf), "Complete (%d / %d assets)", totalItems, totalItems);
                } else {
                    snprintf(overlayBuf, sizeof(overlayBuf), "Build Failed");
                }
            } else {
                if (totalItems > 0 && curItem > 0) {
                    snprintf(overlayBuf, sizeof(overlayBuf), "%.0f%% (%d / %d assets)", progress * 100.0f, curItem, totalItems);
                } else {
                    snprintf(overlayBuf, sizeof(overlayBuf), "%.0f%%", progress * 100.0f);
                }
            }

            ImGui::PushStyleColor(ImGuiCol_PlotHistogram, (success || building) ? ImVec4(0.95f, 0.78f, 0.35f, 0.90f) : ImVec4(0.85f, 0.28f, 0.28f, 0.90f));
            ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0.12f, 0.13f, 0.17f, 0.85f));
            ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 5.0f);
            ImGui::ProgressBar(progress, ImVec2(480.0f, 24.0f), overlayBuf);
            ImGui::PopStyleVar();
            ImGui::PopStyleColor(2);

            ImGui::Dummy(ImVec2(0, 6.0f));

            if (building) {
                // Smooth rotating arc spinner next to item info
                ImDrawList* dl = ImGui::GetWindowDrawList();
                ImVec2 curPos = ImGui::GetCursorScreenPos();
                float time = (float)ImGui::GetTime();
                float spinRadius = 7.0f;
                ImVec2 spinCenter = ImVec2(curPos.x + spinRadius + 2.0f, curPos.y + spinRadius + 2.0f);

                float aMin = time * 6.0f;
                float aMax = aMin + 1.8f;
                dl->PathClear();
                dl->PathArcTo(spinCenter, spinRadius, aMin, aMax, 16);
                dl->PathStroke(IM_COL32(242, 193, 78, 220), 0, 2.0f);

                ImGui::SetCursorScreenPos(ImVec2(curPos.x + spinRadius * 2.0f + 10.0f, curPos.y));
                ImGui::PushTextWrapPos(ImGui::GetCursorPos().x + 450.0f);
                if (!itemText.empty()) {
                    ImGui::TextDisabled("Item: %s", itemText.c_str());
                } else {
                    ImGui::TextDisabled("Processing assets...");
                }
                ImGui::PopTextWrapPos();

                ImGui::Dummy(ImVec2(0, 8.0f));
                ImGui::TextColored(ImVec4(0.60f, 0.62f, 0.68f, 0.85f), "Please wait while assets are compiled and written...");
            }
            else if (success) {
                if (!outputPath.empty()) {
                    ImGui::TextDisabled("Output Directory:");
                    ImGui::PushTextWrapPos(ImGui::GetCursorPos().x + 480.0f);
                    ImGui::TextWrapped("%s", outputPath.c_str());
                    ImGui::PopTextWrapPos();
                }
            }
            else {
                if (!errorMsg.empty()) {
                    ImGui::PushTextWrapPos(ImGui::GetCursorPos().x + 480.0f);
                    ImGui::TextWrapped("%s", errorMsg.c_str());
                    ImGui::PopTextWrapPos();
                }
            }

            ImGui::Dummy(ImVec2(0, 10.0f));
            ImGui::Separator();
            ImGui::Dummy(ImVec2(0, 8.0f));

            if (finished) {
                if (success && !outputPath.empty() && fs::exists(outputPath)) {
                    if (DrawAccentButton("Open Folder in Explorer", ImVec2(190, 30),
                        ImVec4(0.18f, 0.35f, 0.60f, 0.90f), ImVec4(0.25f, 0.48f, 0.80f, 1.00f))) {
                        ShellExecuteA(NULL, "open", outputPath.c_str(), NULL, NULL, SW_SHOWNORMAL);
                    }
                    ImGui::SameLine(0, 10.0f);
                }

                if (DrawAccentButton("Close", ImVec2(100, 30),
                    ImVec4(0.20f, 0.22f, 0.26f, 0.90f), ImVec4(0.30f, 0.33f, 0.38f, 1.00f))) {
                    s_ModBuildState.Finished = false;
                    ImGui::CloseCurrentPopup();
                }
            }
            else {
                ImGui::TextDisabled("Background build in progress - EgoCore is responsive.");
            }

            ImGui::EndPopup();
        }
        ImGui::PopStyleVar(2);
        ImGui::PopStyleColor(3);

        // Notification Modal Popup (drag-and-drop notices)
        if (s_ShowModPackagePopup) {
            ImGui::OpenPopup("Mod Package Notification");
            s_ShowModPackagePopup = false;
        }

        ImGui::PushStyleColor(ImGuiCol_ModalWindowDimBg, ImVec4(0.0f, 0.0f, 0.0f, 0.75f));
        ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.07f, 0.08f, 0.11f, 0.98f));
        ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.85f, 0.70f, 0.30f, 0.35f));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 10.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(20.0f, 18.0f));

        ImGui::SetNextWindowSize(ImVec2(480, 0), ImGuiCond_Appearing);
        ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));

        if (ImGui::BeginPopupModal("Mod Package Notification", NULL, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoSavedSettings)) {
            DrawGoldModalHeader("NOTICE");

            ImGui::PushTextWrapPos(ImGui::GetCursorPos().x + 440.0f);
            ImGui::TextColored(ImVec4(0.95f, 0.70f, 0.25f, 1.0f), "%s", s_ModPackagePopupMsg.c_str());
            ImGui::PopTextWrapPos();

            ImGui::Dummy(ImVec2(0, 10.0f));
            ImGui::Separator();
            ImGui::Dummy(ImVec2(0, 8.0f));

            if (DrawAccentButton("OK", ImVec2(100, 28),
                ImVec4(0.20f, 0.22f, 0.26f, 0.90f), ImVec4(0.30f, 0.33f, 0.38f, 1.00f))) {
                ImGui::CloseCurrentPopup();
            }

            ImGui::EndPopup();
        }
        ImGui::PopStyleVar(2);
        ImGui::PopStyleColor(3);
    }
    ImGui::End();
}