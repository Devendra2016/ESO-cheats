#include "esp.h"
#include "../core/process.h"
#include "../core/pattern.h"
#include "../core/config.h"
#include <imgui.h>
#include <cmath>
#include <algorithm>

// ESO entity list memory layout constants — offsets within the entity manager and individual entities.
// These are relative offsets from the pattern-scanned base pointers.
namespace offsets {
    constexpr uint32_t ENTITY_MGR_LIST      = 0x08;  // ptr to entity array
    constexpr uint32_t ENTITY_MGR_COUNT     = 0x10;  // int32 entity count
    constexpr uint32_t ENTITY_STRIDE        = 0x08;  // ptr array stride (array of pointers)

    constexpr uint32_t ENT_POS_X            = 0x80;
    constexpr uint32_t ENT_POS_Y            = 0x84;
    constexpr uint32_t ENT_POS_Z            = 0x88;
    constexpr uint32_t ENT_TYPE             = 0x34;  // uint32 type field
    constexpr uint32_t ENT_FLAGS            = 0x38;  // uint32 flags
    constexpr uint32_t ENT_NAME_PTR         = 0x48;  // ptr to name string
    constexpr uint32_t ENT_NAME_LEN         = 0x50;  // uint32 name length
    constexpr uint32_t ENT_HEALTH           = 0x1A8; // float current
    constexpr uint32_t ENT_MAX_HEALTH       = 0x1AC; // float max
    constexpr uint32_t ENT_ALLIANCE         = 0x3C;  // uint8
    constexpr uint32_t ENT_CLASS_ID         = 0x40;  // uint32
    constexpr uint32_t ENT_LEVEL            = 0x44;  // uint32
    constexpr uint32_t ENT_HOSTILE          = 0x9C;  // uint8 (nonzero = hostile)
    constexpr uint32_t ENT_HEADING          = 0x8C;  // float, radians

    constexpr uint32_t LOCAL_PLAYER_PTR     = 0x00;  // deref from pattern gives player ptr directly

    // View/projection matrix is 64 bytes (4x4 float) at the resolved address
}

float Vec3::Length() const {
    return sqrtf(x * x + y * y + z * z);
}

