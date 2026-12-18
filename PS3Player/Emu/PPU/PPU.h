#pragma once
#include <PS3Player/Core/GuestMem.h>
#include <PS3Player/Emu/PPU/PPUInstructions.h>
#include <libPs3Core/Include/CoreTypes.h>

#include <bit>

struct PPURegisters {
	uint64_t	gpr[32]{};
	uint64_t	fpr[32]{};
	__m128		vmx[32]{};
	uint32_t	cr{ 0 };
	uint64_t	lr{ 0 };
	uint64_t	ctr{ 0 };
	uint64_t	xer{ 0 };
	uint32_t	vrsave{ 0 };
	uint32_t	pc{ 0 };
	uint64_t	timeBase{};

	inline double GetFprDouble(int i) const { return std::bit_cast<double>(fpr[i]); }
	inline void SetFprDouble(int i, double v) { fpr[i] = std::bit_cast<uint64_t>(v); }
};

typedef struct PPUThread {
	PPURegisters	reg{};
	InstField		inst{};
	InstData		instData{};
	GuestMem*		guestMem{};
	uint64_t		operands[5]{};
	uint32_t		cia{ 0 };
	uint32_t		threadId{};
	uint32_t		threadPriority{};
	uint32_t		exitReq{ 0 };
	uint32_t		exitCode{ 0 };
	uint32_t		memAccess{ 0 };
	uint32_t		resAddr{ 0 };
	uint64_t		resValue{ 0 };
	bool			resValid{ false };
} PPUThread;

bool PPUCycle(
	PPUThread& ppu);
