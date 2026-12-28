#include <PS3Player/Emu/SPU/SPUMemory.h>

SpuLocalStorage::SpuLocalStorage() {
	mMemory = std::make_unique<uint8_t[]>(kLocalStorageSize);
}

SpuLocalStorage::~SpuLocalStorage() {
	mMemory.release();
}

Vr
SpuLocalStorage::Read128(
	uint32_t addr) const {
	if (!ValidateAccess(addr)) return {};
	
	Vr value{};
	memcpy(&value.b[0], mMemory.get() + (addr & kLocalStorageMask), 16);
	
	return value;
}

void
SpuLocalStorage::Write128(
	uint32_t addr, 
	const Vr& value) const {
	if (!ValidateAccess(addr)) return;

	memcpy(mMemory.get() + (addr & kLocalStorageMask), &value.b[0], 16);
}
