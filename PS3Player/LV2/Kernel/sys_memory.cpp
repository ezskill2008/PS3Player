#include <PS3Player/LV2/Kernel/sys_memory.h>
#include <PS3Player/Emu/PPU/PPU.h>

#include <Windows.h>

namespace {
constexpr uint64_t kAreaGranularity{ 0x10000000 };  // 256 MB
constexpr uint64_t kPageFlag64K{ 0x200 };
constexpr uint64_t kPageFlag1M{ 0x400 };
constexpr uint64_t kPageFlagMask{ 0xF00 };

// flags 0 means 1 MB pages
uint32_t
areaPageSize(uint64_t flags) {
	return (flags & kPageFlagMask) == kPageFlag64K
		? GuestMem::kMemoryAlign64K
		: GuestMem::kMemoryAlign1M;
}

HANDLE
createSection(uint64_t size) {
	return CreateFileMappingW(
		INVALID_HANDLE_VALUE,
		nullptr,
		PAGE_READWRITE,
		0,
		static_cast<DWORD>(size),
		nullptr);
}
}

int
sys_memory_container_create(
    PPUThread& thread,
    be<sys_memory_container_t>* cid,
    size_t yield_size) {
    if (!thread.mem.IsCommitted(cid, sizeof(sys_memory_container_t))) return CELL_EACCES;

    sys_memory_container_t id{};

    const int r{ thread.kernel.mMemory.MemContainerCreate(id, yield_size) };

    if (r == CELL_OK) {
        *cid = id;
    }

    return r;
}

int
sys_memory_container_destroy(
    PPUThread& thread,
    sys_memory_container_t cid) {
    return thread.kernel.mMemory.MemContainerDestroy(cid);
}

int
sys_mmapper_free_shared_memory(
    PPUThread& thread,
    sys_memory_t id) {
#if LV2_ENABLE_ARG_LOGGING
    printf("sys_mmapper_free_shared_memory(%u)\n", id);
#endif

    return thread.kernel.mMemory.MMapperFreeSharedMemory(id);
}

int
sys_mmapper_allocate_address(
    PPUThread& thread,
    uint32_t size,
    uint64_t flags,
    uint32_t alignment,
    be<uint32_t>* alloc_addr) {

#if LV2_ENABLE_ARG_LOGGING
    printf("sys_mmapper_allocate_address(%u)\n", size);
#endif

    if (!thread.guestMem->IsCommitted(
        alloc_addr, sizeof(uint32_t)))
        return CELL_EFAULT;

    addr_t addr{};
    const int r{ thread.kernel.mMemory.MMapperAllocateAddress(size, flags, alignment, addr) };
    if (r != CELL_OK) return r;

    *alloc_addr = addr.guestAddr;

    return CELL_OK;
}

int
sys_mmapper_free_address(
    PPUThread& thread, 
    sys_addr_t start_addr) {
#if LV2_ENABLE_ARG_LOGGING
    printf("sys_mmapper_free_address(%u)\n", start_addr.guestAddr);
#endif

    return thread.kernel.mMemory.MMapperFreeAddress(start_addr);
}

int
sys_mmapper_allocate_shared_memory(
    PPUThread& thread,
    uint64_t ipcKey,
    uint64_t size,
    uint64_t flags,
    be<sys_memory_t>* memId) {

#if LV2_ENABLE_ARG_LOGGING
    printf("sys_mmapper_allocate_shared_memory(%llu)\n", size);
#endif

    if (!thread.guestMem->IsCommitted(memId, sizeof(sys_memory_t)))
        return CELL_EFAULT;

    const uint32_t align{
        (flags & SYS_MEMORY_PAGE_SIZE_64K)
            ? GuestMem::kMemoryAlign64K
            : GuestMem::kMemoryAlign1M
    };

    sys_memory_t id{};
    const int r{ thread.kernel.mMemory.MMapperAllocateSharedMemory(ipcKey, size, align, id) };
    if (r != CELL_OK) return r;

    *memId = id;

    return CELL_OK;
}


int
sys_mmapper_map_shared_memory(
    PPUThread& thread,
    uint32_t addr,
    sys_memory_t memId,
    uint64_t flags) {

#if LV2_ENABLE_ARG_LOGGING
    printf("sys_mmapper_map_shared_memory(%u, %u)\n",
        addr, memId);
#endif

    return thread.kernel.mMemory.MMapperMapSharedMemory(addr, memId, flags);
}


