#include "effects.h"

#include "config.h"
#include "log.h"

#include <initializer_list>

namespace sonsvr::effects {

namespace {

using il2cpp::Object;
using unity::api;
using unity::field;

// Bits of UnityEngine.Rendering.HighDefinition.FrameSettingsField.
constexpr std::initializer_list<int> kCameraEffects = {14, 67, 81, 82, 86}; // distortion, rough distortion, depth of
                                                                           // field, motion blur, chromatic aberration
constexpr std::initializer_list<int> kScreenSpace = {21, 23, 24, 94}; // contact shadows, reflections, occlusion,
                                                                      // reflections on transparent surfaces
constexpr std::initializer_list<int> kVolumetrics = {28, 29, 79}; // fog, its reprojection, clouds

il2cpp::Ref g_data;
bool g_haveWorld = false;
int g_worldMask = 0, g_worldClear = 0, g_worldVolumes = 0; // of the camera of the player

} // namespace

void remember(Object* camera, player::View view) {
    Object* data = api.Component_GetComponent(camera, api.HDAdditionalCameraData);
    g_data.set(unity::isAlive(data) ? data : nullptr);
    if (g_data.get() == nullptr) {
        LOG_WARN("This camera has no settings for the pipeline");
    } else if (view == player::View::FirstPerson) {
        g_haveWorld = true;
        g_worldMask = api.Camera_get_cullingMask(camera);
        g_worldClear = field<int>(data, api.cameraData_clearColorMode);
        g_worldVolumes = field<int>(data, api.cameraData_volumeLayerMask);
    }
}

CameraSettings::CameraSettings(Object* camera, player::View view)
    : camera_(camera), data_(unity::isAlive(g_data.get()) ? g_data.get() : nullptr),
      cullingMask_(api.Camera_get_cullingMask(camera)) {
    if (data_ == nullptr) {
        return;
    }
    clearMode_ = field<int>(data_, api.cameraData_clearColorMode);
    volumeMask_ = field<int>(data_, api.cameraData_volumeLayerMask);
    if (view == player::View::Inventory && g_haveWorld) {
        api.Camera_set_cullingMask(camera, cullingMask_ | g_worldMask);
        field<int>(data_, api.cameraData_clearColorMode) = g_worldClear;
        field<int>(data_, api.cameraData_volumeLayerMask) = g_worldVolumes;
    }

    bool& custom = field<bool>(data_, api.cameraData_customRendering);
    auto* settings = &field<uint64_t>(data_, api.cameraData_frameSettings);
    auto* mask = &field<uint64_t>(data_, api.cameraData_frameSettingsMask);
    custom_ = custom;
    for (int i = 0; i < 2; ++i) {
        settings_[i] = settings[i];
        mask_[i] = mask[i];
        if (!custom) {
            mask[i] = 0; // ignored so far, so it must not start to count now
        }
    }
    custom = true;
    const auto turnOff = [&](std::initializer_list<int> bits) {
        for (int bit : bits) {
            mask[bit / 64] |= 1ull << (bit % 64);
            settings[bit / 64] &= ~(1ull << (bit % 64));
        }
    };
    if (g_config.cameraEffectsOff) {
        turnOff(kCameraEffects);
    }
    if (g_config.screenSpaceOff) {
        turnOff(kScreenSpace);
    }
    if (g_config.volumetricsOff) {
        turnOff(kVolumetrics);
    }
}

CameraSettings::~CameraSettings() {
    if (unity::isAlive(camera_) && api.Camera_get_cullingMask(camera_) != cullingMask_) {
        api.Camera_set_cullingMask(camera_, cullingMask_);
    }
    if (data_ == nullptr || !unity::isAlive(data_)) {
        return;
    }
    field<int>(data_, api.cameraData_clearColorMode) = clearMode_;
    field<int>(data_, api.cameraData_volumeLayerMask) = volumeMask_;
    field<bool>(data_, api.cameraData_customRendering) = custom_;
    for (int i = 0; i < 2; ++i) {
        (&field<uint64_t>(data_, api.cameraData_frameSettings))[i] = settings_[i];
        (&field<uint64_t>(data_, api.cameraData_frameSettingsMask))[i] = mask_[i];
    }
}

} // namespace sonsvr::effects
