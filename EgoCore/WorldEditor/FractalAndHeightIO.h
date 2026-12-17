#pragma once
#include <d3d11.h>
#include <vector>
#include <string>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <algorithm>
#include <filesystem>
#include "imgui.h"
#include "../Utilities/stb_image.h"
#include "../Utilities/stb_image_write.h"

extern ID3D11Device* g_pd3dDevice;
extern ID3D11DeviceContext* g_pd3dDeviceContext;

namespace WorldEditor {

enum class EFractalType : int {
    HybridMultifractal = 0, // Vanilla CEditFractal default
    RidgedMultifractal = 1, // NFractal::CRidgedMultifractal
    HeteroTerrain = 2       // NFractal::CHeteroTerrainFractal
};

enum class EHeightApplyMode : int {
    Replace = 0,
    Add = 1,
    Blend = 2,
    MaxOnly = 3,
    MinOnly = 4
};

// Exact port of Lionhead BBBLibrary NFractal::CNoise + CFractal + CEditFractal
class FableFractalGenerator {
public:
    EFractalType type = EFractalType::HybridMultifractal;
    int seed = 0;

    // Exact CFractalDialog defaults (edit_gui_fractal_dialog.cpp)
    float lacunarity = 2.0f;          // 0.001 .. 100.0
    float fractalDimension = 0.07f;   // 0.001 .. 10.0
    float octaves = 12.0f;            // 1.0 .. 100.0
    float mapPosX = 4000.0f;          // 0 .. 1000000
    float mapPosY = 60000.0f;         // 0 .. 1000000
    float worldScaler = 0.2f;         // 0.001 .. 10.0
    bool useFalloff = false;
    float falloffStart = 2000.0f;     // 0 .. 10000
    float falloffEnd = 2500.0f;       // 0 .. 10000
    bool falloffAroundLoadedMaps = true; // Center falloff on loaded maps (more useful than 0,0)

    float heightScale = 128.0f;       // 0.001 .. 2048.0 (Vanilla dialog default 1000m, preset button provided)
    float baseAltitude = 0.0f;        // Optional vertical offset in meters
    EHeightApplyMode applyMode = EHeightApplyMode::Replace;
    float blendStrength = 0.5f;
    bool autoUpdatePreview = true;

    FableFractalGenerator() {
        RebuildNoiseTable();
        RebuildExponents();
    }

    ~FableFractalGenerator() {
        ReleasePreview();
    }

    void ReleasePreview() {
        if (previewSRV_) { previewSRV_->Release(); previewSRV_ = nullptr; }
        if (previewTex_) { previewTex_->Release(); previewTex_ = nullptr; }
    }

    ID3D11ShaderResourceView* GetPreviewSRV() const { return previewSRV_; }

    void RebuildNoiseTable() {
        uint32_t s = static_cast<uint32_t>(seed);
        auto nextRand = [&]() -> uint32_t {
            s = s * 214013u + 2531011u;
            return (s >> 16) & 0x7FFFu;
        };
        auto randFloat = [&](float maxV) -> float {
            return (static_cast<float>(nextRand()) / 32767.0f) * maxV;
        };

        for (int i = 0; i < 256; ++i) {
            p_[i] = i;
            float gx = randFloat(2.0f) - 1.0f;
            float gy = randFloat(2.0f) - 1.0f;
            float len = std::sqrt(gx * gx + gy * gy);
            if (len > 1e-6f) { gx /= len; gy /= len; }
            else { gx = 1.0f; gy = 0.0f; }
            g2x_[i] = gx;
            g2y_[i] = gy;
        }
        for (int i = 255; i > 0; --i) {
            int j = static_cast<int>(nextRand() % 256u);
            std::swap(p_[i], p_[j]);
        }
        for (int i = 0; i < 256; ++i) {
            p_[i + 256] = p_[i];
            g2x_[i + 256] = g2x_[i];
            g2y_[i + 256] = g2y_[i];
        }
        builtSeed_ = seed;
    }

