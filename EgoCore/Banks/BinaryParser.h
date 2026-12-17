#pragma once
#include <vector>
#include <string>
#include <cstdint>
#include <fstream>
#include <iomanip>
#include <algorithm>
#include <regex>
#include <filesystem>
#include <set>
#include "DefBackend.h"

struct BinaryEntry {
    uint32_t CRC;
    int32_t ID;
};

struct BinaryData {
    std::string FileName;
    std::vector<BinaryEntry> Entries;
    bool IsParsed = false;
};

class BinaryParser {
public:
    BinaryData Data;
    std::string StatusMessage;

    static uint32_t CalculateCRC32_Standard(const std::string& str) {
        static uint32_t table[256];
        static bool tableComputed = false;
        if (!tableComputed) {
            for (uint32_t i = 0; i < 256; i++) {
                uint32_t c = i;
                for (int j = 0; j < 8; j++) c = (c & 1) ? (0xEDB88320 ^ (c >> 1)) : (c >> 1);
                table[i] = c;
            }
            tableComputed = true;
        }
        uint32_t crc = 0xFFFFFFFF;
        std::string lower = str;
        std::transform(lower.begin(), lower.end(), lower.begin(), ::tolower);
        for (char c : lower) crc = table[(uint8_t)c ^ (crc & 0xFF)] ^ (crc >> 8);
        return ~crc;
    }

    static uint32_t CalculateCRC32_Fable(const std::string& str) {
        static uint32_t table[256];
        static bool tableComputed = false;
        if (!tableComputed) {
            for (uint32_t i = 0; i < 256; i++) {
                uint32_t c = i;
                for (int j = 0; j < 8; j++) c = (c & 1) ? (0xEDB88320 ^ (c >> 1)) : (c >> 1);
                table[i] = c;
            }
            tableComputed = true;
        }

        uint32_t crc = 0;
        for (char c : str) {
            crc = table[(uint8_t)crc ^ (uint8_t)c] ^ (crc >> 8);
        }
        return crc;
    }

    static uint32_t CalculateCRC32(const std::string& str) {
        return CalculateCRC32_Fable(str);
    }

    void Parse(const std::string& path) {
        Data = BinaryData();
        Data.FileName = std::filesystem::path(path).filename().string();
        StatusMessage = "Loading...";

        std::ifstream file(path, std::ios::binary);
        if (!file.is_open()) {
            StatusMessage = "Failed to open file.";
            return;
        }

        int32_t count = 0;
        file.read((char*)&count, 4);

        if (count < 0 || count > 2000000) {
            StatusMessage = "Invalid header (Count: " + std::to_string(count) + ")";
            return;
        }

        Data.Entries.reserve(count);
        for (int i = 0; i < count; i++) {
            BinaryEntry e;
            file.read((char*)&e.CRC, 4);
            file.read((char*)&e.ID, 4);
            if (file.gcount() != 4) break;
            Data.Entries.push_back(e);
        }

        Data.IsParsed = true;
        StatusMessage = "Loaded " + std::to_string(Data.Entries.size()) + " entries.";
    }

    static void CompileSoundBinaries(const std::string& outputFolder, std::string& outStatus) {
        outStatus = "Scanning SOUND_SETUP definitions...\n";

        std::set<std::string> targetHeaders;

        targetHeaders.insert("gamesnds.h");
        targetHeaders.insert("dialoguesnds.h");
        targetHeaders.insert("dialoguesnds2.h");
        targetHeaders.insert("scriptdialoguesnds.h");
        targetHeaders.insert("scriptdialoguesnds2.h");

        if (g_DefWorkspace.IsLoaded && g_DefWorkspace.CategorizedDefs.count("SOUND_SETUP")) {
            const auto& setups = g_DefWorkspace.CategorizedDefs["SOUND_SETUP"];

            std::regex bankRegex(R"Rgx(CSoundBankEntry\s*\(\s*[^,]+,\s*"[^"]+",\s*"([^"]+)")Rgx");

            for (const auto& def : setups) {
                std::ifstream defFile(def.SourceFile, std::ios::binary);
                if (defFile.is_open()) {
                    defFile.seekg(def.StartOffset);
                    std::string content(def.EndOffset - def.StartOffset, '\0');
                    defFile.read(&content[0], content.size());

                    auto begin = std::sregex_iterator(content.begin(), content.end(), bankRegex);
                    auto end = std::sregex_iterator();

                    for (std::sregex_iterator i = begin; i != end; ++i) {
                        std::smatch match = *i;
                        std::string headerName = match[1].str();
                        std::string headerLower = headerName;
                        std::transform(headerLower.begin(), headerLower.end(), headerLower.begin(), ::tolower);
                        if (targetHeaders.find(headerLower) == targetHeaders.end()) {
                            targetHeaders.insert(headerLower);
                            outStatus += "> Found new dependency: " + headerName + "\n";
                        }
                    }
                }
            }
        }

