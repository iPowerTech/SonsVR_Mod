#pragma once

// Finds out where the head of the player is when they play, sitting or standing, for the character to have its own
// head there. The player takes their position and keeps the right stick pressed.

namespace sonsvr::height {

class Calibration {
public:
    // Takes the height of the headset. True once, when it has been held for long enough.
    bool update(bool pressed, float height, double now);
    float progress() const { return progress_; } // 0 to 1
    float height() const { return height_; }     // the average while the stick was held

private:
    bool holding_ = false;
    double since_ = 0, total_ = 0;
    float first_ = 0, progress_ = 0, height_ = 0;
    int samples_ = 0;
};

// Whether the player has crouched, from how much of their usual height is left.
class Crouch {
public:
    bool update(float left) {
        constexpr float kDown = 0.75f, kUp = 0.81f;
        return down_ = left < (down_ ? kUp : kDown);
    }

private:
    bool down_ = false;
};

} // namespace sonsvr::height
