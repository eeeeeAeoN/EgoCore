#pragma once
#include <directxmath.h>
#include <string>
#include <vector>
#include <map>
#include <set>
#include <fstream>
#include <sstream>
#include <iomanip>
#include <filesystem>
#include <algorithm>
#include <cmath>
#include <cstdint>
#ifdef STB_IMAGE_IMPLEMENTATION
#pragma push_macro("STB_IMAGE_IMPLEMENTATION")
#undef STB_IMAGE_IMPLEMENTATION
#include "../Utilities/stb_image.h"
#pragma pop_macro("STB_IMAGE_IMPLEMENTATION")
#else
#include "../Utilities/stb_image.h"
#endif

namespace WorldEditor {

namespace fs = std::filesystem;

struct SkyFlareElement {
    float radius = 6000.0f;
    float position = 0.0f;
    DirectX::XMFLOAT3 color = { 1.0f, 1.0f, 1.0f };
    std::string texture;
};

struct SkyDefConfig {
    float sunRadius = 100.0f;
    std::string sunTexture = "GRAPHIC_ATMOSPHERIC_SUN";
    float moonRadius = 300.0f;
    std::string moonTexture = "GRAPHIC_ATMOSPHERIC_MOON";
    float sunFlareRadius = 32000.0f;
    std::string sunFlareTexture = "GRAPHIC_ATMOSPHERIC_SUN_FLARE";
    std::string starTexture = "GRAPHIC_ATMOSPHERIC_STAR";
    float starSize = 22.0f;
    float twinkleInterval = 10.0f;
    float twinkleSpeed = 2.0f;
    float twinkleMin = 0.25f;
    float twinkleMax = 1.0f;
    std::vector<SkyFlareElement> flareElements;
};

struct EnvTimeKeyframe {
    int slotIndex = 0;
    float timeOfDay = 0.0f;
    bool moonLit = false;

    // Fog
    float fogStartZ = 0.0f;
    float fogEndZ = 120.0f;

    // Sky & Clouds
    std::string skyTexture0;
    std::string skyTexture1;
    float skyTexture1Blend = 0.0f;
    std::string cloudLowerTexture;
    std::string cloudLowerTexture1;
    float cloudLowerBlend = 0.0f;
    float cloudLowerSpeed = 1.0f;
    std::string cloudUpperTexture;
    std::string cloudUpperTexture1;
    float cloudUpperBlend = 0.0f;
    float cloudUpperSpeed = 0.5f;

    // Shadows (retail FableWin Scalers[21..22])
    float shadowFactor = 0.0f;
    float fadedShadowFactor = 0.5f;

    // Bloom / Glow (retail FableWin Scalers[18..20])
    float glowThresholdScale = 1.0f;
    float glowBloomScale = 0.5f;
    float glowMotionBlur = 0.0f;

    // Water (retail FableWin Scalers[2..4, 23..29])
    float waterReflectionBlend = 0.7f;
    float waterAlphaFactor = 0.9f;
    float waterSpecFactor = 1.5f;
    float waterRefractionBlendStart = 0.0f;
    float waterRefractionBlendEnd = 15.0f;
    float waterFlowSpeedFactor = 0.25f;
    float waterOscilationSpeed = 0.05f;
    float waterSwellFactor = 0.0625f;
    float waterShoreSwellFactor = 0.04167f;
    float waterReflectionOffset = 0.01f;

    // Weather (retail FableWin Scalers[14..17])
    float snowStrength = 0.0f;
    float rainStrength = 0.0f;
    float mistMaxAlpha = 0.0f;
    float lightningFrequency = 0.0f;
};

struct EnvDayTheme {
    std::string name;
    int colourLookupColumn = 0;

    // Exact FableWin Sun/Moon orbit parameters (Scalers[8..13])
    float sunTilt = 0.55f;
    float sunRotate = 0.40f;
    float sunHeight = 0.0f;
    bool hasSunTilt = false;
    bool hasSunRotate = false;
    bool hasSunHeight = false;

    float moonTilt = 0.55f;
    float moonRotate = 0.40f;
    float moonHeight = 0.0f;
    bool hasMoonTilt = false;
    bool hasMoonRotate = false;
    bool hasMoonHeight = false;

    DirectX::XMFLOAT3 editorColour = { 0.5f, 0.7f, 0.9f };
    bool hasEditorColour = false;
    float fishWeightMult = 1.0f;
    bool hasFishWeightMult = false;

    std::vector<EnvTimeKeyframe> keyframes;
};

struct EvaluatedEnvironment {
    // 19 LUT colour slots
    DirectX::XMFLOAT3 diffuseColor = { 0.95f, 0.92f, 0.84f };
    DirectX::XMFLOAT3 ambientColor = { 0.42f, 0.46f, 0.54f };
    DirectX::XMFLOAT3 cloudColor = { 0.95f, 0.95f, 0.98f };
    DirectX::XMFLOAT3 backlightColor = { 0.25f, 0.28f, 0.18f };
    DirectX::XMFLOAT3 reflectionColor = { 0.80f, 0.85f, 0.90f };
    DirectX::XMFLOAT3 mistColor = { 0.65f, 0.72f, 0.78f };
    DirectX::XMFLOAT3 fogColor = { 0.48f, 0.58f, 0.72f };
    DirectX::XMFLOAT3 sunColor = { 1.0f, 0.95f, 0.85f };
    DirectX::XMFLOAT3 moonColor = { 0.75f, 0.82f, 0.95f };
    DirectX::XMFLOAT3 starsColor = { 0.0f, 0.0f, 0.0f };
    DirectX::XMFLOAT3 sunFlareColor = { 1.0f, 0.92f, 0.75f };
    DirectX::XMFLOAT3 lensFlareColor = { 0.85f, 0.88f, 1.0f };
    DirectX::XMFLOAT3 skyGradTop = { 0.22f, 0.42f, 0.74f };
    DirectX::XMFLOAT3 skyGradBottom = { 0.58f, 0.70f, 0.86f };
    DirectX::XMFLOAT3 waterColor = { 0.14f, 0.36f, 0.42f };
    DirectX::XMFLOAT3 seaColor = { 0.08f, 0.24f, 0.38f };
    DirectX::XMFLOAT3 glowThresholdColor = { 0.30f, 0.59f, 0.11f };
    DirectX::XMFLOAT3 glowBloomColor = { 0.45f, 0.42f, 0.36f };

    float fogAlpha = 1.0f;
    float skyGradTopAlpha = 0.0f;
    float skyGradBottomAlpha = 1.0f;

    DirectX::XMFLOAT3 sunDir = { 0.35f, 0.85f, 0.38f };
    DirectX::XMFLOAT3 moonDir = { -0.35f, -0.85f, -0.38f };
    DirectX::XMFLOAT3 activeLightDir = { 0.35f, 0.85f, 0.38f };

    float fogStartZ = 0.0f;
    float fogEndZ = 120.0f;
    float shadowFactor = 0.0f;
    float fadedShadowFactor = 0.5f;
    float glowThresholdScale = 1.0f;
    float glowBloomScale = 0.5f;
    float glowMotionBlur = 0.0f;

    float waterReflectionBlend = 0.75f;
    float waterAlphaFactor = 0.9f;
    float waterSpecFactor = 1.5f;
    float waterRefractionBlendStart = 0.0f;
    float waterRefractionBlendEnd = 15.0f;
    float waterFlowSpeedFactor = 0.25f;
    float waterOscilationSpeed = 0.05f;
    float waterSwellFactor = 0.0625f;
    float waterShoreSwellFactor = 0.04167f;
    float waterReflectionOffset = 0.01f;

    float snowStrength = 0.0f;
    float rainStrength = 0.0f;
    float mistMaxAlpha = 0.0f;
    float lightningFrequency = 0.0f;

    float moonLitBlend = 0.0f;
    bool moonLit = false;

    // Retail Fable light attenuator & region spotlight shadow mode state
    float timeOfDay = 12.0f; // 0..24 hours (used by CTCLight DaylightAttenuator)
    float sunlightAttenuatorAngleFadeStart = 0.0f;
    float sunlightAttenuatorAngleFadeEnd = 1.0f;
    bool spotlightShadowMode = false; // CRegionDef::EnableSpotlightShadowMode (interiors without sun shadows)

    std::string skyTex0 = "GRAPHIC_ATMOSPHERIC_SKY_MIDDAY";
    std::string skyTex1;
    float skyTex1Blend = 0.0f;
    std::string cloudLowerTex = "SKY_BRIGHTWOOD_CLOUDS_02";
    std::string cloudLowerTex1;
    float cloudLowerBlend = 0.0f;
    float cloudLowerSpeed = 1.0f;
    std::string cloudUpperTex = "SKY_BRIGHTWOOD_CLOUDS_01";
    std::string cloudUpperTex1;
    float cloudUpperBlend = 0.0f;
    float cloudUpperSpeed = 0.5f;

    std::string sunTex = "GRAPHIC_ATMOSPHERIC_SUN";
    float sunRadius = 100.0f;
    std::string moonTex = "GRAPHIC_ATMOSPHERIC_MOON";
    float moonRadius = 300.0f;
    std::string sunFlareTex = "GRAPHIC_ATMOSPHERIC_SUN_FLARE";
    float sunFlareRadius = 32000.0f;
    std::string starTex = "GRAPHIC_ATMOSPHERIC_STAR";
    float starSize = 22.0f;
    float twinkleInterval = 10.0f;
    float twinkleSpeed = 2.0f;
    float twinkleMin = 0.25f;
    float twinkleMax = 1.0f;
    std::vector<SkyFlareElement> flareElements;
    std::string waterBumpTex = "WATER_BUMP_PC";
    std::string waterBumpBigTex = "WATER_BUMP_BIG";
    std::string waterBumpSmallTex = "WATER_BUMP_SMALL";
    std::string waterEdgeAlphaTex = "WATER_EDGE_ALPHA";
    std::string waterSurfTex = "WATER_SURF";
    std::string waterEnvMapOverlayTex;
    std::string iceTex = "ICE_TEXTURE";
    std::string iceBumpTex = "ICE_BUMP_PC";

    float seaRadius = 10000.0f;
    float seaFlatSectionStart = 5000.0f;
    float seaFlatSectionEnd = 6000.0f;

