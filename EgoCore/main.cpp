#ifndef MA_COINIT_VALUE
#define MA_COINIT_VALUE 2 /* COINIT_APARTMENTTHREADED */
#endif
#define MINIAUDIO_IMPLEMENTATION
#include "miniaudio.h"
#include "imgui.h"
#include "imgui_impl_win32.h"
#include "imgui_impl_dx11.h"
#include <d3d11.h>
#include <tchar.h>
#include <filesystem>
#include <iostream>
#include <wrl/client.h>
#include "BankExplorer.h"
#include "resource.h"

#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "d3dcompiler.lib")
#pragma comment(linker, "/SUBSYSTEM:windows /ENTRY:mainCRTStartup")

ID3D11Device* g_pd3dDevice = nullptr;
ID3D11DeviceContext* g_pd3dDeviceContext = nullptr;
IDXGISwapChain* g_pSwapChain = nullptr;
ID3D11RenderTargetView* g_mainRenderTargetView = nullptr;
int g_VSyncInterval = 1; // 0 = Off, 1 = 1x VSync, 2 = 2x VSync (half), 3 = 3x VSync (third)
ImFont* g_EditorFont = nullptr;
ImFont* g_CodeFont = nullptr;

MainMenuAudio g_MenuAudio;
ImTextureID g_MusicOnTexture = 0;
ImTextureID g_MusicOffTexture = 0;
ImTextureID g_SearchTexture = 0;
ImTextureID g_SaveTexture = 0;
ImTextureID g_DeleteTexture = 0;
ImTextureID g_CopyTexture = 0;
ImTextureID g_PlayTexture = 0;
ImTextureID g_PauseTexture = 0;
ImTextureID g_StopTexture = 0;
ImTextureID g_PreviousTexture = 0;
ImTextureID g_NextTexture = 0;
ImTextureID g_LoopTexture = 0;
ImTextureID g_ImportTexture = 0;
ImTextureID g_ExportTexture = 0;
ImTextureID g_AddTexture = 0;
ImTextureID g_ResizeTexture = 0;
ImTextureID g_ZoomInTexture = 0;
ImTextureID g_ZoomOutTexture = 0;
ImTextureID g_ChangeTexture = 0;
ImTextureID g_SettingsTexture = 0;
ImTextureID g_CompileTexture = 0;
ImTextureID g_WorldModeTexture = 0;
ImTextureID g_HeightModeTexture = 0;
ImTextureID g_WaterModeTexture = 0;
ImTextureID g_EngineThemeModeTexture = 0;
ImTextureID g_SurveyModeTexture = 0;
ImTextureID g_ThingModeTexture = 0;
ImTextureID g_LightingModeTexture = 0;
ImTextureID g_FloraModeTexture = 0;
ImTextureID g_CutsceneModeTexture = 0;
ImTextureID g_LoadTexture = 0;
ImTextureID g_UnloadTexture = 0;
ImTextureID g_UndoTexture = 0;
ImTextureID g_RedoTexture = 0;

bool CreateDeviceD3D(HWND hWnd);
void CleanupDeviceD3D();
void CreateRenderTarget();
void CleanupRenderTarget();
LRESULT WINAPI WndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

ID3D11ShaderResourceView* g_BackgroundTexture = nullptr;
int g_BgWidth = 0;
int g_BgHeight = 0;
ImFont* g_TitleFont = nullptr;

ID3D11ShaderResourceView* g_ModManagerBgTexture = nullptr;
int g_ModManagerBgWidth = 0;
int g_ModManagerBgHeight = 0;

ID3D11ShaderResourceView* g_CloudTexture = nullptr;
int g_CloudWidth = 0;
int g_CloudHeight = 0;

