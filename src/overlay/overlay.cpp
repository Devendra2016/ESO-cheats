#include "overlay.h"
#include <dwmapi.h>
#include <imgui.h>
#include <imgui_impl_win32.h>
#include <imgui_impl_dx11.h>

#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "dwmapi.lib")

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

Overlay* Overlay::instance_ = nullptr;

bool Overlay::Initialize(HWND targetWindow) {
    targetWnd_ = targetWindow;
    instance_ = this;

    if (!CreateOverlayWindow())
        return false;
    if (!CreateD3D11())
        return false;
    if (!InitImGui())
        return false;

    ShowWindow(overlayWnd_, SW_SHOWNOACTIVATE);
    UpdateWindow(overlayWnd_);
    return true;
}

bool Overlay::CreateOverlayWindow() {
    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = CLASS_NAME;

    if (!RegisterClassExW(&wc))
        return false;

    RECT target;
    if (!GetWindowRect(targetWnd_, &target))
        return false;

    posX_ = target.left;
    posY_ = target.top;
    width_ = target.right - target.left;
    height_ = target.bottom - target.top;

    overlayWnd_ = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_TRANSPARENT | WS_EX_LAYERED | WS_EX_NOACTIVATE,
        CLASS_NAME,
        L"",
        WS_POPUP,
        posX_, posY_, width_, height_,
        nullptr, nullptr,
        GetModuleHandleW(nullptr),
        nullptr
    );

    if (!overlayWnd_)
        return false;

    SetLayeredWindowAttributes(overlayWnd_, RGB(0, 0, 0), 0, LWA_COLORKEY);

    // Extend frame into client area for DWM composited transparency
    MARGINS margins = { -1, -1, -1, -1 };
    DwmExtendFrameIntoClientArea(overlayWnd_, &margins);

    return true;
}

bool Overlay::CreateD3D11() {
    DXGI_SWAP_CHAIN_DESC sd = {};
    sd.BufferCount = 2;
    sd.BufferDesc.Width = width_;
    sd.BufferDesc.Height = height_;
    sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.BufferDesc.RefreshRate.Numerator = 0;
    sd.BufferDesc.RefreshRate.Denominator = 1;
    sd.Flags = DXGI_SWAP_CHAIN_FLAG_ALLOW_MODE_SWITCH;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.OutputWindow = overlayWnd_;
    sd.SampleDesc.Count = 1;
    sd.SampleDesc.Quality = 0;
    sd.Windowed = TRUE;
    sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;

    D3D_FEATURE_LEVEL featureLevel;
    const D3D_FEATURE_LEVEL levels[] = { D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_0 };

    HRESULT hr = D3D11CreateDeviceAndSwapChain(
        nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr,
        0, levels, 2, D3D11_SDK_VERSION,
        &sd, &swapchain_, &device_, &featureLevel, &context_
    );

    if (FAILED(hr))
        return false;

    ID3D11Texture2D* backBuffer = nullptr;
    hr = swapchain_->GetBuffer(0, IID_PPV_ARGS(&backBuffer));
    if (FAILED(hr))
        return false;

    hr = device_->CreateRenderTargetView(backBuffer, nullptr, &rtv_);
    backBuffer->Release();

    return SUCCEEDED(hr);
}

bool Overlay::InitImGui() {
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();

    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    io.IniFilename = nullptr; // no imgui.ini on disk

    if (!ImGui_ImplWin32_Init(overlayWnd_))
        return false;
    if (!ImGui_ImplDX11_Init(device_, context_))
        return false;

    return true;
}

void Overlay::TrackTargetWindow() {
    if (!IsWindow(targetWnd_))
        return;

    RECT target;
    if (!GetWindowRect(targetWnd_, &target))
        return;

    int newX = target.left;
    int newY = target.top;
    int newW = target.right - target.left;
    int newH = target.bottom - target.top;

    bool moved = (newX != posX_ || newY != posY_);
    bool resized = (newW != width_ || newH != height_);

    if (moved || resized) {
        posX_ = newX;
        posY_ = newY;
        width_ = newW;
        height_ = newH;

        MoveWindow(overlayWnd_, posX_, posY_, width_, height_, TRUE);

        if (resized) {
            // Resize swapchain
            if (rtv_) {
                rtv_->Release();
                rtv_ = nullptr;
            }

            swapchain_->ResizeBuffers(0, width_, height_, DXGI_FORMAT_UNKNOWN, 0);

            ID3D11Texture2D* backBuffer = nullptr;
            swapchain_->GetBuffer(0, IID_PPV_ARGS(&backBuffer));
            if (backBuffer) {
                device_->CreateRenderTargetView(backBuffer, nullptr, &rtv_);
                backBuffer->Release();
            }
        }
    }

    // Keep overlay on top when target is focused
    HWND fg = GetForegroundWindow();
    if (fg == targetWnd_) {
        SetWindowPos(overlayWnd_, HWND_TOPMOST, 0, 0, 0, 0,
            SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }
}

void Overlay::UpdateClickThrough() {
    LONG_PTR exStyle = GetWindowLongPtrW(overlayWnd_, GWL_EXSTYLE);
    if (menuVisible_) {
        // Remove transparent flag so overlay captures clicks
        exStyle &= ~WS_EX_TRANSPARENT;
    } else {
        // Add transparent flag for click-through
        exStyle |= WS_EX_TRANSPARENT;
    }
    SetWindowLongPtrW(overlayWnd_, GWL_EXSTYLE, exStyle);
}

void Overlay::ToggleVisibility() {
    menuVisible_ = !menuVisible_;
    UpdateClickThrough();
}

void Overlay::BeginFrame() {
    TrackTargetWindow();

    ImGui_ImplDX11_NewFrame();
    ImGui_ImplWin32_NewFrame();
    ImGui::NewFrame();
}

void Overlay::EndFrame() {
    ImGui::Render();

    const float clear[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
    context_->OMSetRenderTargets(1, &rtv_, nullptr);
    context_->ClearRenderTargetView(rtv_, clear);

    ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
    swapchain_->Present(1, 0);
}

void Overlay::Shutdown() {
    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();

    if (rtv_) { rtv_->Release(); rtv_ = nullptr; }
    if (swapchain_) { swapchain_->Release(); swapchain_ = nullptr; }
    if (context_) { context_->Release(); context_ = nullptr; }
    if (device_) { device_->Release(); device_ = nullptr; }

    if (overlayWnd_) {
        DestroyWindow(overlayWnd_);
        overlayWnd_ = nullptr;
    }
    UnregisterClassW(CLASS_NAME, GetModuleHandleW(nullptr));
    instance_ = nullptr;
}

LRESULT CALLBACK Overlay::WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (instance_ && instance_->menuVisible_) {
        if (ImGui_ImplWin32_WndProcHandler(hwnd, msg, wp, lp))
            return 1;
    }

    switch (msg) {
    case WM_KEYDOWN:
        if (wp == VK_INSERT && instance_) {
            instance_->ToggleVisibility();
            return 0;
        }
        break;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }

    return DefWindowProcW(hwnd, msg, wp, lp);
}
