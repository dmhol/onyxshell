#pragma once
#include <cstdint>

// 48 kHz stereo. Drain the queue with silence before closing the output.
struct PowerFade {
    static constexpr int duration = 48 * 40;
    int left = -1;
    void start(int delayMs = 0) { left = duration + 48 * delayMs; }
    void mix(int16_t* samples, int frames) {
        if (left < 0) return;
        for (int i = 0; i < frames; ++i) {
            if (left < duration)
                for (int c = 2*i; c < 2*i+2; ++c)
                    samples[c] = int16_t(int(samples[c]) * left / duration);
            if (left > 0) --left;
        }
    }
};
