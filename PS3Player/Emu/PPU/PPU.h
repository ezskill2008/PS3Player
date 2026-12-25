#pragma once
#include <PS3Player/Emu/PPU/PPUInstructions.h>
#include <PS3Player/LV2/Memory/GuestMem.h>
#include <PS3Player/LV2/Kernel/SysTypes.h>

#include <bit>

class Process;

struct PPUTraceEntry {
	uint32_t	cia{ 0 };
	uint32_t	raw{ 0 };
};

// A VMX register, stored as one little-endian 128-bit value: b[15] is guest byte 0.
// Lanes then have host endianness, so arithmetic works on them directly.
struct alignas(16) Vr {
	uint8_t b[16]{};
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

	PPURegisters	reg{};
	InstField		inst{};
	InstData		instData{};
	Process*		process{};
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
	PPUTraceEntry	trace[kTraceSize]{};
	uint32_t		traceCount{ 0 };
} PPUThread;

bool PPUCycle(
	PPUThread& ppu);
