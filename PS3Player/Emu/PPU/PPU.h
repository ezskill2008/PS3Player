#pragma once
#include <PS3Player/Emu/PPU/PPUInstructions.h>
#include <PS3Player/Emu/VecHelpers.h>
#include <PS3Player/LV2/Kernel.h>

#include <bit>

class Process;
class Kernel;

struct PPUTraceEntry {
	uint32_t	cia{ 0 };
	uint32_t	raw{ 0 };
};

struct PPURegisters {
	uint64_t	gpr[32]{};
	uint64_t	fpr[32]{};
	uint32_t	fpscr{ 0 };
	Vr			vmx[32]{};
	uint32_t	cr{ 0 };
	uint64_t	lr{ 0 };
	uint64_t	ctr{ 0 };
	uint64_t	xer{ 0 };
	uint32_t	vrsave{ 0 };
	uint32_t	vscr{ 0x00010000 };	// NJ set, SAT clear
	uint32_t	pc{ 0 };
	uint64_t	timeBase{};

	inline double GetFprDouble(int i) const { return std::bit_cast<double>(fpr[i]); }
	inline void SetFprDouble(int i, double v) { fpr[i] = std::bit_cast<uint64_t>(v); }
};

typedef struct PPUThread {
	constexpr static uint32_t kTraceSize{ 32 };

	explicit PPUThread(Kernel& k) 
		: kernel(k), mem(k.mMemory.GetMemory()) {}

	PPURegisters	reg{};
	InstField		inst{};
	InstData		instData{};
	Process*		process{};
	GuestMem*		guestMem{};
	Kernel&			kernel;
	GuestMem&		mem;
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
	PPUTraceEntry	trace[kTraceSize]{};
	uint32_t		traceCount{ 0 };
} PPUThread;

bool PPUCycle(
	PPUThread& ppu);

#include <PS3Player/Emu/FuncWrapper.h>
