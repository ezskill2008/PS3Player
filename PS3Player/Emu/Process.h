#pragma once
#include <PS3Player/Core/GuestMem.h>
#include <PS3Player/Elf/Elf.h>
#include <PS3Player/Emu/Emu.h>
#include <PS3Player/Emu/PPU/PPU.h>

class Process {
public:
	constexpr static uint32_t kStackBase{ 0xD0000000 };

	explicit Process(Emulator& emu) : mEmu(emu) {}
	~Process() {
		mMemory.Release();
	}

	bool LoadExecutable(const char* guestPath);        // SELF/ELF -> map segments, make main thread
	bool LoadModule(const char* guestPath);            // PRX: returns after relocation + import resolve

	Emulator&		mEmu;
	GuestMem		mMemory{};
	Elf64_Program	mElf{};
	SysProcessParam	mProcParams{};
	PPU				mPPU{};
	//List of threads
};
