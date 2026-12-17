#pragma once
#include <PS3Player/Emu/PPU/PPU.h>

#include <mutex>
#include <unordered_map>

struct PPUThread;

bool Syscall(PPUThread& ppu);
