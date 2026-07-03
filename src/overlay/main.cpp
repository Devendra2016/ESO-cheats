#include <windows.h>
#include <d3d11.h>
#include <dxgi.h>
#include <dwmapi.h>
#include <imgui.h>
#include <imgui_impl_win32.h>
#include <imgui_impl_dx11.h>

#include "core/process.h"
#include "core/config.h"
#include "core/pattern.h"
#include "security/syscalls.h"
#include "security/hash_imports.h"

#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "dwmapi.lib")

// Forward declare ImGui's WndProc handler
extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND, UINT, WPARAM, LPARAM);

namespace {

// Globals
ID3D11Device*           g_device          = nullptr;
ID3D11DeviceContext*    g_context         = nullptr;
IDXGISwapChain*         g_swapChain       = nullptr;
ID3D11RenderTargetView* g_renderTarget    = nullptr;
HWND                    g_overlayWindow   = nullptr;
HWND                    g_targetWindow    = nullptr;
keen::ProcessHandle     g_process;
keen::FrameworkConfig   g_config;
bool                    g_menuVisible     = true;
bool                    g_running         = true;

const wchar_t* TARGET_PROCESS = L"eso64.exe";
const wchar_t* TARGET_WINDOW_CLASS = L"Zenimax Online";

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (ImGui_ImplWin32_WndProcHandler(hwnd, msg, wParam, lParam))
        return 0;

