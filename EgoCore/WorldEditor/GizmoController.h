#pragma once
#include <directxmath.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include "imgui.h"
#include "LandscapeRenderer.h"

namespace WorldEditor {

class GizmoController {
public:
    enum class EAxis { None = 0, X, Y, Z, GroundSlide };
    enum class EDragMode { None = 0, TranslateAxis, RotateAxis, GroundSlide };

    int selectedThingIdx = -1;
    bool autoStickToGround = false;
    bool groundSlideMode = false; // simpler move-around keeping base attached to ground
    bool magnetSnap = false;      // Snap AABB faces flush against nearby Things' bounding boxes
    bool autoTiltToGround = false;// Auto-align Thing up/fwd to ground slope using AABB footprint
    float magnetSnapDist = 0.75f; // Max snap distance in meters
    float gridSnap = 0.0f;        // 0 = Off, else meters (0.25, 0.5, 1.0, 2.0)
    float angleSnapDeg = 0.0f;    // 0 = Off, else degrees (15, 45, 90)

    // Aligns a Thing's up/fwd vectors to the terrain slope sampled across its AABB footprint.
    static bool AlignThingToGroundSlope(ObjectRenderer& objs, int thingIdx, const LandscapeRenderer& renderer) {
        auto& things = objs.GetThings();
        if (thingIdx < 0 || thingIdx >= static_cast<int>(things.size())) return false;
        auto& th = things[thingIdx];
        DirectX::XMFLOAT3 bmin, bmax;
        float halfX = 0.6f, halfZ = 0.6f;
        if (objs.GetThingWorldAABB(thingIdx, bmin, bmax)) {
            halfX = std::clamp((bmax.x - bmin.x) * 0.5f, 0.35f, 6.0f);
            halfZ = std::clamp((bmax.z - bmin.z) * 0.5f, 0.35f, 6.0f);
        }
        float cx = th.worldPos.x, cz = th.worldPos.z;
        float hL = th.worldPos.y, hR = th.worldPos.y, hB = th.worldPos.y, hF = th.worldPos.y;
        bool okL = renderer.SampleTerrainHeight(cx - halfX, cz, hL);
        bool okR = renderer.SampleTerrainHeight(cx + halfX, cz, hR);
        bool okB = renderer.SampleTerrainHeight(cx, cz - halfZ, hB);
        bool okF = renderer.SampleTerrainHeight(cx, cz + halfZ, hF);
        if (!okL || !okR || !okB || !okF) return false;

        // DX Y-up surface normal from central differences across the AABB footprint
        float dx = (hR - hL) / (2.0f * halfX);
        float dz = (hF - hB) / (2.0f * halfZ);
        float nx = -dx, ny = 1.0f, nz = -dz;
        float nLen = std::sqrt(nx * nx + ny * ny + nz * nz);
        if (nLen < 1e-5f) return false;
        nx /= nLen; ny /= nLen; nz /= nLen;

        // Convert DX Y-up normal (nx, ny, nz) -> Fable Z-up vector (nx, nz, ny)
        DirectX::XMFLOAT3 newUp = { nx, nz, ny };

        // Project existing Fable forward vector onto plane perpendicular to newUp
        float dot = th.fwd.x * newUp.x + th.fwd.y * newUp.y + th.fwd.z * newUp.z;
        DirectX::XMFLOAT3 newFwd = {
            th.fwd.x - newUp.x * dot,
            th.fwd.y - newUp.y * dot,
            th.fwd.z - newUp.z * dot
        };
        float fLen = std::sqrt(newFwd.x * newFwd.x + newFwd.y * newFwd.y + newFwd.z * newFwd.z);
        if (fLen < 1e-4f) {
            // Fallback tangent if fwd was nearly parallel to newUp
            newFwd = { newUp.z, 0.0f, -newUp.x };
            fLen = std::sqrt(newFwd.x * newFwd.x + newFwd.y * newFwd.y + newFwd.z * newFwd.z);
            if (fLen < 1e-4f) newFwd = { 0.0f, 1.0f, 0.0f };
            else { newFwd.x /= fLen; newFwd.y /= fLen; newFwd.z /= fLen; }
        }
        else {
            newFwd.x /= fLen; newFwd.y /= fLen; newFwd.z /= fLen;
        }
        th.up = newUp;
        th.fwd = newFwd;
        objs.UpdateSingleThingTransform(thingIdx);
        return true;
    }

