#pragma once
#include <cstdint>
#include <vector>
#include <string>

struct FrameworkConfig;
class ProcessHandle;

struct Vec3 {
    float x, y, z;
    Vec3 operator-(const Vec3& o) const { return { x - o.x, y - o.y, z - o.z }; }
    Vec3 operator+(const Vec3& o) const { return { x + o.x, y + o.y, z + o.z }; }
    Vec3 operator*(float s) const { return { x * s, y * s, z * s }; }
    float Length() const;
    float Dot(const Vec3& o) const { return x * o.x + y * o.y + z * o.z; }
};

struct Vec2 {
    float x, y;
};

struct Matrix4x4 {
    float m[4][4];
};

enum class EntityType : uint8_t {
    Player,
    NPC,
    ResourceNode,
    Chest,
    Lorebook,
    Skyshard,
    Enemy,
    Boss,
    Unknown
};

enum class Alliance : uint8_t {
    None = 0,
    AldmeriDominion = 1,
    EbonheartPact = 2,
    DaggerfallCovenant = 3
};

struct EntityData {
    Vec3 position;
    EntityType type;
    Alliance alliance;
    std::string name;
    float health;
    float maxHealth;
    float distance;
    uint32_t classId;
    uint32_t level;
    bool isHostile;
    bool isValid;
};

class ESP {
public:
    void Update(ProcessHandle& proc, const FrameworkConfig& config);
    void Render(const FrameworkConfig& config);
    void RenderRadar(const FrameworkConfig& config);

    const std::vector<EntityData>& GetEntities() const { return entities_; }

private:
    bool WorldToScreen(const Vec3& world, Vec2& screen, int width, int height) const;
    EntityType ClassifyEntity(uint32_t typeField, uint32_t flags) const;
    uint32_t GetEntityColor(const EntityData& ent) const;
    void DrawEntityBox(const EntityData& ent, const Vec2& screenPos, uint32_t color) const;
    void DrawHealthBar(const Vec2& screenPos, float health, float maxHealth) const;
    void DrawNodeIndicator(const EntityData& ent, const Vec2& screenPos) const;
    void DrawSpecialIndicator(const EntityData& ent, const Vec2& screenPos) const;

    std::vector<EntityData> entities_;
    Vec3 localPlayerPos_ = {};
    float localPlayerHeading_ = 0.0f;
    Matrix4x4 viewProjection_ = {};
    int screenWidth_ = 1920;
    int screenHeight_ = 1080;

    uintptr_t entityListBase_ = 0;
    uintptr_t viewMatrixAddr_ = 0;
    bool addressesResolved_ = false;

    // Pattern signatures — these document the byte sequences to scan for in the ESO client.
    // The actual byte patterns match instruction sequences near the data structures.
    static constexpr const char* SIG_ENTITY_LIST = "48 8B 05 ?? ?? ?? ?? 48 85 C0 74 ?? 48 8B 48 08 48 85 C9";
    static constexpr const char* SIG_VIEW_MATRIX = "F3 0F 11 05 ?? ?? ?? ?? F3 0F 11 4D ?? F3 0F 10 45";
    static constexpr const char* SIG_LOCAL_PLAYER = "48 8B 0D ?? ?? ?? ?? 48 85 C9 74 ?? E8 ?? ?? ?? ?? 48 8B D8";
};
