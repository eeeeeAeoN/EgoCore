#pragma once
#include <string>
#include <unordered_map>
#include <cstdint>
#include <vector>
#include <filesystem>
#include <mutex>
#include <shared_mutex>
#include <fstream>

namespace egostb {

struct MeshBounds {
    float sphereCenter[3] = {0.0f, 0.0f, 0.0f};
    float sphereRadius = 0.0f;
    float boxMin[3] = {0.0f, 0.0f, 0.0f};
    float boxMax[3] = {0.0f, 0.0f, 0.0f};
};

enum class TextureFormat : uint32_t {
    DXT1 = 0,
    DXT3 = 1,
    DXT5 = 2,
    ARGB8888 = 3,
    NormalMap_DXT1 = 4,
    NormalMap_DXT5 = 5
};

struct TextureBankEntry {
    uint32_t id = 0;
    uint32_t type = 0;
    uint32_t offset = 0;
    uint32_t size = 0;
    uint16_t width = 0;
    uint16_t height = 0;
    uint16_t depth = 1;
    uint16_t frameWidth = 0;
    uint16_t frameHeight = 0;
    uint16_t frameCount = 1;
    uint8_t flags = 0;
    uint32_t frameDataSize = 0;
    uint32_t format = 0;
    uint32_t mipSize0 = 0;
    uint8_t transparencyType = 0;
    uint8_t colourDepth = 0;
};

struct MeshBankEntry {
    uint32_t id = 0;
    uint32_t type = 0;
    uint32_t offset = 0;
    uint32_t size = 0;
    std::vector<uint32_t> lodSizes;
    std::vector<float> lodErrors;
};

struct DecodedTextureMip {
    int width = 0;
    int height = 0;
    std::vector<uint8_t> rgb; // 3 bytes per pixel: R, G, B
};

struct DecodedTexture {
    int width = 0;
    int height = 0;
    std::vector<uint8_t> rgb;            // 3 bytes per pixel: R, G, B (mip 0)
    std::vector<DecodedTextureMip> mips; // Mips 1..N downsampled via 2x2 box filter
};

class BankResolver {
public:
    static BankResolver& instance();

    bool loadTextureBank(const std::string& path);
    bool loadMeshBank(const std::string& path);
    bool loadRetailHeaders(const std::string& meshHeaderPath, const std::string& texHeaderPath);

    uint32_t getTextureId(const std::string& name) const;
    uint32_t getMeshId(const std::string& name) const;

    const MeshBounds* getMeshBounds(uint32_t id) const;
    const MeshBounds* getMeshBounds(const std::string& name) const;

    bool hasTexture(const std::string& name) const;
    bool hasMesh(const std::string& name) const;

    void setTextureId(const std::string& name, uint32_t id);
    void setMeshId(const std::string& name, uint32_t id);

    bool isTexturesLoaded() const { return !m_textureBankEntries.empty(); }
    bool isMeshesLoaded() const { return !m_meshIds.empty(); }

    size_t textureCount() const { return m_textureIds.size(); }
    size_t meshCount() const { return m_meshIds.size(); }

    std::vector<std::string> getAllTextureNames() const {
        std::vector<std::string> out;
        out.reserve(m_textureBankEntriesByName.size() + m_textureIds.size());
        for (const auto& kv : m_textureBankEntriesByName) out.push_back(kv.first);
        if (out.empty()) {
            for (const auto& kv : m_textureIds) out.push_back(kv.first);
        }
        return out;
    }

    std::vector<std::string> getAllMeshNames() const {
        std::vector<std::string> out;
        out.reserve(m_meshBankEntriesByName.size() + m_meshIds.size());
        for (const auto& kv : m_meshBankEntriesByName) out.push_back(kv.first);
        if (out.empty()) {
            for (const auto& kv : m_meshIds) out.push_back(kv.first);
        }
        return out;
    }

    const DecodedTexture* getDecodedTexture(uint32_t id) const;
    const DecodedTexture* getDecodedTexture(const std::string& name) const;

    bool getRawTextureData(uint32_t id, uint16_t& outW, uint16_t& outH, TextureFormat& outFmt, std::vector<uint8_t>& outRaw) const;
    bool getRawTextureData(const std::string& name, uint16_t& outW, uint16_t& outH, TextureFormat& outFmt, std::vector<uint8_t>& outRaw) const;
    bool getRawVolumeTextureData(uint32_t id, uint16_t& outW, uint16_t& outH, uint16_t& outD, TextureFormat& outFmt, std::vector<uint8_t>& outRaw) const;
    bool getRawVolumeTextureData(const std::string& name, uint16_t& outW, uint16_t& outH, uint16_t& outD, TextureFormat& outFmt, std::vector<uint8_t>& outRaw) const;
    bool getTextureEntryInfo(uint32_t id, TextureBankEntry& outEntry) const;
    bool getRawTextureFullBlob(uint32_t id, std::vector<uint8_t>& outRaw) const;

    bool getRawMeshData(uint32_t id, std::vector<uint8_t>& outRaw, uint32_t& outType) const;
    bool getRawMeshData(const std::string& name, std::vector<uint8_t>& outRaw, uint32_t& outType) const;
    bool getRawMeshDataLOD(uint32_t id, uint32_t lodIndex, std::vector<uint8_t>& outRaw, uint32_t& outType) const;
    bool getRawMeshDataLOD(const std::string& name, uint32_t lodIndex, std::vector<uint8_t>& outRaw, uint32_t& outType) const;
    uint32_t getMeshLODCount(uint32_t id) const;
    uint32_t getMeshLODCount(const std::string& name) const;
    bool getMeshLODErrors(uint32_t id, std::vector<float>& outErrors) const;
    bool getMeshLODErrors(const std::string& name, std::vector<float>& outErrors) const;

    const std::string& getTextureBankPath() const { return m_textureBankPath; }
    const std::string& getMeshBankPath() const { return m_meshBankPath; }

    void clear();

private:
    std::unordered_map<std::string, uint32_t> m_textureIds;
    std::unordered_map<std::string, uint32_t> m_meshIds;
    std::unordered_map<uint32_t, MeshBounds> m_meshBounds;
    std::unordered_map<std::string, MeshBounds> m_meshBoundsByName;

    std::string m_textureBankPath;
    std::unordered_map<uint32_t, TextureBankEntry> m_textureBankEntries;
    std::unordered_map<std::string, TextureBankEntry> m_textureBankEntriesByName;
    std::string m_meshBankPath;
    std::unordered_map<uint32_t, MeshBankEntry> m_meshBankEntries;
    std::unordered_map<std::string, MeshBankEntry> m_meshBankEntriesByName;
    mutable std::shared_mutex m_decodeMutex;
    mutable std::ifstream m_textureBankFile;
    mutable std::ifstream m_meshBankFile;
    mutable std::unordered_map<uint32_t, DecodedTexture> m_decodedTextures;
};

} // namespace egostb