bool LoadTextureFromFile(const char* filename, ID3D11Device* d3dDevice, ID3D11ShaderResourceView** out_srv, int* out_width, int* out_height, float alphaBoost = 1.0f) {
    int image_width = 0;
    int image_height = 0;
    unsigned char* image_data = stbi_load(filename, &image_width, &image_height, NULL, 4);
    if (image_data == NULL) return false;
    if (alphaBoost != 1.0f) {
        int pixelCount = image_width * image_height;
        for (int i = 0; i < pixelCount; i++) {
            unsigned char* a = &image_data[i * 4 + 3];
            float boosted = (float)(*a) * alphaBoost;
            *a = (unsigned char)(boosted > 255.0f ? 255.0f : boosted);
        }
    }

    D3D11_TEXTURE2D_DESC desc;
    ZeroMemory(&desc, sizeof(desc));
    desc.Width = image_width;
    desc.Height = image_height;
    desc.MipLevels = 0; // 0 = allocate full mipmap chain
    desc.ArraySize = 1;
    desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.Usage = D3D11_USAGE_DEFAULT;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
    desc.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;
    desc.CPUAccessFlags = 0;

    ID3D11Texture2D* pTexture = NULL;
    HRESULT hr = d3dDevice->CreateTexture2D(&desc, NULL, &pTexture);
    if (SUCCEEDED(hr) && pTexture) {
        ID3D11DeviceContext* pContext = nullptr;
        d3dDevice->GetImmediateContext(&pContext);
        pContext->UpdateSubresource(pTexture, 0, NULL, image_data, desc.Width * 4, 0);

        D3D11_SHADER_RESOURCE_VIEW_DESC srvDesc;
        ZeroMemory(&srvDesc, sizeof(srvDesc));
        srvDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        srvDesc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
        srvDesc.Texture2D.MipLevels = (UINT)-1;
        srvDesc.Texture2D.MostDetailedMip = 0;
        d3dDevice->CreateShaderResourceView(pTexture, &srvDesc, out_srv);
        pContext->GenerateMips(*out_srv);
        pContext->Release();
        pTexture->Release();
    }
    else {
        // Fallback to single mip level if render target / autogen is unsupported
        desc.MipLevels = 1;
        desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        desc.MiscFlags = 0;
        D3D11_SUBRESOURCE_DATA subResource;
        subResource.pSysMem = image_data;
        subResource.SysMemPitch = desc.Width * 4;
        subResource.SysMemSlicePitch = 0;
        d3dDevice->CreateTexture2D(&desc, &subResource, &pTexture);

        D3D11_SHADER_RESOURCE_VIEW_DESC srvDesc;
        ZeroMemory(&srvDesc, sizeof(srvDesc));
        srvDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        srvDesc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
        srvDesc.Texture2D.MipLevels = 1;
        srvDesc.Texture2D.MostDetailedMip = 0;
        d3dDevice->CreateShaderResourceView(pTexture, &srvDesc, out_srv);
        if (pTexture) pTexture->Release();
    }

    *out_width = image_width;
    *out_height = image_height;
    stbi_image_free(image_data);

    return true;
}

