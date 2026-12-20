#pragma once
#include <libPs3Core/Include/IO/StreamReader.h>

#include <PS3Player/Core/GuestMem.h>
#include <PS3Player/Emu/Emu.h>
#include <PS3Player/Emu/Tls.h>
#include <PS3Player/Emu/PPU/PPU.h>
#include <PS3Player/Emu/Module/Elf.h>
#include <PS3Player/Emu/Module/ModuleList.h>

class Process {
public:
	constexpr static uint32_t kStackBase{ 0xD0000000 };
	constexpr static uint32_t kArgBase{ 0x10000000 };
	constexpr static uint32_t kPrxBase{ 0x10001000 };
	constexpr static uint32_t kHostReturnAddr{ 0xFFFFFFF0 };

	explicit Process(Emulator& emu) : mEmu(emu) { }

	~Process();

	bool Init();

	bool LoadExecutable(const char* guestPath);        // SELF/ELF -> map segments, make main thread
	bool LoadModule(const char* guestPath);            // PRX: returns after relocation + import resolve
	bool CallGuest(uint32_t opdAddr,
		uint64_t arg0,
		uint64_t arg1,
		uint64_t& result);

	bool StartModules();

	Emulator&		mEmu;
	GuestMem		mMemory{};
	SysProcessParam	mProcParams{};
	uint32_t		mNextPrxAddr{ kPrxBase };
	ModuleList		mModules{ mMemory };
	TlsTemplate		mTlsTemplate{};
	PPUThread		mPPU{};

private:
	bool loadElfProgram(const char* guestPath,
		std::vector<uint8_t>& elf);

	bool loadSegments(StreamReader& reader,
		Elf64_Program& prg,
		uint32_t base,
		std::vector<uint32_t>& segs,
		uint32_t& segEnd);

	bool applyPrxRelocs(StreamReader& reader,
		const Elf64_Phdr& phdr,
		const std::vector<uint32_t>& segs);
};