    // Rotated OBB face-to-face Magnet Snap (#19):
    // Aligns the closest opposite face centers of the dragged Thing's OBB against a neighbor's OBB
    // (flush & centered when parallel; overlapping prism join when angled).
    bool ApplyMagnetSnap(ObjectRenderer& objs, int thingIdx,
                         DirectX::XMFLOAT3& outSnapA, DirectX::XMFLOAT3& outSnapB) const {
        auto& things = objs.GetThings();
        if (thingIdx < 0 || thingIdx >= static_cast<int>(things.size())) return false;
        ObjectRenderer::ThingOBB obbA;
        if (!objs.GetThingOBB(thingIdx, obbA)) return false;

        auto dot3 = [](const DirectX::XMFLOAT3& a, const DirectX::XMFLOAT3& b) {
            return a.x * b.x + a.y * b.y + a.z * b.z;
        };

        float bestDist = magnetSnapDist;
        DirectX::XMFLOAT3 bestDelta = { 0, 0, 0 };
        bool snapped = false;
        auto& th = things[thingIdx];

        for (int i = 0; i < static_cast<int>(things.size()); ++i) {
            if (i == thingIdx) continue;
            const auto& ot = things[i];
            float cdx = ot.worldPos.x - th.worldPos.x;
            float cdz = ot.worldPos.z - th.worldPos.z;
            if (cdx * cdx + cdz * cdz > 400.0f) continue;

            ObjectRenderer::ThingOBB obbB;
            if (!objs.GetThingOBB(i, obbB)) continue;

            // Test all 6 oriented faces of neighbor OBB B (+/- axes[0..2])
            for (int axisB = 0; axisB < 3; ++axisB) {
                for (int signB = -1; signB <= 1; signB += 2) {
                    DirectX::XMFLOAT3 nB = {
                        obbB.axes[axisB].x * signB,
                        obbB.axes[axisB].y * signB,
                        obbB.axes[axisB].z * signB
                    };
                    DirectX::XMFLOAT3 faceCenterB = {
                        obbB.center.x + nB.x * obbB.halfExtents[axisB],
                        obbB.center.y + nB.y * obbB.halfExtents[axisB],
                        obbB.center.z + nB.z * obbB.halfExtents[axisB]
                    };

                    // Pick the face of OBB A that most opposes nB
                    int bestAxisA = 0;
                    int bestSignA = 1;
                    float bestOppDot = -2.0f;
                    for (int axisA = 0; axisA < 3; ++axisA) {
                        float dp = dot3(obbA.axes[axisA], nB);
                        if (-dp > bestOppDot) { bestOppDot = -dp; bestAxisA = axisA; bestSignA = 1; }
                        if ( dp > bestOppDot) { bestOppDot =  dp; bestAxisA = axisA; bestSignA = -1; }
                    }

                    // Place A's opposing face center directly onto B's face center:
                    // If parallel -> flush & middle-centered wall/domino/column; if angled -> clean prism overlap!
                    DirectX::XMFLOAT3 oppVecA = {
                        obbA.axes[bestAxisA].x * bestSignA * obbA.halfExtents[bestAxisA],
                        obbA.axes[bestAxisA].y * bestSignA * obbA.halfExtents[bestAxisA],
                        obbA.axes[bestAxisA].z * bestSignA * obbA.halfExtents[bestAxisA]
                    };
                    DirectX::XMFLOAT3 faceCenterA = {
                        obbA.center.x + oppVecA.x,
                        obbA.center.y + oppVecA.y,
                        obbA.center.z + oppVecA.z
                    };

                    float fx = faceCenterB.x - faceCenterA.x;
                    float fy = faceCenterB.y - faceCenterA.y;
                    float fz = faceCenterB.z - faceCenterA.z;
                    float dist = std::sqrt(fx * fx + fy * fy + fz * fz);
                    if (dist < bestDist) {
                        bestDist = dist;
                        bestDelta = { fx, fy, fz };
                        outSnapA = faceCenterB;
                        outSnapB = obbB.center;
                        snapped = true;
                    }
                }
            }
        }
        if (snapped) {
            th.worldPos.x += bestDelta.x;
            th.worldPos.y += bestDelta.y;
            th.worldPos.z += bestDelta.z;
            objs.UpdateSingleThingTransform(thingIdx);
        }
        return snapped;
    }

    void ClearSelection() {
        selectedThingIdx = -1;
        dragMode_ = EDragMode::None;
        activeAxis_ = EAxis::None;
        hoveredAxis_ = EAxis::None;
    }

    bool IsDragging() const { return dragMode_ != EDragMode::None; }

