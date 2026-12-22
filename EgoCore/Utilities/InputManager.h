#pragma once
#include "imgui.h"
#include <vector>
#include <string>

enum class EAppMode { Banks, Defs, FSE };
inline EAppMode g_CurrentMode = EAppMode::Banks;

enum class EDefViewType { Defs, Headers, Events };
inline EDefViewType g_CurrentDefView = EDefViewType::Defs;

struct ShortcutKey {
    ImGuiKey Key;
    bool Ctrl;
    bool Shift;
    bool Alt;

    bool IsPressed() const {
        ImGuiIO& io = ImGui::GetIO();
        if (Key != ImGuiKey_None && !ImGui::IsKeyPressed(Key, false)) return false;
        if (Key == ImGuiKey_None && !Ctrl && !Shift && !Alt) return false;
        if (Ctrl != io.KeyCtrl) return false;
        if (Shift != io.KeyShift) return false;
        if (Alt != io.KeyAlt) return false;
        return true;
    }

    bool IsDown() const {
        ImGuiIO& io = ImGui::GetIO();
        if (Key != ImGuiKey_None && !ImGui::IsKeyDown(Key)) return false;
        if (Key == ImGuiKey_None && !Ctrl && !Shift && !Alt) return false;
        if (Ctrl != io.KeyCtrl) return false;
        if (Shift != io.KeyShift) return false;
        if (Alt != io.KeyAlt) return false;
        return true;
    }

    // For continuous movement keys (e.g. WASD/QE) where Shift/Ctrl act as speed modifiers
    bool IsMoveKeyDown() const {
        if (Key == ImGuiKey_None) return false;
        if (!ImGui::IsKeyDown(Key)) return false;
        ImGuiIO& io = ImGui::GetIO();
        if (Ctrl && !io.KeyCtrl) return false;
        if (Shift && !io.KeyShift) return false;
        if (Alt && !io.KeyAlt) return false;
        return true;
    }

    std::string ToString() const {
        std::string s = "";
        if (Ctrl) s += "Ctrl + ";
        if (Shift) s += "Shift + ";
        if (Alt) s += "Alt + ";
        if (Key != ImGuiKey_None) s += ImGui::GetKeyName(Key);
        else if (s.empty()) s = "Unbound";
        return s;
    }
};

struct AppKeybindings {
    ShortcutKey SwitchBankMode = { ImGuiKey_F1, false, false, false };
    ShortcutKey SwitchDefMode = { ImGuiKey_F2, false, false, false };
    ShortcutKey SwitchFSEMode = { ImGuiKey_F3, false, false, false };
    ShortcutKey SaveEntry = { ImGuiKey_S, true, false, false };
    ShortcutKey Compile = { ImGuiKey_F5, false, false, false };
    ShortcutKey NavigateBack = { ImGuiKey_LeftArrow, true, false, true };
    ShortcutKey NavigateForward = { ImGuiKey_RightArrow, true, false, true };
    ShortcutKey DeleteEntry = { ImGuiKey_Delete, false, false, false };
    ShortcutKey DuplicateEntry = { ImGuiKey_D, true, false, false };
    ShortcutKey MarkForPackaging = { ImGuiKey_M, true, false, false };
    ShortcutKey ToggleLeftPanel = { ImGuiKey_T, true, false, false };
    ShortcutKey ToggleRightPanel = { ImGuiKey_Y, true, false, false };
    ShortcutKey LookupDefinition = { ImGuiKey_LeftCtrl, true, false, false };
};
inline AppKeybindings g_Keybinds;

struct WorldEditorKeybindings {
    // 3D Camera Movement
    ShortcutKey MoveForward    = { ImGuiKey_W, false, false, false };
    ShortcutKey MoveBackward   = { ImGuiKey_S, false, false, false };
    ShortcutKey StrafeLeft     = { ImGuiKey_A, false, false, false };
    ShortcutKey StrafeRight    = { ImGuiKey_D, false, false, false };
    ShortcutKey MoveUp         = { ImGuiKey_E, false, false, false };
    ShortcutKey MoveDown       = { ImGuiKey_Q, false, false, false };
    ShortcutKey SpeedUp        = { ImGuiKey_PageUp, false, false, false };
    ShortcutKey SpeedDown      = { ImGuiKey_PageDown, false, false, false };