int main(int, char**) {
    HRESULT hrCom = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    //InitDebugConsole();
    WNDCLASSEXW wc = { sizeof(wc), CS_CLASSDC, WndProc, 0L, 0L, GetModuleHandle(nullptr), nullptr, nullptr, nullptr, nullptr, L"FableTool", nullptr };

    wc.hIcon = LoadIcon(wc.hInstance, MAKEINTRESOURCE(IDI_MAIN_ICON));
    wc.hIconSm = LoadIcon(wc.hInstance, MAKEINTRESOURCE(IDI_MAIN_ICON));

    ::RegisterClassExW(&wc);
    HWND hwnd = ::CreateWindowW(wc.lpszClassName, L"EgoCore", WS_OVERLAPPEDWINDOW, 100, 100, 1000, 800, nullptr, nullptr, wc.hInstance, nullptr);

    if (!CreateDeviceD3D(hwnd)) { CleanupDeviceD3D(); ::UnregisterClassW(wc.lpszClassName, wc.hInstance); return 1; }
    ::ShowWindow(hwnd, SW_SHOWMAXIMIZED);
    ::UpdateWindow(hwnd);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO(); (void)io;
    ImGui::StyleColorsDark();

    ImGui_ImplWin32_Init(hwnd);
    ImGui_ImplDX11_Init(g_pd3dDevice, g_pd3dDeviceContext);

    if (std::filesystem::exists("Assets/Font.ttf")) {
        g_EditorFont = io.Fonts->AddFontFromFileTTF("Assets/Font.ttf", 18.0f);
    }
    else {
        g_EditorFont = io.Fonts->AddFontDefault();
    }

    if (std::filesystem::exists("Assets/TitleFont.ttf")) {
        g_TitleFont = io.Fonts->AddFontFromFileTTF("Assets/TitleFont.ttf", 32.0f);
    }

    if (std::filesystem::exists("Assets/CodeFont.ttf")) {
        g_CodeFont = io.Fonts->AddFontFromFileTTF("Assets/CodeFont.ttf", 18.0f);
    }

    if (std::filesystem::exists("Assets/WorldMap.png")) {
        LoadTextureFromFile("Assets/WorldMap.png", g_pd3dDevice, &g_BackgroundTexture, &g_BgWidth, &g_BgHeight);
    }

    if (std::filesystem::exists("Assets/ModManagerBackground.png")) {
        LoadTextureFromFile("Assets/ModManagerBackground.png", g_pd3dDevice, &g_ModManagerBgTexture, &g_ModManagerBgWidth, &g_ModManagerBgHeight);
    }

    if (std::filesystem::exists("Assets/Cloud.png")) {
        LoadTextureFromFile("Assets/Cloud.png", g_pd3dDevice, &g_CloudTexture, &g_CloudWidth, &g_CloudHeight, 4.0f);
    }

    int iconWidth = 0, iconHeight = 0;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> srvMusicOn, srvMusicOff, srvSearch, srvSave, srvDelete, srvCopy;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> srvPlay, srvPause, srvStop, srvPrev, srvNext, srvLoop, srvImport;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> srvExport, srvAdd, srvResize, srvZoomIn, srvZoomOut, srvChange, srvSettings, srvCompile;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> srvWorldMode, srvHeightMode, srvWaterMode, srvEngineThemeMode, srvSurveyMode, srvThingMode, srvLightingMode, srvFloraMode, srvCutsceneMode;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> srvLoad, srvUnload, srvUndo, srvRedo;

    auto LoadIcon = [&](const char* path, Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>& srv, ImTextureID& targetTex) {
        if (std::filesystem::exists(path)) {
            if (LoadTextureFromFile(path, g_pd3dDevice, srv.GetAddressOf(), &iconWidth, &iconHeight)) {
                targetTex = (ImTextureID)srv.Get();
            }
        }
    };

    LoadIcon("Assets/MusicOn.png", srvMusicOn, g_MusicOnTexture);
    LoadIcon("Assets/MusicOff.png", srvMusicOff, g_MusicOffTexture);
    LoadIcon("Assets/Search.png", srvSearch, g_SearchTexture);
    LoadIcon("Assets/Save.png", srvSave, g_SaveTexture);
    LoadIcon("Assets/Delete.png", srvDelete, g_DeleteTexture);
    LoadIcon("Assets/Copy.png", srvCopy, g_CopyTexture);
    LoadIcon("Assets/Play.png", srvPlay, g_PlayTexture);
    LoadIcon("Assets/Pause.png", srvPause, g_PauseTexture);
    LoadIcon("Assets/Stop.png", srvStop, g_StopTexture);
    LoadIcon("Assets/Previous.png", srvPrev, g_PreviousTexture);
    LoadIcon("Assets/Next.png", srvNext, g_NextTexture);
    LoadIcon("Assets/Loop.png", srvLoop, g_LoopTexture);
    LoadIcon("Assets/Import.png", srvImport, g_ImportTexture);
    LoadIcon("Assets/Export.png", srvExport, g_ExportTexture);
    LoadIcon("Assets/Add.png", srvAdd, g_AddTexture);
    LoadIcon("Assets/Resize.png", srvResize, g_ResizeTexture);
    LoadIcon("Assets/ZoomIn.png", srvZoomIn, g_ZoomInTexture);
    LoadIcon("Assets/ZoomOut.png", srvZoomOut, g_ZoomOutTexture);
    LoadIcon("Assets/Change.png", srvChange, g_ChangeTexture);
    LoadIcon("Assets/Settings.png", srvSettings, g_SettingsTexture);
    LoadIcon("Assets/Compile.png", srvCompile, g_CompileTexture);
    LoadIcon("Assets/WorldMode.png", srvWorldMode, g_WorldModeTexture);
    LoadIcon("Assets/HeightMode.png", srvHeightMode, g_HeightModeTexture);
    LoadIcon("Assets/WaterMode.png", srvWaterMode, g_WaterModeTexture);
    LoadIcon("Assets/EngineThemeMode.png", srvEngineThemeMode, g_EngineThemeModeTexture);
    LoadIcon("Assets/SurveyMode.png", srvSurveyMode, g_SurveyModeTexture);
    LoadIcon("Assets/ThingMode.png", srvThingMode, g_ThingModeTexture);
    LoadIcon("Assets/LightingMode.png", srvLightingMode, g_LightingModeTexture);
    LoadIcon("Assets/FloraMode.png", srvFloraMode, g_FloraModeTexture);
    LoadIcon("Assets/CutsceneMode.png", srvCutsceneMode, g_CutsceneModeTexture);
    LoadIcon("Assets/Load.png", srvLoad, g_LoadTexture);
    LoadIcon("Assets/Unload.png", srvUnload, g_UnloadTexture);
    LoadIcon("Assets/Undo.png", srvUndo, g_UndoTexture);
    LoadIcon("Assets/Redo.png", srvRedo, g_RedoTexture);

    bool done = false;
    while (!done) {
        MSG msg;
        while (::PeekMessage(&msg, nullptr, 0U, 0U, PM_REMOVE)) {
            ::TranslateMessage(&msg);
            ::DispatchMessage(&msg);
            if (msg.message == WM_QUIT) done = true;
        }
        if (done) break;

        ImGui_ImplDX11_NewFrame();
        ImGui_ImplWin32_NewFrame();
        ImGui::NewFrame();

        ImGui::SetNextWindowPos(ImVec2(0, 0));
        ImGui::SetNextWindowSize(io.DisplaySize);
        ImGui::Begin("Main", nullptr,
            ImGuiWindowFlags_NoTitleBar |
            ImGuiWindowFlags_NoResize |
            ImGuiWindowFlags_NoMove |
            ImGuiWindowFlags_NoBringToFrontOnFocus |
            ImGuiWindowFlags_NoBackground);
        DrawBankExplorer();

        ImGui::End();

        ImGui::Render();
        const float clear_color[4] = { 0.1f, 0.1f, 0.1f, 1.00f };
        g_pd3dDeviceContext->OMSetRenderTargets(1, &g_mainRenderTargetView, nullptr);
        g_pd3dDeviceContext->ClearRenderTargetView(g_mainRenderTargetView, clear_color);
        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
        int syncInt = (g_VSyncInterval < 0) ? 0 : (g_VSyncInterval > 4 ? 4 : g_VSyncInterval);
        // Accurate frame pacing: 0=Off, 1=1x VSync (full refresh, e.g. 90), 2=60 fps (or 2/3), 3=45 fps (1/2), 4=30 fps (1/3)
        static LARGE_INTEGER qpcFreq = {};
        static LARGE_INTEGER lastPresentTick = {};
        static double monitorHz = 60.0;
        if (qpcFreq.QuadPart == 0) {
            QueryPerformanceFrequency(&qpcFreq);
            QueryPerformanceCounter(&lastPresentTick);
            DEVMODEW dm = {};
            dm.dmSize = sizeof(dm);
            if (EnumDisplaySettingsW(nullptr, ENUM_CURRENT_SETTINGS, &dm) && dm.dmDisplayFrequency >= 24) {
                monitorHz = static_cast<double>(dm.dmDisplayFrequency);
            }
        }
        // Only use hardware Present(1) for 1x VSync; for 2x/3x/4x use Present(0) + exact QPC pacing so 90Hz -> 60/45/30 cleanly
        g_pSwapChain->Present(syncInt == 1 ? 1u : 0u, 0);
        if (syncInt >= 2 && qpcFreq.QuadPart > 0) {
            double targetFps = monitorHz;
            if (syncInt == 2)      targetFps = (monitorHz > 65.0) ? (monitorHz * (2.0 / 3.0)) : (monitorHz * 0.5);
            else if (syncInt == 3) targetFps = monitorHz * 0.5;
            else if (syncInt == 4) targetFps = monitorHz / 3.0;
            if (targetFps < 15.0) targetFps = 15.0;
            double targetSec = 1.0 / targetFps;
            LARGE_INTEGER now;
            QueryPerformanceCounter(&now);
            double elapsed = static_cast<double>(now.QuadPart - lastPresentTick.QuadPart) / static_cast<double>(qpcFreq.QuadPart);
            if (elapsed < targetSec) {
                double remMs = (targetSec - elapsed) * 1000.0;
                if (remMs > 2.0) ::Sleep(static_cast<DWORD>(remMs - 1.5));
                do {
                    QueryPerformanceCounter(&now);
                    elapsed = static_cast<double>(now.QuadPart - lastPresentTick.QuadPart) / static_cast<double>(qpcFreq.QuadPart);
                } while (elapsed < targetSec);
            }
            lastPresentTick = now;
        }
        else {
            QueryPerformanceCounter(&lastPresentTick);
        }
    }

    srvMusicOn.Reset(); srvMusicOff.Reset(); srvSearch.Reset(); srvSave.Reset(); srvDelete.Reset(); srvCopy.Reset();
    srvPlay.Reset(); srvPause.Reset(); srvStop.Reset(); srvPrev.Reset(); srvNext.Reset(); srvLoop.Reset(); srvImport.Reset();
    srvExport.Reset(); srvAdd.Reset(); srvResize.Reset(); srvZoomIn.Reset(); srvZoomOut.Reset();
    srvChange.Reset(); srvSettings.Reset(); srvCompile.Reset();
    srvWorldMode.Reset(); srvHeightMode.Reset(); srvWaterMode.Reset();
    srvEngineThemeMode.Reset(); srvSurveyMode.Reset(); srvThingMode.Reset();
    srvLoad.Reset(); srvUnload.Reset(); srvUndo.Reset(); srvRedo.Reset();

    if (g_BackgroundTexture) { g_BackgroundTexture->Release(); g_BackgroundTexture = nullptr; }
    if (g_ModManagerBgTexture) { g_ModManagerBgTexture->Release(); g_ModManagerBgTexture = nullptr; }
    if (g_CloudTexture) { g_CloudTexture->Release(); g_CloudTexture = nullptr; }
    if (g_FontAtlasSRV) { g_FontAtlasSRV->Release(); g_FontAtlasSRV = nullptr; }

    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
    CleanupDeviceD3D();
    ::DestroyWindow(hwnd);
    ::UnregisterClassW(wc.lpszClassName, wc.hInstance);
    if (SUCCEEDED(hrCom)) {
        CoUninitialize();
    }
    return 0;
}