    switch (msg) {
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    case WM_KEYDOWN:
        if (wParam == static_cast<WPARAM>(g_config.hotkeys.toggleMenu))
            g_menuVisible = !g_menuVisible;
        if (wParam == static_cast<WPARAM>(g_config.hotkeys.panic))
            g_running = false;
        break;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

bool CreateOverlayWindow() {
    WNDCLASSEXW wc{};
    wc.cbSize        = sizeof(wc);
    wc.style         = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc   = WndProc;
    wc.hInstance      = GetModuleHandleW(nullptr);
    wc.lpszClassName  = L"KeenOverlay";
    RegisterClassExW(&wc);

    int screenW = GetSystemMetrics(SM_CXSCREEN);
    int screenH = GetSystemMetrics(SM_CYSCREEN);

    g_overlayWindow = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_TRANSPARENT | WS_EX_LAYERED | WS_EX_TOOLWINDOW,
        wc.lpszClassName, L"",
        WS_POPUP,
        0, 0, screenW, screenH,
        nullptr, nullptr, wc.hInstance, nullptr
    );
    if (!g_overlayWindow) return false;

    SetLayeredWindowAttributes(g_overlayWindow, RGB(0, 0, 0), 0, LWA_COLORKEY);

    // Extend frame into client area for DWM composition
    MARGINS margins = { -1, -1, -1, -1 };
    DwmExtendFrameIntoClientArea(g_overlayWindow, &margins);

    ShowWindow(g_overlayWindow, SW_SHOWDEFAULT);
    UpdateWindow(g_overlayWindow);
    return true;
}

bool CreateD3D11Device() {
    RECT rc;
    GetClientRect(g_overlayWindow, &rc);

    DXGI_SWAP_CHAIN_DESC sd{};
    sd.BufferCount                        = 1;
    sd.BufferDesc.Width                   = rc.right - rc.left;
    sd.BufferDesc.Height                  = rc.bottom - rc.top;
    sd.BufferDesc.Format                  = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.BufferDesc.RefreshRate.Numerator   = 0;
    sd.BufferDesc.RefreshRate.Denominator = 1;
    sd.BufferUsage                        = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.OutputWindow                       = g_overlayWindow;
    sd.SampleDesc.Count                   = 1;
    sd.SampleDesc.Quality                 = 0;
    sd.Windowed                           = TRUE;
    sd.SwapEffect                         = DXGI_SWAP_EFFECT_DISCARD;

    D3D_FEATURE_LEVEL featureLevel;
    HRESULT hr = D3D11CreateDeviceAndSwapChain(
        nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0,
        nullptr, 0, D3D11_SDK_VERSION,
        &sd, &g_swapChain, &g_device, &featureLevel, &g_context
    );
    if (FAILED(hr)) return false;

    ID3D11Texture2D* backBuffer = nullptr;
    g_swapChain->GetBuffer(0, IID_PPV_ARGS(&backBuffer));
    g_device->CreateRenderTargetView(backBuffer, nullptr, &g_renderTarget);
    backBuffer->Release();

    return true;
}

void CleanupD3D11() {
    if (g_renderTarget) { g_renderTarget->Release(); g_renderTarget = nullptr; }
    if (g_swapChain)    { g_swapChain->Release();    g_swapChain = nullptr; }
    if (g_context)      { g_context->Release();      g_context = nullptr; }
    if (g_device)       { g_device->Release();       g_device = nullptr; }
}

void SyncOverlayToTarget() {
    if (!g_targetWindow || !IsWindow(g_targetWindow)) {
        g_targetWindow = FindWindowW(TARGET_WINDOW_CLASS, nullptr);
        if (!g_targetWindow) return;
    }

    RECT rc;
    GetWindowRect(g_targetWindow, &rc);
    MoveWindow(g_overlayWindow, rc.left, rc.top,
               rc.right - rc.left, rc.bottom - rc.top, TRUE);
}

void RenderMenu() {
    if (!g_menuVisible) return;

    // When menu is visible, make overlay accept input
    LONG_PTR exStyle = GetWindowLongPtrW(g_overlayWindow, GWL_EXSTYLE);
    SetWindowLongPtrW(g_overlayWindow, GWL_EXSTYLE, exStyle & ~WS_EX_TRANSPARENT);

    ImGui::Begin("keen-carson", &g_menuVisible, ImGuiWindowFlags_AlwaysAutoResize);

    if (ImGui::CollapsingHeader("ESP", ImGuiTreeNodeFlags_DefaultOpen)) {
        ImGui::Checkbox("Enable ESP",       &g_config.esp.enabled);
        ImGui::Checkbox("Show Names",       &g_config.esp.showNames);
        ImGui::Checkbox("Show Health",      &g_config.esp.showHealth);
        ImGui::Checkbox("Show Distance",    &g_config.esp.showDistance);
        ImGui::Checkbox("Show Bounding Box",&g_config.esp.showBoundingBox);
        ImGui::SliderFloat("Max Distance",  &g_config.esp.maxDistance, 10.f, 1000.f);
        ImGui::Checkbox("Players",          &g_config.esp.filterPlayers);
        ImGui::Checkbox("NPCs",             &g_config.esp.filterNPCs);
        ImGui::Checkbox("Resources",        &g_config.esp.filterResources);
        ImGui::Checkbox("Chests",           &g_config.esp.filterChests);
    }

    if (ImGui::CollapsingHeader("Combat Bot")) {
        ImGui::Checkbox("Enable Combat Bot", &g_config.combatBot.enabled);
        ImGui::SliderFloat("Rotation Delay", &g_config.combatBot.rotationDelay, 0.1f, 3.0f);
        ImGui::SliderFloat("Target Switch",  &g_config.combatBot.targetSwitchDelay, 0.1f, 2.0f);
        ImGui::SliderFloat("Engage Range",   &g_config.combatBot.maxEngageRange, 5.f, 100.f);
        ImGui::Checkbox("Heavy Attacks",     &g_config.combatBot.useHeavyAttack);
        ImGui::Checkbox("Light Attacks",     &g_config.combatBot.useLight);
        ImGui::Checkbox("Block Cancel",      &g_config.combatBot.blockCancel);
    }

    if (ImGui::CollapsingHeader("Speed Hack")) {
        ImGui::Checkbox("Enable Speed Hack", &g_config.speedHack.enabled);
        ImGui::SliderFloat("Multiplier",     &g_config.speedHack.multiplier, 1.0f, 10.0f);
    }

    if (ImGui::CollapsingHeader("Teleport")) {
        ImGui::Checkbox("Enable Teleport", &g_config.teleport.enabled);
        for (size_t i = 0; i < g_config.teleport.bookmarks.size(); ++i) {
            auto& bm = g_config.teleport.bookmarks[i];
            ImGui::PushID(static_cast<int>(i));
            ImGui::Text("%s (%.1f, %.1f, %.1f)", bm.name.c_str(), bm.x, bm.y, bm.z);
            ImGui::SameLine();
            if (ImGui::Button("Go")) {
                // Teleport logic goes here when entity system is wired
            }
            ImGui::PopID();
        }
    }

    if (ImGui::CollapsingHeader("Bot Timing")) {
        ImGui::SliderFloat("Input Jitter",    &g_config.botTiming.inputJitter, 0.0f, 0.5f);
        ImGui::SliderFloat("Action Cooldown", &g_config.botTiming.actionCooldown, 0.05f, 1.0f);
        ImGui::SliderFloat("Harvest Delay",   &g_config.botTiming.harvestDelay, 0.5f, 5.0f);
        ImGui::SliderFloat("Loot Delay",      &g_config.botTiming.lootDelay, 0.1f, 2.0f);
    }

    ImGui::Separator();
    if (ImGui::Button("Save Config")) {
        g_config.Save("config/keen_config.json");
    }
    ImGui::SameLine();
    if (ImGui::Button("Load Config")) {
        g_config.Load("config/keen_config.json");
    }

    ImGui::Separator();
    ImGui::Text("Process: %s | PID: %lu | Attached: %s",
        "eso64.exe", g_process.GetPID(),
        g_process.IsValid() ? "Yes" : "No");

    ImGui::End();
}

void Render() {
    ImGui_ImplDX11_NewFrame();
    ImGui_ImplWin32_NewFrame();
    ImGui::NewFrame();

    // When menu is hidden, pass input through
    if (!g_menuVisible) {
        LONG_PTR exStyle = GetWindowLongPtrW(g_overlayWindow, GWL_EXSTYLE);
        SetWindowLongPtrW(g_overlayWindow, GWL_EXSTYLE, exStyle | WS_EX_TRANSPARENT);
    }

    RenderMenu();

    // ESP draw calls would go here, driven by g_config.esp settings

    ImGui::Render();

    const float clearColor[4] = { 0.f, 0.f, 0.f, 0.f };
    g_context->OMSetRenderTargets(1, &g_renderTarget, nullptr);
    g_context->ClearRenderTargetView(g_renderTarget, clearColor);
    ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
    g_swapChain->Present(1, 0); // vsync on
}

} // anon namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, LPWSTR, int) {
    // Initialize indirect syscalls
    if (!keen::InitializeSyscalls()) {
        return 1;
    }

    // Load config
    g_config = keen::FrameworkConfig::GetDefault();
    g_config.Load("config/default_config.json");

    // Attach to target
    g_process.Attach(TARGET_PROCESS);

    // Create overlay
    if (!CreateOverlayWindow()) return 1;
    if (!CreateD3D11Device())   return 1;

    // Init ImGui
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    ImGui::StyleColorsDark();

    ImGui_ImplWin32_Init(g_overlayWindow);
    ImGui_ImplDX11_Init(g_device, g_context);

    // Main loop
    MSG msg{};
    while (g_running) {
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) {
                g_running = false;
                break;
            }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (!g_running) break;

        SyncOverlayToTarget();
        Render();
    }

    // Cleanup
    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
    CleanupD3D11();
    DestroyWindow(g_overlayWindow);

    return 0;
}