int
sys_mmapper_unmap_shared_memory(
    PPUThread& thread,
    uint32_t addr,
    be<sys_memory_t>* memId) {

#if LV2_ENABLE_ARG_LOGGING
    printf("sys_mmapper_unmap_shared_memory(%u)\n", addr);
#endif

    if (!thread.guestMem->IsCommitted(memId, sizeof(sys_memory_t)))
        return CELL_EFAULT;

    sys_memory_t id{};
    const int r{ thread.kernel.mMemory.MMapperUnMapSharedMemory(addr, &id) };
    if (r != CELL_OK) return r;

    *memId = id;

    return CELL_OK;
}


int
sys_mmapper_search_and_map(
    PPUThread& thread,
    uint32_t start_addr,
    sys_memory_t mem_id,
    uint64_t flags,
    be<uint32_t>* alloc_addr) {

#if LV2_ENABLE_ARG_LOGGING
    printf("sys_mmapper_search_and_map(%08X, %u)\n",
        start_addr, mem_id);
#endif

    if (!thread.guestMem->IsCommitted(alloc_addr, sizeof(uint32_t)))
        return CELL_EFAULT;

    addr_t addr{};
    const int r{ thread.kernel.mMemory.MMapperSearchAndMap(start_addr, mem_id, flags, addr) };
    if (r != CELL_OK) return r;

    *alloc_addr = addr.guestAddr;

    return CELL_OK;
}


int
sys_memory_allocate(
    PPUThread& thread,
    size_t size,
    uint64_t flags,
    be<uint32_t>* alloc_addr) {

#if LV2_ENABLE_ARG_LOGGING
    printf("sys_memory_allocate(%zu)\n", size);
#endif

    if (!thread.mem.IsCommitted(alloc_addr, sizeof(uint32_t))) return CELL_EFAULT;

    const uint32_t align{
        (flags & SYS_MEMORY_PAGE_SIZE_64K)
            ? GuestMem::kMemoryAlign64K
            : GuestMem::kMemoryAlign1M
    };

    addr_t addr{};
    const int r{ thread.kernel.mMemory.MemAllocate(size, align, addr) };
    if (r != CELL_OK) return r;

    *alloc_addr = addr.guestAddr;

    return CELL_OK;
}

int
sys_memory_free(
    PPUThread& thread,
    uint32_t start_addr) {

#if LV2_ENABLE_ARG_LOGGING
    printf("sys_memory_free(%08X)\n", start_addr);
#endif

    return thread.kernel.mMemory.MemFree(start_addr);
}

int
sys_memory_allocate_from_container(
    PPUThread& thread, 
    uint64_t size, 
    sys_memory_container_t container, 
    uint64_t flags, 
    be<uint32_t>* alloc_addr) {

#if LV2_ENABLE_ARG_LOGGING
    printf("sys_memory_allocate_from_container(%llu, %u)\n", size, container);
#endif

    const uint32_t align{
    (flags & SYS_MEMORY_PAGE_SIZE_64K)
        ? GuestMem::kMemoryAlign64K
        : GuestMem::kMemoryAlign1M
    };

    addr_t addr{};
    const int r{ thread.kernel.mMemory.MemAllocateFromContainer(size, container, align, addr) };
    if (r != CELL_OK) return r;

    *alloc_addr = addr.guestAddr;

    return CELL_OK;
}

int
sys_memory_container_get_size(
    PPUThread& thread, 
    sys_memory_info_t* mem_info, 
    sys_memory_container_t cid) {
    if (!thread.mem.IsCommitted(mem_info, sizeof(sys_memory_info_t))) return CELL_EACCES;

    auto& container{ thread.kernel.mMemory.GetMemContainer(cid) };
    if (!container.get()) return CELL_ESRCH;

    mem_info->total_user_memory = static_cast<uint32_t>(container->totalSize);
    mem_info->available_user_memory = static_cast<uint32_t>(container->Available());

    return CELL_OK;
}

