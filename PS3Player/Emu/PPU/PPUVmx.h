#pragma once
#include <PS3Player/Emu/PPU/PPU.h>

// Returns the handler for a VMX mnemonic (InstMnemonic::Vaddubm and later).
void(*GetVmxOp(InstMnemonic mnemonic))(PPUThread&);