void ESP::Update(ProcessHandle& proc, const FrameworkConfig& config) {
    if (!config.espEnabled && !config.radarEnabled)
        return;

    // Resolve addresses once via pattern scan
    if (!addressesResolved_) {
        Pattern pat;
        entityListBase_ = pat.ScanModule(proc, "eso64.exe", SIG_ENTITY_LIST);
        viewMatrixAddr_ = pat.ScanModule(proc, "eso64.exe", SIG_VIEW_MATRIX);

        uintptr_t localPlayerSig = pat.ScanModule(proc, "eso64.exe", SIG_LOCAL_PLAYER);

        if (!entityListBase_ || !viewMatrixAddr_ || !localPlayerSig)
            return;

        // Resolve RIP-relative addresses from the LEA/MOV instructions
        // Pattern: 48 8B 05 [XX XX XX XX] — RIP+disp32 at +3 from match
        int32_t disp = proc.Read<int32_t>(entityListBase_ + 3);
        entityListBase_ = entityListBase_ + 7 + disp;

        disp = proc.Read<int32_t>(viewMatrixAddr_ + 4);
        viewMatrixAddr_ = viewMatrixAddr_ + 8 + disp;

        disp = proc.Read<int32_t>(localPlayerSig + 3);
        uintptr_t localPlayerAddr = localPlayerSig + 7 + disp;

        // Read the local player pointer for position and heading
        uintptr_t localPlayerPtr = proc.Read<uintptr_t>(localPlayerAddr);
        if (localPlayerPtr) {
            localPlayerPos_.x = proc.Read<float>(localPlayerPtr + offsets::ENT_POS_X);
            localPlayerPos_.y = proc.Read<float>(localPlayerPtr + offsets::ENT_POS_Y);
            localPlayerPos_.z = proc.Read<float>(localPlayerPtr + offsets::ENT_POS_Z);
            localPlayerHeading_ = proc.Read<float>(localPlayerPtr + offsets::ENT_HEADING);
        }

        addressesResolved_ = true;
    }

    // Re-read local player each frame (address was resolved but pointer may change)
    {
        uintptr_t localPlayerSigAddr = 0;
        Pattern pat;
        uintptr_t lpSig = pat.ScanModule(proc, "eso64.exe", SIG_LOCAL_PLAYER);
        if (lpSig) {
            int32_t d = proc.Read<int32_t>(lpSig + 3);
            uintptr_t lpAddr = lpSig + 7 + d;
            uintptr_t lpPtr = proc.Read<uintptr_t>(lpAddr);
            if (lpPtr) {
                localPlayerPos_.x = proc.Read<float>(lpPtr + offsets::ENT_POS_X);
                localPlayerPos_.y = proc.Read<float>(lpPtr + offsets::ENT_POS_Y);
                localPlayerPos_.z = proc.Read<float>(lpPtr + offsets::ENT_POS_Z);
                localPlayerHeading_ = proc.Read<float>(lpPtr + offsets::ENT_HEADING);
            }
        }
    }

    // Read view-projection matrix
    proc.Read(viewMatrixAddr_, &viewProjection_, sizeof(viewProjection_));

    // Read entity list
    uintptr_t entityMgr = proc.Read<uintptr_t>(entityListBase_);
    if (!entityMgr) return;

    uintptr_t listPtr = proc.Read<uintptr_t>(entityMgr + offsets::ENTITY_MGR_LIST);
    int32_t count = proc.Read<int32_t>(entityMgr + offsets::ENTITY_MGR_COUNT);

    if (!listPtr || count <= 0 || count > 4096) {
        entities_.clear();
        return;
    }

    // Read all entity pointers in one batch
    std::vector<uintptr_t> entPtrs(count);
    proc.Read(listPtr, entPtrs.data(), count * sizeof(uintptr_t));

    entities_.clear();
    entities_.reserve(count);

    for (int i = 0; i < count; ++i) {
        if (!entPtrs[i]) continue;

        uintptr_t e = entPtrs[i];
        EntityData ent = {};

        ent.position.x = proc.Read<float>(e + offsets::ENT_POS_X);
        ent.position.y = proc.Read<float>(e + offsets::ENT_POS_Y);
        ent.position.z = proc.Read<float>(e + offsets::ENT_POS_Z);

        Vec3 diff = ent.position - localPlayerPos_;
        ent.distance = diff.Length();

        if (ent.distance > config.espMaxDistance)
            continue;

        uint32_t typeField = proc.Read<uint32_t>(e + offsets::ENT_TYPE);
        uint32_t flags = proc.Read<uint32_t>(e + offsets::ENT_FLAGS);
        ent.type = ClassifyEntity(typeField, flags);

        // Filter by enabled types
        bool show = false;
        switch (ent.type) {
        case EntityType::Player:       show = config.espPlayers; break;
        case EntityType::NPC:          show = config.espNPCs; break;
        case EntityType::Enemy:
        case EntityType::Boss:         show = config.espEnemies; break;
        case EntityType::ResourceNode: show = config.espNodes; break;
        case EntityType::Chest:        show = config.espChests; break;
        case EntityType::Skyshard:     show = config.espSkyshards; break;
        case EntityType::Lorebook:     show = config.espLorebooks; break;
        default: break;
        }
        if (!show) continue;

        // Read name
        uintptr_t namePtr = proc.Read<uintptr_t>(e + offsets::ENT_NAME_PTR);
        uint32_t nameLen = proc.Read<uint32_t>(e + offsets::ENT_NAME_LEN);
        if (namePtr && nameLen > 0 && nameLen < 128) {
            char buf[128] = {};
            proc.Read(namePtr, buf, nameLen);
            buf[nameLen] = 0;
            ent.name = buf;
        }

        ent.health = proc.Read<float>(e + offsets::ENT_HEALTH);
        ent.maxHealth = proc.Read<float>(e + offsets::ENT_MAX_HEALTH);
        ent.alliance = static_cast<Alliance>(proc.Read<uint8_t>(e + offsets::ENT_ALLIANCE));
        ent.classId = proc.Read<uint32_t>(e + offsets::ENT_CLASS_ID);
        ent.level = proc.Read<uint32_t>(e + offsets::ENT_LEVEL);
        ent.isHostile = proc.Read<uint8_t>(e + offsets::ENT_HOSTILE) != 0;
        ent.isValid = true;

        entities_.push_back(std::move(ent));
    }
}