int
sys_memory_get_user_memory_size(
    PPUThread& thread,
    sys_memory_info_t* mem_info) {
    if (!thread.mem.IsCommitted(mem_info, sizeof(sys_memory_info_t))) return CELL_EACCES;

    auto& container{ thread.kernel.mMemory.GetDefaultContainer() };

    mem_info->total_user_memory = static_cast<uint32_t>(container.totalSize);
    mem_info->available_user_memory = static_cast<uint32_t>(container.Available());

    return CELL_OK;
}

int
sys_mmapper_allocate_memory_from_container(
    PPUThread& thread, 
    uint64_t size, 
    sys_memory_container_t container, 
    uint64_t flags, 
    be<sys_memory_t>* mem_id) {

#if LV2_ENABLE_ARG_LOGGING
    printf("sys_mmapper_allocate_memory_from_container(%llu, %u)\n", size, container);
#endif

    if (!thread.guestMem->IsCommitted(mem_id, sizeof(sys_memory_t)))
        return CELL_EFAULT;

    const uint32_t align{
        (flags & SYS_MEMORY_PAGE_SIZE_64K)
            ? GuestMem::kMemoryAlign64K
            : GuestMem::kMemoryAlign1M
    };

    sys_memory_t id{};
    const int r{ thread.kernel.mMemory.MMapperAllocateSharedMemoryFromContainer(size, container, align, id) };
    if (r != CELL_OK) return r;

    *mem_id = id;

    return CELL_OK;
}


MemoryManager::MemoryManager() {
	if (!mMemory.Initialize()) {
		printf("MemoryManager::MemoryManager() Failed to init memory!\n");
	}
}

int
MemoryManager::VmMemoryMap(
	uint64_t vsize,
	uint64_t psize,
	sys_memory_container_t cid,
	uint64_t flags,
	uint64_t policy,
	addr_t& addr) {
	return CELL_ENOSYS;
}

// ---------------------------------------------------------------- mmapper

int
MemoryManager::MMapperAllocateAddress(
	uint64_t size,
	uint64_t flags,
	uint64_t align,
	addr_t& addr) {
	if (!size || size % kAreaGranularity) return CELL_EALIGN;
	if (size > UINT32_MAX) return CELL_ENOMEM;

	const uint64_t pageFlags{ flags & kPageFlagMask };
	if (pageFlags && pageFlags != kPageFlag64K && pageFlags != kPageFlag1M) return CELL_EINVAL;

	if (!align) align = kAreaGranularity;
	if (align != 0x10000000 && align != 0x20000000 &&
		align != 0x40000000 && align != 0x80000000) return CELL_EALIGN;

	std::lock_guard lock{ mLock };

	const uint32_t base{ mMemory.ReserveArea(
		static_cast<uint32_t>(size), static_cast<uint32_t>(align)) };
	if (!base) return CELL_ENOMEM;

	GuestMemoryRange range{};
	range.address = base;
	range.size = size;
	range.alignment = align;
	range.flags = flags;

	mMmReservations.try_emplace(base, range);
	addr = base;

	return CELL_OK;
}

int
MemoryManager::MMapperFreeAddress(
	addr_t addr) {
	std::lock_guard lock{ mLock };

	const auto reservation{ mMmReservations.find(addr.guestAddr) };
	if (reservation == mMmReservations.end()) return CELL_EINVAL;

	const uint64_t end{ addr.guestAddr + reservation->second.size };

	// first mapping at or after the base
	const auto mapping{ mMappings.lower_bound(addr.guestAddr) };
	if (mapping != mMappings.end() && mapping->first < end) return CELL_EBUSY;

	if (!mMemory.FreeArea(addr.guestAddr, static_cast<uint32_t>(reservation->second.size)))
		return CELL_EBUSY;

	mMmReservations.erase(reservation);

	return CELL_OK;
}

int
MemoryManager::createShared(
	MemoryContainer& container,
	sys_memory_container_t cid,
	uint64_t key,
	uint64_t size,
	uint64_t align,
	sys_memory_t& id) {
	if (!(align == GuestMem::kMemoryAlign64K || align == GuestMem::kMemoryAlign1M)) return CELL_EINVAL;
	if (!size || size % align) return CELL_EALIGN;

	if (!container.TryAllocate(size)) return CELL_ENOMEM;

	const HANDLE section{ createSection(size) };
	if (!section) {
		container.Free(size);
		return CELL_ENOMEM;
	}

	auto obj{ std::make_shared<SharedMemoryObj>() };
	obj->cid = cid;
	obj->section = section;
	obj->key = key;
	obj->range.size = size;
	obj->range.alignment = align;

	id = mSharedMemObjs.Add(obj);

	return CELL_OK;
}

