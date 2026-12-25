#pragma once
#include <PS3Player/Emu/PPU/PPU.h>

// Returns the handler for a floating-point mnemonic (loads/stores, arithmetic,
// compare, convert, move and FPSCR), or nullptr.
void(*GetFpuOp(InstMnemonic mnemonic))(PPUThread&);