    // View & Viewport Toggles
    ShortcutKey Toggle2D3D       = { ImGuiKey_Q, true, false, false };
    ShortcutKey FrameSelection   = { ImGuiKey_F, false, false, false };
    ShortcutKey MeasureTool      = { ImGuiKey_M, false, false, false };
    ShortcutKey ToggleWireframe  = { ImGuiKey_F4, false, false, false };
    ShortcutKey ToggleCompass    = { ImGuiKey_F8, false, false, false };
    ShortcutKey ToggleFpsCounter = { ImGuiKey_F9, false, false, false };
    ShortcutKey ToggleFlora      = { ImGuiKey_Space, false, false, false };
    ShortcutKey ToggleMarkers    = { ImGuiKey_H, false, false, false };
    ShortcutKey ToggleDayNight   = { ImGuiKey_P, false, false, false };

    // Editing & Actions
    ShortcutKey Save           = { ImGuiKey_S, true, false, false };
    ShortcutKey Undo           = { ImGuiKey_Z, true, false, false };
    ShortcutKey Redo           = { ImGuiKey_Z, true, true, false };
    ShortcutKey DeleteSelected = { ImGuiKey_Delete, false, false, false };

    // Editor Modes (1..8)
    ShortcutKey ModeWorld    = { ImGuiKey_1, false, false, false };
    ShortcutKey ModeHeight   = { ImGuiKey_2, false, false, false };
    ShortcutKey ModeWater    = { ImGuiKey_3, false, false, false };
    ShortcutKey ModeTheme    = { ImGuiKey_4, false, false, false };
    ShortcutKey ModeSurvey   = { ImGuiKey_5, false, false, false };
    ShortcutKey ModeThing    = { ImGuiKey_6, false, false, false };
    ShortcutKey ModeLighting = { ImGuiKey_7, false, false, false };
    ShortcutKey ModeCutscene = { ImGuiKey_8, false, false, false };

    void ResetDefaults() {
        *this = WorldEditorKeybindings{};
    }
};
inline WorldEditorKeybindings g_WEKeybinds;

struct BankHistoryNode {
    int BankIndex;
    int SubBankIndex;
    int EntryIndex;
};

struct DefHistoryNode {
    EDefViewType View;
    int ContextIndex;
    std::string Category;
    int Index;
};

inline std::vector<BankHistoryNode> g_BankHistory;
inline std::vector<BankHistoryNode> g_BankForwardHistory;

inline std::vector<DefHistoryNode> g_DefHistory;
inline std::vector<DefHistoryNode> g_DefForwardHistory;

inline bool g_IsNavigating = false;

inline void ResetBankNavigationHistory() {
    g_BankHistory.clear();
    g_BankForwardHistory.clear();
    g_DefHistory.clear();
    g_DefForwardHistory.clear();
    g_IsNavigating = false;
}

inline void PushBankHistory(int bankIdx, int subBankIdx, int entryIdx) {
    if (g_IsNavigating || bankIdx == -1) return;
    if (!g_BankHistory.empty() && g_BankHistory.back().BankIndex == bankIdx &&
        g_BankHistory.back().SubBankIndex == subBankIdx && g_BankHistory.back().EntryIndex == entryIdx) return;

    g_BankHistory.push_back({ bankIdx, subBankIdx, entryIdx });
    if (g_BankHistory.size() > 50) g_BankHistory.erase(g_BankHistory.begin());
    g_BankForwardHistory.clear();
}

inline void PushDefHistory(EDefViewType view, int contextIdx, const std::string& cat, int idx) {
    if (g_IsNavigating) return;
    if (!g_DefHistory.empty() && g_DefHistory.back().View == view && g_DefHistory.back().ContextIndex == contextIdx &&
        g_DefHistory.back().Category == cat && g_DefHistory.back().Index == idx) return;

    g_DefHistory.push_back({ view, contextIdx, cat, idx });
    if (g_DefHistory.size() > 50) g_DefHistory.erase(g_DefHistory.begin());
    g_DefForwardHistory.clear();
}