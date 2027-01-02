#pragma once
#include <PS3Player/LV2/Kernel/sys_event.h>
#include <PS3Player/LV2/Kernel/sys_memory.h>
#include <PS3Player/LV2/Kernel/sys_spu.h>

//TODO: FIX PRX
#include <PS3Player/LV2/Module/PrxManager.h>

class Kernel {
public:
	EventManager	mEvent{};
	MemoryManager	mMemory{};
	PRXManager		mPrx{ mMemory.GetMemory() };
};