bool ESP::WorldToScreen(const Vec3& world, Vec2& screen, int width, int height) const {
    const float* m = &viewProjection_.m[0][0];

    float clipX = world.x * m[0] + world.y * m[4] + world.z * m[8]  + m[12];
    float clipY = world.x * m[1] + world.y * m[5] + world.z * m[9]  + m[13];
    float clipW = world.x * m[3] + world.y * m[7] + world.z * m[11] + m[15];

    if (clipW < 0.001f)
        return false;

    float ndcX = clipX / clipW;
    float ndcY = clipY / clipW;

    screen.x = (1.0f + ndcX) * 0.5f * width;
    screen.y = (1.0f - ndcY) * 0.5f * height;

    return (ndcX >= -1.0f && ndcX <= 1.0f && ndcY >= -1.0f && ndcY <= 1.0f);
}

EntityType ESP::ClassifyEntity(uint32_t typeField, uint32_t flags) const {
    // ESO entity type classification based on the type field and flags bitmask.
    // Type field values are from reverse-engineered entity manager structures.
    switch (typeField) {
    case 1:  return EntityType::Player;
    case 2:  return (flags & 0x100) ? EntityType::Boss : EntityType::Enemy;
    case 3:  return EntityType::NPC;
    case 6:  return EntityType::ResourceNode;
    case 10: return EntityType::Chest;
    case 14: return EntityType::Skyshard;
    case 15: return EntityType::Lorebook;
    default: return EntityType::Unknown;
    }
}

uint32_t ESP::GetEntityColor(const EntityData& ent) const {
    switch (ent.type) {
    case EntityType::Player:
        switch (ent.alliance) {
        case Alliance::AldmeriDominion:    return IM_COL32(220, 50, 50, 255);   // red
        case Alliance::EbonheartPact:      return IM_COL32(50, 120, 220, 255);  // blue
        case Alliance::DaggerfallCovenant: return IM_COL32(220, 200, 50, 255);  // yellow
        default:                           return IM_COL32(200, 200, 200, 255);
        }
    case EntityType::Enemy:       return IM_COL32(255, 60, 60, 255);
    case EntityType::Boss:        return IM_COL32(255, 30, 30, 255);
    case EntityType::NPC:         return IM_COL32(180, 180, 180, 255);
    case EntityType::ResourceNode:return IM_COL32(50, 220, 120, 255);
    case EntityType::Chest:       return IM_COL32(240, 200, 40, 255);
    case EntityType::Skyshard:    return IM_COL32(100, 180, 255, 255);
    case EntityType::Lorebook:    return IM_COL32(200, 140, 255, 255);
    default:                      return IM_COL32(128, 128, 128, 255);
    }
}

void ESP::DrawEntityBox(const EntityData& ent, const Vec2& pos, uint32_t color) const {
    ImDrawList* dl = ImGui::GetBackgroundDrawList();

    // Scale box height by distance for rough perspective
    float scale = 1.0f - (ent.distance / 300.0f);
    scale = std::clamp(scale, 0.2f, 1.0f);

    float boxH = 40.0f * scale;
    float boxW = 18.0f * scale;

    ImVec2 tl(pos.x - boxW, pos.y - boxH);
    ImVec2 br(pos.x + boxW, pos.y + boxH * 0.3f);

    // Cornered box style — lines at corners only
    float cornerLen = 6.0f * scale;
    float thickness = 1.5f;

    // Top-left
    dl->AddLine({tl.x, tl.y}, {tl.x + cornerLen, tl.y}, color, thickness);
    dl->AddLine({tl.x, tl.y}, {tl.x, tl.y + cornerLen}, color, thickness);
    // Top-right
    dl->AddLine({br.x, tl.y}, {br.x - cornerLen, tl.y}, color, thickness);
    dl->AddLine({br.x, tl.y}, {br.x, tl.y + cornerLen}, color, thickness);
    // Bottom-left
    dl->AddLine({tl.x, br.y}, {tl.x + cornerLen, br.y}, color, thickness);
    dl->AddLine({tl.x, br.y}, {tl.x, br.y - cornerLen}, color, thickness);
    // Bottom-right
    dl->AddLine({br.x, br.y}, {br.x - cornerLen, br.y}, color, thickness);
    dl->AddLine({br.x, br.y}, {br.x, br.y - cornerLen}, color, thickness);

    // Name + distance text
    char label[192];
    snprintf(label, sizeof(label), "%s [%dm]", ent.name.c_str(), (int)ent.distance);

    ImVec2 textSize = ImGui::CalcTextSize(label);
    ImVec2 textPos(pos.x - textSize.x * 0.5f, tl.y - textSize.y - 2.0f);

    // Text shadow
    dl->AddText({textPos.x + 1, textPos.y + 1}, IM_COL32(0, 0, 0, 200), label);
    dl->AddText(textPos, color, label);
}