    void RebuildExponents() {
        double lac = (std::max)(0.001, static_cast<double>(lacunarity));
        double h = (std::max)(0.001, static_cast<double>(fractalDimension));
        for (int i = 0; i < 128; ++i) {
            expArray_[i] = std::pow(lac, static_cast<double>(-i) * h);
        }
    }

    void PrepareForSampling() {
        if (builtSeed_ != seed) RebuildNoiseTable();
        RebuildExponents();
        if (falloffEnd < falloffStart) falloffEnd = falloffStart;
    }

    float PerlinNoise(float px, float py) const {
        float tx = px + 4096.0f;
        int itx = static_cast<int>(std::floor(tx));
        int bx0 = itx & 255;
        int bx1 = (bx0 + 1) & 255;
        float rx0 = tx - static_cast<float>(itx);
        float rx1 = rx0 - 1.0f;

        float ty = py + 4096.0f;
        int ity = static_cast<int>(std::floor(ty));
        int by0 = ity & 255;
        int by1 = (by0 + 1) & 255;
        float ry0 = ty - static_cast<float>(ity);
        float ry1 = ry0 - 1.0f;

        int i = p_[bx0];
        int j = p_[bx1];
        int b00 = p_[i + by0];
        int b10 = p_[j + by0];
        int b01 = p_[i + by1];
        int b11 = p_[j + by1];

        auto sCurve = [](float t) { return t * t * (3.0f - 2.0f * t); };
        auto lerp = [](float t, float a, float b) { return a + t * (b - a); };
        auto at2 = [&](int idx, float rx, float ry) { return rx * g2x_[idx] + ry * g2y_[idx]; };

        float sx = sCurve(rx0);
        float sy = sCurve(ry0);
        float a = lerp(sx, at2(b00, rx0, ry0), at2(b10, rx1, ry0));
        float b = lerp(sx, at2(b01, rx0, ry1), at2(b11, rx1, ry1));
        return lerp(sy, a, b);
    }

    // Exact NFractal::CFractal::GetFractalHeight (lib_fractal.cpp)
    double EvalFractalRaw(double x, double y) const {
        constexpr double kTwoPi = 6.2831853071795864769;
        double lac = (std::max)(0.001, static_cast<double>(lacunarity));
        double oct = std::clamp(static_cast<double>(octaves), 1.0, 100.0);

        if (type == EFractalType::HybridMultifractal) {
            constexpr double offset = 0.7;
            constexpr double gain = 1.0;
            double value = static_cast<double>(PerlinNoise(static_cast<float>(x), static_cast<float>(y)));
            value = (value + 1.0) * 0.5;
            // FableWin GFCos(value * 0.25) where GFCos takes revolutions (0..1 = 0..2pi)
            value = 1.0 - std::cos(value * 0.25 * kTwoPi);
            value = value * 2.0 - 1.0 + offset;
            double weight = gain * value;
            x *= lac;
            y *= lac;

            int i = 1;
            for (; weight > 0.001 && i < static_cast<int>(oct) && i < 127; ++i) {
                if (weight > 1.0) weight = 1.0;
                double signal = (static_cast<double>(PerlinNoise(static_cast<float>(x), static_cast<float>(y))) + offset) * expArray_[i];
                value += weight * signal;
                weight *= gain * signal;
                x *= lac;
                y *= lac;
            }
            double rem = oct - static_cast<int>(oct);
            if (rem > 1e-6 && i < 128) {
                value += static_cast<double>(PerlinNoise(static_cast<float>(x), static_cast<float>(y))) * rem * expArray_[i];
            }
            value = (value + 0.3) / 3.2;
            return std::clamp(value, 0.0, 1.0);
        }
        else if (type == EFractalType::RidgedMultifractal) {
            constexpr double threshold = 2.0;
            double n0 = 1.0 - std::fabs(static_cast<double>(PerlinNoise(static_cast<float>(x), static_cast<float>(y))));
            double signal = n0 * n0;
            double value = signal;
            double weight = 1.0;
            for (int i = 1; weight > 0.001 && i < static_cast<int>(oct) && i < 127; ++i) {
                x *= lac;
                y *= lac;
                weight = std::clamp(signal * threshold, 0.0, 1.0);
                double ni = 1.0 - std::fabs(static_cast<double>(PerlinNoise(static_cast<float>(x), static_cast<float>(y))));
                signal = ni * ni * weight;
                value += signal * expArray_[i];
            }
            value /= 3.4;
            return std::clamp(value, 0.0, 1.0);
        }
        else { // HeteroTerrain
            double value = static_cast<double>(PerlinNoise(static_cast<float>(x), static_cast<float>(y)));
            x *= lac;
            y *= lac;
            int i = 1;
            for (; i < static_cast<int>(oct) && i < 127; ++i) {
                double inc = static_cast<double>(PerlinNoise(static_cast<float>(x), static_cast<float>(y))) * expArray_[i] * value;
                value += inc;
                x *= lac;
                y *= lac;
            }
            double rem = oct - static_cast<int>(oct);
            if (rem > 1e-6 && i < 128) {
                double inc = static_cast<double>(PerlinNoise(static_cast<float>(x), static_cast<float>(y))) * expArray_[i];
                value += rem * inc * value;
            }
            value = (value + 0.48) / 1.5;
            return std::clamp(value, 0.0, 1.0);
        }
    }

