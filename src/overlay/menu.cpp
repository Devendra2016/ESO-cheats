#include "menu.h"
#include "../core/config.h"
#include <imgui.h>
#include <cstdio>

void Menu::ApplyTheme() {
    if (themeApplied_) return;
    themeApplied_ = true;

    ImGuiStyle& s = ImGui::GetStyle();
    s.WindowRounding = 4.0f;
    s.FrameRounding = 3.0f;
    s.GrabRounding = 3.0f;
    s.TabRounding = 3.0f;
    s.ChildRounding = 3.0f;
    s.ScrollbarRounding = 3.0f;
    s.WindowBorderSize = 1.0f;
    s.FrameBorderSize = 0.0f;
    s.WindowPadding = { 10.0f, 10.0f };
    s.FramePadding = { 8.0f, 4.0f };
    s.ItemSpacing = { 8.0f, 6.0f };

    // Deep purple / cyan accent scheme
    ImVec4* c = s.Colors;
    c[ImGuiCol_WindowBg]             = { 0.08f, 0.06f, 0.12f, 0.94f };
    c[ImGuiCol_ChildBg]              = { 0.10f, 0.08f, 0.14f, 1.00f };
    c[ImGuiCol_PopupBg]              = { 0.10f, 0.08f, 0.14f, 0.96f };
    c[ImGuiCol_Border]               = { 0.30f, 0.20f, 0.45f, 0.60f };
    c[ImGuiCol_FrameBg]              = { 0.14f, 0.10f, 0.20f, 1.00f };
    c[ImGuiCol_FrameBgHovered]       = { 0.22f, 0.16f, 0.32f, 1.00f };
    c[ImGuiCol_FrameBgActive]        = { 0.30f, 0.20f, 0.42f, 1.00f };
    c[ImGuiCol_TitleBg]              = { 0.06f, 0.04f, 0.10f, 1.00f };
    c[ImGuiCol_TitleBgActive]        = { 0.12f, 0.08f, 0.18f, 1.00f };
    c[ImGuiCol_Tab]                  = { 0.14f, 0.10f, 0.22f, 1.00f };
    c[ImGuiCol_TabHovered]           = { 0.00f, 0.80f, 0.85f, 0.80f };
    c[ImGuiCol_TabActive]            = { 0.00f, 0.70f, 0.75f, 1.00f };
    c[ImGuiCol_TabSelectedOverline]  = { 0.00f, 0.90f, 0.95f, 1.00f };
    c[ImGuiCol_Button]               = { 0.18f, 0.12f, 0.28f, 1.00f };
    c[ImGuiCol_ButtonHovered]        = { 0.00f, 0.75f, 0.80f, 0.80f };
    c[ImGuiCol_ButtonActive]         = { 0.00f, 0.60f, 0.65f, 1.00f };
    c[ImGuiCol_Header]               = { 0.16f, 0.12f, 0.24f, 1.00f };
    c[ImGuiCol_HeaderHovered]        = { 0.00f, 0.75f, 0.80f, 0.60f };
    c[ImGuiCol_HeaderActive]         = { 0.00f, 0.65f, 0.70f, 1.00f };
    c[ImGuiCol_SliderGrab]           = { 0.00f, 0.80f, 0.85f, 1.00f };
    c[ImGuiCol_SliderGrabActive]     = { 0.00f, 0.95f, 1.00f, 1.00f };
    c[ImGuiCol_CheckMark]            = { 0.00f, 0.90f, 0.95f, 1.00f };
    c[ImGuiCol_Text]                 = { 0.90f, 0.88f, 0.95f, 1.00f };
    c[ImGuiCol_TextDisabled]         = { 0.45f, 0.40f, 0.55f, 1.00f };
    c[ImGuiCol_Separator]            = { 0.30f, 0.20f, 0.45f, 0.50f };
    c[ImGuiCol_ScrollbarBg]          = { 0.06f, 0.04f, 0.10f, 0.60f };
    c[ImGuiCol_ScrollbarGrab]        = { 0.22f, 0.16f, 0.32f, 1.00f };
    c[ImGuiCol_ScrollbarGrabHovered] = { 0.30f, 0.22f, 0.42f, 1.00f };
    c[ImGuiCol_ScrollbarGrabActive]  = { 0.00f, 0.75f, 0.80f, 1.00f };
}

