#pragma once
#include <PS3Player/Emu/SPU/SPUMemory.h>
#include <PS3Player/Emu/SPU/SPUInstructions.h>
#include <PS3Player/Emu/VecHelpers.h>
#include <PS3Player/LV2/Memory/GuestMem.h>

struct SPUThread {
	Vr				gpr[128]{};
	Vr				spr[128]{};
	SpuLocalStorage	memory{};
	uint32_t		pc{};
	SpuInstField	inst{};
};