    void UpdateAndDraw(
        LandscapeRenderer& renderer,
        ImDrawList* dl,
        ImVec2 canvasPos,
        ImVec2 canvasSize,
        bool isHovered)
    {
        auto& objs = renderer.GetObjects();
        auto& things = objs.GetThings();
        if (selectedThingIdx >= static_cast<int>(things.size())) {
            ClearSelection();
        }

        // Ctrl+Z / Ctrl+Shift+Z undo/redo hotkeys (Ctrl+Y is reserved for ToggleRightPanel #2)
        ImGuiIO& io = ImGui::GetIO();
        if (!io.WantTextInput && io.KeyCtrl && dragMode_ == EDragMode::None) {
            if (io.KeyShift && ImGui::IsKeyPressed(ImGuiKey_Z, false)) {
                int idx = objs.Redo();
                if (idx >= 0) selectedThingIdx = idx;
            }
            else if (ImGui::IsKeyPressed(ImGuiKey_Z, false)) {
                int idx = objs.Undo();
                if (idx >= 0) selectedThingIdx = idx;
            }
        }

        DirectX::XMMATRIX view = renderer.GetLastView();
        DirectX::XMMATRIX proj = renderer.GetLastProj();
        DirectX::XMMATRIX vp = DirectX::XMMatrixMultiply(view, proj);
        DirectX::XMMATRIX invVP = DirectX::XMMatrixInverse(nullptr, vp);

        auto projectPoint = [&](const DirectX::XMFLOAT3& p, ImVec2& outScreen) -> bool {
            DirectX::XMVECTOR v = DirectX::XMVectorSet(p.x, p.y, p.z, 1.0f);
            DirectX::XMVECTOR clip = DirectX::XMVector4Transform(v, vp);
            DirectX::XMFLOAT4 c;
            DirectX::XMStoreFloat4(&c, clip);
            if (c.w <= 0.001f) return false;
            float nx = c.x / c.w;
            float ny = c.y / c.w;
            outScreen.x = canvasPos.x + (nx * 0.5f + 0.5f) * canvasSize.x;
            outScreen.y = canvasPos.y + (0.5f - ny * 0.5f) * canvasSize.y;
            return true;
        };

        auto screenToRay = [&](ImVec2 sp, DirectX::XMFLOAT3& outOrigin, DirectX::XMFLOAT3& outDir) {
            float nx = ((sp.x - canvasPos.x) / canvasSize.x) * 2.0f - 1.0f;
            float ny = 1.0f - ((sp.y - canvasPos.y) / canvasSize.y) * 2.0f;
            DirectX::XMVECTOR pNear = DirectX::XMVector3TransformCoord(DirectX::XMVectorSet(nx, ny, 0.0f, 1.0f), invVP);
            DirectX::XMVECTOR pFar  = DirectX::XMVector3TransformCoord(DirectX::XMVectorSet(nx, ny, 1.0f, 1.0f), invVP);
            DirectX::XMVECTOR dir = DirectX::XMVector3Normalize(DirectX::XMVectorSubtract(pFar, pNear));
            DirectX::XMStoreFloat3(&outOrigin, pNear);
            DirectX::XMStoreFloat3(&outDir, dir);
        };

        auto distPointToSeg = [](ImVec2 p, ImVec2 a, ImVec2 b) -> float {
            float abx = b.x - a.x, aby = b.y - a.y;
            float apx = p.x - a.x, apy = p.y - a.y;
            float lenSq = abx * abx + aby * aby;
            float t = (lenSq > 1e-4f) ? std::clamp((apx * abx + apy * aby) / lenSq, 0.0f, 1.0f) : 0.0f;
            float cx = a.x + abx * t - p.x;
            float cy = a.y + aby * t - p.y;
            return std::sqrt(cx * cx + cy * cy);
        };

        auto rotateVecAxis = [](const DirectX::XMFLOAT3& v, const DirectX::XMFLOAT3& axis, float rad) -> DirectX::XMFLOAT3 {
            float c = std::cos(rad), s = std::sin(rad);
            float dot = v.x * axis.x + v.y * axis.y + v.z * axis.z;
            float cx = axis.y * v.z - axis.z * v.y;
            float cy = axis.z * v.x - axis.x * v.z;
            float cz = axis.x * v.y - axis.y * v.x;
            return {
                v.x * c + cx * s + axis.x * dot * (1.0f - c),
                v.y * c + cy * s + axis.y * dot * (1.0f - c),
                v.z * c + cz * s + axis.z * dot * (1.0f - c)
            };
        };

        renderer.suppressRightDragLook = false;
        hoveredAxis_ = EAxis::None;

        ImVec2 sOrigin(0, 0), sX(0, 0), sY(0, 0), sZ(0, 0);
        bool gizmoVisible = false;
        float gizmoLen = 2.0f;

        if (selectedThingIdx >= 0 && selectedThingIdx < static_cast<int>(things.size())) {
            const auto& th = things[selectedThingIdx];
            float dx = th.worldPos.x - renderer.camPos.x;
            float dy = th.worldPos.y - renderer.camPos.y;
            float dz = th.worldPos.z - renderer.camPos.z;
            float dist = std::sqrt(dx * dx + dy * dy + dz * dz);
            gizmoLen = std::clamp(dist * 0.14f, 0.8f, 14.0f);

            bool okO = projectPoint(th.worldPos, sOrigin);
            bool okX = projectPoint({ th.worldPos.x + gizmoLen, th.worldPos.y, th.worldPos.z }, sX);
            bool okY = projectPoint({ th.worldPos.x, th.worldPos.y + gizmoLen, th.worldPos.z }, sY);
            bool okZ = projectPoint({ th.worldPos.x, th.worldPos.y, th.worldPos.z + gizmoLen }, sZ);
            gizmoVisible = okO && (okX || okY || okZ);

            if (gizmoVisible && isHovered && dragMode_ == EDragMode::None) {
                ImVec2 mp = io.MousePos;
                float dCenter = std::hypot(mp.x - sOrigin.x, mp.y - sOrigin.y);
                float dX = okX ? distPointToSeg(mp, sOrigin, sX) : 1e9f;
                float dY = okY ? distPointToSeg(mp, sOrigin, sY) : 1e9f;
                float dZ = okZ ? distPointToSeg(mp, sOrigin, sZ) : 1e9f;

                if (dCenter <= 13.0f) {
                    hoveredAxis_ = EAxis::GroundSlide;
                }
                else {
                    float bestD = 12.0f;
                    if (dX < bestD) { bestD = dX; hoveredAxis_ = EAxis::X; }
                    if (dY < bestD) { bestD = dY; hoveredAxis_ = EAxis::Y; }
                    if (dZ < bestD) { bestD = dZ; hoveredAxis_ = EAxis::Z; }
                }
            }
        }

        // Suppress camera right-drag look whenever hovering or right-dragging a gizmo axis
        if ((hoveredAxis_ == EAxis::X || hoveredAxis_ == EAxis::Y || hoveredAxis_ == EAxis::Z) ||
            dragMode_ == EDragMode::RotateAxis) {
            renderer.suppressRightDragLook = true;
        }

        // Start drag or pick on click (never pick/deselect while any menu/popup is open)
        if (isHovered && dragMode_ == EDragMode::None && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId)) {
            if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
                if (selectedThingIdx >= 0 && hoveredAxis_ != EAxis::None) {
                    auto& th = things[selectedThingIdx];
                    activeAxis_ = hoveredAxis_;
                    dragMode_ = (hoveredAxis_ == EAxis::GroundSlide) ? EDragMode::GroundSlide : EDragMode::TranslateAxis;
                    BeginDragSnapshot(selectedThingIdx, th, renderer, io.MousePos);
                }
                else {
                    DirectX::XMFLOAT3 ro, rd;
                    screenToRay(io.MousePos, ro, rd);
                    // Occlude picking against terrain so clicking ground never selects objects behind hills
                    float terrainT = 1e9f;
                    bool hitTerrain = renderer.RayIntersectTerrain(ro, rd, terrainT);
                    float maxPickDist = hitTerrain ? (terrainT + 0.05f) : 1e9f;
                    int hit = objs.PickThing(ro, rd, renderer.showObjects, renderer.showCreatures, renderer.showMarkers, maxPickDist);
                    selectedThingIdx = hit;
                    // In Ground-Slide mode, immediately allow dragging the newly clicked object across the ground!
                    if (hit >= 0 && groundSlideMode) {
                        activeAxis_ = EAxis::GroundSlide;
                        dragMode_ = EDragMode::GroundSlide;
                        BeginDragSnapshot(hit, things[hit], renderer, io.MousePos);
                    }
                }
            }
            else if (ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
                if (selectedThingIdx >= 0 &&
                    (hoveredAxis_ == EAxis::X || hoveredAxis_ == EAxis::Y || hoveredAxis_ == EAxis::Z)) {
                    auto& th = things[selectedThingIdx];
                    activeAxis_ = hoveredAxis_;
                    dragMode_ = EDragMode::RotateAxis;
                    BeginDragSnapshot(selectedThingIdx, th, renderer, io.MousePos);
                }
            }
        }