void Menu::Render(FrameworkConfig& config) {
    ApplyTheme();

    ImGui::SetNextWindowSize({ 560.0f, 480.0f }, ImGuiCond_FirstUseEver);
    ImGui::Begin("keen-carson", nullptr,
        ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoScrollbar);

    RenderPresetButtons(config);
    ImGui::Separator();

    if (ImGui::BeginTabBar("MainTabs")) {
        if (ImGui::BeginTabItem("Visuals")) {
            RenderVisualsTab(config);
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Combat")) {
            RenderCombatTab(config);
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Movement")) {
            RenderMovementTab(config);
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Bots")) {
            RenderBotsTab(config);
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Settings")) {
            RenderSettingsTab(config);
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }

    ImGui::Separator();
    RenderStatusBar(config);

    ImGui::End();
}

void Menu::RenderVisualsTab(FrameworkConfig& config) {
    // ESP section
    if (ImGui::CollapsingHeader("ESP", ImGuiTreeNodeFlags_DefaultOpen)) {
        ImGui::Checkbox("Enable ESP", &config.espEnabled);
        ImGui::Indent(16.0f);
        ImGui::Checkbox("Players", &config.espPlayers);
        ImGui::SameLine();
        ImGui::Checkbox("NPCs", &config.espNPCs);
        ImGui::SameLine();
        ImGui::Checkbox("Enemies", &config.espEnemies);
        ImGui::Checkbox("Resource Nodes", &config.espNodes);
        ImGui::SameLine();
        ImGui::Checkbox("Chests", &config.espChests);
        ImGui::Checkbox("Skyshards", &config.espSkyshards);
        ImGui::SameLine();
        ImGui::Checkbox("Lorebooks", &config.espLorebooks);
        ImGui::SliderFloat("Max Distance", &config.espMaxDistance, 10.0f, 500.0f, "%.0f m");

        ImGui::ColorEdit4("Player Color", config.espPlayerColor, ImGuiColorEditFlags_NoInputs);
        ImGui::SameLine();
        ImGui::ColorEdit4("Enemy Color", config.espEnemyColor, ImGuiColorEditFlags_NoInputs);
        ImGui::SameLine();
        ImGui::ColorEdit4("Node Color", config.espNodeColor, ImGuiColorEditFlags_NoInputs);
        ImGui::Unindent(16.0f);
    }

    // Radar section
    if (ImGui::CollapsingHeader("Radar")) {
        ImGui::Checkbox("Enable Radar", &config.radarEnabled);
        ImGui::SliderFloat("Radar Size", &config.radarSize, 100.0f, 400.0f, "%.0f px");
        ImGui::SliderFloat("Radar Zoom", &config.radarZoom, 0.5f, 5.0f, "%.1f");
    }

    // Camera section
    if (ImGui::CollapsingHeader("Camera")) {
        ImGui::Checkbox("Camera Hack", &config.cameraHackEnabled);
        ImGui::SliderFloat("FOV", &config.cameraFov, 40.0f, 120.0f, "%.1f");
        ImGui::SliderFloat("Max Zoom", &config.cameraMaxZoom, 10.0f, 100.0f, "%.1f");
        ImGui::Checkbox("Unlock Pitch", &config.cameraUnlockPitch);
        ImGui::Checkbox("Free Cam", &config.cameraFreeCam);
    }

    // Map
    if (ImGui::CollapsingHeader("Map")) {
        ImGui::Checkbox("Reveal Map", &config.mapRevealEnabled);
        if (config.mapRevealEnabled) {
            ImGui::TextColored({ 0.0f, 0.8f, 0.85f, 1.0f }, "All zones will be revealed on the map.");
        }
    }
}

void Menu::RenderCombatTab(FrameworkConfig& config) {
    // Rotation bot
    if (ImGui::CollapsingHeader("Rotation Bot", ImGuiTreeNodeFlags_DefaultOpen)) {
        ImGui::Checkbox("Enable Rotation Bot", &config.rotationBotEnabled);
        ImGui::SliderInt("LA Delay (ms)", &config.lightAttackDelay, 20, 200);
        ImGui::Checkbox("Auto Bar Swap", &config.autoBarSwap);
        ImGui::Checkbox("Auto Ultimate", &config.autoUltimate);
        ImGui::SliderInt("Ult Threshold (%)", &config.ultThreshold, 50, 100);

        ImGui::Separator();
        ImGui::Text("Skill Priority (drag to reorder):");
        for (int i = 0; i < config.rotationSkillCount && i < 12; ++i) {
            ImGui::PushID(i);
            char label[64];
            snprintf(label, sizeof(label), "Slot %d: Skill %u", i + 1, config.rotationSkills[i]);
            ImGui::Selectable(label);
            if (ImGui::IsItemActive() && !ImGui::IsItemHovered()) {
                int next = i + (ImGui::GetMouseDragDelta(0).y < 0.0f ? -1 : 1);
                if (next >= 0 && next < config.rotationSkillCount) {
                    uint32_t tmp = config.rotationSkills[i];
                    config.rotationSkills[i] = config.rotationSkills[next];
                    config.rotationSkills[next] = tmp;
                    ImGui::ResetMouseDragDelta();
                }
            }
            ImGui::PopID();
        }
    }

    // Auto defense
    if (ImGui::CollapsingHeader("Auto Defense")) {
        ImGui::Checkbox("Enable Auto Defense", &config.autoDefenseEnabled);
        ImGui::Indent(16.0f);
        ImGui::Checkbox("Auto Block", &config.autoBlock);
        ImGui::Checkbox("Auto Dodge", &config.autoDodge);
        ImGui::Checkbox("Auto Interrupt", &config.autoInterrupt);
        ImGui::SliderInt("Reaction Min (ms)", &config.reactionDelayMin, 30, 200);
        ImGui::SliderInt("Reaction Max (ms)", &config.reactionDelayMax, 50, 400);
        if (config.reactionDelayMin > config.reactionDelayMax)
            config.reactionDelayMax = config.reactionDelayMin;
        ImGui::Unindent(16.0f);
    }

    // GCD tweak
    if (ImGui::CollapsingHeader("GCD Tweak")) {
        ImGui::Checkbox("Enable GCD Tweak", &config.gcdTweakEnabled);
        ImGui::SliderInt("GCD Reduction (ms)", &config.gcdReduction, 0, 50);
        ImGui::TextColored({ 1.0f, 0.6f, 0.0f, 1.0f },
            "WARNING: Values above 30ms increase detection risk.");
    }
}

void Menu::RenderMovementTab(FrameworkConfig& config) {
    // Speed hack
    if (ImGui::CollapsingHeader("Speed Hack", ImGuiTreeNodeFlags_DefaultOpen)) {
        ImGui::Checkbox("Enable Speed Hack", &config.speedHackEnabled);
        ImGui::SliderFloat("Multiplier", &config.speedMultiplier, 1.0f, 2.0f, "%.2f");
        ImGui::Checkbox("Auto-Disable in PvP", &config.speedAutoDisablePvP);
    }

    // Teleport
    if (ImGui::CollapsingHeader("Teleport")) {
        ImGui::Checkbox("Enable Teleport", &config.teleportEnabled);
        ImGui::SliderFloat("Max Distance Cap", &config.teleportMaxDistance, 10.0f, 500.0f, "%.0f m");

        if (ImGui::Button("Save Waypoint")) {
            config.teleportWaypointSaved = true;
            // Coords will be snapshotted by the teleport module
        }
        ImGui::SameLine();
        if (ImGui::Button("Load Waypoint")) {
            config.teleportLoadRequested = true;
        }

        if (config.teleportWaypointSaved) {
            ImGui::Text("Saved: (%.1f, %.1f, %.1f)",
                config.teleportWaypoint[0], config.teleportWaypoint[1], config.teleportWaypoint[2]);
        }
    }
}

void Menu::RenderBotsTab(FrameworkConfig& config) {
    // Gather bot
    if (ImGui::CollapsingHeader("Gather Bot", ImGuiTreeNodeFlags_DefaultOpen)) {
        ImGui::Checkbox("Enable Gather Bot", &config.gatherBotEnabled);
        ImGui::Indent(16.0f);
        ImGui::Text("Node Types:");
        ImGui::Checkbox("Ore", &config.gatherOre);
        ImGui::SameLine();
        ImGui::Checkbox("Wood", &config.gatherWood);
        ImGui::SameLine();
        ImGui::Checkbox("Fiber", &config.gatherFiber);
        ImGui::Checkbox("Alchemy", &config.gatherAlchemy);
        ImGui::SameLine();
        ImGui::Checkbox("Enchanting", &config.gatherEnchanting);
        ImGui::SameLine();
        ImGui::Checkbox("Water", &config.gatherWater);
        ImGui::Unindent(16.0f);

        ImGui::Separator();
        if (ImGui::Button("Record Route"))
            config.gatherRouteRecording = true;
        ImGui::SameLine();
        if (ImGui::Button("Stop Recording"))
            config.gatherRouteRecording = false;
        ImGui::SameLine();
        if (ImGui::Button("Play Route"))
            config.gatherRoutePlaying = true;
        ImGui::SameLine();
        if (ImGui::Button("Stop Playing"))
            config.gatherRoutePlaying = false;

        ImGui::SliderFloat("Movement Jitter", &config.gatherJitter, 0.0f, 3.0f, "%.1f m");
        ImGui::Text("Route Points: %d", config.gatherRoutePointCount);
    }

    // Writ bot
    if (ImGui::CollapsingHeader("Writ Bot")) {
        ImGui::Checkbox("Enable Writ Bot", &config.writBotEnabled);
        ImGui::SliderInt("Character Count", &config.writCharacterCount, 1, 18);

        const char* hubs[] = { "Vivec City", "Alinor", "Rimmen", "Solitude", "Leyawiin", "Gonfalon Bay" };
        ImGui::Combo("Hub City", &config.writHubIndex, hubs, IM_ARRAYSIZE(hubs));
    }

    // Fish bot
    if (ImGui::CollapsingHeader("Fish Bot")) {
        ImGui::Checkbox("Enable Fish Bot", &config.fishBotEnabled);
        ImGui::Checkbox("Auto Bait Selection", &config.fishAutoBait);
    }
}

void Menu::RenderSettingsTab(FrameworkConfig& config) {
    // Hotkeys
    if (ImGui::CollapsingHeader("Hotkeys", ImGuiTreeNodeFlags_DefaultOpen)) {
        ImGui::Text("INSERT - Toggle Menu");
        ImGui::Text("F1 - Toggle ESP");
        ImGui::Text("F2 - Toggle Radar");
        ImGui::Text("F3 - Toggle Camera Hack");
        ImGui::Text("F4 - Toggle Speed Hack");
        ImGui::Text("F5 - Toggle Rotation Bot");
        ImGui::Text("F6 - Toggle Auto Defense");
        ImGui::Text("F7 - Toggle Gather Bot");
        ImGui::Text("F8 - Toggle Writ Bot");
        ImGui::Text("F9 - Toggle Map Reveal");
        ImGui::Text("F10 - Panic (disable all)");
    }

    // Profile
    if (ImGui::CollapsingHeader("Profile", ImGuiTreeNodeFlags_DefaultOpen)) {
        ImGui::InputText("Profile Name", profileName_, sizeof(profileName_));
        if (ImGui::Button("Save Config")) {
            config.Save(profileName_);
        }
        ImGui::SameLine();
        if (ImGui::Button("Load Config")) {
            config.Load(profileName_);
        }
    }
}

void Menu::RenderPresetButtons(FrameworkConfig& config) {
    if (ImGui::Button("PvP Mode")) {
        config.espEnabled = true;
        config.espPlayers = true;
        config.espEnemies = true;
        config.espNPCs = false;
        config.espNodes = false;
        config.espChests = false;
        config.espSkyshards = false;
        config.espLorebooks = false;
        config.espMaxDistance = 120.0f;
        config.radarEnabled = true;
        config.autoDefenseEnabled = true;
        config.autoBlock = true;
        config.autoDodge = true;
        config.autoInterrupt = true;
        config.rotationBotEnabled = true;
        config.speedHackEnabled = false;
        config.gatherBotEnabled = false;
        config.writBotEnabled = false;
    }
    ImGui::SameLine();
    if (ImGui::Button("Farm Mode")) {
        config.espEnabled = true;
        config.espPlayers = false;
        config.espEnemies = false;
        config.espNPCs = false;
        config.espNodes = true;
        config.espChests = true;
        config.espSkyshards = true;
        config.espLorebooks = true;
        config.espMaxDistance = 200.0f;
        config.radarEnabled = true;
        config.autoDefenseEnabled = false;
        config.rotationBotEnabled = false;
        config.speedHackEnabled = true;
        config.speedMultiplier = 1.3f;
        config.mapRevealEnabled = true;
    }
    ImGui::SameLine();
    if (ImGui::Button("Trial Mode")) {
        config.espEnabled = true;
        config.espPlayers = true;
        config.espEnemies = true;
        config.espNPCs = false;
        config.espNodes = false;
        config.espChests = false;
        config.espSkyshards = false;
        config.espLorebooks = false;
        config.espMaxDistance = 80.0f;
        config.radarEnabled = false;
        config.autoDefenseEnabled = true;
        config.autoBlock = true;
        config.autoDodge = true;
        config.autoInterrupt = false;
        config.rotationBotEnabled = true;
        config.gcdTweakEnabled = true;
        config.gcdReduction = 15;
        config.speedHackEnabled = false;
        config.gatherBotEnabled = false;
    }
}

void Menu::RenderStatusBar(FrameworkConfig& config) {
    // FPS counter — update every ~0.5s to avoid flicker
    ImGuiIO& io = ImGui::GetIO();
    fpsUpdateTimer_ += io.DeltaTime;
    if (fpsUpdateTimer_ >= 0.5f) {
        fps_ = io.Framerate;
        fpsUpdateTimer_ = 0.0f;
    }

    const char* stateText = config.attached ? "ATTACHED" : "DETACHED";
    ImVec4 stateColor = config.attached ?
        ImVec4(0.0f, 0.9f, 0.5f, 1.0f) : ImVec4(1.0f, 0.3f, 0.3f, 1.0f);

    ImGui::TextColored(stateColor, "%s", stateText);
    ImGui::SameLine();
    ImGui::Text("| PID: %u | Base: 0x%llX | %.0f FPS",
        config.targetPid, config.moduleBase, fps_);
}
