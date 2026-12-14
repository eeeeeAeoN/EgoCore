#pragma once
#include "imgui.h"
#include "TextBackend.h" 
#include "FileDialogs.h"
#include "LipSyncCompiler.h"
#include "AudioExplorer.h"
#include <functional> 
#include <algorithm>

bool LoadDialogueBankInBackground(bool forceRefresh = false);

static bool g_ShowAddGroupItemPopup = false;
static char g_GroupSearchBuf[128] = "";
static bool g_ShowLipSyncAnalysisPopup = false;
static std::string g_PendingWavPath = "";
static std::string g_PendingSpeechBank = "";
static std::string g_PendingIdentifier = "";
static int32_t g_PendingExistingSoundID = -1;
static bool g_ShowReplaceWavConfirmPopup = false;
static std::string g_PendingReplaceWavPath = "";
static std::string g_PendingReplaceSpeechBank = "";
static int g_PendingReplaceAudioIndex = -1;
static bool g_ShowDeleteLinkedMediaPopup = false;
static std::string g_PendingDeleteSpeechBank = "";
static std::string g_PendingDeleteIdentifier = "";
static std::string g_LinkedMediaErrorMsg = "";
static bool g_LinkedMediaLoopEnabled = false;

struct GroupItemPreview {
    std::string Speaker;
    std::string ContentShort;
    bool Loaded = false;
};
static std::map<uint32_t, GroupItemPreview> g_GroupPreviewCache;

inline void ResetTextPropertiesCache() {
    g_GroupPreviewCache.clear();
}

void DeleteLinkedMedia(const std::string& speechBankName, const std::string& identifier, bool forceDeleteVanilla = false);

inline void RecompileLinkedMediaCascade(LoadedBank* bank) {
    if (!bank) return;

    int savedSubBank = bank->ActiveSubBankIndex;
    uint32_t savedEntryID = 0;
    bool hasSelectedEntry = (bank->SelectedEntryIndex >= 0 && bank->SelectedEntryIndex < (int)bank->Entries.size());
    if (hasSelectedEntry) {
        savedEntryID = bank->Entries[bank->SelectedEntryIndex].ID;
    }

    SaveEntryChanges(bank);
    SaveBigBank(bank);

    if (savedSubBank >= 0 && savedSubBank < (int)bank->SubBanks.size() && savedSubBank != bank->ActiveSubBankIndex) {
        LoadSubBankEntries(bank, savedSubBank);
    }
    if (hasSelectedEntry) {
        for (int i = 0; i < (int)bank->Entries.size(); ++i) {
            if (bank->Entries[i].ID == savedEntryID) {
                SelectEntry(bank, i);
                break;
            }
        }
    }

    g_LinkedMediaCacheDirty = true;
}

inline bool TextInputField(const char* label, std::string& str, float width = 0.0f) {
    static char buffer[1024];
    strncpy_s(buffer, sizeof(buffer), str.c_str(), _TRUNCATE);

    if (width != 0.0f) ImGui::SetNextItemWidth(width);

    bool changed = ImGui::InputText(label, buffer, sizeof(buffer));

    if (changed) {
        str = buffer;
    }
    return changed;
}

inline GroupItemPreview GetItemPreview(LoadedBank* bank, uint32_t id) {
    if (g_GroupPreviewCache.count(id) && g_GroupPreviewCache[id].Loaded) {
        return g_GroupPreviewCache[id];
    }

    GroupItemPreview preview;
    preview.Loaded = true;

    int idx = -1;
    for (int i = 0; i < (int)bank->Entries.size(); i++) {
        if (bank->Entries[i].ID == id) {
            idx = i;
            break;
        }
    }

    if (idx != -1) {
        const auto& entry = bank->Entries[idx];
        std::vector<uint8_t> data(entry.Size);

        bank->Stream->clear();
        bank->Stream->seekg(entry.Offset, std::ios::beg);
        bank->Stream->read((char*)data.data(), entry.Size);

        if (data.size() > 4) {
            CTextParser tempParser;
            if (tempParser.Parse(data, entry.Type)) {
                preview.Speaker = tempParser.TextData.Speaker;
                preview.ContentShort = WStringToString(tempParser.TextData.Content);
                if (preview.ContentShort.length() > 100) {
                    preview.ContentShort = preview.ContentShort.substr(0, 97) + "...";
                }
            }
        }
    }

    g_GroupPreviewCache[id] = preview;
    return preview;
}

enum class TagMode { Custom, Attitude, Animation, Camera };

