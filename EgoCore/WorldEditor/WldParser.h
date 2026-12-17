#pragma once
#include <string>
#include <vector>
#include <map>
#include <fstream>
#include <sstream>
#include <filesystem>
#include <cstdint>
#include <cctype>
#include <algorithm>

namespace WorldEditor {

namespace fs = std::filesystem;

struct WldMapEntry {
    int id = 0;
    int mapUID = 0;
    int mapX = 0;
    int mapY = 0;
    int sizeX = 256;
    int sizeY = 256;
    bool sizeFromLev = false;
    bool levExistsOnDisk = false;
    bool tngExistsOnDisk = false;
    bool isSea = false;
    bool loadedOnPlayerProximity = true;
    std::string levelName;       // raw path from .wld (e.g. "FinalAlbion\Guild.lev")
    std::string shortName;       // filename without extension (e.g. "Guild")
    std::string levelScriptName;
    std::string resolvedLevPath;
    std::string resolvedTngPath;
    int regionIndex = -1;        // index into WldWorld::regions (-1 if unassigned)
};

struct WldRegionEntry {
    int id = 0;
    std::string name;            // RegionName / DisplayName
    std::string newDisplayName;  // NewDisplayName
    std::string regionDef;       // RegionDef
    bool appearOnWorldMap = false;
    std::string miniMapGraphic;
    float miniMapScale = 1.0f;
    float miniMapOffsetX = 0.0f;
    float miniMapOffsetY = 0.0f;
    float worldMapOffsetX = 0.0f;
    float worldMapOffsetY = 0.0f;
    float nameGraphicOffsetX = 0.0f;
    float nameGraphicOffsetY = 0.0f;
    std::vector<std::string> containsMapNames;
    std::vector<int> containsMapIndices; // indices into WldWorld::maps
    std::vector<std::string> seesMapNames;
    std::vector<int> seesMapIndices;     // indices into WldWorld::maps
};

struct WldWorld {
    std::string filePath;
    std::string levelsBaseDir;
    int mapUIDCount = 1;
    uint64_t thingManagerUIDCount = 1;
    std::vector<WldMapEntry> maps;
    std::vector<WldRegionEntry> regions;
    std::vector<std::string> warnings;

    int minX = 0, minY = 0, maxX = 256, maxY = 256;
    bool loaded = false;
};

namespace detail {

inline std::string ToLowerCopy(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return (char)std::tolower(c); });
    return s;
}

inline std::string NormalizeRelPath(std::string s) {
    std::replace(s.begin(), s.end(), '/', '\\');
    while (!s.empty() && s.front() == '\\') s.erase(s.begin());
    return ToLowerCopy(s);
}

inline std::string ExtractShortName(const std::string& pathStr) {
    std::string normalized = pathStr;
    std::replace(normalized.begin(), normalized.end(), '\\', '/');
    size_t slash = normalized.find_last_of('/');
    std::string fname = (slash == std::string::npos) ? normalized : normalized.substr(slash + 1);
    size_t dot = fname.find_last_of('.');
    return (dot == std::string::npos) ? fname : fname.substr(0, dot);
}

// Reads WorldSizeX and WorldSizeY from a .lev binary file.
// Format verified from FableWin (file_format_level.hpp / file_format_map.hpp / lib_serialise.hpp):
//   Offset 0: CFileFormatLevel (packed): uint32 ByteLength, uint8 Version, int32 MapDataOffset, ...
//   Offset MapDataOffset: CFileFormatMapHeader (packed): uint32 ByteLength, uint8 Version, uint64 ThingUIDCount, uint32 WorldSizeX, uint32 WorldSizeY
inline bool ReadLevDimensions(const fs::path& levPath, int& outSizeX, int& outSizeY) {
    std::ifstream f(levPath, std::ios::binary);
    if (!f.is_open()) return false;

    uint32_t levelByteLen = 0;
    uint8_t levelVer = 0;
    int32_t mapDataOffset = 0;
    f.read(reinterpret_cast<char*>(&levelByteLen), 4);
    f.read(reinterpret_cast<char*>(&levelVer), 1);
    f.read(reinterpret_cast<char*>(&mapDataOffset), 4);
    if (!f.good() || mapDataOffset <= 0) return false;

    f.seekg(mapDataOffset, std::ios::beg);
    if (!f.good()) return false;

    uint32_t mapByteLen = 0;
    uint8_t mapVer = 0;
    uint64_t thingUIDCount = 0;
    uint32_t worldSizeX = 0;
    uint32_t worldSizeY = 0;
    f.read(reinterpret_cast<char*>(&mapByteLen), 4);
    f.read(reinterpret_cast<char*>(&mapVer), 1);
    f.read(reinterpret_cast<char*>(&thingUIDCount), 8);
    f.read(reinterpret_cast<char*>(&worldSizeX), 4);
    f.read(reinterpret_cast<char*>(&worldSizeY), 4);
    if (!f.good()) return false;

    if (worldSizeX > 0 && worldSizeX <= 4096 && worldSizeY > 0 && worldSizeY <= 4096) {
        outSizeX = static_cast<int>(worldSizeX);
        outSizeY = static_cast<int>(worldSizeY);
        return true;
    }
    return false;
}

struct SimpleWldScanner {
    const std::string& src;
    size_t pos = 0;

    void SkipWSAndComments() {
        while (pos < src.size()) {
            char c = src[pos];
            if (std::isspace(static_cast<unsigned char>(c))) {
                pos++;
            }
            else if (c == '/' && pos + 1 < src.size() && src[pos + 1] == '/') {
                pos += 2;
                while (pos < src.size() && src[pos] != '\n') pos++;
            }
            else if (c == '/' && pos + 1 < src.size() && src[pos + 1] == '*') {
                pos += 2;
                while (pos + 1 < src.size() && !(src[pos] == '*' && src[pos + 1] == '/')) pos++;
                if (pos + 1 < src.size()) pos += 2;
            }
            else {
                break;
            }
        }
    }

