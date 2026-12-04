#pragma once
#include "imgui.h"
#include "FSEBackend.h"
#include "FSEAutosuggest.h"
#include "ModPackageTracker.h"
#include <algorithm> 

extern ImTextureID g_SaveTexture;
extern ImTextureID g_DeleteTexture;

static void DrawFSETab() {
    if (g_SidebarWidth < 50.0f) g_SidebarWidth = 50.0f;
    if (g_SidebarWidth > ImGui::GetWindowWidth() - 100.0f) g_SidebarWidth = ImGui::GetWindowWidth() - 100.0f;

    static bool showLeftPanel = true;

    if (!g_FSEWorkspace.IsLoaded) {
        LoadQuestsLua();

        FSEAutosuggest::LoadDictionaries("LookupTable/FSEAPI.ini", "LookupTable/APIEnums.ini");
    }



    static bool showCreateQuest = false;
    static bool showCreateEntity = false;
    static bool showCreateScript = false;
    static bool showDeleteConfirm = false;
    static int targetQuestIdx = -1;
    static char inputName[128] = "";
    static char questFilter[128] = "";

    if (!ImGui::GetIO().WantTextInput) {
        if (g_Keybinds.ToggleLeftPanel.IsPressed()) {
            showLeftPanel = !showLeftPanel;
        }

        if (g_FSEWorkspace.ActiveQuestIdx >= 0 && g_FSEWorkspace.ActiveQuestIdx < (int)g_FSEWorkspace.Quests.size()) {
            auto& quest = g_FSEWorkspace.Quests[g_FSEWorkspace.ActiveQuestIdx];

            if (g_Keybinds.MarkForPackaging.IsPressed()) {
                if (g_FSEWorkspace.ActiveItemType == EFSEItemType::QuestMain) {
                    std::string mainFileName = fs::path(quest.File).filename().string() + ".lua";
                    StagedModPackageEntry staged;
                    staged.Category = EModAssetCategory::FSEScript;
                    staged.EntryID = (uint32_t)quest.ID;
                    staged.EntryName = mainFileName;
                    staged.TypeName = "FSE Quest Script";
                    staged.BankName = "FSE";
                    staged.SubBankName = quest.GetFolder();
                    staged.SourceFullPath = (fs::path(g_FSEWorkspace.FSERoot) / (quest.File + ".lua")).string();
                    ModPackageTracker::ToggleMark(staged);
                }
                else if (g_FSEWorkspace.ActiveItemType == EFSEItemType::ExtraScript && !g_FSEWorkspace.ActiveExtraScriptName.empty()) {
                    std::string extraFile = g_FSEWorkspace.ActiveExtraScriptName + ".lua";
                    StagedModPackageEntry staged;
                    staged.Category = EModAssetCategory::FSEScript;
                    staged.EntryName = extraFile;
                    staged.TypeName = "FSE Extra Script";
                    staged.BankName = "FSE";
                    staged.SubBankName = quest.GetFolder();
                    staged.SourceFullPath = (fs::path(g_FSEWorkspace.FSERoot) / quest.GetFolder() / extraFile).string();
                    ModPackageTracker::ToggleMark(staged);
                }
                else if (g_FSEWorkspace.ActiveItemType == EFSEItemType::Entity && g_FSEWorkspace.ActiveEntityIdx >= 0 && g_FSEWorkspace.ActiveEntityIdx < (int)quest.Entities.size()) {
                    auto& ent = quest.Entities[g_FSEWorkspace.ActiveEntityIdx];
                    std::string entFile = ent.Name + ".lua";
                    StagedModPackageEntry staged;
                    staged.Category = EModAssetCategory::FSEScript;
                    staged.EntryID = (uint32_t)ent.ID;
                    staged.EntryName = entFile;
                    staged.TypeName = "FSE Entity Script";
                    staged.BankName = "FSE";
                    staged.SubBankName = quest.GetFolder() + "\\Entities";
                    staged.SourceFullPath = (fs::path(g_FSEWorkspace.FSERoot) / (ent.File + ".lua")).string();
                    ModPackageTracker::ToggleMark(staged);
                }
            }

            if (g_Keybinds.DuplicateEntry.IsPressed()) {
                if (g_FSEWorkspace.ActiveItemType == EFSEItemType::QuestMain) {
                    DuplicateFSEQuest(g_FSEWorkspace.ActiveQuestIdx);
                }
                else if (g_FSEWorkspace.ActiveItemType == EFSEItemType::ExtraScript && !g_FSEWorkspace.ActiveExtraScriptName.empty()) {
                    DuplicateFSEScript(g_FSEWorkspace.ActiveQuestIdx, g_FSEWorkspace.ActiveExtraScriptName);
                }
                else if (g_FSEWorkspace.ActiveItemType == EFSEItemType::Entity && g_FSEWorkspace.ActiveEntityIdx >= 0) {
                    DuplicateFSEEntity(g_FSEWorkspace.ActiveQuestIdx, g_FSEWorkspace.ActiveEntityIdx);
                }
            }

            if (g_Keybinds.DeleteEntry.IsPressed()) {
                showDeleteConfirm = true;
            }
        }
    }



    auto DrawMinusButton = []() -> bool {
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.8f, 0.1f, 0.1f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(1.0f, 0.2f, 0.2f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.6f, 0.1f, 0.1f, 1.0f));
        bool pressed = ImGui::SmallButton("-");
        ImGui::PopStyleColor(3);
        return pressed;
        };

    if (showLeftPanel) {
        ImGui::BeginChild("FSELeftPane", ImVec2(g_SidebarWidth, 0), true);

        if (ImGui::Button("+ Add Quest", ImVec2(-1, 0))) {
            memset(inputName, 0, sizeof(inputName));
            showCreateQuest = true;
        }

        ImGui::Separator();
        float availFW = ImGui::GetContentRegionAvail().x;
        float checkFW = ImGui::GetFrameHeight();
        ImGui::SetNextItemWidth(availFW - checkFW - ImGui::GetStyle().ItemSpacing.x);
        ImGui::InputTextWithHint("##FSEFilter", "Filter...", questFilter, sizeof(questFilter));
        ImGui::SameLine();
        ImGui::Checkbox("##FSEMarked", &g_FSEWorkspace.ShowMarkedOnly);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Show Marked Entries Only");

        std::string filterLower = questFilter;
        std::transform(filterLower.begin(), filterLower.end(), filterLower.begin(), ::tolower);
        bool hasFilter = !filterLower.empty() || g_FSEWorkspace.ShowMarkedOnly;

        // When filter is cleared, reset the pane's state storage so all trees collapse again
        static bool wasFiltering = false;
        if (wasFiltering && !hasFilter) {
            ImGui::GetStateStorage()->Clear();
        }
        wasFiltering = hasFilter;

        ImGui::Separator();
        ImGui::Dummy(ImVec2(0, 5));

        struct FSENavScriptItem {
            EFSEItemType Type;
            int QuestIdx;
            int EntityIdx;
            std::string ExtraScriptName;
            std::string RelativePath;
        };

        std::vector<FSENavScriptItem> matchingScripts;
        for (int i = 0; i < (int)g_FSEWorkspace.Quests.size(); i++) {
            auto& quest = g_FSEWorkspace.Quests[i];

            bool questMatches = false;
            bool mainMatches = false;

            if (hasFilter) {
                std::string qName = quest.Name;
                std::transform(qName.begin(), qName.end(), qName.begin(), ::tolower);
                if (qName.find(filterLower) != std::string::npos) questMatches = true;

                std::string mainName = quest.Name + " " + quest.File;
                std::transform(mainName.begin(), mainName.end(), mainName.begin(), ::tolower);
                if (mainName.find(filterLower) != std::string::npos) mainMatches = true;
            }

            std::string mainFileName = fs::path(quest.File).filename().string() + ".lua";
            bool isMainMarked = ModPackageTracker::IsMarked("FSE", mainFileName);

            // Main Quest Script
            if (!g_FSEWorkspace.ShowMarkedOnly || isMainMarked) {
                if (!hasFilter || questMatches || mainMatches) {
                    matchingScripts.push_back({ EFSEItemType::QuestMain, i, -1, "", quest.File });
                }
            }

            // Extra Scripts
            for (const auto& script : quest.ExtraScripts) {
                std::string extraFileName = script + ".lua";
                bool isExtraMarked = ModPackageTracker::IsMarked("FSE", extraFileName);
                if (g_FSEWorkspace.ShowMarkedOnly && !isExtraMarked) continue;

                if (!filterLower.empty() && !questMatches) {
                    std::string sLo = script;
                    std::transform(sLo.begin(), sLo.end(), sLo.begin(), ::tolower);
                    if (sLo.find(filterLower) == std::string::npos) continue;
                }
                std::string relPath = quest.GetFolder() + "/" + script;
                matchingScripts.push_back({ EFSEItemType::ExtraScript, i, -1, script, relPath });
            }

            // Entity Scripts
            for (int j = 0; j < (int)quest.Entities.size(); j++) {
                auto& ent = quest.Entities[j];
                std::string entFileName = ent.Name + ".lua";
                bool isEntMarked = ModPackageTracker::IsMarked("FSE", entFileName);
                if (g_FSEWorkspace.ShowMarkedOnly && !isEntMarked) continue;

                if (!filterLower.empty() && !questMatches) {
                    std::string eLo = ent.Name + " " + ent.File;
                    std::transform(eLo.begin(), eLo.end(), eLo.begin(), ::tolower);
                    if (eLo.find(filterLower) == std::string::npos) continue;
                }
                matchingScripts.push_back({ EFSEItemType::Entity, i, j, "", ent.File });
            }
        }

        static int s_FSEForceOpenQuestIdx = -1;
        static bool s_FSEForceOpenEntities = false;
        static bool s_FSEScrollToSelected = false;

        if (ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows) && !matchingScripts.empty() && !ImGui::GetIO().WantTextInput) {
            if (ImGui::IsKeyPressed(ImGuiKey_UpArrow) || ImGui::IsKeyPressed(ImGuiKey_DownArrow)) {
                int direction = ImGui::IsKeyPressed(ImGuiKey_DownArrow) ? 1 : -1;
                int currentPos = -1;

                for (int k = 0; k < (int)matchingScripts.size(); k++) {
                    const auto& it = matchingScripts[k];
                    bool match = (it.Type == g_FSEWorkspace.ActiveItemType && it.QuestIdx == g_FSEWorkspace.ActiveQuestIdx);
                    if (match) {
                        if (it.Type == EFSEItemType::ExtraScript && it.ExtraScriptName != g_FSEWorkspace.ActiveExtraScriptName) match = false;
                        if (it.Type == EFSEItemType::Entity && it.EntityIdx != g_FSEWorkspace.ActiveEntityIdx) match = false;
                    }
                    if (!match && !g_FSEWorkspace.ActiveFilePath.empty() && g_FSEWorkspace.ActiveFilePath.find(it.RelativePath) != std::string::npos) {
                        match = true;
                    }

                    if (match) {
                        currentPos = k;
                        break;
                    }
                }

                if (currentPos == -1) {
                    currentPos = (direction == 1) ? -1 : (int)matchingScripts.size();
                }

                int newPos = std::clamp(currentPos + direction, 0, (int)matchingScripts.size() - 1);
                const auto& target = matchingScripts[newPos];

                LoadFSEScriptContent(target.RelativePath, target.Type, target.QuestIdx, target.EntityIdx, target.ExtraScriptName);
                s_FSEForceOpenQuestIdx = target.QuestIdx;
                if (target.Type == EFSEItemType::Entity) {
                    s_FSEForceOpenEntities = true;
                }
                s_FSEScrollToSelected = true;
            }
        }

        for (int i = 0; i < (int)g_FSEWorkspace.Quests.size(); i++) {
            auto& quest = g_FSEWorkspace.Quests[i];

            bool questMatches = false;
            bool mainMatches = false;
            bool hasMatchingExtra = false;
            bool hasMatchingEntity = false;

            if (hasFilter) {
                std::string qName = quest.Name;
                std::transform(qName.begin(), qName.end(), qName.begin(), ::tolower);
                if (qName.find(filterLower) != std::string::npos) questMatches = true;

                std::string mainName = quest.Name + " " + quest.File;
                std::transform(mainName.begin(), mainName.end(), mainName.begin(), ::tolower);
                if (mainName.find(filterLower) != std::string::npos) mainMatches = true;

                for (const auto& script : quest.ExtraScripts) {
                    std::string sName = script;
                    std::transform(sName.begin(), sName.end(), sName.begin(), ::tolower);
                    if (sName.find(filterLower) != std::string::npos) {
                        hasMatchingExtra = true;
                        break;
                    }
                }

                for (const auto& ent : quest.Entities) {
                    std::string eName = ent.Name + " " + ent.File;
                    std::transform(eName.begin(), eName.end(), eName.begin(), ::tolower);
                    if (eName.find(filterLower) != std::string::npos) {
                        hasMatchingEntity = true;
                        break;
                    }
                }

                if (!questMatches && !mainMatches && !hasMatchingExtra && !hasMatchingEntity) {
                    continue;
                }
            }

            if (g_FSEWorkspace.ShowMarkedOnly) {
                std::string mainFileName = fs::path(quest.File).filename().string() + ".lua";
                bool isMainMarked = ModPackageTracker::IsMarked("FSE", mainFileName);
                bool hasAnyMarked = isMainMarked;
                if (!hasAnyMarked) {
                    for (const auto& s : quest.ExtraScripts) {
                        if (ModPackageTracker::IsMarked("FSE", s + ".lua")) { hasAnyMarked = true; break; }
                    }
                }
                if (!hasAnyMarked) {
                    for (const auto& e : quest.Entities) {
                        if (ModPackageTracker::IsMarked("FSE", e.Name + ".lua")) { hasAnyMarked = true; break; }
                    }
                }
                if (!hasAnyMarked) continue;
            }

            ImGui::PushID(i);

            if (DrawMinusButton()) {
                g_FSEWorkspace.ActiveItemType = EFSEItemType::QuestMain;
                g_FSEWorkspace.ActiveQuestIdx = i;
                showDeleteConfirm = true;
            }
            ImGui::SameLine();

            if (hasFilter) {
                ImGui::SetNextItemOpen(true, ImGuiCond_Always);
            }
            else if (s_FSEForceOpenQuestIdx == i) {
                ImGui::SetNextItemOpen(true);
            }
            std::string mainFileName = fs::path(quest.File).filename().string() + ".lua";
            bool isQuestMarked = ModPackageTracker::IsMarked("FSE", mainFileName);

            std::string questNodeLabel = quest.Name;
            if (isQuestMarked) questNodeLabel += " [M]";

            if (isQuestMarked) ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.0f, 1.0f, 1.0f, 1.0f));
            bool isNodeOpen = ImGui::TreeNodeEx(questNodeLabel.c_str(), 0);
            if (isQuestMarked) ImGui::PopStyleColor();

            if (ImGui::BeginDragDropSource(ImGuiDragDropFlags_SourceAllowNullID)) {
                FSEDragPayload payload;
                payload.QuestIndex = i;
                payload.ScriptType = 0; // Entire Quest
                ImGui::SetDragDropPayload("FSE_SCRIPT_PAYLOAD", &payload, sizeof(FSEDragPayload));
                ImGui::Text("Stage FSE Quest: %s", quest.Name.c_str());
                ImGui::EndDragDropSource();
            }

            if (ImGui::BeginPopupContextItem()) {
                if (ImGui::MenuItem(isQuestMarked ? "Unmark Quest for Packaging" : "Mark Quest for Packaging (Tracker)")) {
                    if (isQuestMarked) {
                        for (int k = (int)ModPackageTracker::g_MarkedEntries.size() - 1; k >= 0; --k) {
                            const auto& me = ModPackageTracker::g_MarkedEntries[k];
                            if (me.BankName == "FSE" && (me.SubBankName == quest.Name || me.SubBankName == quest.Name + "\\Entities")) {
                                ModPackageTracker::g_MarkedEntries.erase(ModPackageTracker::g_MarkedEntries.begin() + k);
                            }
                        }
                        ModPackageTracker::SaveMarkedState();
                    }
                    else {
                        StagedModPackageEntry stagedMain;
                        stagedMain.Category = EModAssetCategory::FSEScript;
                        stagedMain.EntryID = (uint32_t)quest.ID;
                        stagedMain.EntryName = mainFileName;
                        stagedMain.TypeName = "FSE Quest";
                        stagedMain.BankName = "FSE";
                        stagedMain.SubBankName = quest.Name;
                        stagedMain.SourceFullPath = (fs::path(g_FSEWorkspace.FSERoot) / (quest.File + ".lua")).string();
                        if (!ModPackageTracker::IsMarked("FSE", stagedMain.EntryName)) ModPackageTracker::ToggleMark(stagedMain);

                        for (const auto& extra : quest.ExtraScripts) {
                            std::string extraFile = extra + ".lua";
                            StagedModPackageEntry stagedExtra;
                            stagedExtra.Category = EModAssetCategory::FSEScript;
                            stagedExtra.EntryName = extraFile;
                            stagedExtra.TypeName = "FSE Extra Script";
                            stagedExtra.BankName = "FSE";
                            stagedExtra.SubBankName = quest.GetFolder();
                            stagedExtra.SourceFullPath = (fs::path(g_FSEWorkspace.FSERoot) / quest.GetFolder() / extraFile).string();
                            if (!ModPackageTracker::IsMarked("FSE", extraFile)) ModPackageTracker::ToggleMark(stagedExtra);
                        }

                        for (const auto& ent : quest.Entities) {
                            std::string entFile = ent.Name + ".lua";
                            StagedModPackageEntry stagedEnt;
                            stagedEnt.Category = EModAssetCategory::FSEScript;
                            stagedEnt.EntryID = (uint32_t)ent.ID;
                            stagedEnt.EntryName = entFile;
                            stagedEnt.TypeName = "FSE Entity Script";
                            stagedEnt.BankName = "FSE";
                            stagedEnt.SubBankName = quest.Name + "\\Entities";
                            stagedEnt.SourceFullPath = (fs::path(g_FSEWorkspace.FSERoot) / (ent.File + ".lua")).string();
                            if (!ModPackageTracker::IsMarked("FSE", entFile)) ModPackageTracker::ToggleMark(stagedEnt);
                        }
                    }
                }
                ImGui::Separator();
                if (ImGui::MenuItem("Duplicate Quest")) {
                    DuplicateFSEQuest(i);
                    ImGui::EndPopup();
                    if (isNodeOpen) ImGui::TreePop();
                    ImGui::EndChild();
                    return;
                }
                if (ImGui::MenuItem("Delete Quest")) {
                    g_FSEWorkspace.ActiveItemType = EFSEItemType::QuestMain;
                    g_FSEWorkspace.ActiveQuestIdx = i;
                    showDeleteConfirm = true;
                }
                ImGui::EndPopup();
            }

            if (isNodeOpen) {
                // Main Quest Script
                std::string mainFileName = fs::path(quest.File).filename().string() + ".lua";
                bool isMainMarked = ModPackageTracker::IsMarked("FSE", mainFileName);

                if ((!hasFilter || questMatches || mainMatches) && (!g_FSEWorkspace.ShowMarkedOnly || isMainMarked)) {
                    bool isMainSelected = (g_FSEWorkspace.ActiveItemType == EFSEItemType::QuestMain && g_FSEWorkspace.ActiveQuestIdx == i);

                    std::string mainLabel = "[Main] " + mainFileName;
                    if (isMainMarked) mainLabel += " [M]";

                    if (isMainMarked) ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.0f, 1.0f, 1.0f, 1.0f));

                    if (ImGui::Selectable(mainLabel.c_str(), isMainSelected)) {
                        LoadFSEScriptContent(quest.File, EFSEItemType::QuestMain, i);
                    }
                    if (isMainSelected && s_FSEScrollToSelected) {
                        ImGui::SetScrollHereY(0.5f);
                        s_FSEScrollToSelected = false;
                    }
                    if (ImGui::BeginDragDropSource(ImGuiDragDropFlags_SourceAllowNullID)) {
                        FSEDragPayload payload;
                        payload.QuestIndex = i;
                        payload.ScriptType = 1; // Main script
                        ImGui::SetDragDropPayload("FSE_SCRIPT_PAYLOAD", &payload, sizeof(FSEDragPayload));
                        ImGui::Text("Stage FSE Script: [Main] %s.lua", quest.Name.c_str());
                        ImGui::EndDragDropSource();
                    }

                    if (isMainMarked) ImGui::PopStyleColor();

                    if (ImGui::BeginPopupContextItem()) {
                        if (ImGui::MenuItem(isMainMarked ? "Unmark for Packaging" : "Mark for Packaging (Tracker)")) {
                            StagedModPackageEntry staged;
                            staged.Category = EModAssetCategory::FSEScript;
                            staged.EntryID = (uint32_t)quest.ID;
                            staged.EntryName = mainFileName;
                            staged.TypeName = "FSE Quest Script";
                            staged.BankName = "FSE";
                            staged.SubBankName = quest.Name;
                            staged.SourceFullPath = (fs::path(g_FSEWorkspace.FSERoot) / (quest.File + ".lua")).string();
                            ModPackageTracker::ToggleMark(staged);
                        }
                        ImGui::Separator();
                        if (ImGui::MenuItem("Duplicate Quest")) {
                            DuplicateFSEQuest(i);
                            ImGui::EndPopup();
                            ImGui::TreePop();
                            ImGui::EndChild();
                            return;
                        }
                        if (ImGui::MenuItem("Delete Quest")) {
                            g_FSEWorkspace.ActiveItemType = EFSEItemType::QuestMain;
                            g_FSEWorkspace.ActiveQuestIdx = i;
                            showDeleteConfirm = true;
                        }
                        ImGui::EndPopup();
                    }
                }

                // Extra Scripts
                for (const auto& script : quest.ExtraScripts) {
                    std::string extraFileName = script + ".lua";
                    bool isExtraMarked = ModPackageTracker::IsMarked("FSE", extraFileName);
                    if (g_FSEWorkspace.ShowMarkedOnly && !isExtraMarked) continue;

                    if (hasFilter && !questMatches) {
                        std::string sLo = script;
                        std::transform(sLo.begin(), sLo.end(), sLo.begin(), ::tolower);
                        if (sLo.find(filterLower) == std::string::npos) continue;
                    }

                    ImGui::PushID(script.c_str());
                    if (DrawMinusButton()) {
                        g_FSEWorkspace.ActiveItemType = EFSEItemType::ExtraScript;
                        g_FSEWorkspace.ActiveQuestIdx = i;
                        g_FSEWorkspace.ActiveExtraScriptName = script;
                        showDeleteConfirm = true;
                    }
                    ImGui::SameLine();

                    std::string relPath = quest.GetFolder() + "/" + script;

                    std::string extraLabel = script + ".lua";
                    if (isExtraMarked) extraLabel += " [M]";

                    if (isExtraMarked) ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.0f, 1.0f, 1.0f, 1.0f));

                    bool isExtraSelected = (g_FSEWorkspace.ActiveItemType == EFSEItemType::ExtraScript && g_FSEWorkspace.ActiveQuestIdx == i && g_FSEWorkspace.ActiveExtraScriptName == script);
                    if (ImGui::Selectable(extraLabel.c_str(), isExtraSelected)) {
                        LoadFSEScriptContent(relPath, EFSEItemType::ExtraScript, i, -1, script);
                    }
                    if (isExtraSelected && s_FSEScrollToSelected) {
                        ImGui::SetScrollHereY(0.5f);
                        s_FSEScrollToSelected = false;
                    }
                    if (ImGui::BeginDragDropSource(ImGuiDragDropFlags_SourceAllowNullID)) {
                        FSEDragPayload payload;
                        payload.QuestIndex = i;
                        payload.ScriptType = 2; // Extra script
                        strncpy_s(payload.ExtraScriptName, script.c_str(), sizeof(payload.ExtraScriptName) - 1);
                        ImGui::SetDragDropPayload("FSE_SCRIPT_PAYLOAD", &payload, sizeof(FSEDragPayload));
                        ImGui::Text("Stage FSE Script: %s.lua", script.c_str());
                        ImGui::EndDragDropSource();
                    }

                    if (isExtraMarked) ImGui::PopStyleColor();

                    if (ImGui::BeginPopupContextItem()) {
                        if (ImGui::MenuItem(isExtraMarked ? "Unmark for Packaging" : "Mark for Packaging (Tracker)")) {
                            StagedModPackageEntry staged;
                            staged.Category = EModAssetCategory::FSEScript;
                            staged.EntryName = extraFileName;
                            staged.TypeName = "FSE Extra Script";
                            staged.BankName = "FSE";
                            staged.SubBankName = quest.GetFolder();
                            staged.SourceFullPath = (fs::path(g_FSEWorkspace.FSERoot) / quest.GetFolder() / extraFileName).string();
                            ModPackageTracker::ToggleMark(staged);
                        }
                        ImGui::Separator();
                        if (ImGui::MenuItem("Duplicate Script")) {
                            DuplicateFSEScript(i, script);
                            ImGui::EndPopup();
                            ImGui::PopID();
                            ImGui::TreePop();
                            ImGui::EndChild();
                            return;
                        }
                        if (ImGui::MenuItem("Delete Script")) {
                            g_FSEWorkspace.ActiveItemType = EFSEItemType::ExtraScript;
                            g_FSEWorkspace.ActiveQuestIdx = i;
                            g_FSEWorkspace.ActiveExtraScriptName = script;
                            showDeleteConfirm = true;
                        }
                        ImGui::EndPopup();
                    }
                    ImGui::PopID();
                }

                if (!hasFilter && !g_FSEWorkspace.ShowMarkedOnly) {
                    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.4f, 0.8f, 0.4f, 1.0f));
                    if (ImGui::Selectable("+ Create Script")) {
                        targetQuestIdx = i;
                        memset(inputName, 0, sizeof(inputName));
                        showCreateScript = true;
                    }
                    ImGui::PopStyleColor();
                }

                // Entities Tree
                bool hasAnyMarkedEntity = false;
                if (g_FSEWorkspace.ShowMarkedOnly) {
                    for (const auto& ent : quest.Entities) {
                        if (ModPackageTracker::IsMarked("FSE", ent.Name + ".lua")) {
                            hasAnyMarkedEntity = true;
                            break;
                        }
                    }
                }
                bool showEntitiesNode = (!g_FSEWorkspace.ShowMarkedOnly || hasAnyMarkedEntity) && (!hasFilter || questMatches || hasMatchingEntity);
                if (showEntitiesNode) {
                    if (hasFilter) {
                        ImGui::SetNextItemOpen(true, ImGuiCond_Always);
                    }
                    else if (s_FSEForceOpenEntities && g_FSEWorkspace.ActiveQuestIdx == i) {
                        ImGui::SetNextItemOpen(true);
                    }
                    if (ImGui::TreeNodeEx("Entities", 0)) {
                        for (int j = 0; j < (int)quest.Entities.size(); j++) {
                            auto& ent = quest.Entities[j];
                            std::string entFileName = ent.Name + ".lua";
                            bool isEntMarked = ModPackageTracker::IsMarked("FSE", entFileName);
                            if (g_FSEWorkspace.ShowMarkedOnly && !isEntMarked) continue;

                            if (hasFilter && !questMatches) {
                                std::string eLo = ent.Name + " " + ent.File;
                                std::transform(eLo.begin(), eLo.end(), eLo.begin(), ::tolower);
                                if (eLo.find(filterLower) == std::string::npos) continue;
                            }

                            ImGui::PushID(j);
                            if (DrawMinusButton()) {
                                g_FSEWorkspace.ActiveItemType = EFSEItemType::Entity;
                                g_FSEWorkspace.ActiveQuestIdx = i;
                                g_FSEWorkspace.ActiveEntityIdx = j;
                                showDeleteConfirm = true;
                            }
                            ImGui::SameLine();

                            std::string entLabel = ent.Name + ".lua";
                            if (isEntMarked) entLabel += " [M]";

                            if (isEntMarked) ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.0f, 1.0f, 1.0f, 1.0f));

                            bool isEntSelected = (g_FSEWorkspace.ActiveItemType == EFSEItemType::Entity && g_FSEWorkspace.ActiveQuestIdx == i && g_FSEWorkspace.ActiveEntityIdx == j);
                            if (ImGui::Selectable(entLabel.c_str(), isEntSelected)) {
                                LoadFSEScriptContent(ent.File, EFSEItemType::Entity, i, j);
                            }
                            if (isEntSelected && s_FSEScrollToSelected) {
                                ImGui::SetScrollHereY(0.5f);
                                s_FSEScrollToSelected = false;
                            }
                            if (ImGui::BeginDragDropSource(ImGuiDragDropFlags_SourceAllowNullID)) {
                                FSEDragPayload payload;
                                payload.QuestIndex = i;
                                payload.EntityIndex = j;
                                payload.ScriptType = 3; // Entity script
                                ImGui::SetDragDropPayload("FSE_SCRIPT_PAYLOAD", &payload, sizeof(FSEDragPayload));
                                ImGui::Text("Stage FSE Entity: %s.lua", ent.Name.c_str());
                                ImGui::EndDragDropSource();
                            }

                            if (isEntMarked) ImGui::PopStyleColor();

                            if (ImGui::BeginPopupContextItem()) {
                                if (ImGui::MenuItem(isEntMarked ? "Unmark for Packaging" : "Mark for Packaging (Tracker)")) {
                                    StagedModPackageEntry staged;
                                    staged.Category = EModAssetCategory::FSEScript;
                                    staged.EntryID = (uint32_t)ent.ID;
                                    staged.EntryName = entFileName;
                                    staged.TypeName = "FSE Entity Script";
                                    staged.BankName = "FSE";
                                    staged.SubBankName = quest.Name + "\\Entities";
                                    staged.SourceFullPath = (fs::path(g_FSEWorkspace.FSERoot) / (ent.File + ".lua")).string();
                                    ModPackageTracker::ToggleMark(staged);
                                }
                                ImGui::Separator();
                                if (ImGui::MenuItem("Duplicate Entity")) {
                                    DuplicateFSEEntity(i, j);
                                    ImGui::EndPopup();
                                    ImGui::PopID();
                                    ImGui::TreePop(); // entities
                                    ImGui::TreePop(); // quest
                                    ImGui::EndChild();
                                    return;
                                }
                                if (ImGui::MenuItem("Delete Entity")) {
                                    g_FSEWorkspace.ActiveItemType = EFSEItemType::Entity;
                                    g_FSEWorkspace.ActiveQuestIdx = i;
                                    g_FSEWorkspace.ActiveEntityIdx = j;
                                    showDeleteConfirm = true;
                                }
                                ImGui::EndPopup();
                            }
                            ImGui::PopID();
                        }

                        if (!hasFilter) {
                            ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.4f, 0.8f, 0.4f, 1.0f));
                            if (ImGui::Selectable("+ Create Entity")) {
                                targetQuestIdx = i;
                                memset(inputName, 0, sizeof(inputName));
                                showCreateEntity = true;
                            }
                            ImGui::PopStyleColor();
                        }
                        ImGui::TreePop();
                    }
                }

                ImGui::TreePop();
            }
            ImGui::PopID();
        }
        s_FSEForceOpenQuestIdx = -1;
        s_FSEForceOpenEntities = false;
        s_FSEScrollToSelected = false;

        ImGui::EndChild();

        ImGui::SameLine();
        ImGui::InvisibleButton("vsplitterFSE", ImVec2(4.0f, -1.0f));
        if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
        if (ImGui::IsItemActive()) g_SidebarWidth += ImGui::GetIO().MouseDelta.x;
        ImGui::SameLine();
    }

    ImGui::BeginChild("FSERightPane", ImVec2(0, 0), true);

    if (!g_FSEWorkspace.ActiveFilePath.empty()) {
        ImGui::TextDisabled("Editing: %s", g_FSEWorkspace.ActiveFilePath.c_str());

        float btnSize = 20.0f;
        float marginRight = 10.0f;
        bool saveVisible = g_FSEWorkspace.IsDirty();
        float spacing = ImGui::GetStyle().ItemSpacing.x;
        float totalWidth = btnSize + (saveVisible ? btnSize + spacing : 0.0f);
        float availWidth = ImGui::GetContentRegionAvail().x;
        float cursorX = ImGui::GetCursorPosX();
        float targetX = availWidth - marginRight - totalWidth;
        if (targetX > cursorX) {
            ImGui::SameLine(targetX - cursorX);
        }
        else {
            ImGui::SameLine();
        }

        if (saveVisible) {
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.95f, 0.82f, 0.45f, 0.3f));
            ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.95f, 0.82f, 0.45f, 0.5f));
            ImVec4 saveTint = ImVec4(0.95f, 0.82f, 0.45f, 1.0f);
            if (ImGui::ImageButton("##SaveFSEBtn", g_SaveTexture, ImVec2(btnSize, btnSize), ImVec2(0, 0), ImVec2(1, 1), ImVec4(0, 0, 0, 0), saveTint)) {
                SaveActiveFSEScript();
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Save changes to this script");
            ImGui::PopStyleColor(3);
            ImGui::SameLine();
        }

        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(1.0f, 0.2f, 0.2f, 0.3f));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(1.0f, 0.2f, 0.2f, 0.5f));
        ImVec4 deleteTint = ImVec4(1.0f, 0.2f, 0.2f, 1.0f);
        if (ImGui::ImageButton("##DeleteFSEBtn", g_DeleteTexture, ImVec2(btnSize, btnSize), ImVec2(0, 0), ImVec2(1, 1), ImVec4(0, 0, 0, 0), deleteTint)) {
            showDeleteConfirm = true;
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip(g_FSEWorkspace.ActiveItemType == EFSEItemType::QuestMain ? "Delete entire quest" : "Delete this script");
        }
        ImGui::PopStyleColor(3);

        ImGui::Separator();

        ImGuiIO& io = ImGui::GetIO();
        if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) || g_FSEWorkspace.IsSearchOpen) {
            if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_F)) {
                g_FSEWorkspace.IsSearchOpen = !g_FSEWorkspace.IsSearchOpen;
                if (g_FSEWorkspace.IsSearchOpen) ImGui::SetKeyboardFocusHere(0);
            }
        }
        if (g_FSEWorkspace.IsSearchOpen) {
            ImGui::SetNextItemWidth(200);
            static bool needsRefocus = false;
            if (needsRefocus) { ImGui::SetKeyboardFocusHere(0); needsRefocus = false; }
            if (ImGui::InputText("Find", g_FSEWorkspace.SearchBuffer, 128, ImGuiInputTextFlags_EnterReturnsTrue)) {
                FindNextInFSEEditor(); needsRefocus = true;
            }
            ImGui::SameLine(); if (ImGui::Button("Next")) { FindNextInFSEEditor(); needsRefocus = true; }
            ImGui::SameLine(); ImGui::Checkbox("Aa", &g_FSEWorkspace.SearchCaseSensitive);
            ImGui::SameLine(); if (ImGui::Button("X")) g_FSEWorkspace.IsSearchOpen = false;
            ImGui::Separator();
        }

        if (io.KeyCtrl && io.MouseWheel != 0.0f && ImGui::IsWindowHovered(ImGuiHoveredFlags_RootAndChildWindows)) {
            float step = (io.MouseWheel > 0) ? 0.2f : -0.2f;
            g_FSEWorkspace.EditorFontScale = std::clamp(g_FSEWorkspace.EditorFontScale + step, 0.5f, 3.0f);
        }

        extern ImFont* g_CodeFont;
        ImFont* fontToUse = g_CodeFont ? g_CodeFont : ImGui::GetFont();
        float oldScale = fontToUse->Scale;
        fontToUse->Scale = g_FSEWorkspace.EditorFontScale;
        ImGui::PushFont(fontToUse);

        g_FSEWorkspace.Editor.Render("FSEEditor");

        if (g_AppConfig.EnableAutosuggest) {
            FSEAutosuggest::ProcessEditorInput(g_FSEWorkspace.Editor);

            if (FSEAutosuggest::IsSuggestPopupOpen) {

                if (ImGui::IsKeyPressed(ImGuiKey_Escape)) {
                    FSEAutosuggest::IsSuggestPopupOpen = false;
                    FSEAutosuggest::DismissedLine = g_FSEWorkspace.Editor.GetCursorPosition().mLine;
                }

                if (FSEAutosuggest::IsSuggestPopupOpen) {
                    ImVec2 cPos = g_FSEWorkspace.Editor.GetCursorScreenPos();

                    float lineHeight = ImGui::GetTextLineHeight();
                    float wordWidth = ImGui::CalcTextSize(FSEAutosuggest::CurrentFilter.c_str()).x;

                    ImGui::SetNextWindowPos(ImVec2(cPos.x - wordWidth, cPos.y + lineHeight + 2.0f));

                    ImGuiWindowFlags flags = ImGuiWindowFlags_Tooltip | ImGuiWindowFlags_NoTitleBar |
                        ImGuiWindowFlags_NoMove | ImGuiWindowFlags_AlwaysAutoResize |
                        ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing;

                    if (ImGui::Begin("AutosuggestPopup", nullptr, flags)) {
                        for (int i = 0; i < (int)FSEAutosuggest::FilteredSuggestions.size(); i++) {
                            std::string label = FSEAutosuggest::FilteredSuggestions[i];
                            std::string helper = FSEAutosuggest::FilteredSignatures[i];

                            if (ImGui::Selectable(helper.c_str(), false)) {
                                std::string toInsert = label.substr(FSEAutosuggest::CurrentFilter.length());
                                if (helper.find('(') != std::string::npos) toInsert += "()";

                                g_FSEWorkspace.Editor.InsertText(toInsert);

                                if (helper.find("()") == std::string::npos && helper.find('(') != std::string::npos) {
                                    auto newCursor = g_FSEWorkspace.Editor.GetCursorPosition();
                                    newCursor.mColumn -= 1;
                                    g_FSEWorkspace.Editor.SetCursorPosition(newCursor);
                                }
                                FSEAutosuggest::IsSuggestPopupOpen = false;
                            }
                        }
                    }
                    ImGui::End();
                }
            }
        }

        ImGui::PopFont();
        fontToUse->Scale = oldScale;

        if (ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows) && ImGui::GetIO().KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_S)) {
            SaveActiveFSEScript();
        }
    }
    else {
        ImGui::TextDisabled("Select a script from the tree to edit.");
    }
    ImGui::EndChild();

    if (showCreateQuest) ImGui::OpenPopup("Create New Quest");
    if (ImGui::BeginPopupModal("Create New Quest", NULL, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::InputText("Quest Name", inputName, 128);
        ImGui::Separator();
        if (ImGui::Button("Create", ImVec2(100, 0))) {
            if (strlen(inputName) > 0) CreateFSEQuest(inputName);
            showCreateQuest = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(100, 0))) { showCreateQuest = false; ImGui::CloseCurrentPopup(); }
        ImGui::EndPopup();
    }

    if (showCreateEntity) ImGui::OpenPopup("Create New Entity");
    if (ImGui::BeginPopupModal("Create New Entity", NULL, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::Text("Quest: %s", g_FSEWorkspace.Quests[targetQuestIdx].Name.c_str());
        ImGui::InputText("Entity Name", inputName, 128);
        ImGui::Separator();
        if (ImGui::Button("Create", ImVec2(100, 0))) {
            if (strlen(inputName) > 0) CreateFSEEntity(targetQuestIdx, inputName);
            showCreateEntity = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(100, 0))) { showCreateEntity = false; ImGui::CloseCurrentPopup(); }
        ImGui::EndPopup();
    }

    if (showCreateScript) ImGui::OpenPopup("Create New Script");
    if (ImGui::BeginPopupModal("Create New Script", NULL, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::Text("Quest: %s", g_FSEWorkspace.Quests[targetQuestIdx].Name.c_str());
        ImGui::InputText("Script Name", inputName, 128);
        ImGui::Separator();
        if (ImGui::Button("Create", ImVec2(100, 0))) {
            if (strlen(inputName) > 0) CreateFSEScript(targetQuestIdx, inputName);
            showCreateScript = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(100, 0))) { showCreateScript = false; ImGui::CloseCurrentPopup(); }
        ImGui::EndPopup();
    }

    if (showDeleteConfirm) ImGui::OpenPopup("Confirm Delete");
    if (ImGui::BeginPopupModal("Confirm Delete", NULL, ImGuiWindowFlags_AlwaysAutoResize)) {
        if (g_FSEWorkspace.ActiveItemType == EFSEItemType::QuestMain) {
            ImGui::TextColored(ImVec4(1.0f, 0.2f, 0.2f, 1.0f), "WARNING: This will delete the ENTIRE quest folder");
            ImGui::TextColored(ImVec4(1.0f, 0.2f, 0.2f, 1.0f), "and all of its child scripts. This cannot be undone.");
        }
        else {
            ImGui::Text("Are you sure you want to delete this script?");
            ImGui::TextColored(ImVec4(1.0f, 0.2f, 0.2f, 1.0f), "This file will be permanently removed.");
        }
        ImGui::Separator();

        if (ImGui::Button("Yes, Delete", ImVec2(120, 0))) {
            DeleteActiveFSEItem();
            showDeleteConfirm = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(120, 0))) { showDeleteConfirm = false; ImGui::CloseCurrentPopup(); }
        ImGui::EndPopup();
    }
}