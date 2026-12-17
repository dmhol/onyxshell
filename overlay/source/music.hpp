#pragma once
#include <switch.h>
#include <string>
#include "queue_order.hpp"

namespace music {
struct View {
    int count=0, index=-1, volume=40;
    Mode mode=Ordered;
    bool playing=false, scanning=false, error=false, limited=false;
    u64 frame=0, length=0;
    std::string title;
    float envelope[48]{};
    unsigned revision=0;
};
bool scan();
View view();
std::string title(int index);
void toggle();
void play(int index);
void step(int direction);
void cycle();
void volume(int percent);
void seek(u64 frame);
void mix(s16* output,int frames);
void pause();
}
