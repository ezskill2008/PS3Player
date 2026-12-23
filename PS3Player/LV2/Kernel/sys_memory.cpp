#include <PS3Player/LV2/Kernel/sys_memory.h>

#include <map>

struct allocation {
	uint32_t		start{};
	uint32_t		size{};
};

std::map<uint32_t, allocation>		gMemAllocations{};
std::mutex							gMutex{};

int
sys_memory_allocate(
	PPUThread& thread,
	size_t size,
	uint64_t flags,
	be<uint32_t>* alloc_addr) {
	GuestMem& mem{ *thread.guestMem };

	if (!size) return CELL_EINVAL;

	const uint32_t align{ flags & SYS_MEMORY_PAGE_SIZE_64K ? GuestMem::kMemoryAlign64K : GuestMem::kMemoryAlign1M };
	const uint32_t addr{ mem.ReservePages(static_cast<uint32_t>(size), align) };
	if (addr == -1) return CELL_ENOMEM;

	if (!mem.CommitPages(addr, static_cast<uint32_t>(size))) {
		mem.ReleasePages(addr, static_cast<uint32_t>(size));
		return CELL_ENOMEM;
	}

	allocation alloc{};
	alloc.start = addr;
	alloc.size = static_cast<uint32_t>(size);

	if (!mem.IsCommitted(alloc_addr, sizeof(uint32_t))) return CELL_EACCES;
	*alloc_addr = addr;
	
	std::lock_guard lock{ gMutex };
	gMemAllocations[addr] = alloc;

	return CELL_OK;
}

int
sys_memory_free(
	PPUThread& thread,
	be<uint8_t>* start_addr) {
	if (!start_addr) return CELL_EINVAL;

	std::lock_guard lock{ gMutex };

	auto it{ gMemAllocations.find(thread.guestMem->ToGuest(start_addr)) };
	if (it == gMemAllocations.end()) return CELL_EINVAL;

	const allocation& alloc{ it->second };
	GuestMem& mem{ *thread.guestMem };

	if(!mem.DecommitPages(alloc.start, alloc.size)) return false;
	if (!mem.ReleasePages(alloc.start, alloc.size)) return false;

	gMemAllocations.erase(it);

	return CELL_OK;
}

int
sys_memory_get_user_memory_size(
	PPUThread& thread,
	sys_memory_info_t* mem_info) {
	GuestMem& mem{ *thread.guestMem };
	if (!mem.IsCommitted(mem_info, sizeof(sys_memory_info_t))) return CELL_EACCES;

	constexpr uint32_t kTotal{ 0x0D500000 };

	uint32_t used{ 0 };
	{
		std::lock_guard lock{ gMutex };
		for (const auto& [addr, alloc] : gMemAllocations) used += alloc.size;
	}

	mem_info->total_user_memory = kTotal;
	mem_info->available_user_memory = kTotal > used ? kTotal - used : 0;

	return CELL_OK;
}