void ESP::DrawHealthBar(const Vec2& pos, float health, float maxHealth) const {
    if (maxHealth <= 0.0f) return;

    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    float ratio = std::clamp(health / maxHealth, 0.0f, 1.0f);

    float barW = 36.0f;
    float barH = 3.0f;
    float barX = pos.x - barW * 0.5f;
    float barY = pos.y + 2.0f;

    // Background
    dl->AddRectFilled({barX, barY}, {barX + barW, barY + barH}, IM_COL32(0, 0, 0, 180));

    // Health fill — green to red gradient
    uint8_t r = (uint8_t)((1.0f - ratio) * 255);
    uint8_t g = (uint8_t)(ratio * 255);
    dl->AddRectFilled({barX, barY}, {barX + barW * ratio, barY + barH}, IM_COL32(r, g, 0, 255));
}

void ESP::DrawNodeIndicator(const EntityData& ent, const Vec2& pos) const {
    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    uint32_t color = GetEntityColor(ent);

    // Diamond shape for resource nodes
    float sz = 6.0f;
    ImVec2 points[4] = {
        {pos.x, pos.y - sz},
        {pos.x + sz, pos.y},
        {pos.x, pos.y + sz},
        {pos.x - sz, pos.y}
    };
    dl->AddConvexPolyFilled(points, 4, color);
    dl->AddPolyline(points, 4, IM_COL32(255, 255, 255, 180), ImDrawFlags_Closed, 1.0f);

    // Node type label
    char label[128];
    snprintf(label, sizeof(label), "%s [%dm]", ent.name.c_str(), (int)ent.distance);
    ImVec2 textSize = ImGui::CalcTextSize(label);
    ImVec2 textPos(pos.x - textSize.x * 0.5f, pos.y + sz + 2.0f);
    dl->AddText({textPos.x + 1, textPos.y + 1}, IM_COL32(0, 0, 0, 200), label);
    dl->AddText(textPos, color, label);
}

