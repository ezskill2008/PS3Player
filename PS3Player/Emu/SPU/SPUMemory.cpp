#include <PS3Player/Emu/SPU/SPUMemory.h>

SpuLocalStorage::SpuLocalStorage() {
	mMemory = std::make_unique<uint8_t[]>(kLocalStorageSize);
}

SpuLocalStorage::~SpuLocalStorage() {
}

Vr
SpuLocalStorage::Read128(
	uint32_t addr) const {
	if (!ValidateAccess()) return {};
	
	Vr value{};
	memcpy(&value.b[0], mMemory.get() + (addr & 0x3FFF0), 16);
	
	return value;
}

void
SpuLocalStorage::Write128(
	uint32_t addr, 
	const Vr& value) const {
	if (!ValidateAccess()) return;

	memcpy(mMemory.get() + (addr & 0x3FFF0), &value.b[0], 16);
}