bool CreateDeviceD3D(HWND hWnd) {
    DXGI_SWAP_CHAIN_DESC sd; ZeroMemory(&sd, sizeof(sd));
    sd.BufferCount = 2; sd.BufferDesc.Width = 0; sd.BufferDesc.Height = 0;
    sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.BufferDesc.RefreshRate.Numerator = 60; sd.BufferDesc.RefreshRate.Denominator = 1;
    sd.Flags = DXGI_SWAP_CHAIN_FLAG_ALLOW_MODE_SWITCH; sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.OutputWindow = hWnd; sd.SampleDesc.Count = 1; sd.SampleDesc.Quality = 0;
    sd.Windowed = TRUE; sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
    UINT createDeviceFlags = 0; D3D_FEATURE_LEVEL featureLevel;
    const D3D_FEATURE_LEVEL featureLevelArray[2] = { D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_0, };
    if (D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, createDeviceFlags, featureLevelArray, 2, D3D11_SDK_VERSION, &sd, &g_pSwapChain, &g_pd3dDevice, &featureLevel, &g_pd3dDeviceContext) != S_OK) return false;
    // Eliminate multi-frame GPU driver input lag at lower VSync intervals (#14)
    {
        IDXGIDevice1* dxgiDev1 = nullptr;
        if (SUCCEEDED(g_pd3dDevice->QueryInterface(__uuidof(IDXGIDevice1), reinterpret_cast<void**>(&dxgiDev1))) && dxgiDev1) {
            dxgiDev1->SetMaximumFrameLatency(1);
            dxgiDev1->Release();
        }
    }
    CreateRenderTarget(); return true;
}
void CleanupDeviceD3D() { CleanupRenderTarget(); if (g_pSwapChain) { g_pSwapChain->Release(); g_pSwapChain = nullptr; } if (g_pd3dDeviceContext) { g_pd3dDeviceContext->Release(); g_pd3dDeviceContext = nullptr; } if (g_pd3dDevice) { g_pd3dDevice->Release(); g_pd3dDevice = nullptr; } }
void CreateRenderTarget() { ID3D11Texture2D* pBackBuffer; g_pSwapChain->GetBuffer(0, IID_PPV_ARGS(&pBackBuffer)); g_pd3dDevice->CreateRenderTargetView(pBackBuffer, nullptr, &g_mainRenderTargetView); pBackBuffer->Release(); }
void CleanupRenderTarget() { if (g_mainRenderTargetView) { g_mainRenderTargetView->Release(); g_mainRenderTargetView = nullptr; } }

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