        // Active drag update
        if (dragMode_ != EDragMode::None && selectedThingIdx >= 0 && selectedThingIdx < static_cast<int>(things.size())) {
            bool buttonDown = (dragMode_ == EDragMode::RotateAxis)
                ? ImGui::IsMouseDown(ImGuiMouseButton_Right)
                : ImGui::IsMouseDown(ImGuiMouseButton_Left);

            auto& th = things[selectedThingIdx];
            bool ctrlSlow = io.KeyCtrl;
            bool shiftAngleSnap = io.KeyShift;
            float effGridSnap = ctrlSlow ? 0.0f : gridSnap;
            float effAngleSnap = (angleSnapDeg > 0.1f) ? angleSnapDeg : (shiftAngleSnap ? 15.0f : 0.0f);
            bool effStickGround = autoStickToGround;

            if (buttonDown) {
                if (dragMode_ == EDragMode::TranslateAxis) {
                    ImVec2 axisEnd = (activeAxis_ == EAxis::X) ? sX : ((activeAxis_ == EAxis::Y) ? sY : sZ);
                    float sx = axisEnd.x - sOrigin.x;
                    float sy = axisEnd.y - sOrigin.y;
                    float sLen = std::hypot(sx, sy);
                    if (sLen > 4.0f) {
                        float dmx = io.MousePos.x - dragLastMouse_.x;
                        float dmy = io.MousePos.y - dragLastMouse_.y;
                        float projStep = (dmx * sx + dmy * sy) / sLen;
                        float speedMul = ctrlSlow ? 0.15f : 1.0f;
                        dragAccumDelta_ += (projStep / sLen) * gizmoLen * speedMul;
                        float worldDelta = dragAccumDelta_;
                        if (effGridSnap > 0.001f) {
                            worldDelta = std::round(worldDelta / effGridSnap) * effGridSnap;
                        }
                        th.worldPos = dragStartPos_;
                        if (activeAxis_ == EAxis::X) th.worldPos.x += worldDelta;
                        else if (activeAxis_ == EAxis::Y) th.worldPos.y += worldDelta;
                        else if (activeAxis_ == EAxis::Z) th.worldPos.z += worldDelta;

                        if (effStickGround && activeAxis_ != EAxis::Y) {
                            float gh = 0.0f;
                            if (renderer.SampleTerrainHeight(th.worldPos.x, th.worldPos.z, gh)) {
                                th.worldPos.y = gh;
                            }
                        }
                        objs.UpdateSingleThingTransform(selectedThingIdx);
                        if (magnetSnap) {
                            DirectX::XMFLOAT3 snapA, snapB;
                            if (ApplyMagnetSnap(objs, selectedThingIdx, snapA, snapB)) {
                                ImVec2 sA, sB;
                                if (projectPoint(snapA, sA) && projectPoint(snapB, sB)) {
                                    dl->AddLine(sA, sB, IM_COL32(80, 245, 255, 245), 2.5f);
                                    dl->AddCircleFilled(sA, 5.0f, IM_COL32(80, 245, 255, 255));
                                }
                            }
                        }
                        if (autoTiltToGround && activeAxis_ != EAxis::Y) {
                            AlignThingToGroundSlope(objs, selectedThingIdx, renderer);
                        }
                    }
                    dragLastMouse_ = io.MousePos;
                }
                else if (dragMode_ == EDragMode::GroundSlide) {
                    DirectX::XMFLOAT3 ro, rd, pro, prd;
                    screenToRay(io.MousePos, ro, rd);
                    screenToRay(dragLastMouse_, pro, prd);
                    if (std::fabs(rd.y) > 1e-4f && std::fabs(prd.y) > 1e-4f) {
                        float tCur = (dragPlaneY_ - ro.y) / rd.y;
                        float tPrev = (dragPlaneY_ - pro.y) / prd.y;
                        if (tCur > 0.0f && tCur < 4000.0f && tPrev > 0.0f && tPrev < 4000.0f) {
                            float speedMul = ctrlSlow ? 0.15f : 1.0f;
                            float dxW = ((ro.x + rd.x * tCur) - (pro.x + prd.x * tPrev)) * speedMul;
                            float dzW = ((ro.z + rd.z * tCur) - (pro.z + prd.z * tPrev)) * speedMul;
                            dragAccumGroundX_ += dxW;
                            dragAccumGroundZ_ += dzW;
                            float wx = dragStartPos_.x + dragAccumGroundX_;
                            float wz = dragStartPos_.z + dragAccumGroundZ_;
                            if (effGridSnap > 0.001f) {
                                wx = std::round(wx / effGridSnap) * effGridSnap;
                                wz = std::round(wz / effGridSnap) * effGridSnap;
                            }
                            th.worldPos.x = wx;
                            th.worldPos.z = wz;
                            float gh = 0.0f;
                            if (renderer.SampleTerrainHeight(wx, wz, gh)) {
                                th.worldPos.y = gh + dragGroundOffset_;
                            }
                            objs.UpdateSingleThingTransform(selectedThingIdx);
                            if (magnetSnap) {
                                DirectX::XMFLOAT3 snapA, snapB;
                                if (ApplyMagnetSnap(objs, selectedThingIdx, snapA, snapB)) {
                                    ImVec2 sA, sB;
                                    if (projectPoint(snapA, sA) && projectPoint(snapB, sB)) {
                                        dl->AddLine(sA, sB, IM_COL32(80, 245, 255, 245), 2.5f);
                                        dl->AddCircleFilled(sA, 5.0f, IM_COL32(80, 245, 255, 255));
                                    }
                                }
                            }
                            if (autoTiltToGround) {
                                AlignThingToGroundSlope(objs, selectedThingIdx, renderer);
                            }
                        }
                    }
                    dragLastMouse_ = io.MousePos;
                }
                else if (dragMode_ == EDragMode::RotateAxis) {
                    float dxPx = io.MousePos.x - dragStartMouse_.x;
                    float rad = dxPx * 0.012f;
                    if (effAngleSnap > 0.1f) {
                        float stepRad = effAngleSnap * 3.14159265f / 180.0f;
                        rad = std::round(rad / stepRad) * stepRad;
                    }
                    lastRotateRad_ = rad;
                    // Map DX Y-up gizmo axis to Fable Z-up axis (DX X->Fable X, DX Y->Fable Z, DX Z->Fable Y)
                    DirectX::XMFLOAT3 fableAxis = { 0.0f, 0.0f, 1.0f };
                    if (activeAxis_ == EAxis::X) fableAxis = { 1.0f, 0.0f, 0.0f };
                    else if (activeAxis_ == EAxis::Y) fableAxis = { 0.0f, 0.0f, 1.0f };
                    else if (activeAxis_ == EAxis::Z) fableAxis = { 0.0f, 1.0f, 0.0f };

                    th.fwd = rotateVecAxis(dragStartFwd_, fableAxis, rad);
                    th.up  = rotateVecAxis(dragStartUp_,  fableAxis, rad);
                    objs.UpdateSingleThingTransform(selectedThingIdx);
                }
            }
            else {
                // Commit undo entry if transform actually changed
                bool changed =
                    std::fabs(th.worldPos.x - dragStartPos_.x) > 1e-4f ||
                    std::fabs(th.worldPos.y - dragStartPos_.y) > 1e-4f ||
                    std::fabs(th.worldPos.z - dragStartPos_.z) > 1e-4f ||
                    std::fabs(th.fwd.x - dragStartFwd_.x) > 1e-4f ||
                    std::fabs(th.fwd.y - dragStartFwd_.y) > 1e-4f ||
                    std::fabs(th.fwd.z - dragStartFwd_.z) > 1e-4f ||
                    std::fabs(th.up.x - dragStartUp_.x) > 1e-4f ||
                    std::fabs(th.up.y - dragStartUp_.y) > 1e-4f ||
                    std::fabs(th.up.z - dragStartUp_.z) > 1e-4f;
                if (changed) {
                    ObjectRenderer::UndoTransform u;
                    u.thingIndex = selectedThingIdx;
                    u.oldPos = dragStartPos_; u.oldFwd = dragStartFwd_; u.oldUp = dragStartUp_; u.oldScale = dragStartScale_;
                    u.newPos = th.worldPos;   u.newFwd = th.fwd;        u.newUp = th.up;        u.newScale = th.thingScale;
                    objs.PushUndo(u);
                }
                dragMode_ = EDragMode::None;
                activeAxis_ = EAxis::None;
            }
        }