inline void RenderTagEditor(CTextTag& tag) {
    TagMode mode = TagMode::Custom;
    if (tag.Name.rfind("ANIM:", 0) == 0) mode = TagMode::Animation;
    else if (tag.Name.rfind("CAM:", 0) == 0) mode = TagMode::Camera;
    else if (tag.Name.rfind("CONVERSATION_ATTITUDE_", 0) == 0) mode = TagMode::Attitude;

    if (mode == TagMode::Animation) {
        std::string animName = tag.Name.substr(5);
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(kAudioAccent, "ANIM:");
        ImGui::SameLine();
        if (TextInputField("##anim", animName)) {
            tag.Name = "ANIM:" + animName;
            g_IsTextDirty = true;
        }
    }
    else if (mode == TagMode::Attitude) {
        static std::vector<std::string> attitudes;
        if (attitudes.empty()) attitudes = GetEnumMembers("EConversationAttitude");

        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(kAudioAccent, "MOOD:");
        ImGui::SameLine();

        if (ImGui::BeginCombo("##att", tag.Name.c_str(), (ImGuiComboFlags)0)) {
            for (const auto& a : attitudes) {
                bool isSel = (tag.Name == a);
                if (ImGui::Selectable(a.c_str(), isSel, (ImGuiSelectableFlags)0)) {
                    tag.Name = a;
                    g_IsTextDirty = true;
                }
                if (isSel) ImGui::SetItemDefaultFocus();
            }
            ImGui::EndCombo();
        }
    }
    else if (mode == TagMode::Camera) {
        std::string s = tag.Name.substr(4);
        std::string posP = "SPEAKER", pos = "IN_FRONT_OF_FACE";
        std::string focP = "SPEAKER", foc = "FOCUS_FACE";
        std::string zoom = "NO_ZOOM";

        size_t p1 = s.find('('), p2 = s.find(')');
        if (p1 != std::string::npos && p2 != std::string::npos) {
            std::string g1 = s.substr(p1 + 1, p2 - p1 - 1); size_t c = g1.find(',');
            if (c != std::string::npos) { posP = g1.substr(0, c); pos = g1.substr(c + 1); }
            size_t p3 = s.find('(', p2), p4 = s.find(')', p2 + 1);
            if (p3 != std::string::npos && p4 != std::string::npos) {
                std::string g2 = s.substr(p3 + 1, p4 - p3 - 1); size_t c2 = g2.find(',');
                if (c2 != std::string::npos) { focP = g2.substr(0, c2); foc = g2.substr(c2 + 1); }
                size_t p5 = s.find('(', p4), p6 = s.find(')', p4 + 1);
                if (p5 != std::string::npos && p6 != std::string::npos) zoom = s.substr(p5 + 1, p6 - p5 - 1);
            }
        }

        static std::vector<std::string> protags, camPos, camFoc, camZoom;
        if (protags.empty()) protags = GetEnumMembers("EConversationProtagonist");
        if (camPos.empty()) camPos = GetEnumMembers("EConversationCameraPosition");
        if (camFoc.empty()) camFoc = GetEnumMembers("EConversationCameraFocus");
        if (camZoom.empty()) camZoom = GetEnumMembers("EConversationCameraZoomType");

        bool changed = false;
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(kAudioAccent, "Pos:"); ImGui::SameLine(); ImGui::SetNextItemWidth(100);
        if (ImGui::BeginCombo("##pp", posP.c_str(), (ImGuiComboFlags)0)) { for (auto& x : protags) if (ImGui::Selectable(x.c_str(), false, (ImGuiSelectableFlags)0)) { posP = x; changed = true; } ImGui::EndCombo(); }
        ImGui::SameLine(); ImGui::SetNextItemWidth(150);
        if (ImGui::BeginCombo("##p", pos.c_str(), (ImGuiComboFlags)0)) { for (auto& x : camPos) if (ImGui::Selectable(x.c_str(), false, (ImGuiSelectableFlags)0)) { pos = x; changed = true; } ImGui::EndCombo(); }

        ImGui::TextColored(kAudioAccent, "Look:"); ImGui::SameLine(); ImGui::SetNextItemWidth(100);
        if (ImGui::BeginCombo("##fp", focP.c_str(), (ImGuiComboFlags)0)) { for (auto& x : protags) if (ImGui::Selectable(x.c_str(), false, (ImGuiSelectableFlags)0)) { focP = x; changed = true; } ImGui::EndCombo(); }
        ImGui::SameLine(); ImGui::SetNextItemWidth(150);
        if (ImGui::BeginCombo("##f", foc.c_str(), (ImGuiComboFlags)0)) { for (auto& x : camFoc) if (ImGui::Selectable(x.c_str(), false, (ImGuiSelectableFlags)0)) { foc = x; changed = true; } ImGui::EndCombo(); }

        ImGui::TextColored(kAudioAccent, "Zoom:"); ImGui::SameLine(); ImGui::SetNextItemWidth(150);
        if (ImGui::BeginCombo("##z", zoom.c_str(), (ImGuiComboFlags)0)) { for (auto& x : camZoom) if (ImGui::Selectable(x.c_str(), false, (ImGuiSelectableFlags)0)) { zoom = x; changed = true; } ImGui::EndCombo(); }

        if (changed) { tag.Name = "CAM:(" + posP + "," + pos + ")(" + focP + "," + foc + ")(" + zoom + ")"; g_IsTextDirty = true; }
    }
    else {
        if (TextInputField("##raw", tag.Name)) g_IsTextDirty = true;
    }
}

inline std::string WordWrapContent(const std::string& textIn, float wrapWidth) {
    std::string text = textIn;
    for (char& c : text) if (c == '\n') c = ' ';

    if (wrapWidth <= 1.0f) return text;
    ImFont* font = ImGui::GetFont();
    float fontSize = ImGui::GetFontSize();

    size_t n = text.size();
    size_t segStart = 0;
    float lineWidth = 0.0f;
    size_t lastSpace = std::string::npos;
    size_t pos = 0;

    while (pos < n) {
        unsigned char c = (unsigned char)text[pos];
        size_t charLen = 1;
        if ((c & 0x80) != 0) {
            if ((c & 0xE0) == 0xC0) charLen = 2;
            else if ((c & 0xF0) == 0xE0) charLen = 3;
            else if ((c & 0xF8) == 0xF0) charLen = 4;
        }
        charLen = (std::min)(charLen, n - pos);

        float charWidth = font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, text.c_str() + pos, text.c_str() + pos + charLen).x;

        if (lineWidth + charWidth > wrapWidth && pos > segStart) {
            if (lastSpace != std::string::npos) {
                text[lastSpace] = '\n';
                pos = lastSpace + 1;
                segStart = pos;
            }
            else {
                text.insert(pos, 1, '\n');
                n += 1;
                segStart = pos + 1;
                pos = segStart;
            }
            lineWidth = 0.0f;
            lastSpace = std::string::npos;
            continue;
        }

        if (c == ' ') lastSpace = pos;
        lineWidth += charWidth;
        pos += charLen;
    }

    return text;
}

inline std::string StripWrapNewlines(const std::string& text) {
    std::string result = text;
    for (char& c : result) if (c == '\n') c = ' ';
    return result;
}