    bool HasNext() {
        SkipWSAndComments();
        return pos < src.size();
    }

    std::string ReadWord() {
        SkipWSAndComments();
        size_t start = pos;
        while (pos < src.size()) {
            unsigned char c = static_cast<unsigned char>(src[pos]);
            if (std::isspace(c) || c == ';' || c == '"') break;
            pos++;
        }
        return src.substr(start, pos - start);
    }

    std::string ReadQuotedString() {
        SkipWSAndComments();
        if (pos < src.size() && src[pos] == '"') {
            pos++;
            size_t start = pos;
            while (pos < src.size() && src[pos] != '"') pos++;
            std::string val = src.substr(start, pos - start);
            if (pos < src.size() && src[pos] == '"') pos++;
            return val;
        }
        return ReadWord();
    }

    int ReadInt(int fallback = 0) {
        std::string w = ReadWord();
        if (w.empty()) return fallback;
        try { return std::stoi(w); } catch (...) { return fallback; }
    }

    uint64_t ReadUInt64(uint64_t fallback = 0) {
        std::string w = ReadWord();
        if (w.empty()) return fallback;
        try { return std::stoull(w); } catch (...) { return fallback; }
    }

    float ReadFloat(float fallback = 0.0f) {
        std::string w = ReadWord();
        if (w.empty()) return fallback;
        try { return std::stof(w); } catch (...) { return fallback; }
    }

    void SkipToSemicolonOrEOL() {
        while (pos < src.size()) {
            char c = src[pos++];
            if (c == ';' || c == '\n') break;
        }
    }

    void ConsumeSemicolon() {
        SkipWSAndComments();
        if (pos < src.size() && src[pos] == ';') {
            pos++;
        }
        else {
            SkipToSemicolonOrEOL();
        }
    }
};

} // namespace detail

inline void RebuildWorldLinks(WldWorld& world) {
    for (auto& m : world.maps) m.regionIndex = -1;

    std::map<std::string, int> byRelPath;
    std::map<std::string, int> byShortName;
    for (int i = 0; i < static_cast<int>(world.maps.size()); ++i) {
        byRelPath[detail::NormalizeRelPath(world.maps[i].levelName)] = i;
        byShortName[detail::ToLowerCopy(world.maps[i].shortName)] = i;
    }

    auto resolveMapIdx = [&](const std::string& name) -> int {
        auto it = byRelPath.find(detail::NormalizeRelPath(name));
        if (it != byRelPath.end()) return it->second;
        auto it2 = byShortName.find(detail::ToLowerCopy(detail::ExtractShortName(name)));
        if (it2 != byShortName.end()) return it2->second;
        return -1;
    };

    for (int r = 0; r < static_cast<int>(world.regions.size()); ++r) {
        WldRegionEntry& reg = world.regions[r];
        reg.containsMapIndices.clear();
        reg.seesMapIndices.clear();
        for (const auto& mn : reg.containsMapNames) {
            int idx = resolveMapIdx(mn);
            if (idx >= 0) {
                if (std::find(reg.containsMapIndices.begin(), reg.containsMapIndices.end(), idx) == reg.containsMapIndices.end()) {
                    reg.containsMapIndices.push_back(idx);
                }
                world.maps[idx].regionIndex = r;
            }
        }
        for (const auto& mn : reg.seesMapNames) {
            int idx = resolveMapIdx(mn);
            if (idx >= 0) {
                if (std::find(reg.seesMapIndices.begin(), reg.seesMapIndices.end(), idx) == reg.seesMapIndices.end()) {
                    reg.seesMapIndices.push_back(idx);
                }
            }
        }
    }

    if (!world.maps.empty()) {
        world.minX = world.maps[0].mapX;
        world.minY = world.maps[0].mapY;
        world.maxX = world.maps[0].mapX + world.maps[0].sizeX;
        world.maxY = world.maps[0].mapY + world.maps[0].sizeY;
        for (const auto& m : world.maps) {
            world.minX = (std::min)(world.minX, m.mapX);
            world.minY = (std::min)(world.minY, m.mapY);
            world.maxX = (std::max)(world.maxX, m.mapX + m.sizeX);
            world.maxY = (std::max)(world.maxY, m.mapY + m.sizeY);
        }
    }
    else {
        world.minX = 0; world.minY = 0; world.maxX = 256; world.maxY = 256;
    }
}