    float cloudSpeedMultiplier = 0.15f;
    float cloudTexCoordMultiplier = 1.0f;
    float cloudTexCoordOffset = 4.0f;
    float cloudHeightOffset = -1000.0f;
};

struct EnvLutRowInfo {
    int rowIndex;
    const char* label;
    const char* category;
    bool isScalarAlpha; // true for FogAlpha, SkyGradTopAlpha, SkyGradBottomAlpha (uses R channel)
};

class EnvironmentSystem {
public:
    SkyDefConfig skyDef;
    std::vector<EnvDayTheme> themes;

    std::string colourLookupTexture = "lighting_colours.tga";
    int diffuseRow = 0;
    int ambientRow = 1;
    int cloudRow = 2;
    int backlightRow = 3;
    int reflectionRow = 4;
    int mistRow = 5;
    int fogRow = 6;
    int fogAlphaRow = 7;
    int sunRow = 8;
    int moonRow = 9;
    int starsRow = 10;
    int sunFlareRow = 11;
    int lensFlareRow = 12;
    int skyGradTopRow = 13;
    int skyGradTopAlphaRow = 14;
    int skyGradBottomRow = 15;
    int skyGradBottomAlphaRow = 16;
    int waterRow = 17;
    int seaRow = 18;
    int glowThresholdRow = 19;
    int glowBloomRow = 20;

    float diffuseClampAngle = 0.16f;
    float sunlightAttenuatorAngleFadeStart = 0.0f;
    float sunlightAttenuatorAngleFadeEnd = 1.0f;

    std::string waterBumpMapPC = "WATER_BUMP_PC";
    std::string waterBumpBig = "WATER_BUMP_BIG";
    std::string waterBumpSmall = "WATER_BUMP_SMALL";
    std::string waterEdgeAlpha = "WATER_EDGE_ALPHA";
    std::string waterSurf = "WATER_SURF";
    std::string waterEnvMapOverlay;
    std::string iceTexture = "ICE_TEXTURE";
    std::string iceBumpMapPC = "ICE_BUMP_PC";
    float seaRadius = 10000.0f;
    float seaFlatSectionStart = 5000.0f;
    float seaFlatSectionEnd = 6000.0f;
    float cloudSpeedMultiplier = 0.15f;
    float cloudTexCoordMultiplier = 1.0f;
    float cloudTexCoordOffset = 4.0f;
    float cloudHeightOffset = -1000.0f;

    bool skyDefLoaded = false;
    bool envDefLoaded = false;
    bool lutLoaded = false;
    bool envDefDirty = false;
    bool lutDirty = false;

    std::string envDefPath;
    std::string lutPath;
    std::string envHeaderBlockRaw; // Verbatim #definition ENVIRONMENT ... #end_definition preserved on save
    std::map<std::string, std::string> regionEnvThemes;
    std::map<std::string, bool> regionSpotlightShadowModes;
    std::vector<std::string> allRegionDefs;
    std::vector<std::string> knownSkyTextures;
    std::vector<std::string> knownCloudTextures;

    // All 21 LUT rows in retail order
    std::vector<EnvLutRowInfo> GetLutRowTable() const {
        return {
            { diffuseRow,            "Diffuse Light",         "Lighting",  false },
            { ambientRow,            "Ambient Light",         "Lighting",  false },
            { backlightRow,          "Backlight Fill",        "Lighting",  false },
            { reflectionRow,         "Reflection Tint",       "Lighting",  false },
            { cloudRow,              "Cloud Colour",          "Sky",       false },
            { sunRow,                "Sun Colour",            "Sky",       false },
            { moonRow,               "Moon Colour",           "Sky",       false },
            { starsRow,              "Stars Colour",          "Sky",       false },
            { sunFlareRow,           "Sun Flare Colour",      "Sky",       false },
            { lensFlareRow,          "Lens Flare Colour",     "Sky",       false },
            { skyGradTopRow,         "Sky Gradient Top",      "Sky",       false },
            { skyGradTopAlphaRow,    "Sky Grad Top Alpha",    "Sky",       true  },
            { skyGradBottomRow,      "Sky Gradient Bottom",   "Sky",       false },
            { skyGradBottomAlphaRow, "Sky Grad Bottom Alpha", "Sky",       true  },
            { fogRow,                "Fog Colour",            "Fog/Mist",  false },
            { fogAlphaRow,           "Fog Max Alpha",         "Fog/Mist",  true  },
            { mistRow,               "Mist Effect Colour",    "Fog/Mist",  false },
            { waterRow,              "Water Colour",          "Water",     false },
            { seaRow,                "Sea Colour",            "Water",     false },
            { glowThresholdRow,      "Glow Threshold",        "Bloom",     false },
            { glowBloomRow,          "Glow Bloom Tint",       "Bloom",     false },
        };
    }

    int GetLutWidth() const { return lutWidth_; }
    int GetLutHeight() const { return lutHeight_; }

    // --- UNDO / REDO FOR LIGHTING MODE ---
    struct EnvEditSnapshot {
        std::vector<EnvDayTheme> themes;
        int lutW = 0;
        int lutH = 0;
        std::vector<uint8_t> lutPixels;
    };

    bool CanUndo() const { return !undoStack_.empty(); }
    bool CanRedo() const { return !redoStack_.empty(); }

    void PushUndoSnapshot() {
        EnvEditSnapshot s;
        s.themes = themes;
        s.lutW = lutWidth_;
        s.lutH = lutHeight_;
        s.lutPixels = lutPixels_;
        undoStack_.push_back(std::move(s));
        if (undoStack_.size() > 48) undoStack_.erase(undoStack_.begin());
        redoStack_.clear();
    }

    bool Undo() {
        if (undoStack_.empty()) return false;
        EnvEditSnapshot cur = { themes, lutWidth_, lutHeight_, lutPixels_ };
        redoStack_.push_back(std::move(cur));
        EnvEditSnapshot prev = std::move(undoStack_.back());
        undoStack_.pop_back();
        themes = std::move(prev.themes);
        lutWidth_ = prev.lutW;
        lutHeight_ = prev.lutH;
        lutPixels_ = std::move(prev.lutPixels);
        envDefDirty = true;
        lutDirty = true;
        return true;
    }

    bool Redo() {
        if (redoStack_.empty()) return false;
        EnvEditSnapshot cur = { themes, lutWidth_, lutHeight_, lutPixels_ };
        undoStack_.push_back(std::move(cur));
        EnvEditSnapshot next = std::move(redoStack_.back());
        redoStack_.pop_back();
        themes = std::move(next.themes);
        lutWidth_ = next.lutW;
        lutHeight_ = next.lutH;
        lutPixels_ = std::move(next.lutPixels);
        envDefDirty = true;
        lutDirty = true;
        return true;
    }

    void Clear() {
        loadedRoot_.clear();
        themes.clear();
        lutWidth_ = 0;
        lutHeight_ = 0;
        lutPixels_.clear();
        undoStack_.clear();
        redoStack_.clear();
        envDefDirty = false;
        lutDirty = false;
    }

    void LoadFromGameRoot(const std::string& gameRoot) {
        if (loadedRoot_ == gameRoot && !gameRoot.empty()) return;
        loadedRoot_ = gameRoot;
        themes.clear();
        regionEnvThemes.clear();
        knownSkyTextures.clear();
        knownCloudTextures.clear();
        lutPixels_.clear();
        undoStack_.clear();
        redoStack_.clear();
        lutWidth_ = 0;
        lutHeight_ = 0;
        skyDefLoaded = false;
        envDefLoaded = false;
        lutLoaded = false;
        envDefDirty = false;
        lutDirty = false;
        envDefPath.clear();
        lutPath.clear();
        envHeaderBlockRaw.clear();

        if (gameRoot.empty()) return;
        fs::path root(gameRoot);

        for (const auto& cand : {
            root / "Data" / "Defs" / "sky_theme.def",
            root / "Resources" / "Data" / "Defs" / "sky_theme.def" }) {
            if (fs::exists(cand) && ParseSkyThemeDef(cand.string())) {
                skyDefLoaded = true;
                break;
            }
        }

        for (const auto& cand : {
            root / "Data" / "Defs" / "environment.def",
            root / "Resources" / "Data" / "Defs" / "environment.def" }) {
            if (fs::exists(cand) && ParseEnvironmentDef(cand.string())) {
                envDefLoaded = true;
                envDefPath = cand.string();
                break;
            }
        }

        for (const auto& cand : {
            root / "Data" / "Defs" / "region.def",
            root / "Resources" / "Data" / "Defs" / "region.def" }) {
            if (fs::exists(cand)) {
                ParseRegionDef(cand.string());
                break;
            }
        }

        std::vector<fs::path> lutCandidates = {
            root / "data" / "LightingTable" / colourLookupTexture,
            root / "Data" / "LightingTable" / colourLookupTexture,
            root / "data" / "LightingTable" / "lighting_colours.tga",
            root / "Data" / "LightingTable" / "lighting_colours.tga"
        };
        for (const auto& cand : lutCandidates) {
            if (fs::exists(cand) && LoadLookupTGA(cand.string())) {
                lutLoaded = true;
                lutPath = cand.string();
                break;
            }
        }
        RebuildKnownTextureLists();
    }

    void RebuildKnownTextureLists() {
        std::set<std::string> skies, clouds;
        for (const auto& th : themes) {
            for (const auto& kf : th.keyframes) {
                if (!kf.skyTexture0.empty()) skies.insert(kf.skyTexture0);
                if (!kf.skyTexture1.empty()) skies.insert(kf.skyTexture1);
                if (!kf.cloudLowerTexture.empty()) clouds.insert(kf.cloudLowerTexture);
                if (!kf.cloudLowerTexture1.empty()) clouds.insert(kf.cloudLowerTexture1);
                if (!kf.cloudUpperTexture.empty()) clouds.insert(kf.cloudUpperTexture);
                if (!kf.cloudUpperTexture1.empty()) clouds.insert(kf.cloudUpperTexture1);
            }
        }
        knownSkyTextures.assign(skies.begin(), skies.end());
        knownCloudTextures.assign(clouds.begin(), clouds.end());
    }

