#include <PS3Player/LV2/Kernel/sys_memory.h>

#include <array>
#include <map>

/*
To efficiently handle memory allocation and free,
memory is split up into 1M blocks which can be subdivided
into up to 16 64K blocks. To store this, a flat binary array
stores 1M blocks in a uint16_t.
*/

constexpr static uint32_t kMemoryBase{ 0x30000000 };
constexpr static uint32_t kMemoryAlign64K{ 0x10000 };
constexpr static uint32_t kMemoryAlign1M{ 0x100000 };
constexpr static uint32_t kPageSize{ kMemoryAlign64K };
constexpr static uint32_t kPageCount{ 4096 };

struct allocation {
	uint32_t		start{};
	uint32_t		size{};
};

std::array<uint16_t, kPageCount>	gPageBitMap{};
std::array<uint16_t, kPageCount>	gPageCommitMap{};
std::mutex							gMutex{};

std::map<uint32_t, allocation>		gMemAllocations{};

constexpr inline bool 
getPage(
	const std::array<uint16_t, kPageCount>& map,
	uint32_t page) {
	return map[page >> 4] & (1u << (page & 0xF));
}

constexpr inline void 
setPage(
	std::array<uint16_t, kPageCount>& map,
	uint32_t page, 
	bool used) {
	const uint16_t mask = static_cast<uint16_t>(1u << (page & 0xF));
	if (used) map[page >> 4] |= mask;
	else      map[page >> 4] &= static_cast<uint16_t>(~mask);
}

uint32_t
reservePages(
	uint32_t size,
	uint32_t alignment) {
	if (!(size && alignment)) return -1;
	if (alignment < kPageSize || alignment % kPageSize != 0) return -1;

	// 64-bit to avoid overflow on huge sizes
	const uint64_t numPages64{ (uint64_t{ size } + kPageSize - 1) / kPageSize };
	if (numPages64 > kPageCount) return -1;
	const uint32_t numPages{ static_cast<uint32_t>(numPages64) };
	const uint32_t alignPages{ alignment / kPageSize };

	std::lock_guard lock{ gMutex };

	// Only consider start pages whose *address* satisfies the alignment.
	// (kMemoryBase is 256MB-aligned, so this is just page % alignPages
	// for alignments up to 256MB, but this stays correct if the base changes.)
	for (uint32_t start{ 0 }; start + numPages <= kPageCount; ) {
		const uint32_t addr{ kMemoryBase + start * kPageSize };
		if (addr % alignment != 0) { ++start; continue; }

		// Check the run; on conflict, remember where
		uint32_t conflict{ numPages };
		for (uint32_t j{ 0 }; j < numPages; ++j) {
			if (getPage(gPageBitMap, start + j)) { conflict = j; break; }
		}

		if (conflict == numPages) {
			for (uint32_t j{ 0 }; j < numPages; ++j) setPage(gPageBitMap, start + j, true);
			return addr;
		}

		// Skip past the used page that blocked us
		start += conflict + 1;
	}

	return -1;
}

bool
releasePages(
	uint32_t addr, 
	uint32_t size) {
	if (addr < kMemoryBase || addr % kPageSize || !size) return false;

	const uint64_t first{ (addr - kMemoryBase) / kPageSize };
	const uint64_t count{ (uint64_t{ size } + kPageSize - 1) / kPageSize };
	if (first + count > kPageCount) return false;

	std::lock_guard lock{ gMutex };
	for (uint64_t i{ 0 }; i < count; ++i) setPage(gPageBitMap, static_cast<uint32_t>(first + i), false);

	return true;
}

bool
commitPages(
	GuestMem& mem,
	uint32_t addr,
	uint32_t size) {
	if (addr < kMemoryBase || addr % kPageSize || !size) return false;

	const uint64_t first{ (addr - kMemoryBase) / kPageSize };
	const uint64_t count{ (uint64_t{ size } + kPageSize - 1) / kPageSize };
	if (first + count > kPageCount) return false;

	std::lock_guard lock{ gMutex };
	
	for (uint64_t i{ 0 }; i < count; ++i) {
		if (!getPage(gPageBitMap, static_cast<uint32_t>(first + i))) return false;//This should never happen!
		if (getPage(gPageCommitMap, static_cast<uint32_t>(first + i))) return false;//This should never happen!
	}

	mem.Map(addr, static_cast<uint32_t>(count) * kPageSize);
	
	for (uint64_t i{ 0 }; i < count; ++i) setPage(gPageCommitMap, static_cast<uint32_t>(first + i), true);

	return true;
}

bool
decommitPages(
	GuestMem& mem,
	uint32_t addr,
	uint32_t size) {
	if (addr < kMemoryBase || addr % kPageSize || !size) return false;

	const uint64_t first{ (addr - kMemoryBase) / kPageSize };
	const uint64_t count{ (uint64_t{ size } + kPageSize - 1) / kPageSize };
	if (first + count > kPageCount) return false;

	std::lock_guard lock{ gMutex };

	for (uint64_t i{ 0 }; i < count; ++i) {
		if (!getPage(gPageBitMap, static_cast<uint32_t>(first + i))) return false;//This should never happen!
		if (!getPage(gPageCommitMap, static_cast<uint32_t>(first + i))) return false;//This should never happen!
	}

	for (uint64_t i{ 0 }; i < count; ++i) setPage(gPageCommitMap, static_cast<uint32_t>(first + i), false);

	mem.UnMap(addr, size);

	return true;
}

int
sys_memory_allocate(
	PPUThread& thread,
	size_t size,
	uint64_t flags,
	addr_t alloc_addr) {
	if (!size) return CELL_EINVAL;

	const uint32_t align{ flags & SYS_MEMORY_PAGE_SIZE_64K ? kMemoryAlign64K : kMemoryAlign1M };
	const uint32_t addr{ reservePages(static_cast<uint32_t>(size), align) };
	if (addr == -1) return CELL_ENOMEM;

	if (!commitPages(*thread.guestMem, addr, static_cast<uint32_t>(size))) {
		releasePages(addr, static_cast<uint32_t>(size));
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
	auto pair{ gMemAllocations.find(start_addr.guestAddr) };
	if (pair == gMemAllocations.end()) return CELL_EINVAL;

	allocation alloc{ pair->second };

	gMemAllocations.erase(start_addr.guestAddr);

	if (!(decommitPages(*thread.guestMem, alloc.start, alloc.start)
		&& releasePages(alloc.start, alloc.size))) {
		return CELL_EINVAL;
	}

	return CELL_OK;
}

int
sys_memory_get_user_memory_size(
	PPUThread& thread,
	ptr_t<sys_memory_info_t> mem_info) {
	GuestMem& mem{ *thread.guestMem };
	if (!mem.IsMapped(mem_info.guestAddr, mem_info.ptrSize)) return CELL_EACCES;

	mem.Write64(mem_info.guestAddr, 128 * 1024 * 1024);
	mem.Write64(mem_info.guestAddr + 0x08, 128 * 1024 * 1024);

	return CELL_OK;
}