    // Exact CEditFractal::GetFractalHeightAt (edit_fractal.cpp)
    float GetFractalHeightAt(float worldX, float worldY, float centerX = 0.0f, float centerY = 0.0f) const {
        constexpr double kWorldWidth = 4096.0;
        double denom = kWorldWidth * (std::max)(0.001, static_cast<double>(worldScaler));
        double fx = (static_cast<double>(worldX) + static_cast<double>(mapPosX)) / denom;
        double fy = (static_cast<double>(worldY) + static_cast<double>(mapPosY)) / denom;
        double h = EvalFractalRaw(fx, fy);

        if (useFalloff) {
            float dx = worldX - centerX;
            float dy = worldY - centerY;
            float dist = std::sqrt(dx * dx + dy * dy);
            if (dist >= falloffEnd) {
                h = 0.0;
            }
            else if (dist > falloffStart && falloffEnd > falloffStart) {
                float ratio = (dist - falloffStart) / (falloffEnd - falloffStart);
                h *= std::cos(static_cast<double>(ratio) * 1.5707963267948966); // GFCos(ratio * 0.25)
            }
        }
        return static_cast<float>(std::clamp(h, 0.0, 1.0));
    }

    // Renders FableWin's exact 7-stop HeightColours + directional shaded preview texture (192x192)
    void RegeneratePreviewTexture(float worldMinX, float worldMinZ, float worldSpan) {
        if (!g_pd3dDevice || !g_pd3dDeviceContext) return;
        PrepareForSampling();

        constexpr int kSz = 192;
        if (worldSpan < 16.0f) worldSpan = 512.0f;
        float centerX = falloffAroundLoadedMaps ? (worldMinX + worldSpan * 0.5f) : 0.0f;
        float centerZ = falloffAroundLoadedMaps ? (worldMinZ + worldSpan * 0.5f) : 0.0f;

        // Exact CEditFractal::HeightColours[7] from edit_fractal.cpp:58
        struct HCol { float lim; uint8_t r, g, b; };
        static constexpr HCol kCols[7] = {
            { 0.0001f,   0,   0,   0 },
            { 0.05f,     0, 128, 255 },
            { 0.20f,     0, 255, 255 },
            { 0.40f,   255, 255,   0 },
            { 0.60f,     0, 255,   0 },
            { 0.80f,   255, 180, 180 },
            { 1.00f,   255, 255, 255 }
        };

        std::vector<float> hgrid(static_cast<size_t>(kSz) * kSz);
        for (int py = 0; py < kSz; ++py) {
            float wy = worldMinZ + (1.0f - static_cast<float>(py) / static_cast<float>(kSz - 1)) * worldSpan;
            for (int px = 0; px < kSz; ++px) {
                float wx = worldMinX + (static_cast<float>(px) / static_cast<float>(kSz - 1)) * worldSpan;
                hgrid[static_cast<size_t>(py) * kSz + px] = GetFractalHeightAt(wx, wy, centerX, centerZ);
            }
        }

        std::vector<uint8_t> rgba(static_cast<size_t>(kSz) * kSz * 4);
        for (int py = 0; py < kSz; ++py) {
            float wy = worldMinZ + (1.0f - static_cast<float>(py) / static_cast<float>(kSz - 1)) * worldSpan;
            for (int px = 0; px < kSz; ++px) {
                float wx = worldMinX + (static_cast<float>(px) / static_cast<float>(kSz - 1)) * worldSpan;
                float h = hgrid[static_cast<size_t>(py) * kSz + px];
                float h2 = (px + 1 < kSz && py > 0) ? hgrid[static_cast<size_t>(py - 1) * kSz + (px + 1)] : h;

                uint8_t r = 255, g = 255, b = 255;
                for (int c = 0; c < 7; ++c) {
                    if (h <= kCols[c].lim) {
                        r = kCols[c].r; g = kCols[c].g; b = kCols[c].b;
                        break;
                    }
                }
                // FableWin directional lighting + 256m checkerboard tint
                float light = 0.75f - std::atan2(h2 - h, 0.01f) * 0.25f;
                bool dark = ((static_cast<int>(std::floor(wx / 256.0f)) + static_cast<int>(std::floor(wy / 256.0f))) & 1) != 0;
                if (dark) light -= 0.08f;
                light = std::clamp(light, 0.15f, 1.0f);

                size_t idx = (static_cast<size_t>(py) * kSz + px) * 4;
                rgba[idx + 0] = static_cast<uint8_t>(r * light);
                rgba[idx + 1] = static_cast<uint8_t>(g * light);
                rgba[idx + 2] = static_cast<uint8_t>(b * light);
                rgba[idx + 3] = 255;
            }
        }

        if (!previewTex_) {
            D3D11_TEXTURE2D_DESC td = {};
            td.Width = kSz;
            td.Height = kSz;
            td.MipLevels = 1;
            td.ArraySize = 1;
            td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
            td.SampleDesc.Count = 1;
            td.Usage = D3D11_USAGE_DEFAULT;
            td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
            D3D11_SUBRESOURCE_DATA init = { rgba.data(), static_cast<UINT>(kSz * 4), 0 };
            if (SUCCEEDED(g_pd3dDevice->CreateTexture2D(&td, &init, &previewTex_))) {
                g_pd3dDevice->CreateShaderResourceView(previewTex_, nullptr, &previewSRV_);
            }
        }
        else {
            g_pd3dDeviceContext->UpdateSubresource(previewTex_, 0, nullptr, rgba.data(), static_cast<UINT>(kSz * 4), 0);
        }
    }

private:
    int builtSeed_ = -1;
    int p_[512] = {};
    float g2x_[512] = {};
    float g2y_[512] = {};
    double expArray_[128] = {};
    ID3D11Texture2D* previewTex_ = nullptr;
    ID3D11ShaderResourceView* previewSRV_ = nullptr;
};

// Lossless 16-bit Grayscale PNG writer (uses stbi_zlib_compress from stb_image_write.h) + .r16/.raw I/O
namespace HeightmapFileIO {

inline uint32_t Crc32Update(uint32_t crc, const uint8_t* data, size_t len) {
    static uint32_t table[256];
    static bool init = false;
    if (!init) {
        for (uint32_t n = 0; n < 256; ++n) {
            uint32_t c = n;
            for (int k = 0; k < 8; ++k) c = (c & 1u) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
            table[n] = c;
        }
        init = true;
    }
    uint32_t c = crc ^ 0xFFFFFFFFu;
    for (size_t i = 0; i < len; ++i) c = table[(c ^ data[i]) & 0xFFu] ^ (c >> 8);
    return c ^ 0xFFFFFFFFu;
}

inline void AppendBE32(std::vector<uint8_t>& out, uint32_t v) {
    out.push_back(static_cast<uint8_t>((v >> 24) & 0xFF));
    out.push_back(static_cast<uint8_t>((v >> 16) & 0xFF));
    out.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
    out.push_back(static_cast<uint8_t>(v & 0xFF));
}

inline void AppendPngChunk(std::vector<uint8_t>& out, const char type[4], const uint8_t* data, size_t len) {
    AppendBE32(out, static_cast<uint32_t>(len));
    size_t start = out.size();
    out.insert(out.end(), type, type + 4);
    if (data && len > 0) out.insert(out.end(), data, data + len);
    uint32_t crc = Crc32Update(0, out.data() + start, out.size() - start);
    AppendBE32(out, crc);
}

// Writes a standard 16-bit grayscale PNG (bit depth 16, color type 0, big-endian samples)
inline bool WriteGray16PNG(const std::string& path, int width, int height, const std::vector<uint16_t>& pixels, std::string& outErr) {
    if (width <= 0 || height <= 0 || pixels.size() < static_cast<size_t>(width) * height) {
        outErr = "Invalid image dimensions.";
        return false;
    }

    // Build scanlines: filter byte (0) + big-endian uint16 pixels
    size_t rowBytes = 1 + static_cast<size_t>(width) * 2;
    std::vector<uint8_t> raw(rowBytes * height);
    for (int y = 0; y < height; ++y) {
        uint8_t* dst = raw.data() + static_cast<size_t>(y) * rowBytes;
        dst[0] = 0; // None filter
        for (int x = 0; x < width; ++x) {
            uint16_t v = pixels[static_cast<size_t>(y) * width + x];
            dst[1 + x * 2 + 0] = static_cast<uint8_t>((v >> 8) & 0xFF);
            dst[1 + x * 2 + 1] = static_cast<uint8_t>(v & 0xFF);
        }
    }

    int zLen = 0;
    unsigned char* zData = stbi_zlib_compress(raw.data(), static_cast<int>(raw.size()), &zLen, 6);
    if (!zData || zLen <= 0) {
        outErr = "zlib compression failed.";
        return false;
    }

    std::vector<uint8_t> png;
    png.reserve(static_cast<size_t>(zLen) + 128);
    static const uint8_t kSig[8] = { 137, 80, 78, 71, 13, 10, 26, 10 };
    png.insert(png.end(), kSig, kSig + 8);

    std::vector<uint8_t> ihdr;
    AppendBE32(ihdr, static_cast<uint32_t>(width));
    AppendBE32(ihdr, static_cast<uint32_t>(height));
    ihdr.push_back(16); // bit depth = 16
    ihdr.push_back(0);  // color type = 0 (grayscale)
    ihdr.push_back(0);  // compression
    ihdr.push_back(0);  // filter
    ihdr.push_back(0);  // interlace
    AppendPngChunk(png, "IHDR", ihdr.data(), ihdr.size());
    AppendPngChunk(png, "IDAT", zData, static_cast<size_t>(zLen));
    AppendPngChunk(png, "IEND", nullptr, 0);

    STBIW_FREE(zData);

    std::ofstream f(path, std::ios::binary);
    if (!f.is_open()) {
        outErr = "Could not open file for writing: " + path;
        return false;
    }
    f.write(reinterpret_cast<const char*>(png.data()), static_cast<std::streamsize>(png.size()));
    return f.good();
}

// Writes 16-bit unsigned little-endian RAW (.r16 / .raw)
inline bool WriteGray16RAW(const std::string& path, const std::vector<uint16_t>& pixels, std::string& outErr) {
    std::ofstream f(path, std::ios::binary);
    if (!f.is_open()) {
        outErr = "Could not open file for writing: " + path;
        return false;
    }
    f.write(reinterpret_cast<const char*>(pixels.data()), static_cast<std::streamsize>(pixels.size() * sizeof(uint16_t)));
    return f.good();
}

// Loads 16-bit PNG, 8-bit PNG/BMP/TGA/JPG (auto-promoted to 16-bit), or 16-bit .r16/.raw
inline bool LoadHeightmap16(
    const std::string& path,
    int& outW, int& outH,
    bool& outWas16Bit,
    std::vector<uint16_t>& outPixels,
    std::string& outErr,
    int rawHintW = 0, int rawHintH = 0)
{
    outPixels.clear();
    outW = outH = 0;
    outWas16Bit = false;

    std::string ext = std::filesystem::path(path).extension().string();
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });

