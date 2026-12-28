#pragma once
#include <PS3Player/Emu/VecHelpers.h>
#include <PS3Player/LV2/Memory/GuestMem.h>

//TODO: Read and write need to raise exceptions on fail?
class SpuLocalStorage {
public:
	constexpr static uint32_t kLocalStorageSize{ 0x40000 };
	constexpr static uint32_t kLocalStorageMask{ kLocalStorageSize - 1 };
	
	SpuLocalStorage();
	~SpuLocalStorage();

	Vr Read128(
		uint32_t addr) const;
	
	void Write128(
		uint32_t addr, 
		const Vr& value) const;

	uint8_t* Base() const {
		return mMemory.get();
	}

private:
	inline bool ValidateAccess(uint32_t addr) const {
		if (!mMemory.get()) {
			printf("SPU LocalStorage: No memory!\n");
			return false;
		}
		if ((addr & 0x7F) != 0) {
			printf("SPU LocalStorage: Access not aligned!\n");
			return false;
		}
	}

	std::unique_ptr<uint8_t[]>	mMemory{};
};

class MFC {
public:

private:
};
