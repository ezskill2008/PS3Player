#pragma once
#include <PS3Player/Emu/SPU/SPUMemory.h>
#include <PS3Player/Emu/SPU/SPUInstructions.h>
#include <PS3Player/Emu/VecHelpers.h>
#include <PS3Player/LV2/Memory/GuestMem.h>

struct SPUThread {
	Vr				gpr[128]{};
	Vr				spr[128]{};
	SpuLocalStorage	memory{};
	uint32_t		pc{};		// address of the executing instruction
	uint32_t		npc{};		// preset to pc + 4 before a handler runs, branches overwrite it
	SpuInstField	inst{};

	uint32_t		srr0{};					// interrupt return address
	bool			interruptsEnabled{ false };
	bool			stopped{ false };		// set by stop, stopd and the halt instructions
	bool			halted{ false };		// set by the halt instructions only
	uint32_t		stopCode{};				// 14 bit stop-and-signal type
	Vr				fpscr{};
};
