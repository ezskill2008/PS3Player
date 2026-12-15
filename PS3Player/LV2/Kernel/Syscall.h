#pragma once
#include <PS3Player/Emu/PPU/PPU.h>

struct PPU;

template<typename T>
T getArg(PPU& ppu, size_t index) {
    static_assert(std::is_integral_v<T> ||
        std::is_enum_v<T>);

    return static_cast<T>(ppu.reg.gpr[3 + index]);
}

typedef bool(*systemCallFunc)(PPU& ppu);

bool Syscall(PPU& ppu);
