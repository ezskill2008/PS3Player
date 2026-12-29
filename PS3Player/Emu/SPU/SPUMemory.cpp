#include <PS3Player/Emu/SPU/SPUMemory.h>

#include <algorithm>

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
	// Local storage is big endian, Vr keeps guest byte 0 in b[15].
	const uint8_t* src{ mMemory.get() + (addr & 0x3FFF0) };
	std::reverse_copy(src, src + 16, value.b);
	
	return value;
}

void
SpuLocalStorage::Write128(
	uint32_t addr, 
	const Vr& value) const {
	if (!ValidateAccess()) return;

	std::reverse_copy(value.b, value.b + 16, mMemory.get() + (addr & 0x3FFF0));
}