LRESULT WINAPI WndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (ImGui_ImplWin32_WndProcHandler(hWnd, msg, wParam, lParam)) return true;

    switch (msg) {
    case WM_SIZE:
        if (g_pd3dDevice != nullptr && wParam != SIZE_MINIMIZED) {
            CleanupRenderTarget();
            g_pSwapChain->ResizeBuffers(0, (UINT)LOWORD(lParam), (UINT)HIWORD(lParam), DXGI_FORMAT_UNKNOWN, 0);
            CreateRenderTarget();
        }
        return 0;

    case WM_SYSCOMMAND:
        if ((wParam & 0xfff0) == SC_KEYMENU) return 0;
        break;

    case WM_CLOSE:
    {
        if ((g_DefWorkspace.IsDirty() || HasUnsavedBankChanges()) && g_AppConfig.ShowUnsavedChangesWarning) {
            g_DefWorkspace.PendingNav = { DefAction::ExitProgram, "", -1 };
            g_DefWorkspace.TriggerUnsavedPopup = true;
            return 0;
        }
        if ((g_CurrentAppState == EAppState::Frontend || g_CurrentAppState == EAppState::ModsManager) &&
            ModManagerBackend::HasPendingModChanges())
        {
            g_TriggerAssetChangesExitPopup = true;
            return 0;
        }
        ::DestroyWindow(hWnd);
        return 0;
    }
    case WM_DESTROY:
        ::PostQuitMessage(0);
        return 0;
    }
    return ::DefWindowProcW(hWnd, msg, wParam, lParam);
}