inline bool SaveWldFile(const WldWorld& world, std::string& outError) {
    if (world.filePath.empty()) {
        outError = "No .wld file path set.";
        return false;
    }
    std::ofstream f(world.filePath, std::ios::binary | std::ios::trunc);
    if (!f.is_open()) {
        outError = "Failed to open .wld for writing: " + world.filePath;
        return false;
    }

    f << "MapUIDCount " << world.mapUIDCount << ";\r\n";
    f << "ThingManagerUIDCount " << world.thingManagerUIDCount << ";\r\n\r\n";

    for (const auto& m : world.maps) {
        f << "NewMap " << m.id << ";\r\n";
        f << "MapX " << m.mapX << ";\r\n";
        f << "MapY " << m.mapY << ";\r\n";
        f << "LevelName \"" << m.levelName << "\";\r\n";
        f << "LevelScriptName \"" << (m.levelScriptName.empty() ? m.shortName : m.levelScriptName) << "\";\r\n";
        f << "MapUID " << m.mapUID << ";\r\n";
        f << "IsSea " << (m.isSea ? "TRUE" : "FALSE") << ";\r\n";
        f << "LoadedOnPlayerProximity " << (m.loadedOnPlayerProximity ? "TRUE" : "FALSE") << ";\r\n";
        f << "EndMap;\r\n\r\n";
    }

    for (const auto& r : world.regions) {
        f << "NewRegion " << r.id << ";\r\n";
        if (!r.name.empty()) f << "RegionName \"" << r.name << "\";\r\n";
        if (!r.newDisplayName.empty()) f << "NewDisplayName \"" << r.newDisplayName << "\";\r\n";
        if (!r.regionDef.empty()) f << "RegionDef \"" << r.regionDef << "\";\r\n";
        if (r.appearOnWorldMap) f << "AppearOnWorldMap;\r\n";
        if (!r.miniMapGraphic.empty()) f << "MiniMapGraphic " << r.miniMapGraphic << ";\r\n";
        if (r.miniMapScale != 1.0f) f << "MiniMapScale " << r.miniMapScale << ";\r\n";
        if (r.miniMapOffsetX != 0.0f) f << "MiniMapOffsetX " << r.miniMapOffsetX << ";\r\n";
        if (r.miniMapOffsetY != 0.0f) f << "MiniMapOffsetY " << r.miniMapOffsetY << ";\r\n";
        if (r.worldMapOffsetX != 0.0f) f << "WorldMapOffsetX " << r.worldMapOffsetX << ";\r\n";
        if (r.worldMapOffsetY != 0.0f) f << "WorldMapOffsetY " << r.worldMapOffsetY << ";\r\n";
        if (r.nameGraphicOffsetX != 0.0f) f << "NameGraphicOffsetX " << r.nameGraphicOffsetX << ";\r\n";
        if (r.nameGraphicOffsetY != 0.0f) f << "NameGraphicOffsetY " << r.nameGraphicOffsetY << ";\r\n";
        for (const auto& cm : r.containsMapNames) {
            f << "ContainsMap \"" << cm << "\";\r\n";
        }
        for (const auto& sm : r.seesMapNames) {
            f << "SeesMap \"" << sm << "\";\r\n";
        }
        f << "EndRegion;\r\n\r\n";
    }

    f.close();
    return f.good() || !f.fail();
}

