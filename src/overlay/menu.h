#pragma once

struct FrameworkConfig;

class Menu {
public:
    void Render(FrameworkConfig& config);

private:
    void RenderVisualsTab(FrameworkConfig& config);
    void RenderCombatTab(FrameworkConfig& config);
    void RenderMovementTab(FrameworkConfig& config);
    void RenderBotsTab(FrameworkConfig& config);
    void RenderSettingsTab(FrameworkConfig& config);
    void RenderPresetButtons(FrameworkConfig& config);
    void RenderStatusBar(FrameworkConfig& config);
    void ApplyTheme();

    bool themeApplied_ = false;
    float fps_ = 0.0f;
    float fpsUpdateTimer_ = 0.0f;
    char profileName_[128] = "default";
};