void ESP::DrawSpecialIndicator(const EntityData& ent, const Vec2& pos) const {
    ImDrawList* dl = ImGui::GetBackgroundDrawList();

    if (ent.type == EntityType::Skyshard) {
        // Star shape with glow
        uint32_t glow = IM_COL32(100, 180, 255, 60);
        uint32_t core = IM_COL32(100, 180, 255, 255);

        // Outer glow circle
        dl->AddCircleFilled({pos.x, pos.y}, 12.0f, glow, 16);
        // Inner star — 5-pointed via line segments
        float r1 = 8.0f, r2 = 4.0f;
        ImVec2 star[10];
        for (int i = 0; i < 10; ++i) {
            float angle = (float)i * 3.14159f / 5.0f - 3.14159f / 2.0f;
            float r = (i % 2 == 0) ? r1 : r2;
            star[i] = {pos.x + cosf(angle) * r, pos.y + sinf(angle) * r};
        }
        dl->AddConvexPolyFilled(star, 10, core);

        char label[64];
        snprintf(label, sizeof(label), "Skyshard [%dm]", (int)ent.distance);
        ImVec2 ts = ImGui::CalcTextSize(label);
        dl->AddText({pos.x - ts.x * 0.5f + 1, pos.y + 14}, IM_COL32(0, 0, 0, 200), label);
        dl->AddText({pos.x - ts.x * 0.5f, pos.y + 13}, core, label);
    }
    else if (ent.type == EntityType::Lorebook) {
        // Book icon — rectangle with lines
        uint32_t color = IM_COL32(200, 140, 255, 255);
        uint32_t glow = IM_COL32(200, 140, 255, 60);

        dl->AddCircleFilled({pos.x, pos.y}, 10.0f, glow, 16);

        // Book shape
        ImVec2 tl(pos.x - 6.0f, pos.y - 5.0f);
        ImVec2 br(pos.x + 6.0f, pos.y + 5.0f);
        dl->AddRectFilled(tl, br, IM_COL32(60, 30, 80, 200));
        dl->AddRect(tl, br, color, 0.0f, 0, 1.5f);
        // Page lines
        dl->AddLine({pos.x - 4, pos.y - 2}, {pos.x + 4, pos.y - 2}, color, 1.0f);
        dl->AddLine({pos.x - 4, pos.y + 0}, {pos.x + 4, pos.y + 0}, color, 1.0f);
        dl->AddLine({pos.x - 4, pos.y + 2}, {pos.x + 4, pos.y + 2}, color, 1.0f);

        char label[64];
        snprintf(label, sizeof(label), "Lorebook [%dm]", (int)ent.distance);
        ImVec2 ts = ImGui::CalcTextSize(label);
        dl->AddText({pos.x - ts.x * 0.5f + 1, pos.y + 12}, IM_COL32(0, 0, 0, 200), label);
        dl->AddText({pos.x - ts.x * 0.5f, pos.y + 11}, color, label);
    }
    else if (ent.type == EntityType::Chest) {
        // Gold box
        uint32_t color = IM_COL32(240, 200, 40, 255);

        ImVec2 tl(pos.x - 7.0f, pos.y - 5.0f);
        ImVec2 br(pos.x + 7.0f, pos.y + 5.0f);
        dl->AddRectFilled(tl, br, IM_COL32(80, 60, 10, 200));
        dl->AddRect(tl, br, color, 1.0f, 0, 1.5f);
        // Lock line
        dl->AddLine({pos.x - 3, pos.y - 5}, {pos.x + 3, pos.y - 5}, color, 2.0f);

        char label[64];
        snprintf(label, sizeof(label), "Chest [%dm]", (int)ent.distance);
        ImVec2 ts = ImGui::CalcTextSize(label);
        dl->AddText({pos.x - ts.x * 0.5f + 1, pos.y + 8}, IM_COL32(0, 0, 0, 200), label);
        dl->AddText({pos.x - ts.x * 0.5f, pos.y + 7}, color, label);
    }
}

void ESP::Render(const FrameworkConfig& config) {
    if (!config.espEnabled)
        return;

    ImGuiIO& io = ImGui::GetIO();
    screenWidth_ = (int)io.DisplaySize.x;
    screenHeight_ = (int)io.DisplaySize.y;

    for (const auto& ent : entities_) {
        if (!ent.isValid) continue;

        Vec2 screenPos;
        if (!WorldToScreen(ent.position, screenPos, screenWidth_, screenHeight_))
            continue;

        uint32_t color = GetEntityColor(ent);

        switch (ent.type) {
        case EntityType::Player:
            DrawEntityBox(ent, screenPos, color);
            DrawHealthBar(screenPos, ent.health, ent.maxHealth);
            break;
        case EntityType::Enemy:
        case EntityType::Boss:
            DrawEntityBox(ent, screenPos, color);
            DrawHealthBar(screenPos, ent.health, ent.maxHealth);
            break;
        case EntityType::NPC: {
            char label[128];
            snprintf(label, sizeof(label), "%s [L%u]", ent.name.c_str(), ent.level);
            ImVec2 ts = ImGui::CalcTextSize(label);
            ImDrawList* dl = ImGui::GetBackgroundDrawList();
            dl->AddText({screenPos.x - ts.x * 0.5f + 1, screenPos.y + 1}, IM_COL32(0, 0, 0, 200), label);
            dl->AddText({screenPos.x - ts.x * 0.5f, screenPos.y}, color, label);
            break;
        }
        case EntityType::ResourceNode:
            DrawNodeIndicator(ent, screenPos);
            break;
        case EntityType::Chest:
        case EntityType::Skyshard:
        case EntityType::Lorebook:
            DrawSpecialIndicator(ent, screenPos);
            break;
        default:
            break;
        }
    }
}

