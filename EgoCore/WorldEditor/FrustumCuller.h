#pragma once
#include <directxmath.h>
#include <cmath>

namespace WorldEditor {

struct FrustumCuller {
    // 6 normalized planes: (nx, ny, nz, d) where dot(n, p) + d >= 0 is inside
    DirectX::XMFLOAT4 planes[6] = {};

    // Extracts 6 normalized planes from row-vector (view * proj) matrix (DirectX LH clip: -w<=x,y<=w, 0<=z<=w)
    void Extract(const DirectX::XMMATRIX& viewProjNonTransposed) {
        DirectX::XMFLOAT4X4 m;
        DirectX::XMStoreFloat4x4(&m, viewProjNonTransposed);

        // Left:   col3 + col0
        planes[0] = { m._14 + m._11, m._24 + m._21, m._34 + m._31, m._44 + m._41 };
        // Right:  col3 - col0
        planes[1] = { m._14 - m._11, m._24 - m._21, m._34 - m._31, m._44 - m._41 };
        // Bottom: col3 + col1
        planes[2] = { m._14 + m._12, m._24 + m._22, m._34 + m._32, m._44 + m._42 };
        // Top:    col3 - col1
        planes[3] = { m._14 - m._12, m._24 - m._22, m._34 - m._32, m._44 - m._42 };
        // Near:   col2 (DirectX z >= 0)
        planes[4] = { m._13,         m._23,         m._33,         m._43         };
        // Far:    col3 - col2
        planes[5] = { m._14 - m._13, m._24 - m._23, m._34 - m._33, m._44 - m._43 };

        for (int i = 0; i < 6; ++i) {
            float len = std::sqrt(planes[i].x * planes[i].x + planes[i].y * planes[i].y + planes[i].z * planes[i].z);
            if (len > 1e-6f) {
                planes[i].x /= len;
                planes[i].y /= len;
                planes[i].z /= len;
                planes[i].w /= len;
            }
        }
    }

    bool TestAABB(const DirectX::XMFLOAT3& bmin, const DirectX::XMFLOAT3& bmax) const {
        for (int i = 0; i < 6; ++i) {
            const auto& p = planes[i];
            float px = (p.x >= 0.0f) ? bmax.x : bmin.x;
            float py = (p.y >= 0.0f) ? bmax.y : bmin.y;
            float pz = (p.z >= 0.0f) ? bmax.z : bmin.z;
            if (p.x * px + p.y * py + p.z * pz + p.w < 0.0f) return false;
        }
        return true;
    }

    bool TestSphere(float cx, float cy, float cz, float radius) const {
        for (int i = 0; i < 6; ++i) {
            const auto& p = planes[i];
            if (p.x * cx + p.y * cy + p.z * cz + p.w < -radius) return false;
        }
        return true;
    }
};

} // namespace WorldEditor