    if (ext == ".r16" || ext == ".raw") {
        std::ifstream f(path, std::ios::binary | std::ios::ate);
        if (!f.is_open()) { outErr = "Cannot open RAW file."; return false; }
        std::streamsize sz = f.tellg();
        if (sz < 2 || (sz & 1) != 0) { outErr = "Invalid 16-bit RAW file size."; return false; }
        f.seekg(0, std::ios::beg);
        size_t count = static_cast<size_t>(sz) / 2;
        outPixels.resize(count);
        f.read(reinterpret_cast<char*>(outPixels.data()), sz);
        if (rawHintW > 0 && rawHintH > 0 && static_cast<size_t>(rawHintW) * rawHintH == count) {
            outW = rawHintW;
            outH = rawHintH;
        }
        else {
            int side = static_cast<int>(std::lround(std::sqrt(static_cast<double>(count))));
            if (static_cast<size_t>(side) * side == count) {
                outW = outH = side;
            }
            else {
                outErr = "Non-square RAW file: enter expected width/height or use 16-bit PNG.";
                outPixels.clear();
                return false;
            }
        }
        outWas16Bit = true;
        return true;
    }

    outWas16Bit = (stbi_is_16_bit(path.c_str()) != 0);
    int w = 0, h = 0, comp = 0;
    stbi_us* data = stbi_load_16(path.c_str(), &w, &h, &comp, 1);
    if (!data || w <= 0 || h <= 0) {
        outErr = std::string("Image load failed: ") + (stbi_failure_reason() ? stbi_failure_reason() : "unknown");
        return false;
    }
    outW = w;
    outH = h;
    outPixels.assign(data, data + static_cast<size_t>(w) * h);
    stbi_image_free(data);
    return true;
}

