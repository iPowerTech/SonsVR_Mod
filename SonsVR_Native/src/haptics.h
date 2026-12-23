#pragma once

// Vibration of the controllers. Anything in the mod may ask for a pulse at any time, the strongest one is felt.

#include <cstddef>

namespace sonsvr::haptics {

// What one controller is asked to do. A runtime plays one vibration at a time and drops it for the next one, so a
// weak tick would cut a shot short. Here the weaker one waits, and is felt if it lasts longer.
class Mixer {
public:
    struct Command {
        bool send = false;
        float strength = 0, ms = 0;
    };
    void add(float strength, float ms);
    Command next(double now); // once for each frame

private:
    struct Pulse {
        float strength = 0, ms = 0;
        double ends = 0; // 0 until it was considered for the first time
    };
    static constexpr size_t kMost = 6;
    Pulse pulses_[kMost];
    size_t count_ = 0;
    double playingEnds_ = 0;
    float playing_ = 0;
};

bool install();

// `hand` is 0 for the left controller, 1 for the right one, `strength` goes from 0 to 1.
void pulse(int hand, float strength, float ms);
void both(float strength, float ms);

void update(); // once for each frame, on the main thread

} // namespace sonsvr::haptics