        // Draw 3D Gizmo overlay on top of the viewport
        if (gizmoVisible && selectedThingIdx >= 0 && selectedThingIdx < static_cast<int>(things.size())) {
            const auto& th = things[selectedThingIdx];
            projectPoint(th.worldPos, sOrigin);
            bool okX = projectPoint({ th.worldPos.x + gizmoLen, th.worldPos.y, th.worldPos.z }, sX);
            bool okY = projectPoint({ th.worldPos.x, th.worldPos.y + gizmoLen, th.worldPos.z }, sY);
            bool okZ = projectPoint({ th.worldPos.x, th.worldPos.y, th.worldPos.z + gizmoLen }, sZ);

            auto drawAxis = [&](bool ok, ImVec2 tip, EAxis ax, ImU32 baseCol, const char* lbl) {
                if (!ok) return;
                bool hi = (activeAxis_ == ax) || (dragMode_ == EDragMode::None && hoveredAxis_ == ax);
                ImU32 col = hi ? IM_COL32(255, 235, 95, 255) : baseCol;
                float thick = hi ? 4.0f : 2.6f;
                dl->AddLine(sOrigin, tip, col, thick);
                dl->AddCircleFilled(tip, hi ? 6.0f : 4.5f, col);
                dl->AddText(ImVec2(tip.x + 6.0f, tip.y - 7.0f), col, lbl);
            };

            drawAxis(okX, sX, EAxis::X, IM_COL32(235, 75, 75, 245),  "X");
            drawAxis(okY, sY, EAxis::Y, IM_COL32(85, 225, 110, 245), "Y (Up)");
            drawAxis(okZ, sZ, EAxis::Z, IM_COL32(85, 155, 245, 245), "Z");

            bool hiCenter = (activeAxis_ == EAxis::GroundSlide) || (dragMode_ == EDragMode::None && hoveredAxis_ == EAxis::GroundSlide);
            ImU32 cCol = hiCenter ? IM_COL32(255, 240, 120, 255) : IM_COL32(225, 185, 75, 230);
            dl->AddCircleFilled(sOrigin, hiCenter ? 8.5f : 6.5f, IM_COL32(25, 25, 30, 200));
            dl->AddCircle(sOrigin, hiCenter ? 8.5f : 6.5f, cCol, 16, 2.2f);

            if (dragMode_ == EDragMode::RotateAxis) {
                // Draw 3D rotation angle circle + 15-degree tick marks + swept angle indicator (#8)
                DirectX::XMFLOAT3 uAxis = { 1.0f, 0.0f, 0.0f }, vAxis = { 0.0f, 0.0f, 1.0f };
                ImU32 ringCol = IM_COL32(85, 225, 110, 235);
                if (activeAxis_ == EAxis::X) {
                    uAxis = { 0.0f, 1.0f, 0.0f }; vAxis = { 0.0f, 0.0f, 1.0f };
                    ringCol = IM_COL32(235, 95, 95, 235);
                }
                else if (activeAxis_ == EAxis::Z) {
                    uAxis = { 1.0f, 0.0f, 0.0f }; vAxis = { 0.0f, 1.0f, 0.0f };
                    ringCol = IM_COL32(95, 165, 250, 235);
                }
                float ringR = gizmoLen * 0.92f;
                const int kSegs = 48;
                ImVec2 prevP;
                bool prevOk = false;
                for (int si = 0; si <= kSegs; ++si) {
                    float a = (static_cast<float>(si) / static_cast<float>(kSegs)) * 6.2831853f;
                    float ca = std::cos(a), sa = std::sin(a);
                    DirectX::XMFLOAT3 wp = {
                        th.worldPos.x + (uAxis.x * ca + vAxis.x * sa) * ringR,
                        th.worldPos.y + (uAxis.y * ca + vAxis.y * sa) * ringR,
                        th.worldPos.z + (uAxis.z * ca + vAxis.z * sa) * ringR
                    };
                    ImVec2 sp;
                    bool ok = projectPoint(wp, sp);
                    if (ok && prevOk) dl->AddLine(prevP, sp, ringCol, 2.0f);
                    prevP = sp;
                    prevOk = ok;
                }
                for (int ti = 0; ti < 24; ++ti) {
                    float a = static_cast<float>(ti) * (15.0f * 3.14159265f / 180.0f);
                    float ca = std::cos(a), sa = std::sin(a);
                    bool major = (ti % 3) == 0;
                    float rIn = ringR * (major ? 0.80f : 0.90f);
                    DirectX::XMFLOAT3 p0 = {
                        th.worldPos.x + (uAxis.x * ca + vAxis.x * sa) * rIn,
                        th.worldPos.y + (uAxis.y * ca + vAxis.y * sa) * rIn,
                        th.worldPos.z + (uAxis.z * ca + vAxis.z * sa) * rIn
                    };
                    DirectX::XMFLOAT3 p1 = {
                        th.worldPos.x + (uAxis.x * ca + vAxis.x * sa) * ringR,
                        th.worldPos.y + (uAxis.y * ca + vAxis.y * sa) * ringR,
                        th.worldPos.z + (uAxis.z * ca + vAxis.z * sa) * ringR
                    };
                    ImVec2 s0, s1;
                    if (projectPoint(p0, s0) && projectPoint(p1, s1)) {
                        dl->AddLine(s0, s1, major ? IM_COL32(255, 235, 110, 240) : IM_COL32(220, 225, 235, 165), major ? 2.0f : 1.2f);
                    }
                }
                DirectX::XMFLOAT3 pZero = { th.worldPos.x + uAxis.x * ringR, th.worldPos.y + uAxis.y * ringR, th.worldPos.z + uAxis.z * ringR };
                float ca = std::cos(lastRotateRad_), sa = std::sin(lastRotateRad_);
                DirectX::XMFLOAT3 pCur = {
                    th.worldPos.x + (uAxis.x * ca + vAxis.x * sa) * ringR,
                    th.worldPos.y + (uAxis.y * ca + vAxis.y * sa) * ringR,
                    th.worldPos.z + (uAxis.z * ca + vAxis.z * sa) * ringR
                };
                ImVec2 sZ0, sCur;
                if (projectPoint(pZero, sZ0)) dl->AddLine(sOrigin, sZ0, IM_COL32(200, 200, 210, 150), 1.5f);
                if (projectPoint(pCur, sCur)) {
                    dl->AddLine(sOrigin, sCur, IM_COL32(255, 235, 85, 255), 3.0f);
                    dl->AddCircleFilled(sCur, 5.0f, IM_COL32(255, 235, 85, 255));
                }

                float deg = lastRotateRad_ * (180.0f / 3.14159265f);
                char tipBuf[128];
                snprintf(tipBuf, sizeof(tipBuf), "ROTATE: %+.1f deg%s", deg, (io.KeyShift || io.KeyCtrl) ? " [15 deg SNAP]" : " (Hold Shift: 15 deg snap)");
                dl->AddText(ImVec2(sOrigin.x + 14.0f, sOrigin.y + 12.0f), IM_COL32(255, 235, 120, 255), tipBuf);
            }
            else if (dragMode_ != EDragMode::None) {
                const char* modeTxt = (dragMode_ == EDragMode::GroundSlide) ? "GROUND SLIDE" : "MOVING";
                char tipBuf[160];
                snprintf(tipBuf, sizeof(tipBuf), "%s%s | (%.2f, %.2f, %.2f)",
                    modeTxt, io.KeyCtrl ? " [SLOW]" : "",
                    th.worldPos.x, th.worldPos.y, th.worldPos.z);
                dl->AddText(ImVec2(sOrigin.x + 14.0f, sOrigin.y + 12.0f), IM_COL32(255, 235, 120, 255), tipBuf);
            }
        }
    }