int
MemoryManager::MMapperAllocateSharedMemory(
	uint64_t shMemKey,
	uint64_t size,
	uint64_t align,
	sys_memory_t& id) {
	std::lock_guard lock{ mLock };

	return createShared(mDefaultContainer, 0, shMemKey, size, align, id);
}

int
MemoryManager::MMapperAllocateSharedMemoryFromContainer(
	uint64_t size,
	sys_memory_container_t cid,
	uint64_t align,
	sys_memory_t& id) {
	std::lock_guard lock{ mLock };

	const auto container{ mMemContainers.Get(cid) };
	if (!container) return CELL_ESRCH;

	return createShared(*container, cid, 0, size, align, id);
}

int
MemoryManager::MMapperFreeSharedMemory(
	sys_memory_t id) {
	std::lock_guard lock{ mLock };

	const auto obj{ mSharedMemObjs.Get(id) };
	if (!obj) return CELL_ESRCH;
	if (obj->mapCount) return CELL_EBUSY;

	if (obj->cid == 0) {
		mDefaultContainer.Free(obj->range.size);
	}
	else if (const auto container{ mMemContainers.Get(obj->cid) }) {
		container->Free(obj->range.size);
	}

	// The destructor closes the section once 'obj' goes out of scope.
	mSharedMemObjs.Remove(id);

	return CELL_OK;
}

bool
MemoryManager::mapShared(
	uint32_t addr,
	sys_memory_t memId,
	SharedMemoryObj& obj) {
	const uint32_t size{ static_cast<uint32_t>(obj.range.size) };

	// Fails unless the whole range is unmapped Area pages.
	if (!mMemory.MapShared(addr, obj.section, size)) return false;

	mMappings.emplace(addr, SharedMemoryMapping{ memId, addr, size });
	++obj.mapCount;

	return true;
}

int
MemoryManager::MMapperMapSharedMemory(
	addr_t addr,
	sys_memory_t memId,
	uint64_t flags) {
	std::lock_guard lock{ mLock };

	const auto obj{ mSharedMemObjs.Get(memId) };
	if (!obj) return CELL_ESRCH;

	// reservation containing addr
	auto reservation{ mMmReservations.upper_bound(addr.guestAddr) };
	if (reservation == mMmReservations.begin()) return CELL_EINVAL;
	--reservation;

	const GuestMemoryRange& area{ reservation->second };
	const uint64_t end{ reservation->first + area.size };
	if (addr.guestAddr >= end) return CELL_EINVAL;

	const uint32_t pageSize{ areaPageSize(area.flags) };
	if (obj->range.alignment < pageSize) return CELL_EINVAL;
	if (addr.guestAddr % pageSize) return CELL_EALIGN;
	if (addr.guestAddr + obj->range.size > end) return CELL_EINVAL;

	return mapShared(addr.guestAddr, memId, *obj) ? CELL_OK : CELL_EBUSY;
}

int
MemoryManager::MMapperSearchAndMap(
	addr_t startAddr,
	sys_memory_t memId,
	uint64_t flags,
	addr_t& addr) {
	std::lock_guard lock{ mLock };

	const auto reservation{ mMmReservations.find(startAddr.guestAddr) };
	if (reservation == mMmReservations.end()) return CELL_EINVAL;

	const auto obj{ mSharedMemObjs.Get(memId) };
	if (!obj) return CELL_ESRCH;

	const GuestMemoryRange& area{ reservation->second };
	if (obj->range.alignment < areaPageSize(area.flags)) return CELL_EALIGN;

	const uint64_t end{ reservation->first + area.size };

	for (uint64_t at{ reservation->first }; at + obj->range.size <= end; at += obj->range.alignment) {
		if (mapShared(static_cast<uint32_t>(at), memId, *obj)) {
			addr = static_cast<uint32_t>(at);
			return CELL_OK;
		}
	}

	return CELL_ENOMEM;
}

