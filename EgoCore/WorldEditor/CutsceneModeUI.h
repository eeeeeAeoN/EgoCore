#pragma once
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <functional>
#include <string>
#include <vector>
#include "imgui.h"
#include "../TextEditor/TextEditor.h"
#include "CutsceneParser.h"
#include "CutscenePlayer.h"
#include "WldParser.h"

extern ImTextureID g_AddTexture;
extern ImTextureID g_PlayTexture;
extern ImTextureID g_PauseTexture;
extern ImTextureID g_StopTexture;
extern ImTextureID g_PreviousTexture;
extern ImTextureID g_NextTexture;
extern ImTextureID g_SearchTexture;
extern ImFont* g_TitleFont;
extern ImFont* g_CodeFont;

namespace WorldEditor {

inline TextEditor::LanguageDefinition BuildCutsceneLanguageDef() {
    static bool built = false;
    static TextEditor::LanguageDefinition lang;
    if (built) return lang;
    built = true;

    lang.mName = "FableCutscene";
    static const char* const kKeywords[] = {
        "Macro", "SetupCond", "SkipCond", "Answer0", "Answer1", "Lights", "LightScene", "Add",
        "CCutsceneDef", "TRUE", "FALSE", "NULL", "LIMBO", "RETURN", "HERO", "FOREVER", "RESET", "CLOCK",
        "UseCamera", "NoLoadUseCamera", "ResetCamera", "WaitForCamera", "WaitForMessageCamera",
        "CameraLookAt", "CameraLookBetween", "CameraFOVLookBetween", "CameraFOVLookBetweenPos",
        "CameraPath", "CameraRotateThing", "CameraRig", "UseCameraFOVMarkerList", "CameraShake",
        "CameraPause", "DebugCamera", "NoDialogCam", "CameraPreload", "DoCameraPreloading",
        "FadeOut", "FadeIn", "StayFadedOut", "FadeThingIn", "FadeThingOut",
        "TintScreenTo", "TintScreenOut", "Fullscreen", "EnableBlackScreenSubtitles",
        "GamePause", "DoScriptFrame", "DoOneFrame", "ScriptFrame", "AnimationPause", "StartTimeCode",
        "SetTime", "UseTheme", "SetLightScene", "CreateLight",
        "Create", "CreateNear", "ObjectCreate", "RegisterActor", "ScriptEntity", "Get", "FallbackAcquire",
        "Remove", "RemoveThing", "RemoveAll", "RemoveAllThings", "RemoveExtras", "DrawThing",
        "Collide", "SetGravityOnThing", "SetDoorOpen", "SetChestOpen", "SetThingConscious",
        "CrowdCreate", "CrowdCreateMixed", "CrowdAcquire", "CrowdTeleport", "CrowdTeleportRipple",
        "CrowdRipplePosition", "CrowdMove", "CrowdLookTo", "CrowdLookAt", "CrowdAnimate",
        "CrowdCombatAnimate", "CrowdClearActions", "CrowdCollide", "CrowdKill",
        "WaitActiveDialog", "AskQuestion", "GameInfo", "Print", "SetFlag", "WaitFlag",
        "TeleportToHSP", "TeleportThing", "SetHomePosThing", "PutInFrontOf", "SlideTeleport",
        "PutInHeroHands", "PutUpYourSwords", "PlayObjectAnim", "CreateEffect", "DummyEffect", "RemoveEffect"
    };
    for (auto* k : kKeywords) lang.mKeywords.insert(k);

    static const char* const kIdentifiers[] = {
        "Teleport", "TeleportInFrontOf", "ResetPos", "SlideTeleport",
        "WalkTo", "RunTo", "SneakTo", "MoveTo", "WalkUpToThing", "FollowNavRoute",
        "FollowThing", "StopFollowingThing",
        "EntitySetMaxWalkingSpeed", "EntitySetMaxRunningSpeed",
        "LookToThing", "LookToCamera", "LookAt", "LookAtNothing", "LookInDirection",
        "PlayAnimation", "PlayCombatAnim", "PlayLoopingAnim", "WaitPlayAnimation",
        "WaitForAnimationEvent", "WaitForUnderRadius", "ClearCommands", "ClearActions",
        "Speak", "DataSpeak", "DialogSpeak", "DialogadSpeak", "InteractiveSpeak", "InteractiveSpeakGroup",
        "WaitTask", "Drawable", "SetAlpha", "FadeIn", "FadeOut", "FadeCross",
        "Collide", "HoldInHand", "Sheathe", "TurnInto", "Decapitate", "SetAppearanceSeed"
    };
    for (auto* id : kIdentifiers) {
        TextEditor::Identifier ident;
        ident.mDeclaration = "Fable Cutscene Actor Command";
        lang.mIdentifiers.insert(std::make_pair(std::string(id), ident));
    }

    lang.mTokenRegexStrings.push_back(std::make_pair<std::string, TextEditor::PaletteIndex>("#[a-zA-Z_][a-zA-Z0-9_]*", TextEditor::PaletteIndex::Preprocessor));
    lang.mTokenRegexStrings.push_back(std::make_pair<std::string, TextEditor::PaletteIndex>("L?\\\"(\\\\.|[^\\\"])*\\\"", TextEditor::PaletteIndex::String));
    lang.mTokenRegexStrings.push_back(std::make_pair<std::string, TextEditor::PaletteIndex>("'[^']*'", TextEditor::PaletteIndex::CharLiteral));
    lang.mTokenRegexStrings.push_back(std::make_pair<std::string, TextEditor::PaletteIndex>("[+-]?([0-9]+([.][0-9]*)?|[.][0-9]+)", TextEditor::PaletteIndex::Number));
    lang.mTokenRegexStrings.push_back(std::make_pair<std::string, TextEditor::PaletteIndex>("[a-zA-Z_][a-zA-Z0-9_]*", TextEditor::PaletteIndex::Identifier));
    lang.mTokenRegexStrings.push_back(std::make_pair<std::string, TextEditor::PaletteIndex>("[\\[\\]\\{\\}\\!\\%\\^\\&\\*\\(\\)\\-\\+\\=\\~\\|\\<\\>\\?\\/\\;\\,\\.]", TextEditor::PaletteIndex::Punctuation));

    lang.mCommentStart = "/*";
    lang.mCommentEnd = "*/";
    lang.mSingleLineComment = "//";
    lang.mCaseSensitive = false;
    lang.mAutoIndentation = true;
    return lang;
}

inline TextEditor::Palette BuildCutsceneEditorPalette() {
    auto pal = TextEditor::GetDarkPalette();
    // Warm amber/gold highlight for the actively executing cutscene step line (Breakpoint slot)
    pal[static_cast<int>(TextEditor::PaletteIndex::Breakpoint)] = IM_COL32(230, 178, 45, 92);
    pal[static_cast<int>(TextEditor::PaletteIndex::Preprocessor)] = IM_COL32(235, 190, 95, 255);
    pal[static_cast<int>(TextEditor::PaletteIndex::Keyword)] = IM_COL32(110, 190, 245, 255);
    pal[static_cast<int>(TextEditor::PaletteIndex::KnownIdentifier)] = IM_COL32(135, 225, 170, 255);
    pal[static_cast<int>(TextEditor::PaletteIndex::String)] = IM_COL32(235, 180, 130, 255);
    pal[static_cast<int>(TextEditor::PaletteIndex::CharLiteral)] = IM_COL32(245, 215, 115, 255);
    return pal;
}

struct CutsceneModeUIState {
    int selectedEntryIdx = -1;
    char searchFilter[128] = "";
    std::string editorBuffer;
    bool scriptDirty = false;
    bool validationDirty = true;
    CutsceneValidationReport validation;