void ESP::RenderRadar(const FrameworkConfig& config) {
    if (!config.radarEnabled)
        return;

    ImGuiIO& io = ImGui::GetIO();
    float radarSize = config.radarSize;
    float radarZoom = config.radarZoom;

    // Position radar in top-right corner
    ImVec2 radarPos(io.DisplaySize.x - radarSize - 20.0f, 20.0f);
    ImVec2 radarCenter(radarPos.x + radarSize * 0.5f, radarPos.y + radarSize * 0.5f);
    float radarRadius = radarSize * 0.5f;

    ImGui::SetNextWindowPos(radarPos);
    ImGui::SetNextWindowSize({radarSize, radarSize});
    ImGui::Begin("##Radar", nullptr,
        ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
        ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoInputs |
        ImGuiWindowFlags_NoBackground);

    ImDrawList* dl = ImGui::GetWindowDrawList();

    // Background circle
    dl->AddCircleFilled(radarCenter, radarRadius, IM_COL32(10, 8, 16, 200), 48);
    dl->AddCircle(radarCenter, radarRadius, IM_COL32(0, 180, 190, 120), 48, 1.5f);

    // Range rings
    dl->AddCircle(radarCenter, radarRadius * 0.33f, IM_COL32(0, 180, 190, 40), 32, 1.0f);
    dl->AddCircle(radarCenter, radarRadius * 0.66f, IM_COL32(0, 180, 190, 40), 32, 1.0f);

    // Cross-hair lines
    dl->AddLine({radarCenter.x - radarRadius, radarCenter.y},
                {radarCenter.x + radarRadius, radarCenter.y}, IM_COL32(0, 180, 190, 30));
    dl->AddLine({radarCenter.x, radarCenter.y - radarRadius},
                {radarCenter.x, radarCenter.y + radarRadius}, IM_COL32(0, 180, 190, 30));

    // Player arrow at center
    float arrowSz = 5.0f;
    dl->AddTriangleFilled(
        {radarCenter.x, radarCenter.y - arrowSz},
        {radarCenter.x - arrowSz * 0.6f, radarCenter.y + arrowSz * 0.6f},
        {radarCenter.x + arrowSz * 0.6f, radarCenter.y + arrowSz * 0.6f},
        IM_COL32(0, 230, 240, 255)
    );

    // Heading rotation
    float cosH = cosf(-localPlayerHeading_);
    float sinH = sinf(-localPlayerHeading_);

    // Draw entity dots
    for (const auto& ent : entities_) {
        if (!ent.isValid) continue;

        Vec3 diff = ent.position - localPlayerPos_;

        // Rotate by player heading so forward is up
        float rx = diff.x * cosH - diff.y * sinH;
        float ry = diff.x * sinH + diff.y * cosH;

        // Scale to radar
        float scale = radarRadius / (config.espMaxDistance / radarZoom);
        float dotX = radarCenter.x + rx * scale;
        float dotY = radarCenter.y - ry * scale;

        // Clip to radar circle
        float dx = dotX - radarCenter.x;
        float dy = dotY - radarCenter.y;
        float dist = sqrtf(dx * dx + dy * dy);
        if (dist > radarRadius - 4.0f) {
            float clampScale = (radarRadius - 4.0f) / dist;
            dotX = radarCenter.x + dx * clampScale;
            dotY = radarCenter.y + dy * clampScale;
        }

        uint32_t color = GetEntityColor(ent);
        float dotSize = 3.0f;

        if (ent.type == EntityType::Player || ent.type == EntityType::Boss)
            dotSize = 4.0f;

        dl->AddCircleFilled({dotX, dotY}, dotSize, color, 8);
    }

    ImGui::End();
}