struct ContentWrapCallbackData { float Width; };


inline int ContentWrapInputCallback(ImGuiInputTextCallbackData* data) {
    if (data->EventFlag != ImGuiInputTextFlags_CallbackEdit) return 0;
    ContentWrapCallbackData* wrapData = (ContentWrapCallbackData*)data->UserData;

    int cursorPos = data->CursorPos;

    std::string logical(data->Buf, data->BufTextLen);
    for (char& c : logical) if (c == '\n') c = ' ';

    std::string wrapped = WordWrapContent(logical, wrapData->Width);
    if ((int)wrapped.size() > data->BufSize - 1) wrapped.resize(data->BufSize - 1);

    data->DeleteChars(0, data->BufTextLen);
    data->InsertChars(0, wrapped.c_str());
    data->CursorPos = (std::max)(0, (std::min)(cursorPos, data->BufTextLen));
    data->SelectionStart = data->SelectionEnd = data->CursorPos;
    return 0;
}

inline void DrawTextProperties(LoadedBank* bank, std::function<void()> onSave, std::function<void(std::string, uint32_t, std::string)> onJump) {
    if (!g_TextParser.IsParsed) {
        ImGui::TextColored(ImVec4(1, 0, 0, 1), "Failed to parse text entry.");
        return;
    }

    if (bank != g_LastBankPtr || (bank && bank->SelectedEntryIndex != g_LastEntryID)) {
        g_IsTextDirty = false;
        g_LinkedMediaCacheDirty = true;
        g_LinkedMediaErrorMsg.clear();
        g_LastBankPtr = bank;
        if (bank) g_LastEntryID = bank->SelectedEntryIndex;
        for (auto& [k, p] : g_BackgroundAudioBanks) p->Player.Reset();
        if (g_TextParser.IsParsed) g_OriginalIdentifier = g_TextParser.TextData.Identifier;
    }

    if (ImGui::GetIO().KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_S)) { if (onSave) onSave(); }

    if (g_TextParser.IsGroup) {
        int itemToRemove = -1;
        int jumpToID = -1;

        for (int i = 0; i < g_TextParser.GroupData.Items.size(); i++) {
            auto& item = g_TextParser.GroupData.Items[i];
            if (item.CachedName.empty() && bank) item.CachedName = PeekEntryName(bank, item.ID);
            GroupItemPreview preview = GetItemPreview(bank, item.ID);

            ImGui::PushID(i);
            ImGui::BeginChild(("Item_" + std::to_string(i)).c_str(), ImVec2(0, 75), true);

            ImGui::AlignTextToFramePadding();
            ImGui::TextDisabled("%d", item.ID);
            ImGui::SameLine(); ImGui::Text("|"); ImGui::SameLine();
            ImGui::Text("%s", item.CachedName.c_str());

            float avail = ImGui::GetContentRegionAvail().x;
            ImGui::SameLine(avail - 70);

            if (ImGui::Button("Jump")) jumpToID = item.ID;
            ImGui::SameLine();
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.8f, 0.2f, 0.2f, 1.0f));
            if (ImGui::Button("X", ImVec2(25, 0))) itemToRemove = i;
            ImGui::PopStyleColor();

            if (!preview.Speaker.empty()) {
                ImGui::Text("%s:", preview.Speaker.c_str());
                ImGui::SameLine();
            }
            ImGui::TextDisabled("\"%s\"", preview.ContentShort.c_str());

            ImGui::EndChild();
            ImGui::Spacing();
            ImGui::PopID();
        }

        if (ImGui::Button("+ Add Entry", ImVec2(-FLT_MIN, 30))) {
            g_ShowAddGroupItemPopup = true;
            g_GroupSearchBuf[0] = '\0';
            ImGui::OpenPopup("Add Group Item");
        }

        if (ImGui::BeginPopupModal("Add Group Item", &g_ShowAddGroupItemPopup, ImGuiWindowFlags_AlwaysAutoResize)) {
            ImGui::Text("Search for an entry to add:");
            ImGui::InputText("##search", g_GroupSearchBuf, 128);
            ImGui::Separator();
            std::string search = g_GroupSearchBuf;
            std::transform(search.begin(), search.end(), search.begin(), ::tolower);

            int suggestionsFound = 0;
            if (bank && !search.empty()) {
                if (ImGui::BeginListBox("##suggestions", ImVec2(400, 150))) {
                    for (const auto& entry : bank->Entries) {
                        if (entry.Type != 0) continue;
                        if (entry.ID == bank->Entries[bank->SelectedEntryIndex].ID) continue;

                        std::string nameLower = entry.Name;
                        std::transform(nameLower.begin(), nameLower.end(), nameLower.begin(), ::tolower);
                        std::string idStr = std::to_string(entry.ID);

                        if (nameLower.find(search) != std::string::npos || idStr.find(search) != std::string::npos) {
                            std::string label = entry.Name + " (" + std::to_string(entry.ID) + ")";
                            if (ImGui::Selectable(label.c_str(), false, (ImGuiSelectableFlags)0)) {
                                CTextGroupItem newItem;
                                newItem.ID = entry.ID;
                                newItem.CachedName = entry.Name;
                                g_TextParser.GroupData.Items.push_back(newItem);
                                g_IsTextDirty = true;
                                g_ShowAddGroupItemPopup = false;
                                ImGui::CloseCurrentPopup();
                            }
                            suggestionsFound++;
                            if (suggestionsFound >= 5) break;
                        }
                    }
                    ImGui::EndListBox();
                }
            }
            ImGui::Separator();
            if (ImGui::Button("Cancel", ImVec2(120, 0))) { g_ShowAddGroupItemPopup = false; ImGui::CloseCurrentPopup(); }
            ImGui::EndPopup();
        }

        if (itemToRemove != -1) {
            g_TextParser.GroupData.Items.erase(g_TextParser.GroupData.Items.begin() + itemToRemove);
            g_IsTextDirty = true;
        }

        if (jumpToID != -1 && bank && onJump) {
            onJump(bank->FileName, (uint32_t)jumpToID, "");
        }
    }
    else if (g_TextParser.IsNarratorList) {

        int itemToRemove = -1;

        for (int i = 0; i < g_TextParser.NarratorStrings.size(); i++) {
            std::string& str = g_TextParser.NarratorStrings[i];

            ImGui::PushID(i);
            ImGui::BeginChild(("NarrItem_" + std::to_string(i)).c_str(), ImVec2(0, 45), true);

            ImGui::AlignTextToFramePadding();
            ImGui::TextDisabled("%d", i);
            ImGui::SameLine();

            float avail = ImGui::GetContentRegionAvail().x;
            float inputWidth = avail - 60;

            if (TextInputField("##val", str, inputWidth)) g_IsTextDirty = true;

            ImGui::SameLine();
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.8f, 0.2f, 0.2f, 1.0f));
            if (ImGui::Button("X", ImVec2(25, 0))) itemToRemove = i;
            ImGui::PopStyleColor();

            ImGui::EndChild();
            ImGui::Spacing();
            ImGui::PopID();
        }

        if (ImGui::Button("+ Add Speaker", ImVec2(-FLT_MIN, 30))) {
            g_TextParser.NarratorStrings.push_back("NEW_SPEAKER");
            g_IsTextDirty = true;
        }

        if (itemToRemove != -1) {
            g_TextParser.NarratorStrings.erase(g_TextParser.NarratorStrings.begin() + itemToRemove);
            g_IsTextDirty = true;
        }
    }
    else {
        CTextEntry& e = g_TextParser.TextData;

        float rowAvail = ImGui::GetContentRegionAvail().x;
        float rowSpacing = ImGui::GetStyle().ItemSpacing.x;
        float idColWidth = (rowAvail - rowSpacing * 2.0f) * 0.5f;
        float sideColWidth = (rowAvail - rowSpacing * 2.0f) * 0.25f;
        float idFieldWidth = (std::max)(idColWidth - 24.0f, 80.0f);
        float sideFieldWidth = (std::max)(sideColWidth - 24.0f, 60.0f);

        ImGui::BeginGroup();
        ImGui::TextColored(kAudioAccent, "Identifier");
        if (TextInputField("##id", e.Identifier, idFieldWidth)) g_IsTextDirty = true;
        ImGui::EndGroup();

        ImGui::SameLine();

        ImGui::BeginGroup();
        ImGui::TextColored(kAudioAccent, "Speaker");
        if (TextInputField("##speaker", e.Speaker, sideFieldWidth)) g_IsTextDirty = true;
        ImGui::EndGroup();

        ImGui::SameLine();

        ImGui::BeginGroup();
        ImGui::TextColored(kAudioAccent, "Sound Bank");
        ImGui::SetNextItemWidth(sideFieldWidth);
        if (g_AvailableSoundBanks.empty()) {
            if (TextInputField("##soundbank", e.SpeechBank)) g_IsTextDirty = true;
        }
        else {
            const char* previewSB = e.SpeechBank.empty() ? "(None)" : e.SpeechBank.c_str();
            if (ImGui::BeginCombo("##soundbank", previewSB, (ImGuiComboFlags)0)) {
                if (ImGui::Selectable("(None)", e.SpeechBank.empty(), (ImGuiSelectableFlags)0)) {
                    e.SpeechBank.clear();
                    g_IsTextDirty = true;
                }
                for (const auto& sb : g_AvailableSoundBanks) {
                    std::string cleanName = EnforceLugExtension(sb);
                    bool isSelected = (e.SpeechBank == cleanName);
                    if (ImGui::Selectable(cleanName.c_str(), isSelected, (ImGuiSelectableFlags)0)) { e.SpeechBank = cleanName; g_IsTextDirty = true; }
                    if (isSelected) ImGui::SetItemDefaultFocus();
                }
                ImGui::EndCombo();
            }
        }
        ImGui::EndGroup();

        ImGui::Spacing(); ImGui::Separator();

        ImGui::TextColored(kAudioAccent, "Content");
        // Height raised 20% (100 -> 120) to give the text more room to breathe.
        float contentBoxWidth = ImGui::GetContentRegionAvail().x;
        float wrapWidth = contentBoxWidth - ImGui::GetStyle().FramePadding.x * 2.0f;

        static char contentBuf[8192];
        static std::wstring s_LastWrappedContent;
        static float s_LastWrapWidth = -1.0f;

        if (e.Content != s_LastWrappedContent || fabsf(wrapWidth - s_LastWrapWidth) > 1.0f) {
            std::string utf8Content = WStringToString(e.Content);
            std::string wrapped = WordWrapContent(utf8Content, wrapWidth);
            strncpy_s(contentBuf, sizeof(contentBuf), wrapped.c_str(), _TRUNCATE);
            s_LastWrappedContent = e.Content;
            s_LastWrapWidth = wrapWidth;
        }

        static ContentWrapCallbackData contentWrapData;
        contentWrapData.Width = wrapWidth;
        if (ImGui::InputTextMultiline("##content", contentBuf, sizeof(contentBuf), ImVec2(contentBoxWidth, 120),
            ImGuiInputTextFlags_CallbackEdit, ContentWrapInputCallback, &contentWrapData)) {
            e.Content = StringToWString(StripWrapNewlines(std::string(contentBuf)));
            g_IsTextDirty = true;
            s_LastWrappedContent = e.Content;
        }

        ImGui::Spacing();

        {
            ImGui::SetNextItemAllowOverlap();
            bool openTagsHeader = ImGui::CollapsingHeader("Tags / Modifiers");
            ImGui::SameLine(ImGui::GetWindowContentRegionMax().x - 24);

            static bool showTagPopup = false;
            if (ImGui::Button("+##AddTag", ImVec2(20, 0))) { showTagPopup = true; ImGui::OpenPopup("New Tag Type"); }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Add Tag");

            if (openTagsHeader) {
                if (e.Tags.empty()) {
                    ImGui::TextDisabled("No tags yet. Use the + on the header above to add one.");
                }
                else if (ImGui::BeginTable("TagsTable", 2, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_Resizable)) {
                    ImGui::TableSetupColumn("Tag Data", ImGuiTableColumnFlags_WidthStretch);
                    ImGui::TableSetupColumn("Action", ImGuiTableColumnFlags_WidthFixed, 50);

                    int tagToDelete = -1;
                    for (int i = 0; i < e.Tags.size(); i++) {
                        ImGui::PushID(i);
                        ImGui::TableNextRow();
                        ImGui::TableSetColumnIndex(0); RenderTagEditor(e.Tags[i]);
                        ImGui::TableSetColumnIndex(1);
                        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.75f, 0.15f, 0.15f, 0.85f));
                        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.9f, 0.2f, 0.2f, 1.0f));
                        ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(1.0f, 0.25f, 0.25f, 1.0f));
                        if (ImGui::Button("X")) tagToDelete = i;
                        ImGui::PopStyleColor(3);
                        ImGui::PopID();
                    }
                    ImGui::EndTable();
                    if (tagToDelete != -1) { e.Tags.erase(e.Tags.begin() + tagToDelete); g_IsTextDirty = true; }
                }
            }

            if (ImGui::BeginPopupModal("New Tag Type", &showTagPopup, ImGuiWindowFlags_AlwaysAutoResize)) {
                auto AddT = [&](std::string n) {
                    CTextTag t; t.Position = 0; t.Name = n; e.Tags.push_back(t);
                    g_IsTextDirty = true; showTagPopup = false; ImGui::CloseCurrentPopup();
                    };
                if (ImGui::Button("Attitude / Mood", ImVec2(200, 0))) AddT("CONVERSATION_ATTITUDE_NEUTRAL");
                if (ImGui::Button("Animation (ANIM)", ImVec2(200, 0))) AddT("ANIM:SCRIPT_IDLE");
                if (ImGui::Button("Camera (Detailed)", ImVec2(200, 0))) AddT("CAM:(SPEAKER,IN_FRONT_OF_FACE)(SPEAKER,FOCUS_FACE)(NO_ZOOM)");
                if (ImGui::Button("Custom / Manual", ImVec2(200, 0))) AddT("NEW_TAG");
                ImGui::Separator();
                if (ImGui::Button("Cancel", ImVec2(200, 0))) { showTagPopup = false; ImGui::CloseCurrentPopup(); }
                ImGui::EndPopup();
            }
        }

        ImGui::Spacing();

        {
            static std::string s_CachedSpeechBank;
            static std::string s_CachedIdentifier;
            static bool s_CachedCanLinkMedia = false;
            static int32_t s_CachedSoundID = -1;
            static int s_CachedAudioIndex = -1;
            static bool s_CachedAudioFound = false;

            std::string entryTocName = (bank && bank->SelectedEntryIndex >= 0 && bank->SelectedEntryIndex < (int)bank->Entries.size())
                ? bank->Entries[bank->SelectedEntryIndex].Name
                : "";
            std::string effectiveIdentifier = !e.Identifier.empty() ? e.Identifier : entryTocName;

            if (g_LinkedMediaCacheDirty || s_CachedSpeechBank != e.SpeechBank || s_CachedIdentifier != effectiveIdentifier) {
                s_CachedSpeechBank = e.SpeechBank;
                s_CachedIdentifier = effectiveIdentifier;
                s_CachedCanLinkMedia = !e.SpeechBank.empty() && !effectiveIdentifier.empty();
                s_CachedSoundID = -1;
                g_CachedLinkedAudioBank = nullptr;
                s_CachedAudioIndex = -1;
                s_CachedAudioFound = false;

                if (s_CachedCanLinkMedia) {
                    if (g_DefWorkspace.AllEnums.empty() && !g_AppConfig.GameRootPath.empty()) {
                        LoadHeadersFromDir(g_AppConfig.GameRootPath);
                    }
                    s_CachedSoundID = ResolveAudioID(e.SpeechBank, effectiveIdentifier);
                    if (s_CachedSoundID != -1) {
                        std::string loadPath = e.SpeechBank;
                        if (loadPath.find(".lug") != std::string::npos) loadPath = loadPath.substr(0, loadPath.find(".lug")) + ".lut";
                        g_CachedLinkedAudioBank = GetOrLoadAudioBank(loadPath);
                        if (g_CachedLinkedAudioBank) {
                            for (int i = 0; i < (int)g_CachedLinkedAudioBank->Entries.size(); i++) {
                                if (g_CachedLinkedAudioBank->Entries[i].SoundID == (uint32_t)s_CachedSoundID) { s_CachedAudioIndex = i; s_CachedAudioFound = true; break; }
                            }
                        }
                    }
                }
                g_LinkedMediaCacheDirty = false;
            }

            bool canLinkMedia = s_CachedCanLinkMedia;
            int32_t soundID = s_CachedSoundID;
            std::shared_ptr<AudioBankParser> audioBank = g_CachedLinkedAudioBank;
            int audioIndex = s_CachedAudioIndex;
            bool audioFound = s_CachedAudioFound;

            ImGui::SetNextItemAllowOverlap();
            bool openLinkedMedia = ImGui::CollapsingHeader("Linked Media", ImGuiTreeNodeFlags_DefaultOpen);
            ImGui::SameLine(ImGui::GetWindowContentRegionMax().x - 24);

            if (audioFound) {
                bool isVanillaMedia = (soundID > 0 && IsVanillaDialogueSoundID(e.SpeechBank, (uint32_t)soundID));
                if (ImGui::Button("-##RemoveLinkedMedia", ImVec2(20, 0))) {
                    g_PendingDeleteSpeechBank = e.SpeechBank;
                    g_PendingDeleteIdentifier = effectiveIdentifier;
                    g_ShowDeleteLinkedMediaPopup = true;
                    ImGui::OpenPopup("Confirm Remove Linked Media?");
                }
                if (ImGui::IsItemHovered()) {
                    if (isVanillaMedia) {
                        ImGui::SetTooltip("Unlink Vanilla Media\nClears Sound Bank so this text entry plays silently (mod-safe; preserves vanilla audio/lipsync entries).");
                    }
                    else {
                        ImGui::SetTooltip("Remove Linked Media\nWarning: Recompiles text, audio, and dialogue banks immediately.");
                    }
                }
            }
            else {
                bool canCreateNow = canLinkMedia;
                ImGui::BeginDisabled(!canCreateNow);
                if (ImGui::Button("+##AddLinkedMedia", ImVec2(20, 0))) {
                    g_LinkedMediaErrorMsg.clear();
                    // Auto-populate empty Identifier from the bank entry's TOC name (common on unvoiced vanilla text entries)
                    if (e.Identifier.empty() && !entryTocName.empty()) {
                        e.Identifier = entryTocName;
                        g_IsTextDirty = true;
                    }
                    std::string loadPath = e.SpeechBank;
                    if (loadPath.find(".lug") != std::string::npos) loadPath = loadPath.substr(0, loadPath.find(".lug")) + ".lut";
                    audioBank = GetOrLoadAudioBank(loadPath);
                    if (audioBank) {
                        std::string wavPath = OpenFileDialog("WAV File\0*.wav\0All Files\0*.*\0");
                        if (!wavPath.empty()) {
                            g_PendingWavPath = wavPath;
                            g_PendingSpeechBank = e.SpeechBank;
                            g_PendingIdentifier = e.Identifier;
                            g_PendingExistingSoundID = soundID;
                            g_ShowLipSyncAnalysisPopup = true;
                            ImGui::OpenPopup("Analyze LipSync?");
                        }
                    }
                    else {
                        g_LinkedMediaErrorMsg = "Could not find or load audio bank (.lut) for " + e.SpeechBank;
                    }
                }
                ImGui::EndDisabled();
                if (ImGui::IsItemHovered()) {
                    if (!canLinkMedia) ImGui::SetTooltip("Assign an Identifier and Sound Bank first");
                    else if (soundID != -1) ImGui::SetTooltip("Attach WAV to existing Sound ID %d\nWarning: Recompiles text, audio, and dialogue banks immediately.", soundID);
                    else ImGui::SetTooltip("Create Linked Media (Import WAV)\nWarning: Recompiles text, audio, and dialogue banks immediately.");
                }
            }

            if (openLinkedMedia) {
                if (!g_LinkedMediaErrorMsg.empty()) {
                    ImGui::TextColored(ImVec4(1.0f, 0.35f, 0.35f, 1.0f), "%s", g_LinkedMediaErrorMsg.c_str());
                }
                if (!canLinkMedia) {
                    ImGui::TextDisabled("Assign a SpeechBank and Identifier to link media.");
                }
                else if (soundID == -1) {
                    ImGui::TextDisabled("No linked media yet. Use the + on the header above to import one.");
                }
                else if (!audioBank) {
                    ImGui::TextDisabled("Audio bank not found on disk (.lut missing).");
                }
                else if (!audioFound) {
                    ImGui::TextColored(ImVec4(1, 0, 0, 1), "ID %d found in Defs, but not in Audio Bank. Click + above to attach a WAV.", soundID);
                }
                else {
                    if (audioBank->ModifiedCache.count((uint32_t)soundID)) ImGui::TextColored(ImVec4(1, 0.5f, 0, 1), "[PENDING SAVE]");

                    auto& player = audioBank->Player;

                    if (player.GetTotalDuration() > 0.0f && player.GetProgress() >= 1.0f) {
                        if (g_LinkedMediaLoopEnabled) { player.Seek(0.0f); player.Play(); }
                        else player.Stop();
                    }

                    DrawAudioScrubber(player);
                    ImGui::Dummy(ImVec2(0, 6));

                    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0, 0, 0, 0));
                    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.2f, 1.0f, 0.6f, 0.25f));
                    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.2f, 1.0f, 0.6f, 0.4f));

                    BeginCenteredButtonRow(5);

                    ImTextureID playPauseTex = player.IsPlaying() ? g_PauseTexture : g_PlayTexture;
                    if (AudioIconButton("##LinkedPlayPause", playPauseTex, player.IsPlaying() ? "Pause" : "Play", player.IsPlaying() ? "Pause" : "Play")) {
                        if (player.GetTotalDuration() == 0.0f) {
                            auto riff = audioBank->GetRiffBlob(audioIndex);
                            if (!riff.empty()) player.PlayWav(riff);
                        }
                        else { if (player.IsPlaying()) player.Pause(); else player.Play(); }
                    }

                    ImGui::SameLine(0.0f, 12.0f);
                    if (AudioIconButton("##LinkedStop", g_StopTexture, "Stop", "Stop")) player.Stop();

                    ImGui::SameLine(0.0f, 12.0f);
                    if (AudioIconButton("##LinkedLoop", g_LoopTexture, g_LinkedMediaLoopEnabled ? "Loop: On" : "Loop: Off",
                        g_LinkedMediaLoopEnabled ? "Looping enabled" : "Looping disabled", g_LinkedMediaLoopEnabled)) {
                        g_LinkedMediaLoopEnabled = !g_LinkedMediaLoopEnabled;
                    }

                    ImGui::SameLine(0.0f, 12.0f);
                    if (AudioIconButton("##LinkedImport", g_ImportTexture, "Import", "Import WAV (replace)\nWarning: Recompiles text and audio banks immediately.")) {
                        std::string openPath = OpenFileDialog("WAV File\0*.wav\0All Files\0*.*\0");
                        if (!openPath.empty()) {
                            g_PendingReplaceWavPath = openPath;
                            g_PendingReplaceSpeechBank = e.SpeechBank;
                            g_PendingReplaceAudioIndex = audioIndex;
                            g_ShowReplaceWavConfirmPopup = true;
                            ImGui::OpenPopup("Confirm Replace WAV?");
                        }
                    }

                    ImGui::SameLine(0.0f, 12.0f);
                    if (AudioIconButton("##LinkedExport", g_ExportTexture, "Export", "Export WAV")) {
                        auto riff = audioBank->GetRiffBlob(audioIndex);
                        if (!riff.empty()) {
                            std::string savePath = SaveFileDialog("WAV File\0*.wav\0");
                            if (!savePath.empty()) {
                                if (savePath.find(".wav") == std::string::npos) savePath += ".wav";
                                std::ofstream out(savePath, std::ios::binary);
                                out.write((char*)riff.data(), riff.size());
                                out.close();
                            }
                        }
                    }

                    ImGui::PopStyleColor(3);
                    ImGui::Dummy(ImVec2(0, kPlayerBottomMargin));

                    if (ImGui::Button("Phonemes", ImVec2(80, 0))) { if (onJump) onJump("dialogue.big", (uint32_t)soundID, e.SpeechBank); }
                    ImGui::SameLine();
                    if (ImGui::Button("Sample", ImVec2(80, 0))) {
                        std::string lut = e.SpeechBank;
                        if (lut.find(".lug") != std::string::npos) lut = lut.substr(0, lut.find(".lug")) + ".lut";
                        else if (lut.find(".") == std::string::npos) lut += ".lut";
                        if (onJump) onJump(lut, (uint32_t)soundID, "");
                    }
                }
            }
        }
    }

    if (ImGui::BeginPopupModal("Analyze LipSync?", &g_ShowLipSyncAnalysisPopup, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::Text("Do you want to automatically generate lip-sync animation?");
        ImGui::TextDisabled("This uses spectral analysis to guess phonemes.");
        ImGui::Spacing();
        ImGui::TextColored(ImVec4(1.0f, 0.75f, 0.25f, 1.0f), "Warning: Importing a WAV will immediately recompile the text, audio, and dialogue banks.");
        ImGui::Spacing();

        auto GetAudioBank = [&](std::string bankName) {
            if (bankName.find(".lug") != std::string::npos) bankName = bankName.substr(0, bankName.find(".lug")) + ".lut";
            else if (bankName.find(".") == std::string::npos) bankName += ".lut";
            return GetOrLoadAudioBank(bankName);
            };

        auto SyncLoadedBank = [&](std::string bankName, uint32_t newID, uint32_t size, const std::string& friendlyName) {
            if (bankName.find(".lug") != std::string::npos) bankName = bankName.substr(0, bankName.find(".lug")) + ".lut";
            else if (bankName.find(".") == std::string::npos) bankName += ".lut";

            std::transform(bankName.begin(), bankName.end(), bankName.begin(), ::tolower);

            for (auto& b : g_OpenBanks) {
                if (b.Type == EBankType::Audio) {
                    std::string bName = b.FileName;
                    std::transform(bName.begin(), bName.end(), bName.begin(), ::tolower);
                    if (bName == bankName) {
                        bool exists = false;
                        for (auto& existing : b.Entries) {
                            if (existing.ID == newID) {
                                existing.Size = size;
                                if (!friendlyName.empty()) existing.FriendlyName = friendlyName;
                                exists = true;
                                break;
                            }
                        }
                        if (!exists) {
                            BankEntry be;
                            be.ID = newID;
                            be.Name = "Sound ID " + std::to_string(newID);
                            be.FriendlyName = !friendlyName.empty() ? friendlyName : be.Name;
                            be.Size = size;
                            be.Type = 999;
                            be.Offset = 0;
                            b.Entries.push_back(be);
                        }
                        UpdateFilter(b);
                        break;
                    }
                }
            }
            };

        auto ApplyLinkedMedia = [&](bool autoAnalyze) {
            if (g_DefWorkspace.AllEnums.empty() && !g_AppConfig.GameRootPath.empty()) {
                LoadHeadersFromDir(g_AppConfig.GameRootPath);
            }

            std::string hName = GetHeaderName(g_PendingSpeechBank);
            int hIdx = FindHeaderIndex(hName);
            std::string defName = "SND_" + g_PendingIdentifier;
            std::transform(defName.begin(), defName.end(), defName.begin(), ::toupper);

            auto audioBank = GetAudioBank(g_PendingSpeechBank);
            if (!audioBank) {
                g_LinkedMediaErrorMsg = "Could not load audio bank (.lut) for " + g_PendingSpeechBank;
                g_LinkedMediaCacheDirty = true;
                return;
            }

            // Refresh dialogue.big state from disk before allocating so 3-way ID check sees the live bank
            LoadDialogueBankInBackground(true);

            uint32_t targetID = (g_PendingExistingSoundID > 0)
                ? (uint32_t)g_PendingExistingSoundID
                : GetNextSyncedSoundID(g_PendingSpeechBank, audioBank);

            // Add audio entry FIRST so we never leave an orphaned Sound ID in *snds.h if WAV import fails
            if (!audioBank->AddEntry(targetID, g_PendingWavPath)) {
                g_LinkedMediaErrorMsg = "Failed to import WAV (invalid or unsupported WAV format).";
                g_LinkedMediaCacheDirty = true;
                return;
            }

            if (g_PendingExistingSoundID <= 0 && hIdx != -1) {
                InjectHeaderDefinition(hIdx, defName, targetID);
            }

            uint32_t size = 0;
            if (!audioBank->Entries.empty()) size = audioBank->Entries.back().Length;

            SyncLoadedBank(g_PendingSpeechBank, targetID, size, defName);

            if (autoAnalyze) {
                AddLipSyncEntryFromWav(g_PendingSpeechBank, targetID, g_PendingWavPath);
            }
            else {
                std::vector<int16_t> pcm; int rate = 0;
                if (CSpeechAnalyzer::LoadWav(g_PendingWavPath, pcm, rate) && rate > 0) {
                    float dur = (float)pcm.size() / rate;
                    AddLipSyncEntry(g_PendingSpeechBank, targetID, dur);
                }
                else {
                    AddLipSyncEntry(g_PendingSpeechBank, targetID, 1.0f);
                }
            }

            g_LinkedMediaErrorMsg.clear();
            g_IsTextDirty = true;
            RecompileLinkedMediaCascade(bank);
        };

        if (ImGui::Button("Yes (Auto-Analyze)", ImVec2(160, 0))) {
            ApplyLinkedMedia(true);
            g_ShowLipSyncAnalysisPopup = false;
            ImGui::CloseCurrentPopup();
        }

        ImGui::SameLine();

        if (ImGui::Button("No (Empty Entry)", ImVec2(160, 0))) {
            ApplyLinkedMedia(false);
            g_ShowLipSyncAnalysisPopup = false;
            ImGui::CloseCurrentPopup();
        }

        ImGui::Spacing();
        if (ImGui::Button("Cancel", ImVec2(330, 0))) {
            g_ShowLipSyncAnalysisPopup = false;
            ImGui::CloseCurrentPopup();
        }

        ImGui::EndPopup();
    }

    if (ImGui::BeginPopupModal("Confirm Replace WAV?", &g_ShowReplaceWavConfirmPopup, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::Text("Replace the linked audio sample with this WAV file?");
        ImGui::TextDisabled("%s", std::filesystem::path(g_PendingReplaceWavPath).filename().string().c_str());
        ImGui::Spacing();
        ImGui::TextColored(ImVec4(1.0f, 0.75f, 0.25f, 1.0f), "Warning: Importing a WAV will immediately recompile the text and audio banks.");
        ImGui::Spacing();

        if (ImGui::Button("Replace & Recompile", ImVec2(165, 0))) {
            std::string loadPath = g_PendingReplaceSpeechBank;
            if (loadPath.find(".lug") != std::string::npos) loadPath = loadPath.substr(0, loadPath.find(".lug")) + ".lut";
            else if (loadPath.find(".") == std::string::npos) loadPath += ".lut";

            auto replaceAudioBank = GetOrLoadAudioBank(loadPath);
            if (!replaceAudioBank) {
                g_LinkedMediaErrorMsg = "Could not load audio bank (.lut) for " + g_PendingReplaceSpeechBank;
                g_LinkedMediaCacheDirty = true;
            }
            else if (!replaceAudioBank->ImportWav(g_PendingReplaceAudioIndex, g_PendingReplaceWavPath)) {
                g_LinkedMediaErrorMsg = "Failed to import WAV (invalid or unsupported WAV format).";
                g_LinkedMediaCacheDirty = true;
            }
            else {
                replaceAudioBank->Player.Reset();
                g_LinkedMediaErrorMsg.clear();
                g_IsTextDirty = true;
                RecompileLinkedMediaCascade(bank);
            }
            g_ShowReplaceWavConfirmPopup = false;
            ImGui::CloseCurrentPopup();
        }

        ImGui::SameLine();

        if (ImGui::Button("Cancel", ImVec2(165, 0))) {
            g_ShowReplaceWavConfirmPopup = false;
            ImGui::CloseCurrentPopup();
        }

        ImGui::EndPopup();
    }

    if (ImGui::BeginPopupModal("Confirm Remove Linked Media?", &g_ShowDeleteLinkedMediaPopup, ImGuiWindowFlags_AlwaysAutoResize)) {
        int32_t pendingDelID = ResolveAudioID(g_PendingDeleteSpeechBank, g_PendingDeleteIdentifier);
        bool isVanillaDel = (pendingDelID > 0 && IsVanillaDialogueSoundID(g_PendingDeleteSpeechBank, (uint32_t)pendingDelID));

        if (isVanillaDel) {
            ImGui::Text("Unlink vanilla media from '%s'?", g_PendingDeleteIdentifier.c_str());
            ImGui::Spacing();
            ImGui::TextColored(ImVec4(1.0f, 0.75f, 0.25f, 1.0f),
                "Clears the entry's Sound Bank in text.big so it plays silently (mod-safe).\nThe vanilla audio/lipsync entry itself is preserved to avoid breaking defs or other mods.");
        }
        else {
            ImGui::Text("Remove linked media for '%s'?", g_PendingDeleteIdentifier.c_str());
            ImGui::Spacing();
            ImGui::TextColored(ImVec4(1.0f, 0.75f, 0.25f, 1.0f),
                "Warning: Removing linked media will clear the entry's Sound Bank and immediately recompile the text, audio, and dialogue banks.");
        }
        ImGui::Spacing();

        if (ImGui::Button(isVanillaDel ? "Unlink & Recompile" : "Remove & Recompile", ImVec2(165, 0))) {
            DeleteLinkedMedia(g_PendingDeleteSpeechBank, g_PendingDeleteIdentifier);
            g_TextParser.TextData.SpeechBank.clear();
            g_IsTextDirty = true;
            g_LinkedMediaCacheDirty = true;
            RecompileLinkedMediaCascade(bank);
            g_ShowDeleteLinkedMediaPopup = false;
            ImGui::CloseCurrentPopup();
        }

        ImGui::SameLine();

        if (ImGui::Button("Cancel", ImVec2(165, 0))) {
            g_ShowDeleteLinkedMediaPopup = false;
            ImGui::CloseCurrentPopup();
        }

        ImGui::EndPopup();
    }
}