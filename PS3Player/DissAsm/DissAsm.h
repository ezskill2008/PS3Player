#pragma once
#include <PS3Player/Emu/PPU/PPUInstructions.h>

#define LC_INSTRUCTION_LENGTH 64

struct PPUThread;
struct Elf64_Program;
struct GuestMem;

struct DissassemblyOptions {
	bool		includePc{ false };
	bool		followThrough{ false };
	uint32_t	nonFollowOps{ 256 };
};

void PrintInstruction(
	uint32_t raw,
	uint32_t pc);

bool OutputDissassemblyToStdOut(
	const Elf64_Program& prg,
	const GuestMem& mem,
	const DissassemblyOptions& options = {});

void PPUDump(
	const PPUThread& ppu);