    // --- MUTABLE LUT PIXEL API ---
    void EnsureLutSize(int minWidth, int minHeight = 24) {
        if (minWidth <= lutWidth_ && minHeight <= lutHeight_ && lutLoaded) return;
        int newW = (std::max)(lutWidth_, minWidth);
        int newH = (std::max)((std::max)(lutHeight_, minHeight), 24);
        std::vector<uint8_t> next(static_cast<size_t>(newW) * newH * 4, 255);
        for (int y = 0; y < lutHeight_; ++y) {
            for (int x = 0; x < lutWidth_; ++x) {
                size_t src = (static_cast<size_t>(y) * lutWidth_ + x) * 4;
                size_t dst = (static_cast<size_t>(y) * newW + x) * 4;
                next[dst + 0] = lutPixels_[src + 0];
                next[dst + 1] = lutPixels_[src + 1];
                next[dst + 2] = lutPixels_[src + 2];
                next[dst + 3] = lutPixels_[src + 3];
            }
        }
        lutPixels_ = std::move(next);
        lutWidth_ = newW;
        lutHeight_ = newH;
        lutLoaded = true;
    }

    int FindNextFreeLutColumn() const {
        int maxUsed = 0;
        for (const auto& th : themes) {
            for (const auto& kf : th.keyframes) {
                maxUsed = (std::max)(maxUsed, th.colourLookupColumn + kf.slotIndex + 1);
            }
            if (th.keyframes.empty()) maxUsed = (std::max)(maxUsed, th.colourLookupColumn + 1);
        }
        return (std::max)(maxUsed, lutWidth_);
    }

    void CopyLutColumn(int srcCol, int dstCol) {
        EnsureLutSize(dstCol + 1, (std::max)(lutHeight_, 24));
        if (srcCol < 0 || srcCol >= lutWidth_) return;
        for (int y = 0; y < lutHeight_; ++y) {
            size_t s = (static_cast<size_t>(y) * lutWidth_ + srcCol) * 4;
            size_t d = (static_cast<size_t>(y) * lutWidth_ + dstCol) * 4;
            lutPixels_[d + 0] = lutPixels_[s + 0];
            lutPixels_[d + 1] = lutPixels_[s + 1];
            lutPixels_[d + 2] = lutPixels_[s + 2];
            lutPixels_[d + 3] = lutPixels_[s + 3];
        }
        lutDirty = true;
    }

    void SetPixelRGB(int col, int row, float r, float g, float b) {
        if (col < 0 || row < 0) return;
        EnsureLutSize(col + 1, row + 1);
        size_t idx = (static_cast<size_t>(row) * lutWidth_ + col) * 4;
        lutPixels_[idx + 0] = static_cast<uint8_t>(std::clamp(std::lround(r * 255.0f), 0L, 255L));
        lutPixels_[idx + 1] = static_cast<uint8_t>(std::clamp(std::lround(g * 255.0f), 0L, 255L));
        lutPixels_[idx + 2] = static_cast<uint8_t>(std::clamp(std::lround(b * 255.0f), 0L, 255L));
        lutPixels_[idx + 3] = 255;
        lutDirty = true;
    }

    // --- THEME & KEYFRAME CRUD ---
    int AddNewTheme(const std::string& newName, int cloneFromIdx = -1) {
        PushUndoSnapshot();
        EnvDayTheme t;
        if (cloneFromIdx >= 0 && cloneFromIdx < static_cast<int>(themes.size())) {
            t = themes[cloneFromIdx];
        }
        else {
            EnvTimeKeyframe k0; k0.slotIndex = 0; k0.timeOfDay = 0.0f; k0.moonLit = true; k0.skyTexture0 = "GRAPHIC_ATMOSPHERIC_SKY_MIDNIGHT";
            EnvTimeKeyframe k1; k1.slotIndex = 1; k1.timeOfDay = 6.0f; k1.moonLit = false; k1.skyTexture0 = "GRAPHIC_ATMOSPHERIC_SKY_MORNING_BRIGHTWOOD";
            EnvTimeKeyframe k2; k2.slotIndex = 2; k2.timeOfDay = 12.0f; k2.moonLit = false; k2.skyTexture0 = "GRAPHIC_ATMOSPHERIC_SKY_MIDDAY";
            EnvTimeKeyframe k3; k3.slotIndex = 3; k3.timeOfDay = 18.0f; k3.moonLit = false; k3.skyTexture0 = "GRAPHIC_ATMOSPHERIC_SKY_EVENING";
            t.keyframes = { k0, k1, k2, k3 };
        }
        t.name = newName;
        int newBaseCol = FindNextFreeLutColumn();
        int oldBaseCol = t.colourLookupColumn;
        t.colourLookupColumn = newBaseCol;
        int maxSlot = 0;
        for (const auto& kf : t.keyframes) maxSlot = (std::max)(maxSlot, kf.slotIndex);
        EnsureLutSize(newBaseCol + maxSlot + 1, (std::max)(lutHeight_, 24));
        if (cloneFromIdx >= 0 && cloneFromIdx < static_cast<int>(themes.size())) {
            for (const auto& kf : t.keyframes) {
                CopyLutColumn(oldBaseCol + kf.slotIndex, newBaseCol + kf.slotIndex);
            }
        }
        themes.push_back(std::move(t));
        envDefDirty = true;
        lutDirty = true;
        return static_cast<int>(themes.size()) - 1;
    }

    bool DeleteTheme(int idx) {
        if (idx < 0 || idx >= static_cast<int>(themes.size()) || themes.size() <= 1) return false;
        PushUndoSnapshot();
        themes.erase(themes.begin() + idx);
        envDefDirty = true;
        return true;
    }

    int AddKeyframe(int themeIdx, float timeOfDay, int copyFromKfIdx = -1) {
        if (themeIdx < 0 || themeIdx >= static_cast<int>(themes.size())) return -1;
        PushUndoSnapshot();
        auto& th = themes[themeIdx];
        int nextSlot = 0;
        for (const auto& kf : th.keyframes) nextSlot = (std::max)(nextSlot, kf.slotIndex + 1);

        // If the new slot would collide with another theme's LUT column, relocate this theme's columns to the end of the atlas
        int targetCol = th.colourLookupColumn + nextSlot;
        bool collides = false;
        for (int ti = 0; ti < static_cast<int>(themes.size()); ++ti) {
            if (ti == themeIdx) continue;
            for (const auto& okf : themes[ti].keyframes) {
                if (themes[ti].colourLookupColumn + okf.slotIndex == targetCol) { collides = true; break; }
            }
            if (collides) break;
        }
        if (collides) {
            int newBase = FindNextFreeLutColumn();
            int oldBase = th.colourLookupColumn;
            EnsureLutSize(newBase + nextSlot + 1, (std::max)(lutHeight_, 24));
            for (const auto& kf : th.keyframes) {
                CopyLutColumn(oldBase + kf.slotIndex, newBase + kf.slotIndex);
            }
            th.colourLookupColumn = newBase;
            targetCol = newBase + nextSlot;
        }

        EnvTimeKeyframe nk;
        int srcCol = -1;
        if (copyFromKfIdx >= 0 && copyFromKfIdx < static_cast<int>(th.keyframes.size())) {
            nk = th.keyframes[copyFromKfIdx];
            srcCol = th.colourLookupColumn + th.keyframes[copyFromKfIdx].slotIndex;
        }
        else if (!th.keyframes.empty()) {
            nk = th.keyframes.back();
            srcCol = th.colourLookupColumn + th.keyframes.back().slotIndex;
        }
        nk.slotIndex = nextSlot;
        nk.timeOfDay = std::clamp(timeOfDay, 0.0f, 23.99f);
        EnsureLutSize(targetCol + 1, (std::max)(lutHeight_, 24));
        if (srcCol >= 0) CopyLutColumn(srcCol, targetCol);

        th.keyframes.push_back(nk);
        std::sort(th.keyframes.begin(), th.keyframes.end(),
            [](const EnvTimeKeyframe& a, const EnvTimeKeyframe& b) { return a.timeOfDay < b.timeOfDay; });
        envDefDirty = true;
        lutDirty = true;
        for (int i = 0; i < static_cast<int>(th.keyframes.size()); ++i) {
            if (th.keyframes[i].slotIndex == nextSlot) return i;
        }
        return 0;
    }

    bool DeleteKeyframe(int themeIdx, int kfIdx) {
        if (themeIdx < 0 || themeIdx >= static_cast<int>(themes.size())) return false;
        auto& th = themes[themeIdx];
        if (kfIdx < 0 || kfIdx >= static_cast<int>(th.keyframes.size()) || th.keyframes.size() <= 1) return false;
        PushUndoSnapshot();
        th.keyframes.erase(th.keyframes.begin() + kfIdx);
        envDefDirty = true;
        return true;
    }

    // --- SAVE TGA & ENVIRONMENT.DEF ---
    bool SaveLookupTGA(const std::string& path = "") {
        std::string dst = path.empty() ? lutPath : path;
        if (dst.empty() || !lutLoaded || lutWidth_ <= 0 || lutHeight_ <= 0) return false;
        std::ofstream f(dst, std::ios::binary);
        if (!f.is_open()) return false;

        uint8_t hdr[18] = {};
        hdr[2] = 2; // Uncompressed True-Color
        hdr[12] = static_cast<uint8_t>(lutWidth_ & 0xFF);
        hdr[13] = static_cast<uint8_t>((lutWidth_ >> 8) & 0xFF);
        hdr[14] = static_cast<uint8_t>(lutHeight_ & 0xFF);
        hdr[15] = static_cast<uint8_t>((lutHeight_ >> 8) & 0xFF);
        hdr[16] = 32;   // 32-bit BGRA
        hdr[17] = 0x28; // Top-left origin (0x20) + 8-bit alpha (0x08)
        f.write(reinterpret_cast<const char*>(hdr), 18);

        std::vector<uint8_t> bgra(static_cast<size_t>(lutWidth_) * lutHeight_ * 4);
        for (size_t i = 0; i < static_cast<size_t>(lutWidth_) * lutHeight_; ++i) {
            bgra[i * 4 + 0] = lutPixels_[i * 4 + 2]; // B
            bgra[i * 4 + 1] = lutPixels_[i * 4 + 1]; // G
            bgra[i * 4 + 2] = lutPixels_[i * 4 + 0]; // R
            bgra[i * 4 + 3] = lutPixels_[i * 4 + 3]; // A
        }
        f.write(reinterpret_cast<const char*>(bgra.data()), static_cast<std::streamsize>(bgra.size()));
        f.flush();
        if (f.good()) { lutDirty = false; return true; }
        return false;
    }