inline bool ResizeLevFileOnDisk(const std::string& levPath, int newW, int newH, std::string& outError, int offsetX = 0, int offsetY = 0) {
    if (newW < 32 || newH < 32 || newW > 512 || newH > 512) {
        outError = "Invalid map dimensions for resize.";
        return false;
    }
    std::ifstream in(levPath, std::ios::binary);
    if (!in.is_open()) {
        outError = "Cannot open .lev for resize: " + levPath;
        return false;
    }
    std::vector<uint8_t> buf((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    in.close();
    if (buf.size() < 67643) {
        outError = "Invalid .lev file (too small).";
        return false;
    }

    uint32_t oldW = 0, oldH = 0;
    std::memcpy(&oldW, buf.data() + 38, 4);
    std::memcpy(&oldH, buf.data() + 42, 4);
    if (oldW == 0 || oldW > 1024 || oldH == 0 || oldH > 1024) {
        outError = "Invalid existing .lev dimensions.";
        return false;
    }
    if (static_cast<int>(oldW) == newW && static_cast<int>(oldH) == newH && offsetX == 0 && offsetY == 0) return true;

    size_t curr = 67643;
    while (curr + 4 < buf.size()) {
        uint32_t strLen = 0;
        std::memcpy(&strLen, buf.data() + curr, 4);
        if (strLen == 0 || strLen > 256 || curr + 4 + strLen > buf.size()) break;
        bool isAscii = true;
        for (uint32_t c = 0; c < strLen; ++c) {
            uint8_t ch = buf[curr + 4 + c];
            if (ch < 32 || ch >= 127) { isAscii = false; break; }
        }
        if (!isAscii) break;
        curr += 4 + strLen;
    }
    size_t headerEnd = curr;

    int oldGW = static_cast<int>(oldW) + 1;
    int oldGH = static_cast<int>(oldH) + 1;
    size_t oldHMCount = static_cast<size_t>(oldGW) * oldGH;
    std::vector<std::pair<size_t, uint32_t>> hmSlices(oldHMCount, { 0, 0 });
    for (size_t i = 0; i < oldHMCount && curr + 4 <= buf.size(); ++i) {
        uint32_t cl = 0;
        std::memcpy(&cl, buf.data() + curr, 4);
        if (cl < 11 || curr + cl > buf.size()) break;
        hmSlices[i] = { curr, cl };
        curr += cl;
    }

    uint32_t mapVer = 0;
    std::memcpy(&mapVer, buf.data() + 33839, 4);
    int oldGameW = static_cast<int>(oldW) / 4;
    int oldGameH = static_cast<int>(oldH) / 4;
    size_t oldGMCount = static_cast<size_t>(oldGameW) * oldGameH;
    std::vector<std::pair<size_t, uint32_t>> gmSlices;
    if (mapVer >= 2 && oldGMCount > 0) {
        gmSlices.assign(oldGMCount, { 0, 0 });
        for (size_t i = 0; i < oldGMCount && curr + 4 <= buf.size(); ++i) {
            uint32_t cl = 0;
            std::memcpy(&cl, buf.data() + curr, 4);
            if (cl < 10 || curr + cl > buf.size()) break;
            gmSlices[i] = { curr, cl };
            curr += cl;
        }
    }

    std::vector<uint8_t> out(buf.begin(), buf.begin() + headerEnd);
    uint32_t nw32 = static_cast<uint32_t>(newW);
    uint32_t nh32 = static_cast<uint32_t>(newH);
    std::memcpy(out.data() + 38, &nw32, 4);
    std::memcpy(out.data() + 42, &nh32, 4);
    // Clear trailing section offsets (Navigation/Thing/Brush) since grid size changed
    int32_t zero = 0;
    std::memcpy(out.data() + 9, &zero, 4);
    std::memcpy(out.data() + 13, &zero, 4);
    std::memcpy(out.data() + 17, &zero, 4);
    std::memcpy(out.data() + 21, &zero, 4);

    // Default fallback 21-byte heightmap cell
    uint8_t defaultHM[21] = {};
    uint32_t hmLen21 = 21;
    std::memcpy(defaultHM, &hmLen21, 4);
    defaultHM[4] = 7; defaultHM[10] = 1; defaultHM[13] = 255; defaultHM[15] = 1; defaultHM[16] = 1;

    int newGW = newW + 1;
    int newGH = newH + 1;
    out.reserve(headerEnd + static_cast<size_t>(newGW) * newGH * 21 + static_cast<size_t>(newW / 4) * (newH / 4) * 11);

    for (int y = 0; y < newGH; ++y) {
        int sy = std::clamp(y + offsetY, 0, oldGH - 1);
        for (int x = 0; x < newGW; ++x) {
            int sx = std::clamp(x + offsetX, 0, oldGW - 1);
            const auto& sl = hmSlices[static_cast<size_t>(sy) * oldGW + sx];
            if (sl.second > 0) {
                out.insert(out.end(), buf.begin() + sl.first, buf.begin() + sl.first + sl.second);
            }
            else {
                out.insert(out.end(), defaultHM, defaultHM + 21);
            }
        }
    }

    if (mapVer >= 2) {
        uint8_t defaultGM[11] = {};
        uint32_t gmLen11 = 11;
        std::memcpy(defaultGM, &gmLen11, 4);
        defaultGM[4] = 3;

        int newGameW = newW / 4;
        int newGameH = newH / 4;
        int gOffX = offsetX / 4;
        int gOffY = offsetY / 4;
        for (int y = 0; y < newGameH; ++y) {
            int sy = (oldGameH > 0) ? std::clamp(y + gOffY, 0, oldGameH - 1) : 0;
            for (int x = 0; x < newGameW; ++x) {
                int sx = (oldGameW > 0) ? std::clamp(x + gOffX, 0, oldGameW - 1) : 0;
                if (!gmSlices.empty() && gmSlices[static_cast<size_t>(sy) * oldGameW + sx].second > 0) {
                    const auto& sl = gmSlices[static_cast<size_t>(sy) * oldGameW + sx];
                    out.insert(out.end(), buf.begin() + sl.first, buf.begin() + sl.first + sl.second);
                }
                else {
                    out.insert(out.end(), defaultGM, defaultGM + 11);
                }
            }
        }
    }

    std::ofstream f(levPath, std::ios::binary | std::ios::trunc);
    if (!f.is_open()) {
        outError = "Failed to write resized .lev: " + levPath;
        return false;
    }
    f.write(reinterpret_cast<const char*>(out.data()), out.size());
    return !f.fail();
}

// Modifies a copied .lev on disk according to Copy Modal options (heightmap, relative-to-bottom, height offset, themes)
// Writes the net vertical shift in meters to outAppliedDz so .tng Things can be shifted by the exact same delta.
inline bool ApplyCopyOptionsToLevOnDisk(
    const std::string& levPath,
    bool copyHeightmap,
    bool placeHeightRelatively,
    float relativeToBottom,
    float heightOffset,
    bool copyThemes,
    float& outAppliedDz,
    std::string& outError)
{
    outAppliedDz = 0.0f;
    if (copyHeightmap && placeHeightRelatively && std::fabs(heightOffset) < 1e-5f && copyThemes) return true;

    std::ifstream in(levPath, std::ios::binary);
    if (!in.is_open()) { outError = "Cannot open copied .lev: " + levPath; return false; }
    std::vector<uint8_t> buf((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    in.close();
    if (buf.size() < 67643) { outError = "Invalid .lev file."; return false; }

    uint32_t w = 0, h = 0;
    std::memcpy(&w, buf.data() + 38, 4);
    std::memcpy(&h, buf.data() + 42, 4);
    if (w == 0 || w > 1024 || h == 0 || h > 1024) { outError = "Invalid .lev dimensions."; return false; }

    if (!copyThemes && buf.size() >= 47 + 256 * 132) {
        for (size_t i = 0; i < 256; ++i) {
            size_t off = 47 + i * 132;
            std::memset(buf.data() + off, 0, 132);
        }
        const char* standin = "INVALID_THEME_STANDIN";
        size_t off1 = 47 + 1 * 132;
        std::memcpy(buf.data() + off1, standin, std::strlen(standin));
        uint32_t used1 = 1;
        std::memcpy(buf.data() + off1 + 128, &used1, 4);
    }

    size_t curr = 67643;
    while (curr + 4 < buf.size()) {
        uint32_t strLen = 0;
        std::memcpy(&strLen, buf.data() + curr, 4);
        if (strLen == 0 || strLen > 256 || curr + 4 + strLen > buf.size()) break;
        bool isAscii = true;
        for (uint32_t c = 0; c < strLen; ++c) {
            uint8_t ch = buf[curr + 4 + c];
            if (ch < 32 || ch >= 127) { isAscii = false; break; }
        }
        if (!isAscii) break;
        curr += 4 + strLen;
    }

    size_t cellsStart = curr;
    size_t totalCells = static_cast<size_t>(w + 1) * (h + 1);

    float minNormH = 1.0f;
    if (copyHeightmap && !placeHeightRelatively) {
        size_t scan = cellsStart;
        for (size_t i = 0; i < totalCells && scan + 4 <= buf.size(); ++i) {
            uint32_t cl = 0;
            std::memcpy(&cl, buf.data() + scan, 4);
            if (cl < 15 || scan + cl > buf.size()) break;
            float nh = 0.0f;
            std::memcpy(&nh, buf.data() + scan + 5, 4);
            if (nh < minNormH) minNormH = nh;
            scan += cl;
        }
    }

    float targetBaseNorm = std::clamp(relativeToBottom / 2048.0f, 0.0f, 1.0f);
    float offsetNorm = heightOffset / 2048.0f;
    if (!copyHeightmap) {
        outAppliedDz = heightOffset;
    }
    else if (!placeHeightRelatively) {
        outAppliedDz = (relativeToBottom - minNormH * 2048.0f) + heightOffset;
    }
    else {
        outAppliedDz = heightOffset;
    }

    for (size_t i = 0; i < totalCells && curr + 4 <= buf.size(); ++i) {
        uint32_t cl = 0;
        std::memcpy(&cl, buf.data() + curr, 4);
        if (cl < 15 || curr + cl > buf.size()) break;
        if (!copyHeightmap) {
            float z = std::clamp(offsetNorm, 0.0f, 1.0f);
            std::memcpy(buf.data() + curr + 5, &z, 4);
        }
        else if (!placeHeightRelatively) {
            float nh = 0.0f;
            std::memcpy(&nh, buf.data() + curr + 5, 4);
            nh = std::clamp((nh - minNormH) + targetBaseNorm + offsetNorm, 0.0f, 1.0f);
            std::memcpy(buf.data() + curr + 5, &nh, 4);
        }
        else if (std::fabs(offsetNorm) > 1e-8f) {
            float nh = 0.0f;
            std::memcpy(&nh, buf.data() + curr + 5, 4);
            nh = std::clamp(nh + offsetNorm, 0.0f, 1.0f);
            std::memcpy(buf.data() + curr + 5, &nh, 4);
        }
        if (!copyThemes) {
            buf[curr + 10] = 1;
            buf[curr + 11] = 0;
            buf[curr + 12] = 0;
            buf[curr + 13] = 255;
            buf[curr + 14] = 0;
        }
        curr += cl;
    }

    std::ofstream out(levPath, std::ios::binary | std::ios::trunc);
    if (!out.is_open()) { outError = "Cannot write copied .lev: " + levPath; return false; }
    out.write(reinterpret_cast<const char*>(buf.data()), static_cast<std::streamsize>(buf.size()));
    return out.good();
}

// Shifts all Thing PositionZ values in a copied .tng file by dz meters (#2)
inline bool ApplyHeightOffsetToTngOnDisk(const std::string& tngPath, float dz) {
    if (std::fabs(dz) < 1e-5f) return true;
    std::ifstream in(tngPath);
    if (!in.is_open()) return false;
    std::vector<std::string> lines;
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        size_t p = line.find("PositionZ");
        if (p != std::string::npos) {
            // Ensure it's the key "PositionZ " followed by float + ';'
            size_t ws = line.find_first_not_of(" \t");
            if (ws == p) {
                size_t valStart = line.find_first_not_of(" \t", p + 9);
                if (valStart != std::string::npos) {
                    char* endPtr = nullptr;
                    float z = std::strtof(line.c_str() + valStart, &endPtr);
                    if (endPtr && endPtr > line.c_str() + valStart) {
                        char zbuf[64];
                        std::snprintf(zbuf, sizeof(zbuf), "%.6f", z + dz);
                        line = line.substr(0, valStart) + zbuf + std::string(endPtr);
                    }
                }
            }
        }
        lines.push_back(std::move(line));
    }
    in.close();
    std::ofstream out(tngPath, std::ios::trunc);
    if (!out.is_open()) return false;
    for (const auto& l : lines) out << l << "\n";
    return out.good();
}

// Transforms a .lev file on disk: op 0=Rotate90CW, 1=Rotate90CCW, 2=Rotate180, 3=FlipH (X), 4=FlipV (Y)
inline bool TransformLevFileOnDisk(const std::string& levPath, int op, int& outNewW, int& outNewH, std::string& outError) {
    std::ifstream in(levPath, std::ios::binary);
    if (!in.is_open()) { outError = "Cannot open .lev for transform: " + levPath; return false; }
    std::vector<uint8_t> buf((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    in.close();
    if (buf.size() < 67643) { outError = "Invalid .lev file."; return false; }

    uint32_t oldW = 0, oldH = 0;
    std::memcpy(&oldW, buf.data() + 38, 4);
    std::memcpy(&oldH, buf.data() + 42, 4);
    if (oldW == 0 || oldW > 1024 || oldH == 0 || oldH > 1024) { outError = "Invalid .lev dimensions."; return false; }

    size_t curr = 67643;
    while (curr + 4 < buf.size()) {
        uint32_t strLen = 0;
        std::memcpy(&strLen, buf.data() + curr, 4);
        if (strLen == 0 || strLen > 256 || curr + 4 + strLen > buf.size()) break;
        bool isAscii = true;
        for (uint32_t c = 0; c < strLen; ++c) {
            uint8_t ch = buf[curr + 4 + c];
            if (ch < 32 || ch >= 127) { isAscii = false; break; }
        }
        if (!isAscii) break;
        curr += 4 + strLen;
    }
    size_t headerEnd = curr;

    int oldGW = static_cast<int>(oldW) + 1;
    int oldGH = static_cast<int>(oldH) + 1;
    std::vector<std::pair<size_t, uint32_t>> hmSlices(static_cast<size_t>(oldGW) * oldGH, { 0, 0 });
    for (size_t i = 0; i < hmSlices.size() && curr + 4 <= buf.size(); ++i) {
        uint32_t cl = 0;
        std::memcpy(&cl, buf.data() + curr, 4);
        if (cl < 11 || curr + cl > buf.size()) break;
        hmSlices[i] = { curr, cl };
        curr += cl;
    }

    uint32_t mapVer = 0;
    std::memcpy(&mapVer, buf.data() + 33839, 4);
    int oldGameW = static_cast<int>(oldW) / 4;
    int oldGameH = static_cast<int>(oldH) / 4;
    std::vector<std::pair<size_t, uint32_t>> gmSlices;
    if (mapVer >= 2 && oldGameW > 0 && oldGameH > 0) {
        gmSlices.assign(static_cast<size_t>(oldGameW) * oldGameH, { 0, 0 });
        for (size_t i = 0; i < gmSlices.size() && curr + 4 <= buf.size(); ++i) {
            uint32_t cl = 0;
            std::memcpy(&cl, buf.data() + curr, 4);
            if (cl < 10 || curr + cl > buf.size()) break;
            gmSlices[i] = { curr, cl };
            curr += cl;
        }
    }

    bool swapWH = (op == 0 || op == 1);
    int newW = swapWH ? static_cast<int>(oldH) : static_cast<int>(oldW);
    int newH = swapWH ? static_cast<int>(oldW) : static_cast<int>(oldH);
    outNewW = newW;
    outNewH = newH;

    std::vector<uint8_t> out(buf.begin(), buf.begin() + headerEnd);
    uint32_t nw32 = static_cast<uint32_t>(newW);
    uint32_t nh32 = static_cast<uint32_t>(newH);
    std::memcpy(out.data() + 38, &nw32, 4);
    std::memcpy(out.data() + 42, &nh32, 4);
    int32_t zero = 0;
    std::memcpy(out.data() + 9, &zero, 4);
    std::memcpy(out.data() + 13, &zero, 4);
    std::memcpy(out.data() + 17, &zero, 4);
    std::memcpy(out.data() + 21, &zero, 4);

    auto mapInv = [&](int dx, int dy, int sW, int sH, int& sx, int& sy) {
        if (op == 0)      { sx = sW - 1 - dy; sy = dx; }          // 90 CW
        else if (op == 1) { sx = dy;          sy = sH - 1 - dx; } // 90 CCW
        else if (op == 2) { sx = sW - 1 - dx; sy = sH - 1 - dy; } // 180
        else if (op == 3) { sx = sW - 1 - dx; sy = dy; }          // Flip H
        else              { sx = dx;          sy = sH - 1 - dy; } // Flip V
        sx = std::clamp(sx, 0, sW - 1);
        sy = std::clamp(sy, 0, sH - 1);
    };

    int newGW = newW + 1;
    int newGH = newH + 1;
    for (int y = 0; y < newGH; ++y) {
        for (int x = 0; x < newGW; ++x) {
            int sx = 0, sy = 0;
            mapInv(x, y, oldGW, oldGH, sx, sy);
            const auto& sl = hmSlices[static_cast<size_t>(sy) * oldGW + sx];
            if (sl.second > 0) out.insert(out.end(), buf.begin() + sl.first, buf.begin() + sl.first + sl.second);
        }
    }
    if (mapVer >= 2 && !gmSlices.empty()) {
        int newGameW = newW / 4;
        int newGameH = newH / 4;
        for (int y = 0; y < newGameH; ++y) {
            for (int x = 0; x < newGameW; ++x) {
                int sx = 0, sy = 0;
                mapInv(x, y, oldGameW, oldGameH, sx, sy);
                const auto& sl = gmSlices[static_cast<size_t>(sy) * oldGameW + sx];
                if (sl.second > 0) out.insert(out.end(), buf.begin() + sl.first, buf.begin() + sl.first + sl.second);
            }
        }
    }

    std::ofstream f(levPath, std::ios::binary | std::ios::trunc);
    if (!f.is_open()) { outError = "Cannot write transformed .lev: " + levPath; return false; }
    f.write(reinterpret_cast<const char*>(out.data()), static_cast<std::streamsize>(out.size()));
    return f.good();
}

// Transforms all Thing positions & Forward/Up vectors in a .tng file matching TransformLevFileOnDisk
inline bool TransformTngFileOnDisk(const std::string& tngPath, int oldW, int oldH, int op) {
    if (tngPath.empty() || !fs::exists(tngPath)) return true;
    std::ifstream in(tngPath);
    if (!in.is_open()) return false;
    std::vector<std::string> lines;
    std::string line;
    while (std::getline(in, line)) lines.push_back(line);
    in.close();

    auto parseFloatVal = [](const std::string& l, const char* key, float& outVal) -> bool {
        size_t pos = l.find(key);
        if (pos == std::string::npos) return false;
        size_t start = pos + std::strlen(key);
        while (start < l.size() && (l[start] == ' ' || l[start] == '\t')) ++start;
        try { outVal = std::stof(l.substr(start)); return true; } catch (...) { return false; }
    };
    auto replaceFloatVal = [](std::string& l, const char* key, float val) {
        size_t pos = l.find(key);
        if (pos == std::string::npos) return;
        std::string prefix = l.substr(0, pos + std::strlen(key));
        char buf[64];
        std::snprintf(buf, sizeof(buf), " %.6f;", val);
        l = prefix + buf;
    };

    float fw = static_cast<float>(oldW);
    float fh = static_cast<float>(oldH);

    size_t i = 0;
    while (i < lines.size()) {
        if (lines[i].find("NewThing") != std::string::npos) {
            size_t endBlock = i + 1;
            int idxPX = -1, idxPY = -1, idxFX = -1, idxFY = -1, idxUX = -1, idxUY = -1;
            float px = 0, py = 0, fx = 0, fy = 1, ux = 0, uy = 0;
            while (endBlock < lines.size() && lines[endBlock].find("EndThing") == std::string::npos) {
                if (parseFloatVal(lines[endBlock], "PositionX", px)) idxPX = static_cast<int>(endBlock);
                else if (parseFloatVal(lines[endBlock], "PositionY", py)) idxPY = static_cast<int>(endBlock);
                else if (parseFloatVal(lines[endBlock], "ForwardX", fx)) idxFX = static_cast<int>(endBlock);
                else if (parseFloatVal(lines[endBlock], "ForwardY", fy)) idxFY = static_cast<int>(endBlock);
                else if (parseFloatVal(lines[endBlock], "UpX", ux)) idxUX = static_cast<int>(endBlock);
                else if (parseFloatVal(lines[endBlock], "UpY", uy)) idxUY = static_cast<int>(endBlock);
                ++endBlock;
            }
            auto xfPos = [&](float x, float y, float& nx, float& ny) {
                if (op == 0)      { nx = y;      ny = fw - x; }
                else if (op == 1) { nx = fh - y; ny = x; }
                else if (op == 2) { nx = fw - x; ny = fh - y; }
                else if (op == 3) { nx = fw - x; ny = y; }
                else              { nx = x;      ny = fh - y; }
            };
            auto xfVec = [&](float x, float y, float& nx, float& ny) {
                if (op == 0)      { nx = y;  ny = -x; }
                else if (op == 1) { nx = -y; ny = x; }
                else if (op == 2) { nx = -x; ny = -y; }
                else if (op == 3) { nx = -x; ny = y; }
                else              { nx = x;  ny = -y; }
            };
            if (idxPX >= 0 && idxPY >= 0) {
                float nx, ny; xfPos(px, py, nx, ny);
                replaceFloatVal(lines[idxPX], "PositionX", nx);
                replaceFloatVal(lines[idxPY], "PositionY", ny);
            }
            if (idxFX >= 0 && idxFY >= 0) {
                float nx, ny; xfVec(fx, fy, nx, ny);
                replaceFloatVal(lines[idxFX], "ForwardX", nx);
                replaceFloatVal(lines[idxFY], "ForwardY", ny);
            }
            if (idxUX >= 0 && idxUY >= 0) {
                float nx, ny; xfVec(ux, uy, nx, ny);
                replaceFloatVal(lines[idxUX], "UpX", nx);
                replaceFloatVal(lines[idxUY], "UpY", ny);
            }
            i = endBlock + 1;
        }
        else {
            ++i;
        }
    }

    std::ofstream out(tngPath, std::ios::trunc);
    if (!out.is_open()) return false;
    for (const auto& l : lines) out << l << "\n";
    return out.good();
}

inline bool LoadWldFile(const std::string& wldPathStr, WldWorld& outWorld, std::string& outError) {
    outWorld = WldWorld{};
    outError.clear();

    std::ifstream in(wldPathStr, std::ios::binary);
    if (!in.is_open()) {
        outError = "Could not open .wld file: " + wldPathStr;
        return false;
    }

    std::ostringstream ss;
    ss << in.rdbuf();
    std::string content = ss.str();

    fs::path wldPath(wldPathStr);
    fs::path levelsDir = wldPath.parent_path();
    outWorld.filePath = wldPathStr;
    outWorld.levelsBaseDir = levelsDir.string();

    detail::SimpleWldScanner sc{ content, 0 };

    // Working state matching CWorldMap::LoadFromFile
    int mapId = 0;
    int mapX = 0;
    int mapY = 0;
    int mapUID = 0;
    bool isSea = false;
    bool loadedOnProximity = true;
    std::string levelName;
    std::string levelScriptName;

    bool inRegion = false;

    while (sc.HasNext()) {
        std::string kw = sc.ReadWord();
        if (kw.empty()) {
            sc.SkipToSemicolonOrEOL();
            continue;
        }

        if (kw == "MapUIDCount") {
            outWorld.mapUIDCount = sc.ReadInt(1);
            sc.ConsumeSemicolon();
        }
        else if (kw == "ThingManagerUIDCount") {
            outWorld.thingManagerUIDCount = sc.ReadUInt64(1);
            sc.ConsumeSemicolon();
        }
        else if (kw == "NewMap") {
            mapId = sc.ReadInt(0);
            mapX = 0;
            mapY = 0;
            mapUID = 0;
            isSea = false;
            loadedOnProximity = true;
            levelName.clear();
            levelScriptName.clear();
            sc.ConsumeSemicolon();
        }
        else if (kw == "MapUID") {
            mapUID = sc.ReadInt(0);
            sc.ConsumeSemicolon();
        }
        else if (kw == "MapX") {
            mapX = sc.ReadInt(0);
            sc.ConsumeSemicolon();
        }
        else if (kw == "MapY") {
            mapY = sc.ReadInt(0);
            sc.ConsumeSemicolon();
        }
        else if (kw == "IsSea") {
            std::string v = detail::ToLowerCopy(sc.ReadWord());
            isSea = (v == "true" || v == "1");
            sc.ConsumeSemicolon();
        }
        else if (kw == "LoadedOnPlayerProximity") {
            std::string v = detail::ToLowerCopy(sc.ReadWord());
            loadedOnProximity = (v == "true" || v == "1");
            sc.ConsumeSemicolon();
        }
        else if (kw == "LevelName") {
            levelName = sc.ReadQuotedString();
            sc.ConsumeSemicolon();
        }
        else if (kw == "LevelScriptName") {
            levelScriptName = sc.ReadQuotedString();
            sc.ConsumeSemicolon();
        }
        else if (kw == "EndMap") {
            if (mapId != 0) {
                WldMapEntry entry;
                entry.id = mapId;
                entry.mapUID = mapUID;
                entry.mapX = mapX;
                entry.mapY = mapY;
                entry.isSea = isSea;
                entry.loadedOnPlayerProximity = loadedOnProximity;
                entry.levelName = levelName;
                entry.shortName = detail::ExtractShortName(levelName);
                entry.levelScriptName = levelScriptName.empty() ? entry.shortName : levelScriptName;

                // Try resolving .lev path relative to the .wld's directory (Data/Levels/)
                if (!levelName.empty()) {
                    std::string rel = levelName;
                    std::replace(rel.begin(), rel.end(), '\\', '/');
                    while (!rel.empty() && rel.front() == '/') rel.erase(rel.begin());

                    fs::path candidate = levelsDir / rel;
                    if (!fs::exists(candidate)) {
                        // Also try sibling folder named after the .wld stem (e.g. FinalAlbion/)
                        fs::path alt = levelsDir / wldPath.stem() / fs::path(rel).filename();
                        if (fs::exists(alt)) candidate = alt;
                    }

                    if (fs::exists(candidate)) {
                        entry.levExistsOnDisk = true;
                        entry.resolvedLevPath = candidate.string();
                        int sx = 256, sy = 256;
                        if (detail::ReadLevDimensions(candidate, sx, sy)) {
                            entry.sizeX = sx;
                            entry.sizeY = sy;
                            entry.sizeFromLev = true;
                        }
                        fs::path tngPath = candidate;
                        tngPath.replace_extension(".tng");
                        entry.tngExistsOnDisk = fs::exists(tngPath);
                        if (entry.tngExistsOnDisk) {
                            entry.resolvedTngPath = tngPath.string();
                        }
                    }
                }

                outWorld.maps.push_back(std::move(entry));
            }
            mapId = 0;
            sc.ConsumeSemicolon();
        }
        else if (kw == "NewRegion") {
            WldRegionEntry reg;
            reg.id = sc.ReadInt(static_cast<int>(outWorld.regions.size()) + 1);
            outWorld.regions.push_back(std::move(reg));
            inRegion = true;
            sc.ConsumeSemicolon();
        }
        else if (kw == "EndRegion") {
            inRegion = false;
            sc.ConsumeSemicolon();
        }
        else if (inRegion && !outWorld.regions.empty()) {
            WldRegionEntry& reg = outWorld.regions.back();
            if (kw == "RegionName" || kw == "DisplayName") {
                reg.name = sc.ReadQuotedString();
                sc.ConsumeSemicolon();
            }
            else if (kw == "NewDisplayName") {
                reg.newDisplayName = sc.ReadQuotedString();
                sc.ConsumeSemicolon();
            }
            else if (kw == "RegionDef") {
                reg.regionDef = sc.ReadQuotedString();
                sc.ConsumeSemicolon();
            }
            else if (kw == "ContainsMap") {
                reg.containsMapNames.push_back(sc.ReadQuotedString());
                sc.ConsumeSemicolon();
            }
            else if (kw == "SeesMap") {
                reg.seesMapNames.push_back(sc.ReadQuotedString());
                sc.ConsumeSemicolon();
            }
            else if (kw == "AppearOnWorldMap") {
                reg.appearOnWorldMap = true;
                sc.ConsumeSemicolon();
            }
            else if (kw == "MiniMapGraphic") {
                reg.miniMapGraphic = sc.ReadWord();
                sc.ConsumeSemicolon();
            }
            else if (kw == "MiniMapScale") {
                reg.miniMapScale = sc.ReadFloat(1.0f);
                sc.ConsumeSemicolon();
            }
            else if (kw == "MiniMapOffsetX") {
                reg.miniMapOffsetX = sc.ReadFloat(0.0f);
                sc.ConsumeSemicolon();
            }
            else if (kw == "MiniMapOffsetY") {
                reg.miniMapOffsetY = sc.ReadFloat(0.0f);
                sc.ConsumeSemicolon();
            }
            else if (kw == "WorldMapOffsetX") {
                reg.worldMapOffsetX = sc.ReadFloat(0.0f);
                sc.ConsumeSemicolon();
            }
            else if (kw == "WorldMapOffsetY") {
                reg.worldMapOffsetY = sc.ReadFloat(0.0f);
                sc.ConsumeSemicolon();
            }
            else if (kw == "NameGraphicOffsetX") {
                reg.nameGraphicOffsetX = sc.ReadFloat(0.0f);
                sc.ConsumeSemicolon();
            }
            else if (kw == "NameGraphicOffsetY") {
                reg.nameGraphicOffsetY = sc.ReadFloat(0.0f);
                sc.ConsumeSemicolon();
            }
            else {
                sc.SkipToSemicolonOrEOL();
            }
        }
        else {
            sc.SkipToSemicolonOrEOL();
        }
    }

    // Build lookup table from normalized levelName & shortName -> map index
    std::map<std::string, int> byRelPath;
    std::map<std::string, int> byShortName;
    for (int i = 0; i < static_cast<int>(outWorld.maps.size()); ++i) {
        byRelPath[detail::NormalizeRelPath(outWorld.maps[i].levelName)] = i;
        byShortName[detail::ToLowerCopy(outWorld.maps[i].shortName)] = i;
    }

    auto resolveMapIdx = [&](const std::string& name) -> int {
        auto it = byRelPath.find(detail::NormalizeRelPath(name));
        if (it != byRelPath.end()) return it->second;
        auto it2 = byShortName.find(detail::ToLowerCopy(detail::ExtractShortName(name)));
        if (it2 != byShortName.end()) return it2->second;
        return -1;
    };

    for (int r = 0; r < static_cast<int>(outWorld.regions.size()); ++r) {
        WldRegionEntry& reg = outWorld.regions[r];
        for (const auto& mn : reg.containsMapNames) {
            int idx = resolveMapIdx(mn);
            if (idx >= 0) {
                reg.containsMapIndices.push_back(idx);
                outWorld.maps[idx].regionIndex = r;
            }
        }
        for (const auto& mn : reg.seesMapNames) {
            int idx = resolveMapIdx(mn);
            if (idx >= 0) {
                reg.seesMapIndices.push_back(idx);
            }
        }
    }

    // Compute world bounding box
    if (!outWorld.maps.empty()) {
        outWorld.minX = outWorld.maps[0].mapX;
        outWorld.minY = outWorld.maps[0].mapY;
        outWorld.maxX = outWorld.maps[0].mapX + outWorld.maps[0].sizeX;
        outWorld.maxY = outWorld.maps[0].mapY + outWorld.maps[0].sizeY;
        for (const auto& m : outWorld.maps) {
            outWorld.minX = (std::min)(outWorld.minX, m.mapX);
            outWorld.minY = (std::min)(outWorld.minY, m.mapY);
            outWorld.maxX = (std::max)(outWorld.maxX, m.mapX + m.sizeX);
            outWorld.maxY = (std::max)(outWorld.maxY, m.mapY + m.sizeY);
        }
    }

    outWorld.loaded = true;
    return true;
}

} // namespace WorldEditor
