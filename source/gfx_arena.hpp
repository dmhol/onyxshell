#pragma once
#include <cstdint>
// Графічна ділянка пам'яті (gfx_arena.cpp): звідси беруть пам'ять пули deko3d
extern "C" void* onyxGpuStorage(uint32_t size, uint32_t align);
uint64_t gfxArenaRelease();                  // повертає, скільки віддано системі
uint64_t gfxArenaMapped();
void gfxArenaDescribe(char* out, unsigned size);   // для журналу: скільки разів просили, скільки дали, чому відмовила