    // Syntax-highlighted TextEditor (same engine as FSE & Def editors)
    TextEditor codeEditor;
    bool codeEditorInitialized = false;
    int lastHighlightedLine = -1;
    float editorFontScale = 1.0f; // Ctrl + Mouse Wheel zoom

    // In-script Search (Ctrl+F)
    bool showScriptSearch = false;
    bool focusScriptSearch = false;
    char scriptSearchBuf[128] = "";
    int scriptSearchMatchCount = 0;

    // Autocomplete / Autofill state
    std::string currentWord;
    std::vector<std::string> suggestions;

    // Bottom bar hover alpha smoothing
    float bottomBarAlpha = 0.14f;

    // Modals
    bool openNewCutsceneModal = false;
    char newCutsceneName[128] = "CS_CUSTOM_NEW";
    bool openNoRegionPromptModal = false;
    int promptRegionIdx = 0;
    bool openMissingThingsWarningModal = false;
    bool openExperimentalInfoModal = false;
    std::string statusMsg;

    void EnsureCodeEditorInit() {
        if (codeEditorInitialized) return;
        codeEditorInitialized = true;
        codeEditor.SetLanguageDefinition(BuildCutsceneLanguageDef());
        codeEditor.SetPalette(BuildCutsceneEditorPalette());
        codeEditor.SetShowWhitespaces(false);
        codeEditor.SetTabSize(4);
    }

    void LoadEntryIntoEditor(const CutsceneEntry& e, int idx) {
        EnsureCodeEditorInit();
        selectedEntryIdx = idx;
        editorBuffer = e.rawDefText;
        codeEditor.SetText(editorBuffer);
        codeEditor.SetBreakpoints({});
        lastHighlightedLine = -1;
        scriptDirty = false;
        validationDirty = true;
        statusMsg.clear();
    }

