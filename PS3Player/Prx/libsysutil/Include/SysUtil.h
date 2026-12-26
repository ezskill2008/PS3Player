#pragma once
#include <PS3Player/Emu/PPU/PPU.h>

typedef void (*sysutilCallback)(uint64_t status, uint64_t param, void* usrdata);

int cellSysutilRegisterCallback(
	PPUThread& thread,
	int32_t slot,
	void* callback,
	void* userData);
