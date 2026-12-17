#include <PS3Player/LV2/Kernel/sys_memory.h>

#include <unordered_map>

constexpr static uint32_t kMemoryBase{ 0x30000000 };
constexpr static uint32_t kMemoryAlign64K{ 0x10000 };
constexpr static uint32_t kMemoryAlign1M{ 0x100000 };

struct memoryRegion {
	addr_t		start{};
	uint32_t	size{};
};

uint32_t									gMemoryNext{ kMemoryBase };
std::unordered_map<uint32_t, memoryRegion>	gRegions{};

int
sys_memory_allocate(
	PPUThread& thread,
	size_t size,
	uint64_t flags,
	addr_t alloc_addr) {
	if (!size) return CELL_EINVAL;

	const uint32_t align{ flags & SYS_MEMORY_PAGE_SIZE_64K ? kMemoryAlign64K : kMemoryAlign1M };

	memoryRegion region{ gMemoryNext, static_cast<uint32_t>(size) };
	if (!thread.guestMem->Map(region.start.guestAddr, region.size, false)) return CELL_ENOMEM;

	gRegions[gMemoryNext] = region;
	gMemoryNext += kMemoryAlign1M;

	thread.guestMem->Write32(alloc_addr.guestAddr, region.start.guestAddr);

	return CELL_OK;
}

int
sys_memory_free(
	PPUThread& thread,
	addr_t start_addr) {
	if (!start_addr.guestAddr) return CELL_EINVAL;

	const auto& pair{ gRegions.find(start_addr.guestAddr) };
	if (pair == gRegions.end()) return CELL_EINVAL;

	memoryRegion& region{ pair->second };
	if (!thread.guestMem->UnMap(region.start.guestAddr, region.size)) return CELL_ENOMEM;

	gRegions.erase(start_addr.guestAddr);

	return CELL_OK;
}
