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
	addr_t alloc_addr) {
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

	thread.guestMem->Write32(alloc_addr.guestAddr, addr);
	
	std::lock_guard lock{ gMutex };
	gMemAllocations[addr] = alloc;

	return CELL_OK;
}

int
sys_memory_free(
	PPUThread& thread,
	addr_t start_addr) {
	if (!start_addr.guestAddr) return CELL_EINVAL;

	std::lock_guard lock{ gMutex };

	auto it{ gMemAllocations.find(start_addr.guestAddr) };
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
	ptr_t<sys_memory_info_t> mem_info) {
	GuestMem& mem{ *thread.guestMem };
	if (!mem.IsCommitted(mem_info.guestAddr, mem_info.ptrSize)) return CELL_EACCES;

	constexpr uint32_t kTotal{ 0x0D500000 };

	uint32_t used{ 0 };
	{
		std::lock_guard lock{ gMutex };
		for (const auto& [addr, alloc] : gMemAllocations) used += alloc.size;
	}

	mem.Write32(mem_info.guestAddr, kTotal);
	mem.Write32(mem_info.guestAddr + 0x04, kTotal > used ? kTotal - used : 0);

	return CELL_OK;
}
