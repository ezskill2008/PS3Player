#include <PS3Player/LV2/Kernel/Syscall.h>

#include <array>

std::array<systemCallFunc, 1024> gSystemFuncs {

};

bool
Syscall(PPU& ppu) {
	const uint64_t scNum{ ppu.reg.gpr[11] };
	if (scNum >= 1024) return false;

	systemCallFunc scFunc{ gSystemFuncs[scNum] };
	if (!scFunc) {
		printf("Syscall %u not implemented!\n", static_cast<uint32_t>(scNum));
		return false;
	}

	scFunc(ppu);

	return true;
}