    void Reset() {
        selectedEntryIdx = -1;
        searchFilter[0] = '\0';
        editorBuffer.clear();
        codeEditor.SetText("");
        codeEditor.SetBreakpoints({});
        lastHighlightedLine = -1;
        scriptDirty = false;
        validationDirty = true;
        validation = CutsceneValidationReport{};
        showScriptSearch = false;
        focusScriptSearch = false;
        scriptSearchBuf[0] = '\0';
        scriptSearchMatchCount = 0;
        currentWord.clear();
        suggestions.clear();
        openNewCutsceneModal = false;
        openNoRegionPromptModal = false;
        openMissingThingsWarningModal = false;
        openExperimentalInfoModal = false;
        statusMsg.clear();
    }
};

inline const std::vector<std::string>& GetCutsceneAutofillCommands() {
    static const std::vector<std::string> kCmds = {
        "Macro.Add(\"\");",
        "SetupCond.Add(\"\");",
        "SkipCond.Add(\"\");",
        "Answer0.Add(\"\");",
        "Answer1.Add(\"\");",
        "Lights.Add(\"\");",
        "LightScene.Add(\"\");",
        "UseCamera ",
        "NoLoadUseCamera ",
        "ResetCamera",
        "WaitForCamera",
        "WaitForMessageCamera ",
        "CameraLookAt ",
        "CameraLookBetween ",
        "CameraFOVLookBetween ",
        "CameraPath ",
        "CameraRotateThing ",
        "CameraRig ",
        "UseCameraFOVMarkerList ",
        "CameraShake ",
        "FadeOut ",
        "FadeIn",
        "StayFadedOut",
        "FadeThingIn ",
        "FadeThingOut ",
        "TintScreenTo ",
        "TintScreenOut ",
        "Fullscreen",
        "EnableBlackScreenSubtitles",
        "GamePause ",
        "DoScriptFrame ",
        "DoOneFrame",
        "ScriptFrame ",
        "AnimationPause ",
        "CameraPause ",
        "SetTime ",
        "UseTheme ",
        "SetLightScene ",
        "CreateLight ",
        "Create ",
        "CreateNear ",
        "ObjectCreate ",
        "RegisterActor ",
        "RemoveExtras TRUE,LIMBO",
        "CrowdCreate ",
        "CrowdAcquire ",
        "CrowdMove ",
        "CrowdAnimate ",
        "CrowdLookTo ",
        "CrowdTeleport ",
        "CrowdTeleportRipple ",
        "CrowdClearActions ",
        "CrowdKill ",
        "WaitActiveDialog",
        "AskQuestion ",
        "GameInfo ",
        "Print ",
        "SetFlag ",
        "WaitFlag ",
        "TeleportToHSP ",
        "TeleportThing ",
        "PutInFrontOf ",
        "SlideTeleport ",
        "PutInHeroHands ",
        "PlayObjectAnim ",
        "SetDoorOpen ",
        "SetChestOpen ",
        "CreateEffect ",
        "DummyEffect ",
        "RemoveEffect ",
        "HERO.Teleport ",
        "HERO.WalkTo ",
        "HERO.RunTo ",
        "HERO.SneakTo ",
        "HERO.FollowNavRoute ",
        "HERO.LookToThing ",
        "HERO.LookInDirection ",
        "HERO.PlayAnimation ",
        "HERO.PlayLoopingAnim ",
        "HERO.WaitPlayAnimation ",
        "HERO.WaitForAnimationEvent ",
        "HERO.WaitForUnderRadius ",
        "HERO.Speak ",
        "HERO.DialogSpeak ",
        "HERO.WaitTask ",
        "HERO.Drawable ",
        ".Teleport ",
        ".TeleportInFrontOf ",
        ".ResetPos",
        ".SlideTeleport ",
        ".WalkTo ",
        ".RunTo ",
        ".SneakTo ",
        ".WalkUpToThing ",
        ".FollowNavRoute ",
        ".FollowThing ",
        ".StopFollowingThing",
        ".EntitySetMaxWalkingSpeed ",
        ".EntitySetMaxRunningSpeed ",
        ".LookToThing ",
        ".LookToCamera",
        ".LookAt ",
        ".LookAtNothing",
        ".LookInDirection ",
        ".PlayAnimation ",
        ".PlayCombatAnim ",
        ".PlayLoopingAnim ",
        ".WaitPlayAnimation ",
        ".WaitForAnimationEvent ",
        ".WaitForUnderRadius ",
        ".ClearCommands",
        ".Speak ",
        ".DataSpeak ",
        ".DialogSpeak ",
        ".DialogadSpeak ",
        ".InteractiveSpeak ",
        ".InteractiveSpeakGroup ",
        ".WaitTask ",
        ".Drawable ",
        ".SetAlpha ",
        ".FadeIn ",
        ".FadeOut ",
        ".FadeCross ",
        ".Collide ",
        ".HoldInHand ",
        ".Sheathe ",
        ".TurnInto ",
        ".SetAppearanceSeed "
    };
    return kCmds;
}

inline bool FindInCutsceneEditor(TextEditor& editor, const std::string& query, bool forward, int& outMatchCount) {
    outMatchCount = 0;
    if (query.empty()) return false;
    auto toLow = [](std::string s) {
        std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return s;
    };
    std::string qLow = toLow(query);
    auto lines = editor.GetTextLines();
    std::vector<TextEditor::Coordinates> matches;
    for (int li = 0; li < static_cast<int>(lines.size()); ++li) {
        std::string lLow = toLow(lines[li]);
        size_t pos = 0;
        while ((pos = lLow.find(qLow, pos)) != std::string::npos) {
            matches.emplace_back(li, static_cast<int>(pos));
            pos += qLow.size();
        }
    }
    outMatchCount = static_cast<int>(matches.size());
    if (matches.empty()) return false;

    auto cur = editor.GetCursorPosition();
    int pick = -1;
    if (forward) {
        for (int i = 0; i < static_cast<int>(matches.size()); ++i) {
            if (matches[i].mLine > cur.mLine || (matches[i].mLine == cur.mLine && matches[i].mColumn > cur.mColumn)) {
                pick = i;
                break;
            }
        }
        if (pick < 0) pick = 0;
    }
    else {
        for (int i = static_cast<int>(matches.size()) - 1; i >= 0; --i) {
            if (matches[i].mLine < cur.mLine || (matches[i].mLine == cur.mLine && matches[i].mColumn < cur.mColumn)) {
                pick = i;
                break;
            }
        }
        if (pick < 0) pick = static_cast<int>(matches.size()) - 1;
    }

    TextEditor::Coordinates startC = matches[pick];
    TextEditor::Coordinates endC(startC.mLine, startC.mColumn + static_cast<int>(query.size()));
    editor.SetCursorPosition(endC);
    editor.SetSelection(startC, endC);
    return true;
}

inline void DrawCutsceneModeLeftPane(
    CutsceneModeUIState& ui,
    CutsceneLibrary& lib,
    CutscenePlayer& player,
    LandscapeRenderer& renderer,
    float& timeOfDay,
    int& envThemeIdx,
    const std::string& gameRoot)
{
    ui.EnsureCodeEditorInit();
    lib.LoadFromGameRoot(gameRoot);
    auto toLower = [](std::string s) {
        std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return s;
    };

    if (ui.selectedEntryIdx < 0 && !lib.entries.empty()) {
        ui.LoadEntryIntoEditor(lib.entries[0], 0);
    }

    // 1. Cutscene Selector + Search Toggle + '+' New Cutscene Icon Button
    {
        float availW = ImGui::GetContentRegionAvail().x;
        ImGui::SetNextItemWidth((std::max)(80.0f, availW - 56.0f));
        const char* curLbl = (ui.selectedEntryIdx >= 0 && ui.selectedEntryIdx < static_cast<int>(lib.entries.size()))
            ? lib.entries[ui.selectedEntryIdx].name.c_str()
            : "(No Cutscene Selected)";
        if (ImGui::BeginCombo("##CS_Selector", curLbl)) {
            ImGui::SetNextItemWidth(-1.0f);
            ImGui::InputTextWithHint("##CS_Filter", "Search cutscenes (name or file)...", ui.searchFilter, sizeof(ui.searchFilter));
            std::string fLow = toLower(ui.searchFilter);
            int shown = 0;
            for (int i = 0; i < static_cast<int>(lib.entries.size()); ++i) {
                const auto& e = lib.entries[i];
                if (!fLow.empty() &&
                    toLower(e.name).find(fLow) == std::string::npos &&
                    toLower(e.sourceFileName).find(fLow) == std::string::npos) continue;
                char itemLbl[256];
                snprintf(itemLbl, sizeof(itemLbl), "%s  [%s]##cs_%d", e.name.c_str(), e.sourceFileName.c_str(), i);
                if (ImGui::Selectable(itemLbl, i == ui.selectedEntryIdx)) {
                    if (i != ui.selectedEntryIdx) {
                        if (player.IsActive()) {
                            player.Stop(renderer, timeOfDay, envThemeIdx);
                        }
                        ui.LoadEntryIntoEditor(e, i);
                    }
                }
                if (++shown >= 350) break;
            }
            ImGui::EndCombo();
        }
        ImGui::SameLine(0.0f, 4.0f);
        bool clickedFind = false;
        if (g_SearchTexture) {
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(3.0f, 3.0f));
            clickedFind = ImGui::ImageButton("##CS_FindBtn", g_SearchTexture, ImVec2(16, 16));
            ImGui::PopStyleVar();
        }
        else {
            clickedFind = ImGui::Button("F##CS_FindBtn", ImVec2(24.0f, 22.0f));
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Find in Script (Ctrl+F)");
        if (clickedFind) {
            ui.showScriptSearch = !ui.showScriptSearch;
            if (ui.showScriptSearch) ui.focusScriptSearch = true;
        }

        ImGui::SameLine(0.0f, 4.0f);
        bool clickedNew = false;
        if (g_AddTexture) {
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(3.0f, 3.0f));
            clickedNew = ImGui::ImageButton("##CS_NewBtn", g_AddTexture, ImVec2(16, 16));
            ImGui::PopStyleVar();
        }
        else {
            clickedNew = ImGui::Button("+##CS_NewBtn", ImVec2(24.0f, 22.0f));
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Create New Cutscene Script");
        if (clickedNew) {
            snprintf(ui.newCutsceneName, sizeof(ui.newCutsceneName), "CS_CUSTOM_NEW");
            ui.openNewCutsceneModal = true;
        }
    }

    // Ctrl+F shortcut to open script search bar
    if (ImGui::GetIO().KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_F) && ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows)) {
        ui.showScriptSearch = true;
        ui.focusScriptSearch = true;
    }

    // 2. Live Region / ScriptName Validation Banner
    const bool hasLoadedRegion = renderer.HasGeometry();
    if (ui.selectedEntryIdx >= 0 && ui.selectedEntryIdx < static_cast<int>(lib.entries.size())) {
        auto& curEntry = lib.entries[ui.selectedEntryIdx];
        if (ui.validationDirty) {
            curEntry.rawDefText = ui.editorBuffer;
            CutsceneLibrary::ParseCutsceneDefText(curEntry);
            ui.validation = CutsceneLibrary::ValidateAgainstLoadedRegion(curEntry, renderer.GetObjects().GetTngRecords());
            ui.validationDirty = false;
        }

        if (!hasLoadedRegion) {
            ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.28f, 0.20f, 0.08f, 0.90f));
            if (ImGui::BeginChild("##CS_NoRegWarn", ImVec2(0.0f, 30.0f), true)) {
                ImGui::TextColored(ImVec4(1.0f, 0.80f, 0.35f, 1.0f), "No region loaded. Load a region in World Mode to validate & play.");
            }
            ImGui::EndChild();
            ImGui::PopStyleColor();
        }
        else if (!ui.validation.missingScriptNames.empty()) {
            ImGui::PushStyleColor(ImGuiCol_Header, ImVec4(0.38f, 0.16f, 0.12f, 0.92f));
            ImGui::PushStyleColor(ImGuiCol_HeaderHovered, ImVec4(0.48f, 0.20f, 0.15f, 0.95f));
            char wHdr[128];
            snprintf(wHdr, sizeof(wHdr), "Warning: %zu missing ScriptName(s) in loaded region###CS_MissHdr", ui.validation.missingScriptNames.size());
            if (ImGui::CollapsingHeader(wHdr)) {
                std::string listStr;
                for (size_t i = 0; i < ui.validation.missingScriptNames.size(); ++i) {
                    if (i > 0) listStr += ", ";
                    listStr += ui.validation.missingScriptNames[i];
                }
                ImGui::TextColored(ImVec4(1.0f, 0.55f, 0.45f, 1.0f), "Missing: %s", listStr.c_str());
            }
            ImGui::PopStyleColor(2);
        }
        else {
            ImGui::TextColored(ImVec4(0.45f, 0.88f, 0.55f, 1.0f),
                "Ready: %zu ScriptName(s) matched in loaded region%s",
                ui.validation.foundScriptNames.size(),
                ui.validation.hasHeroRef ? " (+ HERO proxy)" : "");
        }

        // 3. In-Script Find Bar (Ctrl+F, matching FSE/Def Editor)
        if (ui.showScriptSearch) {
            if (ui.focusScriptSearch) {
                ImGui::SetKeyboardFocusHere();
                ui.focusScriptSearch = false;
            }
            ImGui::SetNextItemWidth((std::max)(110.0f, ImGui::GetContentRegionAvail().x - 148.0f));
            bool enterPressed = ImGui::InputTextWithHint("##CS_ScriptFind", "Find in script...", ui.scriptSearchBuf, sizeof(ui.scriptSearchBuf), ImGuiInputTextFlags_EnterReturnsTrue);
            ImGui::SameLine(0.0f, 4.0f);
            bool nextClick = ImGui::SmallButton("Next") || enterPressed;
            ImGui::SameLine(0.0f, 3.0f);
            bool prevClick = ImGui::SmallButton("Prev");
            ImGui::SameLine(0.0f, 4.0f);
            if (ui.scriptSearchMatchCount > 0) {
                ImGui::TextDisabled("(%d)", ui.scriptSearchMatchCount);
                ImGui::SameLine(0.0f, 4.0f);
            }
            if (ImGui::SmallButton("X##CS_CloseFind")) ui.showScriptSearch = false;

            if (nextClick) FindInCutsceneEditor(ui.codeEditor, ui.scriptSearchBuf, true, ui.scriptSearchMatchCount);
            if (prevClick) FindInCutsceneEditor(ui.codeEditor, ui.scriptSearchBuf, false, ui.scriptSearchMatchCount);
        }

        // 4. Live Autofill Suggestion Strip (extracted from word before TextEditor cursor)
        {
            std::string curLine = ui.codeEditor.GetCurrentLineText();
            auto cpos = ui.codeEditor.GetCursorPosition();
            int col = std::clamp(cpos.mColumn, 0, static_cast<int>(curLine.size()));
            int start = col;
            while (start > 0) {
                char c = curLine[start - 1];
                if (std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '.') --start;
                else break;
            }
            ui.currentWord = (col > start) ? curLine.substr(static_cast<size_t>(start), static_cast<size_t>(col - start)) : "";

            ui.suggestions.clear();
            if (ui.currentWord.size() >= 2 && ui.codeEditor.IsFocused()) {
                std::string wLow = toLower(ui.currentWord);
                for (const auto& cmd : GetCutsceneAutofillCommands()) {
                    if (toLower(cmd).find(wLow) != std::string::npos) {
                        ui.suggestions.push_back(cmd);
                        if (ui.suggestions.size() >= 6) break;
                    }
                }
                if (ui.suggestions.size() < 6 && hasLoadedRegion) {
                    for (const auto& r : renderer.GetObjects().GetTngRecords()) {
                        if (r.scriptName.empty() || r.scriptName == "NULL") continue;
                        if (toLower(r.scriptName).find(wLow) != std::string::npos) {
                            if (std::find(ui.suggestions.begin(), ui.suggestions.end(), r.scriptName) == ui.suggestions.end()) {
                                ui.suggestions.push_back(r.scriptName);
                                if (ui.suggestions.size() >= 6) break;
                            }
                        }
                    }
                }
            }

            if (!ui.suggestions.empty()) {
                ImGui::TextDisabled("Autofill:");
                for (size_t si = 0; si < ui.suggestions.size() && si < 5; ++si) {
                    ImGui::SameLine(0.0f, 4.0f);
                    ImGui::PushID(static_cast<int>(si) + 9100);
                    if (ImGui::SmallButton(ui.suggestions[si].c_str())) {
                        TextEditor::Coordinates sCoord(cpos.mLine, start);
                        TextEditor::Coordinates eCoord(cpos.mLine, col);
                        ui.codeEditor.SetSelection(sCoord, eCoord);
                        ui.codeEditor.Delete();
                        ui.codeEditor.InsertText(ui.suggestions[si]);
                        ui.editorBuffer = ui.codeEditor.GetText();
                        ui.scriptDirty = true;
                        ui.validationDirty = true;
                    }
                    ImGui::PopID();
                }
            }
        }

        // 5. Highlight the currently executing macro line in TextEditor during playback
        if (player.IsActive() && player.currentEditorLine >= 0) {
            if (ui.lastHighlightedLine != player.currentEditorLine) {
                ui.lastHighlightedLine = player.currentEditorLine;
                TextEditor::Breakpoints bp;
                bp.insert(player.currentEditorLine + 1); // TextEditor Breakpoints are 1-based line numbers
                ui.codeEditor.SetBreakpoints(bp);
                int maxL = (std::max)(0, ui.codeEditor.GetTotalLines() - 1);
                int clampLine = std::clamp(player.currentEditorLine, 0, maxL);
                ui.codeEditor.SetCursorPosition(TextEditor::Coordinates(clampLine, 0));
            }
        }
        else if (ui.lastHighlightedLine != -1) {
            ui.lastHighlightedLine = -1;
            ui.codeEditor.SetBreakpoints({});
        }

        // 6. Syntax-Highlighted Monospace Code Editor (g_CodeFont + Ctrl+MouseWheel zoom!)
        float footerH = ui.statusMsg.empty() ? 2.0f : 22.0f;
        ImVec2 edSize(ImGui::GetContentRegionAvail().x, (std::max)(140.0f, ImGui::GetContentRegionAvail().y - footerH));
        if (ui.codeEditor.IsHovered() && ImGui::GetIO().KeyCtrl && ImGui::GetIO().MouseWheel != 0.0f) {
            ui.editorFontScale = std::clamp(ui.editorFontScale + ImGui::GetIO().MouseWheel * 0.1f, 0.65f, 2.2f);
        }
        ImFont* edFont = g_CodeFont ? g_CodeFont : ImGui::GetFont();
        float prevFontScale = edFont->Scale;
        edFont->Scale = prevFontScale * ui.editorFontScale;
        if (g_CodeFont) ImGui::PushFont(g_CodeFont);
        ui.codeEditor.Render("##CS_CodeEditor", edSize, true);
        if (g_CodeFont) ImGui::PopFont();
        edFont->Scale = prevFontScale;

        if (ui.codeEditor.IsTextChanged()) {
            ui.editorBuffer = ui.codeEditor.GetText();
            ui.scriptDirty = true;
            ui.validationDirty = true;
        }

        if (!ui.statusMsg.empty()) {
            ImGui::TextColored(ImVec4(0.55f, 0.92f, 0.62f, 1.0f), "%s", ui.statusMsg.c_str());
        }
    }

    // New Cutscene Modal
    if (ui.openNewCutsceneModal) { ImGui::OpenPopup("New Cutscene Script##CS_NewMod"); ui.openNewCutsceneModal = false; }
    if (ImGui::BeginPopupModal("New Cutscene Script##CS_NewMod", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::Text("New Cutscene Definition Name:");
        ImGui::SetNextItemWidth(280.0f);
        ImGui::InputText("##CS_NewNm", ui.newCutsceneName, sizeof(ui.newCutsceneName));
        if (ImGui::Button("Create", ImVec2(120, 0))) {
            std::string nm = CutsceneLibrary::Trim(ui.newCutsceneName);
            if (!nm.empty()) {
                CutsceneEntry ne;
                ne.name = nm;
                ne.sourceFileName = "cs_custom.def";
                if (!lib.scriptDefsDir.empty()) {
                    ne.sourceFilePath = (std::filesystem::path(lib.scriptDefsDir) / ne.sourceFileName).string();
                }
                ne.rawDefText =
                    "#definition CCutsceneDef " + nm + "\n"
                    "\tSetupCond.Add(\"NoDialogCam TRUE\");\n\n"
                    "\tMacro.Add(\"FadeOut\");\n"
                    "\tMacro.Add(\"GamePause 0.5\");\n"
                    "\tMacro.Add(\"FadeIn\");\n"
                    "\tMacro.Add(\"GamePause 2.0\");\n"
                    "#end_definition\n";
                CutsceneLibrary::ParseCutsceneDefText(ne);
                lib.entries.push_back(std::move(ne));
                int newIdx = static_cast<int>(lib.entries.size()) - 1;
                if (player.IsActive()) {
                    player.Stop(renderer, timeOfDay, envThemeIdx);
                }
                ui.LoadEntryIntoEditor(lib.entries[newIdx], newIdx);
                ui.scriptDirty = true;
            }
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(120, 0))) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }

    // Experimental Info Modal
    if (ui.openExperimentalInfoModal) { ImGui::OpenPopup("Cutscene Mode (Experimental)##CS_ExpModal"); ui.openExperimentalInfoModal = false; }
    ImGui::SetNextWindowSize(ImVec2(440.0f, 0.0f), ImGuiCond_Appearing);
    if (ImGui::BeginPopupModal("Cutscene Mode (Experimental)##CS_ExpModal", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextColored(ImVec4(0.95f, 0.78f, 0.36f, 1.0f), "Mockup & Preview Tool");
        ImGui::Separator();
        ImGui::Spacing();
        ImGui::TextWrapped(
            "Cutscene Mode is an experimental mockup tool intended to help you draft, inspect, and preview "
            "CCutsceneDef scripts inside EgoCore.");
        ImGui::Spacing();
        ImGui::TextWrapped(
            "In the real game, cutscenes depend heavily on active quest scripts, dynamically spawned or "
            "retrieved actors, runtime $SYMBOL arguments passed from quest threads, Hero state, audio/lip-sync "
            "timing, and live world conditions that cannot be fully replicated standalone in the editor.");
        ImGui::Spacing();
        ImGui::TextColored(ImVec4(1.0f, 0.84f, 0.45f, 1.0f),
            "Always double-check and test your cutscenes directly in-game.");
        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();
        float closeW = 120.0f;
        ImGui::SetCursorPosX((ImGui::GetContentRegionAvail().x - closeW) * 0.5f + ImGui::GetCursorPosX());
        if (ImGui::Button("Got It", ImVec2(closeW, 0.0f))) {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
}

// Cinematic viewport overlays (Mockup disclaimer, 16:9 letterbox, FadeOut/FadeIn, ScreenTitle, DebugCam, Subtitles)
inline void DrawCutsceneViewportOverlays(
    const CutscenePlayer& player,
    const LandscapeRenderer& renderer,
    ImDrawList* dl,
    ImVec2 canvasPos,
    ImVec2 canvasSize)
{
    auto drawMockupDisclaimer = [&]() {
        const char* disc = "Mockup Tool — Preview may not reflect how the cutscene looks or behaves in-game.";
        ImFont* f = ImGui::GetFont();
        float fSz = 13.0f;
        ImVec2 tsz = f->CalcTextSizeA(fSz, FLT_MAX, 0.0f, disc);
        float px = std::floor(canvasPos.x + (canvasSize.x - tsz.x) * 0.5f);
        float py = std::floor(canvasPos.y + 8.0f);
        dl->AddRectFilled(
            ImVec2(px - 10.0f, py - 3.0f),
            ImVec2(px + tsz.x + 10.0f, py + tsz.y + 3.0f),
            IM_COL32(10, 12, 16, 175), 5.0f);
        dl->AddText(f, fSz, ImVec2(px, py), IM_COL32(230, 212, 165, 225), disc);
    };

    if (!player.IsActive()) {
        drawMockupDisclaimer();
        return;
    }

    // 0. Optional Debug NPC A* Path & Actor State Visualization
    if (player.showDebugPaths) {
        auto paths = player.GetActiveActorPaths(renderer);
        ImFont* dbgFont = ImGui::GetFont();
        for (const auto& p : paths) {
            float sx0 = 0.0f, sy0 = 0.0f;
            DirectX::XMFLOAT3 prevW = { p.actorPosDX.x, p.actorPosDX.y + 0.15f, p.actorPosDX.z };
            bool hasPrev = renderer.ProjectWorldToScreen(prevW, canvasPos.x, canvasPos.y, canvasSize.x, canvasSize.y, sx0, sy0);
            for (size_t wi = p.currentIdx; wi < p.waypointsDX.size(); ++wi) {
                DirectX::XMFLOAT3 curW = { p.waypointsDX[wi].x, p.waypointsDX[wi].y + 0.15f, p.waypointsDX[wi].z };
                float sx1 = 0.0f, sy1 = 0.0f;
                bool hasCur = renderer.ProjectWorldToScreen(curW, canvasPos.x, canvasPos.y, canvasSize.x, canvasSize.y, sx1, sy1);
                if (hasPrev && hasCur) {
                    dl->AddLine(ImVec2(sx0, sy0), ImVec2(sx1, sy1), IM_COL32(90, 235, 165, 220), 2.5f);
                }
                if (hasCur) {
                    bool isGoal = (wi + 1 == p.waypointsDX.size());
                    dl->AddCircleFilled(ImVec2(sx1, sy1), isGoal ? 5.5f : 3.5f,
                        isGoal ? IM_COL32(255, 200, 70, 240) : IM_COL32(90, 235, 165, 230));
                }
                sx0 = sx1; sy0 = sy1; hasPrev = hasCur;
            }
            // Per-actor compact telemetry badge (state, queue depth, bank anim, speed)
            float hx = 0.0f, hy = 0.0f;
            DirectX::XMFLOAT3 headW = { p.actorPosDX.x, p.actorPosDX.y + 2.05f, p.actorPosDX.z };
            if (renderer.ProjectWorldToScreen(headW, canvasPos.x, canvasPos.y, canvasSize.x, canvasSize.y, hx, hy)) {
                char badge[256];
                if (p.speedMps > 0.01f) {
                    snprintf(badge, sizeof(badge), "%s [%s q=%zu %.2fm/s]\n%s",
                        p.alias.c_str(), p.stateLabel.c_str(), p.queueDepth, p.speedMps,
                        p.animName.empty() ? "(none)" : p.animName.c_str());
                }
                else {
                    snprintf(badge, sizeof(badge), "%s [%s q=%zu]\n%s",
                        p.alias.c_str(), p.stateLabel.c_str(), p.queueDepth,
                        p.animName.empty() ? "(none)" : p.animName.c_str());
                }
                ImVec2 tsz = dbgFont->CalcTextSizeA(12.0f, FLT_MAX, 0.0f, badge);
                ImVec2 bMin(std::floor(hx - tsz.x * 0.5f) - 4.0f, std::floor(hy - tsz.y) - 3.0f);
                ImVec2 bMax(bMin.x + tsz.x + 8.0f, bMin.y + tsz.y + 6.0f);
                dl->AddRectFilled(bMin, bMax, IM_COL32(12, 16, 22, 195), 4.0f);
                dl->AddRect(bMin, bMax, IM_COL32(90, 235, 165, 175), 4.0f);
                dl->AddText(dbgFont, 12.0f, ImVec2(bMin.x + 4.0f, bMin.y + 3.0f), IM_COL32(235, 248, 240, 245), badge);
            }
        }
    }

    float barH = player.letterboxActive ? (std::max)(28.0f, canvasSize.y * 0.095f) : 0.0f;

    auto drawSubtitleText = [&]() {
        if (player.activeSubtitle.empty()) return;
        float wrapW = (std::max)(260.0f, canvasSize.x * 0.76f);
        float baseBottomY = canvasPos.y + canvasSize.y - (std::max)(80.0f, barH + 14.0f);
        float cx = canvasPos.x + canvasSize.x * 0.5f;

        ImFont* subFont = ImGui::GetFont();
        float bodySize = 18.0f;
        ImVec2 bodySz = subFont->CalcTextSizeA(bodySize, FLT_MAX, wrapW, player.activeSubtitle.c_str());
        ImVec2 pos(std::floor(cx - bodySz.x * 0.5f), std::floor(baseBottomY - bodySz.y));
        ImU32 sh = IM_COL32(0, 0, 0, 255);
        dl->AddText(subFont, bodySize, ImVec2(pos.x + 1.0f, pos.y + 1.0f), sh, player.activeSubtitle.c_str(), nullptr, wrapW);
        dl->AddText(subFont, bodySize, ImVec2(pos.x + 1.0f, pos.y - 1.0f), sh, player.activeSubtitle.c_str(), nullptr, wrapW);
        dl->AddText(subFont, bodySize, ImVec2(pos.x - 1.0f, pos.y + 1.0f), sh, player.activeSubtitle.c_str(), nullptr, wrapW);
        dl->AddText(subFont, bodySize, pos, IM_COL32(255, 255, 255, 255), player.activeSubtitle.c_str(), nullptr, wrapW);
    };

    // Subtitles under fade when EnableBlackScreenSubtitles is OFF
    if (!player.displaySubtitlesOverFades) {
        drawSubtitleText();
    }

    // 1. FadeOut / FadeIn (Note: TintScreenTo is rendered natively by PostProcessRenderer::ApplyColourFilter!)
    if (player.fadeAlpha > 0.005f) {
        ImU32 fc = IM_COL32(
            static_cast<int>(player.fadeColor.x * 255),
            static_cast<int>(player.fadeColor.y * 255),
            static_cast<int>(player.fadeColor.z * 255),
            static_cast<int>(std::clamp(player.fadeAlpha, 0.0f, 1.0f) * 255));
        dl->AddRectFilled(canvasPos, ImVec2(canvasPos.x + canvasSize.x, canvasPos.y + canvasSize.y), fc);
    }

    // 2. 16:9 Widescreen Letterbox Bars
    if (player.letterboxActive) {
        dl->AddRectFilled(canvasPos, ImVec2(canvasPos.x + canvasSize.x, canvasPos.y + barH), IM_COL32(0, 0, 0, 242));
        dl->AddRectFilled(ImVec2(canvasPos.x, canvasPos.y + canvasSize.y - barH), ImVec2(canvasPos.x + canvasSize.x, canvasPos.y + canvasSize.y), IM_COL32(0, 0, 0, 242));
    }

    // Subtitles OVER fade when EnableBlackScreenSubtitles is ON
    if (player.displaySubtitlesOverFades) {
        drawSubtitleText();
    }

    // 3. Screen Title Message (Print command)
    if (!player.screenTitleText.empty()) {
        ImFont* titleFont = g_TitleFont ? g_TitleFont : ImGui::GetFont();
        float tSize = 26.0f;
        float wrapW = (std::max)(260.0f, canvasSize.x * 0.72f);
        ImVec2 sz = titleFont->CalcTextSizeA(tSize, FLT_MAX, wrapW, player.screenTitleText.c_str());
        ImVec2 pos(std::floor(canvasPos.x + (canvasSize.x - sz.x) * 0.5f),
                   std::floor(canvasPos.y + barH + 28.0f));
        dl->AddText(titleFont, tSize, ImVec2(pos.x + 2.0f, pos.y + 2.0f), IM_COL32(0, 0, 0, 230), player.screenTitleText.c_str(), nullptr, wrapW);
        dl->AddText(titleFont, tSize, pos, IM_COL32(248, 224, 148, 255), player.screenTitleText.c_str(), nullptr, wrapW);
    }

    // 4. DebugCamera Overlay Badge
    if (player.debugCameraOverlay && !player.activeCameraName.empty()) {
        std::string badge = "CAMERA: " + player.activeCameraName;
        ImVec2 bsz = ImGui::CalcTextSize(badge.c_str());
        ImVec2 bp(canvasPos.x + 14.0f, canvasPos.y + barH + 10.0f);
        dl->AddRectFilled(ImVec2(bp.x - 6.0f, bp.y - 3.0f), ImVec2(bp.x + bsz.x + 6.0f, bp.y + bsz.y + 3.0f), IM_COL32(15, 18, 24, 195), 4.0f);
        dl->AddText(bp, IM_COL32(245, 205, 85, 255), badge.c_str());
    }

    // 5. Top Mockup Disclaimer (always visible above letterbox/fade)
    drawMockupDisclaimer();
}

// Audio-player style floating bottom timeline bar (almost transparent until hovered, centered icons)
inline void DrawCutsceneBottomBar(
    CutsceneModeUIState& ui,
    CutsceneLibrary& lib,
    CutscenePlayer& player,
    LandscapeRenderer& renderer,
    TerrainAssets& assets,
    EnvironmentSystem& envSys,
    const WldWorld& world,
    float& timeOfDay,
    int& envThemeIdx,
    ImVec2 canvasPos,
    ImVec2 canvasSize,
    std::function<void(int)> onLoadRegionByIndex)
{
    const float barH = 64.0f;
    const float margin = 12.0f;
    float barW = (std::max)(340.0f, canvasSize.x - margin * 2.0f);
    ImVec2 barPos(canvasPos.x + margin, canvasPos.y + canvasSize.y - barH - margin);

    // Smooth transparency: almost invisible when idle, opaque when hovered
    ImVec2 mp = ImGui::GetIO().MousePos;
    bool mouseInBar = (mp.x >= barPos.x - 8.0f && mp.x <= barPos.x + barW + 8.0f &&
                       mp.y >= barPos.y - 8.0f && mp.y <= barPos.y + barH + 8.0f);
    float targetAlpha = mouseInBar ? 0.90f : 0.14f;
    float dt = ImGui::GetIO().DeltaTime;
    ui.bottomBarAlpha += (targetAlpha - ui.bottomBarAlpha) * std::clamp(dt * 12.0f, 0.0f, 1.0f);
    float contentAlpha = std::clamp(0.28f + ui.bottomBarAlpha * 0.80f, 0.28f, 1.0f);

    ImGui::SetNextWindowPos(barPos, ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(barW, barH), ImGuiCond_Always);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.06f, 0.07f, 0.10f, ui.bottomBarAlpha));
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.85f, 0.70f, 0.30f, ui.bottomBarAlpha * 0.55f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 10.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10.0f, 6.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, contentAlpha);

    ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                             ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollbar |
                             ImGuiWindowFlags_NoSavedSettings;

    auto startCutsceneNow = [&]() {
        if (ui.selectedEntryIdx < 0 || ui.selectedEntryIdx >= static_cast<int>(lib.entries.size())) return;
        auto& cur = lib.entries[ui.selectedEntryIdx];
        cur.rawDefText = ui.editorBuffer;
        CutsceneLibrary::ParseCutsceneDefText(cur);
        player.Start(cur, renderer, assets, envSys, timeOfDay, envThemeIdx);
    };

    auto iconBtn = [](const char* id, ImTextureID tex, const char* fallback, float sz, const char* tooltip) -> bool {
        bool clicked = false;
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.14f, 0.16f, 0.21f, 0.72f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.26f, 0.28f, 0.34f, 0.95f));
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(4.0f, 4.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 6.0f);
        if (tex) clicked = ImGui::ImageButton(id, tex, ImVec2(sz, sz));
        else clicked = ImGui::Button(fallback, ImVec2(sz + 8.0f, sz + 8.0f));
        ImGui::PopStyleVar(2);
        ImGui::PopStyleColor(2);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tooltip);
        return clicked;
    };

    if (ImGui::Begin("##WE_CutsceneTimelineBar", nullptr, flags)) {
        float innerW = ImGui::GetContentRegionAvail().x;
        float rowY = ImGui::GetCursorPosY();

        // Left: Playback Speed Cycle Button (0.25x -> 0.5x -> 1x -> 1.5x -> 2x -> 2.5x)
        {
            static constexpr float kSpeeds[] = { 0.25f, 0.5f, 1.0f, 1.5f, 2.0f, 2.5f };
            static const char* const kSpeedLabels[] = { "0.25x", "0.5x", "1x", "1.5x", "2x", "2.5x" };
            int curIdx = 2; // default 1x
            float bestDiff = 1e9f;
            for (int si = 0; si < 6; ++si) {
                float d = std::fabs(player.playbackSpeed - kSpeeds[si]);
                if (d < bestDiff) { bestDiff = d; curIdx = si; }
            }
            char spdBtnLbl[32];
            snprintf(spdBtnLbl, sizeof(spdBtnLbl), "%s##CS_SpdCycle", kSpeedLabels[curIdx]);
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.14f, 0.16f, 0.21f, 0.78f));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.26f, 0.28f, 0.34f, 0.95f));
            ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 6.0f);
            if (ImGui::Button(spdBtnLbl, ImVec2(54.0f, 24.0f))) {
                curIdx = (curIdx + 1) % 6;
                player.playbackSpeed = kSpeeds[curIdx];
            }
            ImGui::PopStyleVar();
            ImGui::PopStyleColor(2);
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Playback Speed (click to cycle)");
        }

        // Center: Audio-Player Style Transport Controls [Previous | Play/Pause | Stop | Next]
        const float icoSz = 18.0f;
        const float btnW = icoSz + 8.0f;
        const float gap = 6.0f;
        const float groupW = btnW * 4.0f + gap * 3.0f;
        ImGui::SetCursorPos(ImVec2((innerW - groupW) * 0.5f + 10.0f, rowY - 1.0f));

        ImGui::BeginDisabled(!player.IsActive());
        if (iconBtn("##CS_Prev", g_PreviousTexture, "<<", icoSz, "Previous Step")) {
            player.StepPreviousCommand(renderer, assets, envSys, timeOfDay, envThemeIdx);
        }
        ImGui::EndDisabled();

        ImGui::SameLine(0.0f, gap);
        bool isPlaying = player.IsPlaying();
        if (iconBtn("##CS_PlayPause", isPlaying ? g_PauseTexture : g_PlayTexture, isPlaying ? "||" : ">", icoSz, isPlaying ? "Pause" : "Play")) {
            if (isPlaying) {
                player.state = CutscenePlayer::EState::Paused;
            }
            else if (player.state == CutscenePlayer::EState::Paused) {
                player.state = CutscenePlayer::EState::Playing;
            }
            else {
                if (!renderer.HasGeometry()) {
                    ui.openNoRegionPromptModal = true;
                }
                else if (ui.selectedEntryIdx >= 0 && ui.selectedEntryIdx < static_cast<int>(lib.entries.size())) {
                    auto& cur = lib.entries[ui.selectedEntryIdx];
                    cur.rawDefText = ui.editorBuffer;
                    CutsceneLibrary::ParseCutsceneDefText(cur);
                    ui.validation = CutsceneLibrary::ValidateAgainstLoadedRegion(cur, renderer.GetObjects().GetTngRecords());
                    ui.validationDirty = false;
                    if (!ui.validation.missingScriptNames.empty()) {
                        ui.openMissingThingsWarningModal = true;
                    }
                    else {
                        startCutsceneNow();
                    }
                }
            }
        }

        ImGui::SameLine(0.0f, gap);
        ImGui::BeginDisabled(!player.IsActive());
        if (iconBtn("##CS_Stop", g_StopTexture, "[]", icoSz, "Stop")) {
            player.Stop(renderer, timeOfDay, envThemeIdx);
        }
        ImGui::SameLine(0.0f, gap);
        if (iconBtn("##CS_Next", g_NextTexture, ">>", icoSz, "Next Step")) {
            player.StepOneCommand(renderer, assets, envSys, timeOfDay, envThemeIdx);
        }
        ImGui::EndDisabled();

        // Row 2: Taller Gold Progress Bar (20px height so text never clips)
        ImGui::SetCursorPosY(rowY + 29.0f);
        int totalM = (std::max)(1, player.GetTotalMacroCount());
        float prog = player.IsActive() ? std::clamp(static_cast<float>(player.currentMacroIdx) / static_cast<float>(totalM), 0.0f, 1.0f) : 0.0f;
        char progTxt[96];
        if (player.IsActive()) {
            snprintf(progTxt, sizeof(progTxt), "Step %d / %d  (%.1fs)", player.currentMacroIdx, player.GetTotalMacroCount(), player.elapsedSec);
        }
        else {
            snprintf(progTxt, sizeof(progTxt), "Ready");
        }
        ImGui::PushStyleColor(ImGuiCol_PlotHistogram, ImVec4(0.86f, 0.70f, 0.28f, 0.90f));
        ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0.14f, 0.16f, 0.20f, 0.65f));
        ImGui::ProgressBar(prog, ImVec2(-1.0f, 20.0f), progTxt);
        ImGui::PopStyleColor(2);
    }
    ImGui::End();
    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor(2);

    // Interactive Cutscene Prompts (AskQuestion / GameInfo / WaitFlag)
    if (player.pendingQuestion.active) {
        float pw = std::clamp(canvasSize.x * 0.48f, 300.0f, 520.0f);
        ImGui::SetNextWindowPos(ImVec2(canvasPos.x + (canvasSize.x - pw) * 0.5f, canvasPos.y + canvasSize.y * 0.36f), ImGuiCond_Always);
        ImGui::SetNextWindowSize(ImVec2(pw, 0.0f), ImGuiCond_Always);
        ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.07f, 0.08f, 0.12f, 0.94f));
        ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.88f, 0.72f, 0.32f, 0.85f));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 8.0f);
        if (ImGui::Begin("##CS_AskQuestion", nullptr, flags | ImGuiWindowFlags_AlwaysAutoResize)) {
            ImGui::TextColored(ImVec4(0.95f, 0.82f, 0.42f, 1.0f), "Cutscene Choice");
            ImGui::Separator();
            ImGui::TextWrapped("%s", player.pendingQuestion.questionText.c_str());
            ImGui::Spacing();
            float bw = (ImGui::GetContentRegionAvail().x - 10.0f) * 0.5f;
            if (ImGui::Button(player.pendingQuestion.reply0Text.c_str(), ImVec2(bw, 30.0f))) {
                player.AnswerQuestion(0);
            }
            ImGui::SameLine(0.0f, 10.0f);
            if (ImGui::Button(player.pendingQuestion.reply1Text.c_str(), ImVec2(bw, 30.0f))) {
                player.AnswerQuestion(1);
            }
        }
        ImGui::End();
        ImGui::PopStyleVar();
        ImGui::PopStyleColor(2);
    }
    else if (player.pendingGameInfo.active) {
        float pw = std::clamp(canvasSize.x * 0.48f, 300.0f, 520.0f);
        ImGui::SetNextWindowPos(ImVec2(canvasPos.x + (canvasSize.x - pw) * 0.5f, canvasPos.y + canvasSize.y * 0.36f), ImGuiCond_Always);
        ImGui::SetNextWindowSize(ImVec2(pw, 0.0f), ImGuiCond_Always);
        ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.07f, 0.08f, 0.12f, 0.94f));
        ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.88f, 0.72f, 0.32f, 0.85f));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 8.0f);
        if (ImGui::Begin("##CS_GameInfo", nullptr, flags | ImGuiWindowFlags_AlwaysAutoResize)) {
            ImGui::TextColored(ImVec4(0.95f, 0.82f, 0.42f, 1.0f), "Game Info");
            ImGui::Separator();
            ImGui::TextWrapped("%s", player.pendingGameInfo.text.c_str());
            ImGui::Spacing();
            if (ImGui::Button("Continue", ImVec2(-1.0f, 28.0f))) {
                player.DismissGameInfo();
            }
        }
        ImGui::End();
        ImGui::PopStyleVar();
        ImGui::PopStyleColor(2);
    }
    else if (!player.waitingFlagName.empty()) {
        ImGui::SetNextWindowPos(ImVec2(canvasPos.x + 14.0f, barPos.y - 42.0f), ImGuiCond_Always);
        ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.10f, 0.12f, 0.17f, 0.92f));
        ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.88f, 0.72f, 0.32f, 0.80f));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 6.0f);
        if (ImGui::Begin("##CS_WaitFlag", nullptr, flags | ImGuiWindowFlags_AlwaysAutoResize)) {
            ImGui::TextColored(ImVec4(1.0f, 0.82f, 0.38f, 1.0f), "Waiting for Flag: %s (%s)",
                player.waitingFlagName.c_str(), player.waitingFlagExpected ? "TRUE" : "FALSE");
            ImGui::SameLine();
            if (ImGui::SmallButton("Trigger Flag")) {
                player.ForceSatisfyWaitingFlag();
            }
        }
        ImGui::End();
        ImGui::PopStyleVar();
        ImGui::PopStyleColor(2);
    }

    // Modal: No Region Loaded -> Prompt user to pick & load a region directly!
    if (ui.openNoRegionPromptModal) { ImGui::OpenPopup("Load Region for Cutscene##CS_LoadReg"); ui.openNoRegionPromptModal = false; }
    if (ImGui::BeginPopupModal("Load Region for Cutscene##CS_LoadReg", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextColored(ImVec4(1.0f, 0.82f, 0.35f, 1.0f), "No region is currently loaded in the 3D viewport.");
        ImGui::TextWrapped("Cutscenes resolve actors, cameras, and markers from the currently loaded region. Select a region to load now:");
        ImGui::Spacing();
        if (!world.regions.empty()) {
            ui.promptRegionIdx = std::clamp(ui.promptRegionIdx, 0, static_cast<int>(world.regions.size()) - 1);
            ImGui::SetNextItemWidth(300.0f);
            const char* rName = world.regions[ui.promptRegionIdx].name.c_str();
            if (ImGui::BeginCombo("##CS_PickReg", rName)) {
                for (int r = 0; r < static_cast<int>(world.regions.size()); ++r) {
                    if (ImGui::Selectable(world.regions[r].name.c_str(), r == ui.promptRegionIdx)) {
                        ui.promptRegionIdx = r;
                    }
                }
                ImGui::EndCombo();
            }
            ImGui::Spacing();
            if (ImGui::Button("Load Region & Play", ImVec2(150, 0))) {
                if (onLoadRegionByIndex) onLoadRegionByIndex(ui.promptRegionIdx);
                ui.validationDirty = true;
                startCutsceneNow();
                ImGui::CloseCurrentPopup();
            }
            ImGui::SameLine();
        }
        if (ImGui::Button("Cancel", ImVec2(100, 0))) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }

    // Modal: Missing ScriptNames Warning -> Allow user to Play Anyway or Cancel
    if (ui.openMissingThingsWarningModal) { ImGui::OpenPopup("Missing Cutscene Things##CS_MissMod"); ui.openMissingThingsWarningModal = false; }
    if (ImGui::BeginPopupModal("Missing Cutscene Things##CS_MissMod", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextColored(ImVec4(1.0f, 0.55f, 0.40f, 1.0f),
            "Some ScriptNames referenced by this cutscene were not found in the currently loaded region:");
        ImGui::Spacing();
        if (ImGui::BeginChild("##CS_MissList", ImVec2(380.0f, 120.0f), true)) {
            for (const auto& mn : ui.validation.missingScriptNames) {
                ImGui::BulletText("%s", mn.c_str());
            }
        }
        ImGui::EndChild();
        ImGui::Spacing();
        if (ImGui::Button("Play Anyway", ImVec2(140, 0))) {
            startCutsceneNow();
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(110, 0))) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
}

} // namespace WorldEditor
