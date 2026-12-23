#pragma once

// Settings of a camera that only hold while a stereo frame is drawn. The effects that are uncomfortable
// or expensive in a headset are masked for the pipeline, and the camera of the backpack, which draws
// nothing but the backpack, is made to draw the world around it as well.

#include "player.h"

#include <cstdint>

namespace sonsvr::effects {

void remember(il2cpp::Object* camera, player::View view); // call when the camera changes

class CameraSettings {
public:
    CameraSettings(il2cpp::Object* camera, player::View view);
    ~CameraSettings();
    CameraSettings(const CameraSettings&) = delete;
    CameraSettings& operator=(const CameraSettings&) = delete;

private:
    il2cpp::Object* camera_;
    il2cpp::Object* data_;
    int cullingMask_ = 0, clearMode_ = 0, volumeMask_ = 0;
    bool custom_ = false;
    uint64_t settings_[2] = {}, mask_[2] = {};
};

} // namespace sonsvr::effects
