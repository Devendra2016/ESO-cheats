#pragma once
#include <d3d11.h>
#include <dxgi.h>
#include <Windows.h>

struct ImGuiContext;

class Overlay {
public:
    bool Initialize(HWND targetWindow);
    void BeginFrame();
    void EndFrame();
    void Shutdown();

    HWND GetOverlayWindow() const { return overlayWnd_; }
    ID3D11Device* GetDevice() const { return device_; }
    ID3D11DeviceContext* GetContext() const { return context_; }
    bool IsVisible() const { return menuVisible_; }
    void ToggleVisibility();

    int GetWidth() const { return width_; }
    int GetHeight() const { return height_; }

private:
    bool CreateOverlayWindow();
    bool CreateD3D11();
    bool InitImGui();
    void TrackTargetWindow();
    void UpdateClickThrough();

    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);

    HWND targetWnd_ = nullptr;
    HWND overlayWnd_ = nullptr;
    int width_ = 0;
    int height_ = 0;
    int posX_ = 0;
    int posY_ = 0;
    bool menuVisible_ = false;

    ID3D11Device* device_ = nullptr;
    ID3D11DeviceContext* context_ = nullptr;
    IDXGISwapChain* swapchain_ = nullptr;
    ID3D11RenderTargetView* rtv_ = nullptr;

    static constexpr const wchar_t* CLASS_NAME = L"OverlayWndClass_KC";
    static Overlay* instance_;
};
