#pragma once
#include <cstdint>

struct FrameworkConfig;
class ProcessHandle;

class Camera {
public:
    void Update(ProcessHandle& proc, const FrameworkConfig& config);
    void Restore(ProcessHandle& proc);

private:
    bool ResolveAddresses(ProcessHandle& proc);

    uintptr_t cameraBase_ = 0;
    uintptr_t fovAddr_ = 0;
    uintptr_t zoomMaxAddr_ = 0;
    uintptr_t pitchMinAddr_ = 0;
    uintptr_t pitchMaxAddr_ = 0;
    uintptr_t cameraPosUpdateAddr_ = 0;

    float originalFov_ = 0.0f;
    float originalZoomMax_ = 0.0f;
    float originalPitchMin_ = 0.0f;
    float originalPitchMax_ = 0.0f;
    uint8_t originalPosUpdateBytes_[8] = {};

    bool addressesResolved_ = false;
    bool originalsCached_ = false;
    bool freeCamActive_ = false;

    // Instruction sequence near the camera struct base pointer
    static constexpr const char* SIG_CAMERA = "48 8B 05 ?? ?? ?? ?? F3 0F 10 40 ?? F3 0F 10 48 ?? F3 0F 10 50";
    // The instruction that writes camera position from player position — NOP target for free-cam
    static constexpr const char* SIG_CAM_POS_UPDATE = "F3 0F 11 43 ?? F3 0F 11 4B ?? F3 0F 11 53 ?? 48 8B 5C 24";
};