int
MemoryManager::MMapperUnMapSharedMemory(
	addr_t addr,
	sys_memory_t* memId) {
	if (!memId) return CELL_EFAULT;

	std::lock_guard lock{ mLock };

	const auto mapping{ mMappings.find(addr.guestAddr) };
	if (mapping == mMappings.end()) return CELL_EINVAL;

	const auto obj{ mSharedMemObjs.Get(mapping->second.memoryId) };
	if (!obj) return CELL_ESRCH;

	if (!mMemory.UnmapShared(addr.guestAddr, mapping->second.size)) return CELL_EINVAL;

	--obj->mapCount;
	*memId = mapping->second.memoryId;
	mMappings.erase(mapping);

	return CELL_OK;
}

int
MemoryManager::MMapperChangeAccessRight(
	addr_t addr,
	uint64_t flags) {
	return CELL_OK;	// access rights are not emulated
}

// ---------------------------------------------------------------- containers / memory

int
MemoryManager::MemContainerCreate(
	sys_memory_container_t& cid,
	uint64_t yieldSize) {
	const uint64_t size{ yieldSize & ~0xFFFFFull };	// whole MB
	if (!size) return CELL_ENOMEM;

	auto container{ std::make_shared<MemoryContainer>() };
	container->totalSize = size;

	std::lock_guard lock{ mLock };

	if (!mDefaultContainer.TryAllocate(size)) return CELL_ENOMEM;

	cid = mMemContainers.Add(container);

	return CELL_OK;
}

int
MemoryManager::MemContainerDestroy(
	sys_memory_container_t cid) {
	std::lock_guard lock{ mLock };

	const auto container{ mMemContainers.Get(cid) };
	if (!container) return CELL_ESRCH;
	if (container->usedSize) return CELL_EBUSY;

	mDefaultContainer.Free(container->totalSize);

	return mMemContainers.Remove(cid);
}

int
MemoryManager::MemAllocate(
	uint64_t size,
	uint64_t align,
	addr_t& addr) {
	return MemAllocateFromContainer(size, 0, align, addr);
}

int
MemoryManager::MemAllocateFromContainer(
	uint64_t size,
	sys_memory_container_t cid,
	uint64_t align,
	addr_t& addr) {
	if (!(align == GuestMem::kMemoryAlign64K || align == GuestMem::kMemoryAlign1M)) return CELL_EINVAL;
	if (!size || size % align) return CELL_EALIGN;
	if (size > UINT32_MAX) return CELL_ENOMEM;

	const uint32_t allocSize{ static_cast<uint32_t>(size) };
	std::lock_guard lock{ mLock };

	MemoryContainer* container{ &mDefaultContainer };

	if (cid != 0) {
		container = mMemContainers.Get(cid).get();	// stays owned by the storage
		if (!container) return CELL_ESRCH;
	}

	if (!container->TryAllocate(size)) return CELL_ENOMEM;

	const uint32_t base{ mMemory.Allocate(allocSize, static_cast<uint32_t>(align)) };
	if (!base) {
		container->Free(size);
		return CELL_ENOMEM;
	}

	mMemAllocations.try_emplace(
		base,
		Allocation{ GuestMemoryRange{ base, allocSize, align }, cid });
	addr = base;

	return CELL_OK;
}

int
MemoryManager::MemFree(
	addr_t addr) {
	std::lock_guard lock{ mLock };

	const auto allocation{ mMemAllocations.find(addr.guestAddr) };
	if (allocation == mMemAllocations.end()) return CELL_EINVAL;

	const Allocation& alloc{ allocation->second };

	if (alloc.cid == 0) {
		mDefaultContainer.Free(alloc.range.size);
	}
	else if (const auto container{ mMemContainers.Get(alloc.cid) }) {
		container->Free(alloc.range.size);
	}

	mMemory.Free(addr.guestAddr, static_cast<uint32_t>(alloc.range.size));
	mMemAllocations.erase(allocation);

	return CELL_OK;
}

GuestMem&
MemoryManager::GetMemory() {
	return mMemory;
}

const std::shared_ptr<MemoryContainer>
MemoryManager::GetMemContainer(uint32_t id) {
	std::lock_guard lock{ mLock };
	return mMemContainers.Get(id);
}

const MemoryContainer&
MemoryManager::GetDefaultContainer() {
	std::lock_guard lock{ mLock };
	return mDefaultContainer;
}