// Bilinear sample from normalized [0..1] UV in a 16-bit heightmap -> [0..1] float
inline float SampleHeightmapBilinear(const std::vector<uint16_t>& pixels, int w, int h, float u, float v) {
    if (pixels.empty() || w <= 0 || h <= 0) return 0.0f;
    float fx = std::clamp(u, 0.0f, 1.0f) * static_cast<float>(w - 1);
    float fy = std::clamp(v, 0.0f, 1.0f) * static_cast<float>(h - 1);
    int x0 = std::clamp(static_cast<int>(std::floor(fx)), 0, w - 1);
    int y0 = std::clamp(static_cast<int>(std::floor(fy)), 0, h - 1);
    int x1 = (std::min)(x0 + 1, w - 1);
    int y1 = (std::min)(y0 + 1, h - 1);
    float tx = fx - static_cast<float>(x0);
    float ty = fy - static_cast<float>(y0);

    float p00 = pixels[static_cast<size_t>(y0) * w + x0] / 65535.0f;
    float p10 = pixels[static_cast<size_t>(y0) * w + x1] / 65535.0f;
    float p01 = pixels[static_cast<size_t>(y1) * w + x0] / 65535.0f;
    float p11 = pixels[static_cast<size_t>(y1) * w + x1] / 65535.0f;

    float a = p00 + (p10 - p00) * tx;
    float b = p01 + (p11 - p01) * tx;
    return a + (b - a) * ty;
}

} // namespace HeightmapFileIO

} // namespace WorldEditor
