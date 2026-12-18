#pragma once
#include <PS3Player/Emu/PPU/PPUInstructions.h>

#define LC_INSTRUCTION_LENGTH 64

struct PPUThread;

void PrintInstruction(
	const PPUThread& ppu);

void DumpRange(
	const PPUThread& ppu,
	addr_t start,
	addr_t end);

void PPUDump(
	const PPUThread& ppu);