    bool SaveEnvironmentDef(const std::string& path = "") {
        std::string dst = path.empty() ? envDefPath : path;
        if (dst.empty()) return false;
        std::ofstream f(dst, std::ios::binary);
        if (!f.is_open()) return false;

        if (!envHeaderBlockRaw.empty()) {
            f << envHeaderBlockRaw << "\r\n\r\n";
        }
        else {
            f << "#definition ENVIRONMENT ENVIRONMENT\r\n"
              << "\tColourLookupTexture \"" << colourLookupTexture << "\";\r\n"
              << "\tDiffuseLookupRow " << diffuseRow << ";\r\n"
              << "\tAmbientLookupRow " << ambientRow << ";\r\n"
              << "\tCloudColourLookupRow " << cloudRow << ";\r\n"
              << "\tBacklightLookupRow " << backlightRow << ";\r\n"
              << "\tReflectionLookupRow " << reflectionRow << ";\r\n"
              << "\tMistEffectColourLookupRow " << mistRow << ";\r\n"
              << "\tFogColourLookupRow " << fogRow << ";\r\n"
              << "\tFogAlphaLookupRow " << fogAlphaRow << ";\r\n"
              << "\tSunColourLookupRow " << sunRow << ";\r\n"
              << "\tMoonColourLookupRow " << moonRow << ";\r\n"
              << "\tStarsColourLookupRow " << starsRow << ";\r\n"
              << "\tSunFlareColourLookupRow " << sunFlareRow << ";\r\n"
              << "\tLensFlareColourLookupRow " << lensFlareRow << ";\r\n"
              << "\tSkyGradientTopLookupRow " << skyGradTopRow << ";\r\n"
              << "\tSkyGradientTopAlphaLookupRow " << skyGradTopAlphaRow << ";\r\n"
              << "\tSkyGradientBottomLookupRow " << skyGradBottomRow << ";\r\n"
              << "\tSkyGradientBottomAlphaLookupRow " << skyGradBottomAlphaRow << ";\r\n"
              << "\tWaterColourLookupRow " << waterRow << ";\r\n"
              << "\tSeaColourLookupRow " << seaRow << ";\r\n"
              << "\tGlowThresholdColourLookupRow " << glowThresholdRow << ";\r\n"
              << "\tGlowBloomColourLookupRow " << glowBloomRow << ";\r\n"
              << "\tSunlightAttenuatorColourLookupRow " << sunRow << ";\r\n"
              << "#end_definition\r\n\r\n";
        }

        auto fmtF = [](float v) {
            std::ostringstream oss;
            oss << std::fixed << std::setprecision(4) << v;
            std::string s = oss.str();
            while (s.size() > 1 && s.back() == '0' && s.find('.') != std::string::npos) s.pop_back();
            if (!s.empty() && s.back() == '.') s.pop_back();
            return s;
        };

        for (const auto& th : themes) {
            f << "#definition ENVIRONMENT_THEME_DAY " << th.name << "\r\n";
            if (th.colourLookupColumn != 0) f << "\tColourLookupColumn " << th.colourLookupColumn << ";\r\n";
            if (th.hasSunTilt)    f << "\tSunTilt " << fmtF(th.sunTilt) << ";\r\n";
            if (th.hasSunRotate)  f << "\tSunRotate " << fmtF(th.sunRotate) << ";\r\n";
            if (th.hasSunHeight)  f << "\tSunHeight " << fmtF(th.sunHeight) << ";\r\n";
            if (th.hasMoonTilt)   f << "\tMoonTilt " << fmtF(th.moonTilt) << ";\r\n";
            if (th.hasMoonRotate) f << "\tMoonRotate " << fmtF(th.moonRotate) << ";\r\n";
            if (th.hasMoonHeight) f << "\tMoonHeight " << fmtF(th.moonHeight) << ";\r\n";
            if (th.hasFishWeightMult) f << "\tFishWeightMult " << fmtF(th.fishWeightMult) << ";\r\n";

            // Emit keyframes ordered by slotIndex so Time[slotIndex] matches ColourLookupColumn + slotIndex
            std::vector<EnvTimeKeyframe> bySlot = th.keyframes;
            std::sort(bySlot.begin(), bySlot.end(),
                [](const EnvTimeKeyframe& a, const EnvTimeKeyframe& b) { return a.slotIndex < b.slotIndex; });

            for (const auto& kf : bySlot) {
                std::string p = "\tTime[" + std::to_string(kf.slotIndex) + "].";
                f << p << "TimeOfDay " << fmtF(kf.timeOfDay) << ";\r\n";
                f << p << "MoonLit " << (kf.moonLit ? "TRUE" : "FALSE") << ";\r\n";
                f << p << "FogStartZ " << fmtF(kf.fogStartZ) << ";\r\n";
                f << p << "FogEndZ " << fmtF(kf.fogEndZ) << ";\r\n";
                if (!kf.skyTexture0.empty()) f << p << "SkyTexture0 " << kf.skyTexture0 << ";\r\n";
                if (!kf.skyTexture1.empty()) {
                    f << p << "SkyTexture1 " << kf.skyTexture1 << ";\r\n";
                    f << p << "SkyTexture1Blend " << fmtF(kf.skyTexture1Blend) << ";\r\n";
                }
                if (!kf.cloudLowerTexture.empty()) {
                    f << p << "CloudLowerLayerTexture0 " << kf.cloudLowerTexture << ";\r\n";
                    f << p << "CloudLowerLayerSpeedMultiplier " << fmtF(kf.cloudLowerSpeed) << ";\r\n";
                }
                if (!kf.cloudLowerTexture1.empty()) {
                    f << p << "CloudLowerLayerTexture1 " << kf.cloudLowerTexture1 << ";\r\n";
                    f << p << "CloudLowerLayerTexture1Blend " << fmtF(kf.cloudLowerBlend) << ";\r\n";
                }
                if (!kf.cloudUpperTexture.empty()) {
                    f << p << "CloudUpperLayerTexture0 " << kf.cloudUpperTexture << ";\r\n";
                    f << p << "CloudUpperLayerSpeedMultiplier " << fmtF(kf.cloudUpperSpeed) << ";\r\n";
                }
                if (!kf.cloudUpperTexture1.empty()) {
                    f << p << "CloudUpperLayerTexture1 " << kf.cloudUpperTexture1 << ";\r\n";
                    f << p << "CloudUpperLayerTexture1Blend " << fmtF(kf.cloudUpperBlend) << ";\r\n";
                }
                f << p << "WaterColourToReflectionBlend " << fmtF(kf.waterReflectionBlend) << ";\r\n";
                f << p << "WaterAlphaFactor " << fmtF(kf.waterAlphaFactor) << ";\r\n";
                f << p << "WaterSpecularHightlightFactor " << fmtF(kf.waterSpecFactor) << ";\r\n";
                if (std::fabs(kf.waterRefractionBlendStart) > 1e-4f) f << p << "WaterRefractionBlendStart " << fmtF(kf.waterRefractionBlendStart) << ";\r\n";
                if (std::fabs(kf.waterRefractionBlendEnd - 15.0f) > 1e-4f) f << p << "WaterRefractionBlendEnd " << fmtF(kf.waterRefractionBlendEnd) << ";\r\n";
                if (std::fabs(kf.waterFlowSpeedFactor - 0.25f) > 1e-4f) f << p << "WaterFlowSpeedFactor " << fmtF(kf.waterFlowSpeedFactor) << ";\r\n";
                if (std::fabs(kf.waterOscilationSpeed - 0.05f) > 1e-4f) f << p << "WaterOscilationSpeed " << fmtF(kf.waterOscilationSpeed) << ";\r\n";
                if (std::fabs(kf.waterSwellFactor - 0.0625f) > 1e-4f) f << p << "WaterSwellFactor " << fmtF(kf.waterSwellFactor) << ";\r\n";
                if (std::fabs(kf.waterShoreSwellFactor - 0.04167f) > 1e-4f) f << p << "WaterShoreSwellFactor " << fmtF(kf.waterShoreSwellFactor) << ";\r\n";
                if (std::fabs(kf.waterReflectionOffset - 0.01f) > 1e-4f) f << p << "WaterReflectionOffset " << fmtF(kf.waterReflectionOffset) << ";\r\n";
                f << p << "GlowThresholdScale " << fmtF(kf.glowThresholdScale) << ";\r\n";
                f << p << "GlowBloomScale " << fmtF(kf.glowBloomScale) << ";\r\n";
                if (std::fabs(kf.glowMotionBlur) > 1e-4f) f << p << "GlowMotionBlur " << fmtF(kf.glowMotionBlur) << ";\r\n";
                f << p << "ShadowFactor " << fmtF(kf.shadowFactor) << ";\r\n";
                f << p << "FadedShadowFactor " << fmtF(kf.fadedShadowFactor) << ";\r\n";
                if (kf.snowStrength > 1e-4f) f << p << "SnowStrength " << fmtF(kf.snowStrength) << ";\r\n";
                if (kf.rainStrength > 1e-4f) f << p << "RainStrength " << fmtF(kf.rainStrength) << ";\r\n";
                if (kf.mistMaxAlpha > 1e-4f) f << p << "MistMaxAlpha " << fmtF(kf.mistMaxAlpha) << ";\r\n";
                if (kf.lightningFrequency > 1e-4f) f << p << "LightningFrequency " << fmtF(kf.lightningFrequency) << ";\r\n";
                f << "\r\n";
            }
            f << "#end_definition\r\n\r\n";
        }
        f.flush();
        if (f.good()) { envDefDirty = false; return true; }
        return false;
    }

