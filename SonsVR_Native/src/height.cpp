#include "height.h"

#include <algorithm>
#include <cmath>

namespace sonsvr::height {

bool Calibration::update(bool pressed, float height, double now) {
    constexpr double kHoldMs = 1500;
    constexpr float kStill = 0.05f; // metres
    if (!pressed) {
        holding_ = false;
        progress_ = 0;
        return false;
    }
    if (!holding_ || std::abs(height - first_) > kStill) {
        holding_ = true;
        since_ = now;
        first_ = height;
        total_ = 0;
        samples_ = 0;
    }
    total_ += height;
    ++samples_;
    progress_ = static_cast<float>(std::clamp((now - since_) / kHoldMs, 0.0, 1.0));
    if (progress_ < 1) {
        return false;
    }
    height_ = static_cast<float>(total_ / samples_);
    holding_ = false;
    return true;
}

} // namespace sonsvr::height
