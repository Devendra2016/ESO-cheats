#include "camera.h"
#include "../core/process.h"
#include "../core/pattern.h"
#include "../core/config.h"
#include <cstring>

// Camera struct layout — offsets from the camera base pointer.
// The camera base is a global pointer resolved via pattern scan.
namespace cam_offsets {
    constexpr uint32_t FOV          = 0x28;  // float, radians
    constexpr uint32_t ZOOM_CUR    = 0x2C;  // float, current zoom distance
    constexpr uint32_t ZOOM_MAX    = 0x30;  // float, max zoom distance (clamped by client)
    constexpr uint32_t PITCH_MIN   = 0x38;  // float, min pitch angle (radians, negative = look down)
    constexpr uint32_t PITCH_MAX   = 0x3C;  // float, max pitch angle (radians, positive = look up)
    constexpr uint32_t POS_X       = 0x40;  // float
    constexpr uint32_t POS_Y       = 0x44;  // float
    constexpr uint32_t POS_Z       = 0x48;  // float
}

// Degree/radian conversion
static constexpr float DEG2RAD = 3.14159265f / 180.0f;

bool Camera::ResolveAddresses(ProcessHandle& proc) {
    Pattern pat;

    uintptr_t camSig = pat.ScanModule(proc, "eso64.exe", SIG_CAMERA);
    if (!camSig) return false;

    // Resolve RIP-relative: 48 8B 05 [XX XX XX XX]
    int32_t disp = proc.Read<int32_t>(camSig + 3);
    cameraBase_ = camSig + 7 + disp;

    // Position update instruction — target for NOP when free-cam is active
    uintptr_t posSig = pat.ScanModule(proc, "eso64.exe", SIG_CAM_POS_UPDATE);
    if (!posSig) return false;
    cameraPosUpdateAddr_ = posSig;

    // Compute individual field addresses from the camera object pointer
    uintptr_t camPtr = proc.Read<uintptr_t>(cameraBase_);
    if (!camPtr) return false;

    fovAddr_ = camPtr + cam_offsets::FOV;
    zoomMaxAddr_ = camPtr + cam_offsets::ZOOM_MAX;
    pitchMinAddr_ = camPtr + cam_offsets::PITCH_MIN;
    pitchMaxAddr_ = camPtr + cam_offsets::PITCH_MAX;

    return true;
}

void Camera::Update(ProcessHandle& proc, const FrameworkConfig& config) {
    if (!config.cameraHackEnabled)
        return;

    if (!addressesResolved_) {
        addressesResolved_ = ResolveAddresses(proc);
        if (!addressesResolved_)
            return;
    }

    // Re-read the camera object pointer each frame since it may be reallocated
    uintptr_t camPtr = proc.Read<uintptr_t>(cameraBase_);
    if (!camPtr) return;

    fovAddr_ = camPtr + cam_offsets::FOV;
    zoomMaxAddr_ = camPtr + cam_offsets::ZOOM_MAX;
    pitchMinAddr_ = camPtr + cam_offsets::PITCH_MIN;
    pitchMaxAddr_ = camPtr + cam_offsets::PITCH_MAX;

    // Cache originals on first successful read
    if (!originalsCached_) {
        originalFov_ = proc.Read<float>(fovAddr_);
        originalZoomMax_ = proc.Read<float>(zoomMaxAddr_);
        originalPitchMin_ = proc.Read<float>(pitchMinAddr_);
        originalPitchMax_ = proc.Read<float>(pitchMaxAddr_);
        proc.Read(cameraPosUpdateAddr_, originalPosUpdateBytes_, sizeof(originalPosUpdateBytes_));

        // Sanity check — default FOV should be around 1.0-1.2 rad (~60-70 deg)
        if (originalFov_ < 0.1f || originalFov_ > 3.0f) {
            originalFov_ = 1.0472f; // 60 deg fallback
        }
        if (originalZoomMax_ < 1.0f || originalZoomMax_ > 200.0f) {
            originalZoomMax_ = 12.0f; // default ESO max zoom
        }

        originalsCached_ = true;
    }

    // Apply FOV
    float fovRad = config.cameraFov * DEG2RAD;
    proc.Write<float>(fovAddr_, fovRad);

    // Apply max zoom
    proc.Write<float>(zoomMaxAddr_, config.cameraMaxZoom);

    // Unlock pitch limits
    if (config.cameraUnlockPitch) {
        proc.Write<float>(pitchMinAddr_, -89.0f * DEG2RAD);
        proc.Write<float>(pitchMaxAddr_, 89.0f * DEG2RAD);
    }

    // Free-cam: NOP the camera position update instruction
    if (config.cameraFreeCam && !freeCamActive_) {
        // The position update is 15 bytes (3x MOVSS stores for X/Y/Z):
        // F3 0F 11 43 XX  F3 0F 11 4B XX  F3 0F 11 53 XX
        // NOP all 15 bytes
        uint8_t nops[15];
        memset(nops, 0x90, sizeof(nops));
        proc.Write(cameraPosUpdateAddr_, nops, sizeof(nops));
        freeCamActive_ = true;
    }
    else if (!config.cameraFreeCam && freeCamActive_) {
        // Restore the original position update instruction
        proc.Write(cameraPosUpdateAddr_, originalPosUpdateBytes_, 15);
        freeCamActive_ = false;
    }
}

void Camera::Restore(ProcessHandle& proc) {
    if (!originalsCached_ || !addressesResolved_)
        return;

    uintptr_t camPtr = proc.Read<uintptr_t>(cameraBase_);
    if (!camPtr) return;

    // Restore all values to originals
    proc.Write<float>(camPtr + cam_offsets::FOV, originalFov_);
    proc.Write<float>(camPtr + cam_offsets::ZOOM_MAX, originalZoomMax_);
    proc.Write<float>(camPtr + cam_offsets::PITCH_MIN, originalPitchMin_);
    proc.Write<float>(camPtr + cam_offsets::PITCH_MAX, originalPitchMax_);

    // Restore position update instruction if we NOPed it
    if (freeCamActive_) {
        proc.Write(cameraPosUpdateAddr_, originalPosUpdateBytes_, 15);
        freeCamActive_ = false;
    }
}