        // Index actual header files on disk inside outputFolder (case-insensitive) so we always compile
        // from the real on-disk headers rather than potentially stale in-memory AllEnums.
        std::map<std::string, std::filesystem::path> diskHeaders;
        try {
            if (std::filesystem::exists(outputFolder)) {
                for (const auto& entry : std::filesystem::recursive_directory_iterator(outputFolder)) {
                    if (!entry.is_regular_file()) continue;
                    std::string ext = entry.path().extension().string();
                    std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
                    if (ext != ".h") continue;
                    std::string pathLower = entry.path().string();
                    std::transform(pathLower.begin(), pathLower.end(), pathLower.begin(), ::tolower);
                    if (pathLower.find("devheaders") != std::string::npos) continue;
                    std::string fname = entry.path().filename().string();
                    std::transform(fname.begin(), fname.end(), fname.begin(), ::tolower);
                    if (diskHeaders.find(fname) == diskHeaders.end()) {
                        diskHeaders[fname] = entry.path();
                    }
                }
            }
        }
        catch (...) {}

        int successCount = 0;
        std::regex entryRegex(R"(([A-Za-z0-9_]+)\s*=\s*(\d+))");

        for (const auto& target : targetHeaders) {
            std::string targetLower = target;
            std::transform(targetLower.begin(), targetLower.end(), targetLower.begin(), ::tolower);

            std::string fileContent;
            if (diskHeaders.count(targetLower)) {
                std::ifstream inFile(diskHeaders[targetLower], std::ios::binary);
                if (inFile.is_open()) {
                    fileContent.assign((std::istreambuf_iterator<char>(inFile)), std::istreambuf_iterator<char>());
                    inFile.close();
                }
            }
            if (fileContent.empty()) {
                auto it = std::find_if(g_DefWorkspace.AllEnums.begin(), g_DefWorkspace.AllEnums.end(),
                    [&](const EnumEntry& e) {
                        std::string fn = std::filesystem::path(e.FilePath).filename().string();
                        std::transform(fn.begin(), fn.end(), fn.begin(), ::tolower);
                        return fn == targetLower;
                    });
                if (it != g_DefWorkspace.AllEnums.end()) {
                    fileContent = it->FullContent;
                }
            }

            if (fileContent.empty()) {
                outStatus += "Skipped (Not Found): " + target + "\n";
                continue;
            }

            std::string masked = CreateCommentMaskedString(fileContent);
            std::vector<BinaryEntry> binEntries;
            std::set<std::string> seenNames;

            std::sregex_iterator begin(masked.begin(), masked.end(), entryRegex);
            std::sregex_iterator end;
            for (auto it = begin; it != end; ++it) {
                std::string name = (*it)[1].str();
                if (name == "force_dword" || name == "FORCE_DWORD") continue;
                if (seenNames.count(name)) continue;
                seenNames.insert(name);
                int id = 0;
                try { id = std::stoi((*it)[2].str()); } catch (...) { continue; }

                BinaryEntry be;
                be.ID = id;
                be.CRC = CalculateCRC32_Fable(name);
                binEntries.push_back(be);
            }

            if (binEntries.empty()) {
                outStatus += "Skipped (Empty): " + target + "\n";
                continue;
            }

            std::filesystem::path outPath = std::filesystem::path(outputFolder) / targetLower;
            outPath.replace_extension(".bin");

            std::ofstream outFile(outPath, std::ios::binary | std::ios::trunc);
            if (outFile.is_open()) {
                int32_t count = (int32_t)binEntries.size();
                outFile.write((char*)&count, 4);

                std::sort(binEntries.begin(), binEntries.end(), [](const BinaryEntry& a, const BinaryEntry& b) {
                    return a.CRC < b.CRC;
                    });

                for (const auto& e : binEntries) {
                    outFile.write((char*)&e.CRC, 4);
                    outFile.write((char*)&e.ID, 4);
                }
                outFile.close();
                successCount++;
                outStatus += "Compiled: " + outPath.filename().string() + " (" + std::to_string(count) + " entries)\n";
            }
            else {
                outStatus += "Error Writing: " + outPath.string() + "\n";
            }
        }

        if (successCount == 0) outStatus += "Warning: No binaries were compiled.\n";
        else outStatus += "Done. " + std::to_string(successCount) + " files compiled.\n";
    }
};