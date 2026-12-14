#pragma once
#include "BankBackend.h"
#include "LipSyncProperties.h"
#include <fstream>
#include <vector>
#include <string>
#include <filesystem>
#include <iostream>
#include <map>
#include <algorithm>

namespace LipSyncCompiler {

    inline void WriteBankString(std::ofstream& out, const std::string& s) {
        uint32_t len = (uint32_t)s.length();
        out.write((char*)&len, 4);
        if (len > 0) out.write(s.data(), len);
    }

    inline void WriteNullTermString(std::ofstream& out, const std::string& s) {
        out.write(s.c_str(), s.length() + 1);
    }

    inline std::string ReadCompString(std::fstream& file) {
        uint32_t len = 0; file.read((char*)&len, 4);
        if (len > 0 && len < 4096) {
            std::string s(len, '\0'); file.read(&s[0], len);
            return s;
        }
        return "";
    }

    struct EntryWriteData {
        uint32_t ID;
        int32_t Type;
        uint32_t CRC;
        std::string Name;
        std::vector<uint8_t> Raw;
        std::vector<uint8_t> Info;
        std::vector<std::string> Deps;
    };

    inline bool CompileLipSyncFromState(LipSyncState& state) {
        if (!state.Stream || !state.Stream->is_open()) return false;

        // Refresh SubBanks offsets & entry counts from the live on-disk BIGB footer
        // so we never compile against stale cached offsets after external patches.
        {
            state.Stream->clear();
            state.Stream->seekg(0, std::ios::beg);
            struct LiveHeaderBIG { char m[4]; uint32_t v; uint32_t footOff; uint32_t footSz; } liveHdr{};
            state.Stream->read((char*)&liveHdr, sizeof(liveHdr));
            if (!state.Stream->good() || strncmp(liveHdr.m, "BIGB", 4) != 0) return false;

            state.Stream->seekg(liveHdr.footOff, std::ios::beg);
            uint32_t liveBankCount = 0;
            state.Stream->read((char*)&liveBankCount, 4);
            if (!state.Stream->good() || liveBankCount == 0 || liveBankCount > 256) return false;

            std::vector<InternalBankInfo> liveSubBanks;
            liveSubBanks.reserve(liveBankCount);
            for (uint32_t i = 0; i < liveBankCount; i++) {
                InternalBankInfo b{};
                std::getline(*state.Stream, b.Name, '\0');
                state.Stream->read((char*)&b.Version, 4);
                state.Stream->read((char*)&b.EntryCount, 4);
                state.Stream->read((char*)&b.Offset, 4);
                state.Stream->read((char*)&b.Size, 4);
                state.Stream->read((char*)&b.Align, 4);
                liveSubBanks.push_back(b);
            }
            if (!state.Stream->good()) return false;

            // Remap any pending edits by subbank name in case indices shifted
            if (!state.SubBanks.empty() && state.SubBanks.size() == liveSubBanks.size()) {
                for (size_t i = 0; i < liveSubBanks.size(); ++i) {
                    state.SubBanks[i] = liveSubBanks[i];
                    state.SubBankMap[liveSubBanks[i].Name] = (int)i;
                }
            }
            else if (state.SubBanks.empty()) {
                state.SubBanks = liveSubBanks;
                state.SubBankMap.clear();
                for (size_t i = 0; i < liveSubBanks.size(); ++i) {
                    state.SubBankMap[liveSubBanks[i].Name] = (int)i;
                }
            }
        }

        std::string tempPath = state.FilePath + ".build_tmp";
        std::ofstream out(tempPath, std::ios::binary);
        if (!out.is_open()) return false;

        struct TempHeaderBIG { char m[4]; uint32_t v; uint32_t footOff; uint32_t footSz; };
        TempHeaderBIG header = { {'B','I','G','B'}, 100, 0, 0 };
        out.write((char*)&header, sizeof(header));

        std::vector<std::vector<EntryWriteData>> finalSubBankEntries;

        for (int i = 0; i < (int)state.SubBanks.size(); i++) {
            InternalBankInfo& info = state.SubBanks[i];
            std::map<uint32_t, EntryWriteData> mergedEntries;

            state.Stream->clear();
            state.Stream->seekg(info.Offset, std::ios::beg);

            // Dynamically parse the subbank type-count header (supports 0, 1, or N entry types)
            uint32_t numTypes = 0;
            state.Stream->read((char*)&numTypes, 4);
            if (numTypes == 42) {
                state.Stream->seekg(-4, std::ios::cur);
            }
            else if (numTypes < 1000) {
                state.Stream->seekg((std::streamoff)numTypes * 8, std::ios::cur);
            }
            else {
                state.Stream->seekg(-4, std::ios::cur);
            }

            uint32_t eCount = info.EntryCount;

            for (uint32_t k = 0; k < eCount; k++) {
                EntryWriteData e;
                uint32_t magicE = 0, size = 0, offset = 0;
                state.Stream->read((char*)&magicE, 4);
                state.Stream->read((char*)&e.ID, 4);
                state.Stream->read((char*)&e.Type, 4);
                state.Stream->read((char*)&size, 4);
                state.Stream->read((char*)&offset, 4);
                state.Stream->read((char*)&e.CRC, 4);
                if (!state.Stream->good()) break;

                if (magicE != 42 && size == 0) continue;

                e.Name = ReadCompString(*state.Stream);

                uint32_t timestamp = 0;
                state.Stream->read((char*)&timestamp, 4);

                // Parse dependencies generically so both vanilla (depCount=2: "", speaker)
                // and previously mod-patched entries (depCount=0 or 1) are read safely.
                uint32_t depCount = 0;
                state.Stream->read((char*)&depCount, 4);
                if (!state.Stream->good() || depCount > 64) break;
                for (uint32_t d = 0; d < depCount; ++d) {
                    std::string dep = ReadCompString(*state.Stream);
                    if (!dep.empty()) e.Deps.push_back(dep);
                }

                uint32_t infoSize = 0;
                state.Stream->read((char*)&infoSize, 4);
                if (!state.Stream->good() || infoSize > 1048576 || size > 50000000) break;

                std::streampos infoPos = state.Stream->tellg();

                if (size > 0) {
                    e.Raw.resize(size);
                    state.Stream->seekg(offset, std::ios::beg);
                    state.Stream->read((char*)e.Raw.data(), size);
                }

                state.Stream->clear();
                state.Stream->seekg(infoPos, std::ios::beg);
                if (infoSize > 0) {
                    e.Info.resize(infoSize);
                    state.Stream->read((char*)e.Info.data(), infoSize);
                }

                mergedEntries[e.ID] = e;
            }

            if (state.PendingAdds.count(i)) {
                for (const auto& [id, addData] : state.PendingAdds[i]) {
                    EntryWriteData newItem;
                    newItem.ID = id;
                    newItem.Type = addData.Type;
                    newItem.Name = addData.NamePrefix + "_" + std::to_string(id);
                    newItem.CRC = 0;
                    newItem.Raw = addData.Raw;
                    newItem.Info = addData.Info;

                    if (mergedEntries.count(id) && !mergedEntries[id].Deps.empty()) newItem.Deps = mergedEntries[id].Deps;
                    else if (!addData.Dependencies.empty()) newItem.Deps = addData.Dependencies;
                    else newItem.Deps.push_back("SPEAKER_FEMALE1");

                    mergedEntries[id] = newItem;
                }
            }

            if (state.PendingDeletes.count(i)) {
                for (uint32_t delID : state.PendingDeletes[i]) mergedEntries.erase(delID);
            }

            std::vector<EntryWriteData> sortedList;
            sortedList.reserve(mergedEntries.size());
            for (auto& pair : mergedEntries) sortedList.push_back(std::move(pair.second));

            finalSubBankEntries.push_back(std::move(sortedList));
        }

        out.seekp(sizeof(TempHeaderBIG), std::ios::beg);

        std::vector<std::vector<uint32_t>> savedOffsets;

        for (int i = 0; i < (int)finalSubBankEntries.size(); i++) {
            std::vector<uint32_t> bankOffsets;
            for (auto& entry : finalSubBankEntries[i]) {

                uint32_t pos = (uint32_t)out.tellp();
                uint32_t pad = (pos % 4 != 0) ? (4 - (pos % 4)) : 0;
                if (pad > 0) { std::vector<char> z(pad, 0); out.write(z.data(), pad); }

                uint32_t finalOffset = (uint32_t)out.tellp();
                bankOffsets.push_back(finalOffset);
                if (!entry.Raw.empty()) {
                    out.write((char*)entry.Raw.data(), entry.Raw.size());
                }
            }
            savedOffsets.push_back(bankOffsets);
        }

        std::vector<uint32_t> tableOffsets;
        std::vector<uint32_t> tableSizes;

        for (int i = 0; i < (int)finalSubBankEntries.size(); i++) {
            uint32_t pos = (uint32_t)out.tellp();
            while (pos % 4 != 0) { out.put(0); pos++; }

            uint32_t tStart = (uint32_t)out.tellp();

            std::map<uint32_t, uint32_t> typeCounts;
            for (const auto& entry : finalSubBankEntries[i]) typeCounts[(uint32_t)entry.Type]++;
            uint32_t nTypes = (uint32_t)typeCounts.size();
            out.write((char*)&nTypes, 4);
            for (const auto& [t, c] : typeCounts) {
                uint32_t tv = t, cv = c;
                out.write((char*)&tv, 4);
                out.write((char*)&cv, 4);
            }

            auto& entries = finalSubBankEntries[i];
            auto& offsets = savedOffsets[i];

            for (size_t k = 0; k < entries.size(); k++) {
                EntryWriteData& e = entries[k];
                uint32_t magic = 42;
                out.write((char*)&magic, 4);
                out.write((char*)&e.ID, 4);
                out.write((char*)&e.Type, 4);
                uint32_t sz = (uint32_t)e.Raw.size();
                out.write((char*)&sz, 4);
                out.write((char*)&offsets[k], 4);
                out.write((char*)&e.CRC, 4);

                WriteBankString(out, e.Name);

                uint32_t unk = 0; out.write((char*)&unk, 4);

                uint32_t flags = (e.Raw.size() > 0) ? 2 : 1;
                out.write((char*)&flags, 4);
                out.write((char*)&unk, 4);

                if (flags == 2) {
                    if (e.Deps.empty()) WriteBankString(out, "SPEAKER_FEMALE1");
                    else WriteBankString(out, e.Deps[0]);
                }

                uint32_t infoSz = (uint32_t)e.Info.size();
                out.write((char*)&infoSz, 4);
                if (infoSz > 0) out.write((char*)e.Info.data(), infoSz);
            }

            uint32_t tEnd = (uint32_t)out.tellp();
            tableOffsets.push_back(tStart);
            tableSizes.push_back(tEnd - tStart);
        }

        uint32_t realFootOff = (uint32_t)out.tellp();
        header.footOff = realFootOff;
        uint32_t bankCount = (uint32_t)state.SubBanks.size();
        out.write((char*)&bankCount, 4);

        for (int i = 0; i < (int)state.SubBanks.size(); i++) {
            InternalBankInfo& info = state.SubBanks[i];

            info.EntryCount = (uint32_t)finalSubBankEntries[i].size();
            info.Offset = tableOffsets[i];
            info.Size = tableSizes[i];

            WriteNullTermString(out, info.Name);
            out.write((char*)&info.Version, 4);
            out.write((char*)&info.EntryCount, 4);
            out.write((char*)&info.Offset, 4);
            out.write((char*)&info.Size, 4);
            out.write((char*)&info.Align, 4);
        }

        std::streampos finalPos = out.tellp();
        header.footSz = (uint32_t)(finalPos - (std::streampos)realFootOff);
        out.seekp(0);
        out.write((char*)&header, sizeof(header));
        out.close();

        state.Stream->close();
        std::error_code ec;
        std::filesystem::remove(state.FilePath, ec);
        if (ec) {
            std::error_code ecClean;
            std::filesystem::remove(tempPath, ecClean);
            return false;
        }
        std::filesystem::rename(tempPath, state.FilePath, ec);
        return !ec;
    }
}