private:
    void BeginDragSnapshot(int idx, const ObjectRenderer::SceneThing& th, const LandscapeRenderer& renderer, ImVec2 mousePos) {
        (void)idx;
        dragStartMouse_ = mousePos;
        dragLastMouse_ = mousePos;
        dragAccumDelta_ = 0.0f;
        dragAccumGroundX_ = 0.0f;
        dragAccumGroundZ_ = 0.0f;
        dragStartPos_ = th.worldPos;
        dragStartFwd_ = th.fwd;
        dragStartUp_ = th.up;
        dragStartScale_ = th.thingScale;
        lastRotateRad_ = 0.0f;
        dragPlaneY_ = th.worldPos.y;
        float gh = th.worldPos.y;
        if (renderer.SampleTerrainHeight(th.worldPos.x, th.worldPos.z, gh)) {
            dragGroundOffset_ = autoStickToGround ? 0.0f : (th.worldPos.y - gh);
        }
        else {
            dragGroundOffset_ = 0.0f;
        }
    }

    EDragMode dragMode_ = EDragMode::None;
    EAxis activeAxis_ = EAxis::None;
    EAxis hoveredAxis_ = EAxis::None;
    float lastRotateRad_ = 0.0f;
    ImVec2 dragStartMouse_ = { 0, 0 };
    ImVec2 dragLastMouse_ = { 0, 0 };
    float dragAccumDelta_ = 0.0f;
    float dragAccumGroundX_ = 0.0f;
    float dragAccumGroundZ_ = 0.0f;
    DirectX::XMFLOAT3 dragStartPos_ = {};
    DirectX::XMFLOAT3 dragStartFwd_ = {};
    DirectX::XMFLOAT3 dragStartUp_ = {};
    float dragStartScale_ = 1.0f;
    float dragPlaneY_ = 0.0f;
    float dragGroundOffset_ = 0.0f;
};

} // namespace WorldEditor