    int FindThemeIndexExact(const std::string& name) const {
        if (name.empty()) return -1;
        std::string up = name;
        std::transform(up.begin(), up.end(), up.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
        for (int i = 0; i < static_cast<int>(themes.size()); ++i) {
            std::string tu = themes[i].name;
            std::transform(tu.begin(), tu.end(), tu.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
            if (tu == up) return i;
        }
        return -1;
    }

    int FindLightningThemeIndex() const {
        int exact = FindThemeIndex("ENVIRONMENT_LIGHTNING");
        if (exact >= 0) return exact;
        for (size_t i = 0; i < themes.size(); ++i) {
            std::string up = themes[i].name;
            std::transform(up.begin(), up.end(), up.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
            if (up.find("LIGHTNING") != std::string::npos) return static_cast<int>(i);
        }
        return -1;
    }

    int FindThemeIndex(const std::string& name) const {
        int idx = FindThemeIndexExact(name);
        if (idx >= 0) return idx;
        return themes.empty() ? -1 : 0;
    }

    int FindThemeIndexForRegionDef(const std::string& regionDefName) const {
        if (!regionDefName.empty()) {
            std::string key = regionDefName;
            std::transform(key.begin(), key.end(), key.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
            auto it = regionEnvThemes.find(key);
            if (it != regionEnvThemes.end()) {
                int idx = FindThemeIndexExact(it->second);
                if (idx >= 0) return idx;
            }
        }
        int defIdx = FindThemeIndexExact("ENVIRONMENT_THEME1");
        if (defIdx >= 0) return defIdx;
        return themes.empty() ? -1 : 0;
    }

    bool GetSpotlightShadowModeForRegionDef(const std::string& regionDefName) const {
        if (regionDefName.empty()) return false;
        std::string key = regionDefName;
        std::transform(key.begin(), key.end(), key.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
        auto it = regionSpotlightShadowModes.find(key);
        return (it != regionSpotlightShadowModes.end()) ? it->second : false;
    }

    // Exact column + row lookup matching CEnvironmentTheme::BuildFromSource(..., day_set.ColourLookupColumn + n)
    DirectX::XMFLOAT3 SamplePixel(int col, int row, DirectX::XMFLOAT3 fallback) const {
        if (!lutLoaded || lutWidth_ <= 0 || lutHeight_ <= 0) return fallback;
        int x = std::clamp(col, 0, lutWidth_ - 1);
        int y = std::clamp(row, 0, lutHeight_ - 1);
        size_t idx = (static_cast<size_t>(y) * lutWidth_ + x) * 4;
        return {
            static_cast<float>(lutPixels_[idx + 0]) / 255.0f,
            static_cast<float>(lutPixels_[idx + 1]) / 255.0f,
            static_cast<float>(lutPixels_[idx + 2]) / 255.0f
        };
    }

    EvaluatedEnvironment Evaluate(int themeIndex, float timeOfDay) const {
        EvaluatedEnvironment out;
        float tod = std::fmod(timeOfDay, 24.0f);
        if (tod < 0.0f) tod += 24.0f;
        out.timeOfDay = tod;
        out.sunlightAttenuatorAngleFadeStart = sunlightAttenuatorAngleFadeStart;
        out.sunlightAttenuatorAngleFadeEnd = sunlightAttenuatorAngleFadeEnd;

        out.sunTex = skyDef.sunTexture;
        out.sunRadius = skyDef.sunRadius;
        out.moonTex = skyDef.moonTexture;
        out.moonRadius = skyDef.moonRadius;
        out.sunFlareTex = skyDef.sunFlareTexture;
        out.sunFlareRadius = skyDef.sunFlareRadius;
        out.starTex = skyDef.starTexture;
        out.starSize = skyDef.starSize;
        out.twinkleInterval = skyDef.twinkleInterval;
        out.twinkleSpeed = skyDef.twinkleSpeed;
        out.twinkleMin = skyDef.twinkleMin;
        out.twinkleMax = skyDef.twinkleMax;
        out.flareElements = skyDef.flareElements;
        out.waterBumpTex = waterBumpMapPC;
        out.waterBumpBigTex = waterBumpBig;
        out.waterBumpSmallTex = waterBumpSmall;
        out.waterEdgeAlphaTex = waterEdgeAlpha;
        out.waterSurfTex = waterSurf;
        out.waterEnvMapOverlayTex = waterEnvMapOverlay;
        out.iceTex = iceTexture;
        out.iceBumpTex = iceBumpMapPC;
        out.seaRadius = seaRadius;
        out.seaFlatSectionStart = seaFlatSectionStart;
        out.seaFlatSectionEnd = seaFlatSectionEnd;
        out.cloudSpeedMultiplier = cloudSpeedMultiplier;
        out.cloudTexCoordMultiplier = cloudTexCoordMultiplier;
        out.cloudTexCoordOffset = cloudTexCoordOffset;
        out.cloudHeightOffset = cloudHeightOffset;

        float sunTilt = 0.55f, sunRot = 0.40f, sunHeight = 0.0f;
        float moonTilt = 0.55f, moonRot = 0.40f, moonHeight = 0.0f;

        int col0 = 0;
        int col1 = 0;
        float blend = 0.0f;

        if (themeIndex >= 0 && themeIndex < static_cast<int>(themes.size()) && !themes[themeIndex].keyframes.empty()) {
            const auto& theme = themes[themeIndex];
            sunTilt = theme.sunTilt; sunRot = theme.sunRotate; sunHeight = theme.sunHeight;
            moonTilt = theme.moonTilt; moonRot = theme.moonRotate; moonHeight = theme.moonHeight;

            const auto& kfs = theme.keyframes;
            size_t idx0 = 0;
            size_t idx1 = 0;

            if (kfs.size() > 1) {
                // Guard static themes where every keyframe shares the same TimeOfDay (e.g. 0 on cutscene/cave themes)
                bool hasDistinctTimes = false;
                for (size_t i = 1; i < kfs.size(); ++i) {
                    if (std::fabs(kfs[i].timeOfDay - kfs[0].timeOfDay) > 0.001f) {
                        hasDistinctTimes = true;
                        break;
                    }
                }
                if (hasDistinctTimes) {
                    bool found = false;
                    for (size_t i = 0; i + 1 < kfs.size(); ++i) {
                        if (tod >= kfs[i].timeOfDay && tod <= kfs[i + 1].timeOfDay) {
                            idx0 = i;
                            idx1 = i + 1;
                            float span = kfs[idx1].timeOfDay - kfs[idx0].timeOfDay;
                            blend = (span > 0.001f) ? std::clamp((tod - kfs[idx0].timeOfDay) / span, 0.0f, 1.0f) : 0.0f;
                            found = true;
                            break;
                        }
                    }
                    if (!found) {
                        idx0 = kfs.size() - 1;
                        idx1 = 0;
                        float span = (24.0f - kfs[idx0].timeOfDay) + kfs[idx1].timeOfDay;
                        float dist = (tod >= kfs[idx0].timeOfDay) ? (tod - kfs[idx0].timeOfDay) : ((24.0f - kfs[idx0].timeOfDay) + tod);
                        blend = (span > 0.001f) ? std::clamp(dist / span, 0.0f, 1.0f) : 0.0f;
                    }
                }
            }

            const auto& k0 = kfs[idx0];
            const auto& k1 = kfs[idx1];
            col0 = theme.colourLookupColumn + k0.slotIndex;
            col1 = theme.colourLookupColumn + k1.slotIndex;

            auto lerpf = [&](float a, float b) { return a + (b - a) * blend; };
            out.fogStartZ = lerpf(k0.fogStartZ, k1.fogStartZ);
            out.fogEndZ = (std::max)(5.0f, lerpf(k0.fogEndZ, k1.fogEndZ));
            out.shadowFactor = lerpf(k0.shadowFactor, k1.shadowFactor);
            out.fadedShadowFactor = lerpf(k0.fadedShadowFactor, k1.fadedShadowFactor);
            out.glowThresholdScale = lerpf(k0.glowThresholdScale, k1.glowThresholdScale);
            out.glowBloomScale = lerpf(k0.glowBloomScale, k1.glowBloomScale);
            out.glowMotionBlur = lerpf(k0.glowMotionBlur, k1.glowMotionBlur);

            out.waterReflectionBlend = lerpf(k0.waterReflectionBlend, k1.waterReflectionBlend);
            out.waterAlphaFactor = lerpf(k0.waterAlphaFactor, k1.waterAlphaFactor);
            out.waterSpecFactor = lerpf(k0.waterSpecFactor, k1.waterSpecFactor);
            out.waterRefractionBlendStart = lerpf(k0.waterRefractionBlendStart, k1.waterRefractionBlendStart);
            out.waterRefractionBlendEnd = lerpf(k0.waterRefractionBlendEnd, k1.waterRefractionBlendEnd);
            out.waterFlowSpeedFactor = lerpf(k0.waterFlowSpeedFactor, k1.waterFlowSpeedFactor);
            out.waterOscilationSpeed = lerpf(k0.waterOscilationSpeed, k1.waterOscilationSpeed);
            out.waterSwellFactor = lerpf(k0.waterSwellFactor, k1.waterSwellFactor);
            out.waterShoreSwellFactor = lerpf(k0.waterShoreSwellFactor, k1.waterShoreSwellFactor);
            out.waterReflectionOffset = lerpf(k0.waterReflectionOffset, k1.waterReflectionOffset);

            out.snowStrength = lerpf(k0.snowStrength, k1.snowStrength);
            out.rainStrength = lerpf(k0.rainStrength, k1.rainStrength);
            out.mistMaxAlpha = lerpf(k0.mistMaxAlpha, k1.mistMaxAlpha);
            out.lightningFrequency = lerpf(k0.lightningFrequency, k1.lightningFrequency);

            out.moonLitBlend = lerpf(k0.moonLit ? 1.0f : 0.0f, k1.moonLit ? 1.0f : 0.0f);
            out.moonLit = (out.moonLitBlend >= 0.5f);

            if (!k0.skyTexture0.empty()) {
                out.skyTex0 = k0.skyTexture0;
                if (k0.skyTexture0 == k1.skyTexture0 && k0.skyTexture1 == k1.skyTexture1) {
                    out.skyTex1 = k0.skyTexture1;
                    out.skyTex1Blend = lerpf(k0.skyTexture1Blend, k1.skyTexture1Blend);
                }
                else if (!k1.skyTexture0.empty() && k1.skyTexture0 != k0.skyTexture0) {
                    out.skyTex1 = k1.skyTexture0;
                    out.skyTex1Blend = blend;
                }
                else if (!k0.skyTexture1.empty()) {
                    out.skyTex1 = k0.skyTexture1;
                    out.skyTex1Blend = k0.skyTexture1Blend;
                }
            }
            if (!k0.cloudLowerTexture.empty()) {
                out.cloudLowerTex = k0.cloudLowerTexture;
                if (!k1.cloudLowerTexture.empty() && k1.cloudLowerTexture != k0.cloudLowerTexture) {
                    out.cloudLowerTex1 = k1.cloudLowerTexture;
                    out.cloudLowerBlend = blend;
                }
                else if (!k0.cloudLowerTexture1.empty()) {
                    out.cloudLowerTex1 = k0.cloudLowerTexture1;
                    out.cloudLowerBlend = lerpf(k0.cloudLowerBlend, k1.cloudLowerBlend);
                }
            }
            if (!k0.cloudUpperTexture.empty()) {
                out.cloudUpperTex = k0.cloudUpperTexture;
                if (!k1.cloudUpperTexture.empty() && k1.cloudUpperTexture != k0.cloudUpperTexture) {
                    out.cloudUpperTex1 = k1.cloudUpperTexture;
                    out.cloudUpperBlend = blend;
                }
                else if (!k0.cloudUpperTexture1.empty()) {
                    out.cloudUpperTex1 = k0.cloudUpperTexture1;
                    out.cloudUpperBlend = lerpf(k0.cloudUpperBlend, k1.cloudUpperBlend);
                }
            }
            out.cloudLowerSpeed = lerpf(k0.cloudLowerSpeed, k1.cloudLowerSpeed);
            out.cloudUpperSpeed = lerpf(k0.cloudUpperSpeed, k1.cloudUpperSpeed);
        }

        // Exact FableWin CEnvironment::UpdateSunAndMoonPositions orbit math (converted to DX11 Y-up)
        auto computeOrbitDir = [](float angleRad, float tilt, float rot, float heightOff) -> DirectX::XMFLOAT3 {
            // Base circle in X-Y (Y = up): rises at 6:00, peaks at 12:00, sets at 18:00
            float x0 = std::cos(angleRad);
            float y0 = std::sin(angleRad);
            float z0 = 0.0f;
            // Tilt around X (inclines orbit toward Z)
            float ct = std::cos(tilt), st = std::sin(tilt);
            float y1 = y0 * ct - z0 * st;
            float z1 = y0 * st + z0 * ct;
            float x1 = x0;
            // Rotate around Y (azimuth)
            float cr = std::cos(rot), sr = std::sin(rot);
            float x2 = x1 * cr - z1 * sr;
            float z2 = x1 * sr + z1 * cr;
            float y2 = y1 + heightOff;
            float l = std::sqrt(x2 * x2 + y2 * y2 + z2 * z2);
            if (l > 1e-5f) { x2 /= l; y2 /= l; z2 /= l; }
            return { x2, y2, z2 };
        };

        float sunAngle = ((tod - 6.0f) / 24.0f) * 6.2831853f;
        float moonAngle = sunAngle + 3.14159265f;
        out.sunDir  = computeOrbitDir(sunAngle, sunTilt, sunRot, sunHeight);
        out.moonDir = computeOrbitDir(moonAngle, moonTilt, moonRot, moonHeight);

        auto sampleLerp = [&](int row, DirectX::XMFLOAT3 fallback) -> DirectX::XMFLOAT3 {
            DirectX::XMFLOAT3 a = SamplePixel(col0, row, fallback);
            DirectX::XMFLOAT3 b = SamplePixel(col1, row, fallback);
            return {
                a.x + (b.x - a.x) * blend,
                a.y + (b.y - a.y) * blend,
                a.z + (b.z - a.z) * blend
            };
        };

        out.diffuseColor       = sampleLerp(diffuseRow, out.diffuseColor);
        out.ambientColor       = sampleLerp(ambientRow, out.ambientColor);
        out.cloudColor         = sampleLerp(cloudRow, out.cloudColor);
        out.backlightColor     = sampleLerp(backlightRow, out.backlightColor);
        out.reflectionColor    = sampleLerp(reflectionRow, out.reflectionColor);
        out.mistColor          = sampleLerp(mistRow, out.mistColor);
        out.fogColor           = sampleLerp(fogRow, out.fogColor);
        out.sunColor           = sampleLerp(sunRow, out.sunColor);
        out.moonColor          = sampleLerp(moonRow, out.moonColor);
        out.starsColor         = sampleLerp(starsRow, out.starsColor);
        out.sunFlareColor      = sampleLerp(sunFlareRow, out.sunFlareColor);
        out.lensFlareColor     = sampleLerp(lensFlareRow, out.lensFlareColor);
        out.skyGradTop         = sampleLerp(skyGradTopRow, out.skyGradTop);
        out.skyGradBottom      = sampleLerp(skyGradBottomRow, out.skyGradBottom);
        out.waterColor         = sampleLerp(waterRow, out.waterColor);
        out.seaColor           = sampleLerp(seaRow, out.seaColor);
        out.glowThresholdColor = sampleLerp(glowThresholdRow, out.glowThresholdColor);
        out.glowBloomColor     = sampleLerp(glowBloomRow, out.glowBloomColor);

        out.fogAlpha           = sampleLerp(fogAlphaRow, { 1.0f, 1.0f, 1.0f }).x;
        out.skyGradTopAlpha    = sampleLerp(skyGradTopAlphaRow, { 0.0f, 0.0f, 0.0f }).x;
        out.skyGradBottomAlpha = sampleLerp(skyGradBottomAlphaRow, { 1.0f, 1.0f, 1.0f }).x;

        // Smooth MoonLit blend between SunVector and MoonVector + DiffuseClampAngle
        float mb = std::clamp(out.moonLitBlend, 0.0f, 1.0f);
        out.activeLightDir = {
            out.sunDir.x * (1.0f - mb) + out.moonDir.x * mb,
            out.sunDir.y * (1.0f - mb) + out.moonDir.y * mb,
            out.sunDir.z * (1.0f - mb) + out.moonDir.z * mb
        };
        float minSinY = std::sin((std::max)(0.05f, diffuseClampAngle));
        if (out.activeLightDir.y < minSinY) out.activeLightDir.y = minSinY;
        float al = std::sqrt(out.activeLightDir.x * out.activeLightDir.x +
                             out.activeLightDir.y * out.activeLightDir.y +
                             out.activeLightDir.z * out.activeLightDir.z);
        if (al > 1e-5f) {
            out.activeLightDir.x /= al;
            out.activeLightDir.y /= al;
            out.activeLightDir.z /= al;
        }
        return out;
    }

private:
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

    void ParseRegionDef(const std::string& path) {
        std::ifstream f(path);
        if (!f.is_open()) return;
        allRegionDefs.clear();
        regionSpotlightShadowModes.clear();
        std::string line, curRegion;
        while (std::getline(f, line)) {
            size_t cpos = line.find("//");
            if (cpos != std::string::npos) line.resize(cpos);
            std::string t = Trim(line);
            if (t.empty()) continue;
            std::istringstream iss(t);
            std::string tok;
            iss >> tok;
            if (tok == "#definition") {
                std::string defType, defName;
                iss >> defType >> defName;
                if (defType == "REGION" && !defName.empty()) {
                    std::string rawName = StripQuotes(defName);
                    if (!rawName.empty()) allRegionDefs.push_back(rawName);
                    curRegion = rawName;
                    std::transform(curRegion.begin(), curRegion.end(), curRegion.begin(),
                        [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
                }
                else {
                    curRegion.clear();
                }
            }
            else if (tok == "#end_definition") {
                curRegion.clear();
            }
            else if (!curRegion.empty() && tok == "EnvironmentTheme") {
                std::string val;
                std::getline(iss, val);
                val = StripQuotes(val);
                if (!val.empty()) regionEnvThemes[curRegion] = val;
            }
            else if (!curRegion.empty() && tok == "EnableSpotlightShadowMode") {
                std::string val;
                std::getline(iss, val);
                val = StripQuotes(val);
                std::string up = val;
                std::transform(up.begin(), up.end(), up.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
                regionSpotlightShadowModes[curRegion] = (up == "TRUE" || up == "1");
            }
        }
        std::sort(allRegionDefs.begin(), allRegionDefs.end());
        allRegionDefs.erase(std::unique(allRegionDefs.begin(), allRegionDefs.end()), allRegionDefs.end());
    }

    bool ParseSkyThemeDef(const std::string& path) {
        std::ifstream f(path);
        if (!f.is_open()) return false;
        std::string line;
        bool inSky = false;
        while (std::getline(f, line)) {
            std::string t = Trim(line);
            if (t.empty() || t[0] == '/') continue;
            std::istringstream iss(t);
            std::string tok;
            iss >> tok;
            if (tok == "#definition") {
                std::string type;
                iss >> type;
                if (type == "SKY") inSky = true;
            }
            else if (tok == "#end_definition") {
                inSky = false;
            }
            else if (inSky) {
                std::string val;
                std::getline(iss, val);
                val = StripQuotes(val);
                if (tok == "SunRadius") { try { skyDef.sunRadius = std::stof(val); } catch (...) {} }
                else if (tok == "SunTexture") skyDef.sunTexture = val;
                else if (tok == "MoonRadius") { try { skyDef.moonRadius = std::stof(val); } catch (...) {} }
                else if (tok == "MoonTexture") skyDef.moonTexture = val;
                else if (tok == "SunFlareRadius") { try { skyDef.sunFlareRadius = std::stof(val); } catch (...) {} }
                else if (tok == "SunFlareTexture") skyDef.sunFlareTexture = val;
                else if (tok == "StarTexture") skyDef.starTexture = val;
                else if (tok == "StarSize") { try { skyDef.starSize = std::stof(val); } catch (...) {} }
                else if (tok == "TwinkleInterval") { try { skyDef.twinkleInterval = std::stof(val); } catch (...) {} }
                else if (tok == "TwinkleSpeed") { try { skyDef.twinkleSpeed = std::stof(val); } catch (...) {} }
                else if (tok == "TwinkleMin") { try { skyDef.twinkleMin = std::stof(val); } catch (...) {} }
                else if (tok == "TwinkleMax") { try { skyDef.twinkleMax = std::stof(val); } catch (...) {} }
                else if (tok.rfind("FlareElements[", 0) == 0) {
                    size_t lb = tok.find('['), rb = tok.find(']');
                    if (lb != std::string::npos && rb != std::string::npos && rb > lb + 1) {
                        try {
                            size_t idx = static_cast<size_t>(std::stoul(tok.substr(lb + 1, rb - lb - 1)));
                            if (idx < 32) {
                                if (skyDef.flareElements.size() <= idx) skyDef.flareElements.resize(idx + 1);
                                auto& fe = skyDef.flareElements[idx];
                                std::string field = (rb + 2 <= tok.size()) ? tok.substr(rb + 2) : "";
                                if (field == "Radius") fe.radius = std::stof(val);
                                else if (field == "Position") fe.position = std::stof(val);
                                else if (field == "Texture") fe.texture = val;
                                else if (field == "Colour" || field == "Color") {
                                    uint32_t hex = 0xFFFFFFFFu;
                                    if (val.rfind("0x", 0) == 0 || val.rfind("0X", 0) == 0) hex = std::stoul(val, nullptr, 16);
                                    else hex = std::stoul(val, nullptr, 10);
                                    fe.color = {
                                        static_cast<float>((hex >> 16) & 0xFFu) / 255.0f,
                                        static_cast<float>((hex >> 8)  & 0xFFu) / 255.0f,
                                        static_cast<float>( hex        & 0xFFu) / 255.0f
                                    };
                                }
                            }
                        } catch (...) {}
                    }
                }
            }
        }
        return true;
    }

    bool ParseEnvironmentDef(const std::string& path) {
        std::ifstream f(path);
        if (!f.is_open()) return false;

        enum class Mode { None, Env, EnvTheme };
        Mode mode = Mode::None;
        EnvDayTheme curTheme;
        std::map<int, EnvTimeKeyframe> curKeyframes;
        std::ostringstream headerAcc;

        std::string line;
        while (std::getline(f, line)) {
            std::string rawLine = line;
            size_t cpos = line.find("//");
            if (cpos != std::string::npos) line = line.substr(0, cpos);
            std::string t = Trim(line);
            if (t.empty()) {
                if (mode == Mode::Env) headerAcc << rawLine << "\n";
                continue;
            }

            std::istringstream iss(t);
            std::string tok;
            iss >> tok;

            if (tok == "#definition") {
                std::string defType, defName;
                iss >> defType >> defName;
                if (defType == "ENVIRONMENT") {
                    mode = Mode::Env;
                    headerAcc.str("");
                    headerAcc.clear();
                    headerAcc << rawLine << "\n";
                }
                else if (defType == "ENVIRONMENT_THEME_DAY") {
                    mode = Mode::EnvTheme;
                    curTheme = EnvDayTheme{};
                    curTheme.name = Trim(defName);
                    curKeyframes.clear();
                }
            }
            else if (tok == "#end_definition") {
                if (mode == Mode::Env) {
                    headerAcc << rawLine;
                    envHeaderBlockRaw = headerAcc.str();
                }
                else if (mode == Mode::EnvTheme && !curTheme.name.empty()) {
                    for (auto& kv : curKeyframes) {
                        kv.second.slotIndex = kv.first;
                        curTheme.keyframes.push_back(std::move(kv.second));
                    }
                    std::sort(curTheme.keyframes.begin(), curTheme.keyframes.end(),
                        [](const EnvTimeKeyframe& a, const EnvTimeKeyframe& b) { return a.timeOfDay < b.timeOfDay; });
                    if (!curTheme.keyframes.empty()) {
                        themes.push_back(std::move(curTheme));
                    }
                }
                mode = Mode::None;
            }
            else if (mode == Mode::Env) {
                headerAcc << rawLine << "\n";
                std::string val;
                std::getline(iss, val);
                val = StripQuotes(val);
                if (tok == "ColourLookupTexture") colourLookupTexture = val;
                else if (tok == "DiffuseLookupRow") { try { diffuseRow = std::stoi(val); } catch (...) {} }
                else if (tok == "AmbientLookupRow") { try { ambientRow = std::stoi(val); } catch (...) {} }
                else if (tok == "CloudColourLookupRow") { try { cloudRow = std::stoi(val); } catch (...) {} }
                else if (tok == "BacklightLookupRow") { try { backlightRow = std::stoi(val); } catch (...) {} }
                else if (tok == "ReflectionLookupRow") { try { reflectionRow = std::stoi(val); } catch (...) {} }
                else if (tok == "MistEffectColourLookupRow") { try { mistRow = std::stoi(val); } catch (...) {} }
                else if (tok == "FogColourLookupRow") { try { fogRow = std::stoi(val); } catch (...) {} }
                else if (tok == "FogAlphaLookupRow") { try { fogAlphaRow = std::stoi(val); } catch (...) {} }
                else if (tok == "SunColourLookupRow") { try { sunRow = std::stoi(val); } catch (...) {} }
                else if (tok == "MoonColourLookupRow") { try { moonRow = std::stoi(val); } catch (...) {} }
                else if (tok == "StarsColourLookupRow") { try { starsRow = std::stoi(val); } catch (...) {} }
                else if (tok == "SunFlareColourLookupRow") { try { sunFlareRow = std::stoi(val); } catch (...) {} }
                else if (tok == "LensFlareColourLookupRow") { try { lensFlareRow = std::stoi(val); } catch (...) {} }
                else if (tok == "SkyGradientTopLookupRow") { try { skyGradTopRow = std::stoi(val); } catch (...) {} }
                else if (tok == "SkyGradientTopAlphaLookupRow") { try { skyGradTopAlphaRow = std::stoi(val); } catch (...) {} }
                else if (tok == "SkyGradientBottomLookupRow") { try { skyGradBottomRow = std::stoi(val); } catch (...) {} }
                else if (tok == "SkyGradientBottomAlphaLookupRow") { try { skyGradBottomAlphaRow = std::stoi(val); } catch (...) {} }
                else if (tok == "WaterColourLookupRow") { try { waterRow = std::stoi(val); } catch (...) {} }
                else if (tok == "SeaColourLookupRow") { try { seaRow = std::stoi(val); } catch (...) {} }
                else if (tok == "GlowThresholdColourLookupRow") { try { glowThresholdRow = std::stoi(val); } catch (...) {} }
                else if (tok == "GlowBloomColourLookupRow") { try { glowBloomRow = std::stoi(val); } catch (...) {} }
                else if (tok == "DiffuseClampAngle") { try { diffuseClampAngle = std::stof(val); } catch (...) {} }
                else if (tok == "SunlightAttenuatorAngleFadeStart") { try { sunlightAttenuatorAngleFadeStart = std::stof(val); } catch (...) {} }
                else if (tok == "SunlightAttenuatorAngleFadeEnd") { try { sunlightAttenuatorAngleFadeEnd = std::stof(val); } catch (...) {} }
                else if (tok == "WaterBumpMapPC") waterBumpMapPC = val;
                else if (tok == "WaterBumpMap") waterBumpBig = val;
                else if (tok == "WaterBumpMap2") waterBumpSmall = val;
                else if (tok == "WaterEdgeAlphaMap") waterEdgeAlpha = val;
                else if (tok == "WaterSurfMap") waterSurf = val;
                else if (tok == "WaterEnvMapOverlayTexture") waterEnvMapOverlay = val;
                else if (tok == "IceTexture") iceTexture = val;
                else if (tok == "IceBumpMapPC") iceBumpMapPC = val;
                else if (tok == "SeaRadius") { try { seaRadius = std::stof(val); } catch (...) {} }
                else if (tok == "SeaFlatSectionStart") { try { seaFlatSectionStart = std::stof(val); } catch (...) {} }
                else if (tok == "SeaFlatSectionEnd") { try { seaFlatSectionEnd = std::stof(val); } catch (...) {} }
                else if (tok == "CloudSpeedMultiplier") { try { cloudSpeedMultiplier = std::stof(val); } catch (...) {} }
                else if (tok == "CloudTextureCoordMultiplier") { try { cloudTexCoordMultiplier = std::stof(val); } catch (...) {} }
                else if (tok == "CloudTextureCoordOffset") { try { cloudTexCoordOffset = std::stof(val); } catch (...) {} }
                else if (tok == "CloudHeightOffset") { try { cloudHeightOffset = std::stof(val); } catch (...) {} }
            }
            else if (mode == Mode::EnvTheme) {
                std::string val;
                std::getline(iss, val);
                val = StripQuotes(val);
                if (tok == "ColourLookupColumn") { try { curTheme.colourLookupColumn = std::stoi(val); } catch (...) {} }
                else if (tok == "SunTilt") { try { curTheme.sunTilt = std::stof(val); curTheme.hasSunTilt = true; } catch (...) {} }
                else if (tok == "SunRotate") { try { curTheme.sunRotate = std::stof(val); curTheme.hasSunRotate = true; } catch (...) {} }
                else if (tok == "SunHeight") { try { curTheme.sunHeight = std::stof(val); curTheme.hasSunHeight = true; } catch (...) {} }
                else if (tok == "MoonTilt") { try { curTheme.moonTilt = std::stof(val); curTheme.hasMoonTilt = true; } catch (...) {} }
                else if (tok == "MoonRotate") { try { curTheme.moonRotate = std::stof(val); curTheme.hasMoonRotate = true; } catch (...) {} }
                else if (tok == "MoonHeight") { try { curTheme.moonHeight = std::stof(val); curTheme.hasMoonHeight = true; } catch (...) {} }
                else if (tok == "FishWeightMult") { try { curTheme.fishWeightMult = std::stof(val); curTheme.hasFishWeightMult = true; } catch (...) {} }
                else if (tok.rfind("Time[", 0) == 0) {
                    size_t rb = tok.find(']');
                    if (rb != std::string::npos && rb + 2 < tok.size() && tok[rb + 1] == '.') {
                        int idx = 0;
                        try { idx = std::stoi(tok.substr(5, rb - 5)); } catch (...) { continue; }
                        std::string field = tok.substr(rb + 2);

                        auto& kf = curKeyframes[idx];
                        if (field == "TimeOfDay") { try { kf.timeOfDay = std::stof(val); } catch (...) {} }
                        else if (field == "MoonLit") kf.moonLit = (val == "TRUE" || val == "true" || val == "1");
                        else if (field == "FogStartZ") { try { kf.fogStartZ = std::stof(val); } catch (...) {} }
                        else if (field == "FogEndZ") { try { kf.fogEndZ = std::stof(val); } catch (...) {} }
                        else if (field == "SkyTexture0") kf.skyTexture0 = val;
                        else if (field == "SkyTexture1") kf.skyTexture1 = val;
                        else if (field == "SkyTexture1Blend") { try { kf.skyTexture1Blend = std::stof(val); } catch (...) {} }
                        else if (field == "CloudLowerLayerTexture0") kf.cloudLowerTexture = val;
                        else if (field == "CloudLowerLayerTexture1") kf.cloudLowerTexture1 = val;
                        else if (field == "CloudLowerLayerTexture1Blend") { try { kf.cloudLowerBlend = std::stof(val); } catch (...) {} }
                        else if (field == "CloudLowerLayerSpeedMultiplier") { try { kf.cloudLowerSpeed = std::stof(val); } catch (...) {} }
                        else if (field == "CloudUpperLayerTexture0") kf.cloudUpperTexture = val;
                        else if (field == "CloudUpperLayerTexture1") kf.cloudUpperTexture1 = val;
                        else if (field == "CloudUpperLayerTexture1Blend") { try { kf.cloudUpperBlend = std::stof(val); } catch (...) {} }
                        else if (field == "CloudUpperLayerSpeedMultiplier") { try { kf.cloudUpperSpeed = std::stof(val); } catch (...) {} }
                        else if (field == "ShadowFactor") { try { kf.shadowFactor = std::stof(val); } catch (...) {} }
                        else if (field == "FadedShadowFactor") { try { kf.fadedShadowFactor = std::stof(val); } catch (...) {} }
                        else if (field == "GlowThresholdScale") { try { kf.glowThresholdScale = std::stof(val); } catch (...) {} }
                        else if (field == "GlowBloomScale") { try { kf.glowBloomScale = std::stof(val); } catch (...) {} }
                        else if (field == "GlowMotionBlur") { try { kf.glowMotionBlur = std::stof(val); } catch (...) {} }
                        else if (field == "WaterColourToReflectionBlend") { try { kf.waterReflectionBlend = std::stof(val); } catch (...) {} }
                        else if (field == "WaterAlphaFactor") { try { kf.waterAlphaFactor = std::stof(val); } catch (...) {} }
                        else if (field == "WaterSpecularHightlightFactor") { try { kf.waterSpecFactor = std::stof(val); } catch (...) {} }
                        else if (field == "WaterRefractionBlendStart") { try { kf.waterRefractionBlendStart = std::stof(val); } catch (...) {} }
                        else if (field == "WaterRefractionBlendEnd") { try { kf.waterRefractionBlendEnd = std::stof(val); } catch (...) {} }
                        else if (field == "WaterFlowSpeedFactor") { try { kf.waterFlowSpeedFactor = std::stof(val); } catch (...) {} }
                        else if (field == "WaterOscilationSpeed") { try { kf.waterOscilationSpeed = std::stof(val); } catch (...) {} }
                        else if (field == "WaterSwellFactor") { try { kf.waterSwellFactor = std::stof(val); } catch (...) {} }
                        else if (field == "WaterShoreSwellFactor") { try { kf.waterShoreSwellFactor = std::stof(val); } catch (...) {} }
                        else if (field == "WaterReflectionOffset") { try { kf.waterReflectionOffset = std::stof(val); } catch (...) {} }
                        else if (field == "SnowStrength") { try { kf.snowStrength = std::stof(val); } catch (...) {} }
                        else if (field == "RainStrength") { try { kf.rainStrength = std::stof(val); } catch (...) {} }
                        else if (field == "MistMaxAlpha") { try { kf.mistMaxAlpha = std::stof(val); } catch (...) {} }
                        else if (field == "LightningFrequency") { try { kf.lightningFrequency = std::stof(val); } catch (...) {} }
                    }
                }
            }
        }
        return !themes.empty();
    }

    bool LoadLookupTGA(const std::string& path) {
        int w = 0, h = 0, ch = 0;
        unsigned char* data = stbi_load(path.c_str(), &w, &h, &ch, 4);
        if (!data || w <= 0 || h <= 0) {
            if (data) stbi_image_free(data);
            return false;
        }
        lutWidth_ = w;
        lutHeight_ = h;
        lutPixels_.assign(data, data + static_cast<size_t>(w) * h * 4);
        stbi_image_free(data);
        return true;
    }

    std::string loadedRoot_;
    int lutWidth_ = 0;
    int lutHeight_ = 0;
    std::vector<uint8_t> lutPixels_;
    std::vector<EnvEditSnapshot> undoStack_;
    std::vector<EnvEditSnapshot> redoStack_;
};

// Smoothly blends two EvaluatedEnvironments for gradual crossfades between regions/themes (#9)
inline EvaluatedEnvironment LerpEnvironment(const EvaluatedEnvironment& a, const EvaluatedEnvironment& b, float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    if (t <= 0.0001f) return a;
    if (t >= 0.9999f) return b;
    auto lf = [&](float x, float y) { return x + (y - x) * t; };
    auto l3 = [&](const DirectX::XMFLOAT3& x, const DirectX::XMFLOAT3& y) -> DirectX::XMFLOAT3 {
        return { lf(x.x, y.x), lf(x.y, y.y), lf(x.z, y.z) };
    };
    EvaluatedEnvironment out = b;
    out.diffuseColor = l3(a.diffuseColor, b.diffuseColor);
    out.ambientColor = l3(a.ambientColor, b.ambientColor);
    out.cloudColor = l3(a.cloudColor, b.cloudColor);
    out.backlightColor = l3(a.backlightColor, b.backlightColor);
    out.reflectionColor = l3(a.reflectionColor, b.reflectionColor);
    out.mistColor = l3(a.mistColor, b.mistColor);
    out.fogColor = l3(a.fogColor, b.fogColor);
    out.sunColor = l3(a.sunColor, b.sunColor);
    out.moonColor = l3(a.moonColor, b.moonColor);
    out.starsColor = l3(a.starsColor, b.starsColor);
    out.sunFlareColor = l3(a.sunFlareColor, b.sunFlareColor);
    out.lensFlareColor = l3(a.lensFlareColor, b.lensFlareColor);
    out.skyGradTop = l3(a.skyGradTop, b.skyGradTop);
    out.skyGradBottom = l3(a.skyGradBottom, b.skyGradBottom);
    out.waterColor = l3(a.waterColor, b.waterColor);
    out.seaColor = l3(a.seaColor, b.seaColor);
    out.glowThresholdColor = l3(a.glowThresholdColor, b.glowThresholdColor);
    out.glowBloomColor = l3(a.glowBloomColor, b.glowBloomColor);
    out.fogAlpha = lf(a.fogAlpha, b.fogAlpha);
    out.skyGradTopAlpha = lf(a.skyGradTopAlpha, b.skyGradTopAlpha);
    out.skyGradBottomAlpha = lf(a.skyGradBottomAlpha, b.skyGradBottomAlpha);
    out.fogStartZ = lf(a.fogStartZ, b.fogStartZ);
    out.fogEndZ = lf(a.fogEndZ, b.fogEndZ);
    out.shadowFactor = lf(a.shadowFactor, b.shadowFactor);
    out.fadedShadowFactor = lf(a.fadedShadowFactor, b.fadedShadowFactor);
    out.glowThresholdScale = lf(a.glowThresholdScale, b.glowThresholdScale);
    out.glowBloomScale = lf(a.glowBloomScale, b.glowBloomScale);
    out.glowMotionBlur = lf(a.glowMotionBlur, b.glowMotionBlur);
    out.waterReflectionBlend = lf(a.waterReflectionBlend, b.waterReflectionBlend);
    out.waterAlphaFactor = lf(a.waterAlphaFactor, b.waterAlphaFactor);
    out.waterSpecFactor = lf(a.waterSpecFactor, b.waterSpecFactor);
    out.waterRefractionBlendStart = lf(a.waterRefractionBlendStart, b.waterRefractionBlendStart);
    out.waterRefractionBlendEnd = lf(a.waterRefractionBlendEnd, b.waterRefractionBlendEnd);
    out.waterFlowSpeedFactor = lf(a.waterFlowSpeedFactor, b.waterFlowSpeedFactor);
    out.waterOscilationSpeed = lf(a.waterOscilationSpeed, b.waterOscilationSpeed);
    out.waterSwellFactor = lf(a.waterSwellFactor, b.waterSwellFactor);
    out.waterShoreSwellFactor = lf(a.waterShoreSwellFactor, b.waterShoreSwellFactor);
    out.waterReflectionOffset = lf(a.waterReflectionOffset, b.waterReflectionOffset);
    out.snowStrength = lf(a.snowStrength, b.snowStrength);
    out.rainStrength = lf(a.rainStrength, b.rainStrength);
    out.mistMaxAlpha = lf(a.mistMaxAlpha, b.mistMaxAlpha);
    out.lightningFrequency = lf(a.lightningFrequency, b.lightningFrequency);
    out.cloudLowerSpeed = lf(a.cloudLowerSpeed, b.cloudLowerSpeed);
    out.cloudUpperSpeed = lf(a.cloudUpperSpeed, b.cloudUpperSpeed);
    if (a.skyTex0 != b.skyTex0 && !a.skyTex0.empty() && !b.skyTex0.empty()) {
        out.skyTex0 = a.skyTex0;
        out.skyTex1 = b.skyTex0;
        out.skyTex1Blend = t;
    }
    if (a.cloudLowerTex != b.cloudLowerTex && !a.cloudLowerTex.empty() && !b.cloudLowerTex.empty()) {
        out.cloudLowerTex = a.cloudLowerTex;
        out.cloudLowerTex1 = b.cloudLowerTex;
        out.cloudLowerBlend = t;
    }
    if (a.cloudUpperTex != b.cloudUpperTex && !a.cloudUpperTex.empty() && !b.cloudUpperTex.empty()) {
        out.cloudUpperTex = a.cloudUpperTex;
        out.cloudUpperTex1 = b.cloudUpperTex;
        out.cloudUpperBlend = t;
    }
    return out;
}

} // namespace WorldEditor
