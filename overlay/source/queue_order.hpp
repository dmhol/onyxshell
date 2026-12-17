#pragma once
#include <algorithm>
#include <array>
#include <cstdint>

namespace music {
constexpr int maxTracks=512;
enum Mode { Ordered, Shuffle, Repeat };
struct Order {
    Mode mode=Ordered;
    int count=0,index=-1,cursor=0;
    std::array<uint16_t,maxTracks> bag{};
    uint32_t seed=1;
    unsigned random(unsigned n) {
        seed^=seed<<13; seed^=seed>>17; seed^=seed<<5;
        return uint32_t((uint64_t(seed)*n)>>32);
    }
    void reshuffle(int first) {
        for (int i=0;i<count;i++) bag[i]=i;
        if (first>=0) std::swap(bag[0],bag[first]);
        for (int i=count-1;i>(first>=0 ? 1:0);--i) {
            int offset=first>=0 ? 1:0;
            std::swap(bag[i],bag[offset+random(i+1-offset)]);
        }
        if (first<0 && count>1 && bag[0]==index) std::swap(bag[0],bag[1+random(count-1)]);
        cursor=0;
    }
    void select(int i) {
        index=i;
        if (mode==Shuffle) reshuffle(index);
    }
    void cycle() {
        mode=Mode((mode+1)%3);
        if (mode==Shuffle) reshuffle(index);
    }
    int step(int dir,bool automatic=false) {
        if (!count) return index=-1;
        if (index<0) return index=mode==Shuffle ? int(bag[0]) : (dir<0 ? count-1:0);
        if (mode==Shuffle) {
            if (dir>0 && cursor+1==count) reshuffle(-1);
            else cursor=(cursor+dir+count)%count;
            index=bag[cursor];
        } else if (!automatic || mode!=Repeat) index=(index+dir+count)%count;
        return index;
    }
};
}
