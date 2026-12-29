#include <PS3Player/LV2/Memory/MemoryManager.h>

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

int
MemoryManager::MMapperAllocateAddress(
	uint64_t size, 
	uint64_t flags, 
	uint64_t align, 
	addr_t& addr) {
	if (!(size && size < 0x10000000)) return CELL_EINVAL;
	if (!(align == GuestMem::kMemoryAlign64K || align == GuestMem::kMemoryAlign1M)) return CELL_EINVAL;

	std::lock_guard lock{ mMmLock };

	GuestMemoryRange range{};
	range.address = mMemory.ReserveArea(static_cast<uint32_t>(size), static_cast<uint32_t>(align));
	range.size = size;
	range.alignment = align;
	range.flags = flags;

	mMmReservations.try_emplace(range.address, range);

	return CELL_OK;
}

int
MemoryManager::MMapperFreeAddress(
	addr_t addr) {
	auto reservation{ mMmReservations.find(addr) };
	if (reservation == mMmReservations.end()) return CELL_ESRCH;
	if(mMappings.count(addr)) return CELL_EBUSY;

	const GuestMemoryRange& range{ reservation->second };
	
	mMemory.FreeArea(range.address.guestAddr, range.size);
	mMmReservations.erase(addr);

	return CELL_OK;
}

int
MemoryManager::MMapperAllocateSharedMemory(
	uint64_t shMemKey, 
	uint64_t size, 
	uint64_t align, 
	sys_memory_t& id) {
	const HANDLE section{ createSection(size) };
	if (!section) return CELL_ENOMEM;

	auto obj{ std::make_shared<SharedMemoryObj>() };
	obj->cid = 0;
	obj->section = section;
	obj->key = shMemKey;
	obj->range.size = size;
	obj->range.alignment = align;

	std::lock_guard lock{ mMmLock };

	if (!mDefaultContainer.TryAllocate(size)) {
		CloseHandle(section);
		return CELL_ENOMEM;
	}
	
	id = mSharedMemObjs.Add(obj);
	
	return CELL_OK;
}

int
MemoryManager::MMapperAllocateSharedMemoryFromContainer(
	uint64_t size, 
	sys_memory_container_t cid, 
	uint64_t align, 
	sys_memory_t& id) {
	const HANDLE section{ createSection(size) };
	if (!section) return CELL_ENOMEM;

	auto obj{ std::make_shared<SharedMemoryObj>() };
	obj->cid = cid;
	obj->section = section;
	obj->range.size = size;
	obj->range.alignment = align;

	std::lock_guard lock{ mMmLock };

	auto c{ GetMemContainer(cid) };
	if (!c.get()) return CELL_ESRCH;

	if (!c->TryAllocate(size)) {
		CloseHandle(section);
		return CELL_ENOMEM;
	}


	id = mSharedMemObjs.Add(obj);

	return CELL_OK;
}

int
MemoryManager::MMapperFreeSharedMemory(
	addr_t addr) {


	return 0;
}

int
MemoryManager::MemContainerCreate(
	sys_memory_container_t& cid,
	uint64_t yieldSize) {
	auto container{ std::make_shared<MemoryContainer>() };
	if (!container.get()) return CELL_ENOMEM;

	container->totalSize = yieldSize;

	std::lock_guard lock{ mMcLock };

	cid = mMemContainers.Add(container);

	return CELL_OK;
}

int
MemoryManager::MemContainerDestroy(
	sys_memory_container_t cid) {
	std::lock_guard lock{ mMcLock };
	auto container{ mMemContainers.Get(cid) };
	if (!container.get()) return CELL_ESRCH;
	if (container->usedSize) return CELL_EBUSY;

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
	if (!size || size > UINT32_MAX)
		return CELL_EINVAL;

	const uint32_t allocSize{ static_cast<uint32_t>(size) };
	std::lock_guard lock{ mMcLock };

	MemoryContainer c{};

	if (cid != 0) {
		auto container{ mMemContainers.Get(cid) };
		if (!container.get()) return CELL_ESRCH;
		c = *container;
	}
	else {
		c = mDefaultContainer;
	}

	if (!(align == GuestMem::kMemoryAlign64K || align == GuestMem::kMemoryAlign1M)) return CELL_EINVAL;
	if (!c.TryAllocate(size)) return CELL_ENOMEM;

	addr.guestAddr = mMemory.Allocate(allocSize, static_cast<uint32_t>(align));

	if (!addr.guestAddr) {
		c.Free(size);
		return CELL_ENOMEM;
	}

	mMemAllocations.try_emplace(
		addr.guestAddr,
		Allocation {
			GuestMemoryRange{
				addr.guestAddr,
				allocSize,
				align
			},
			cid,
		}
	);

	return CELL_OK;
}

int
MemoryManager::MemFree(
	addr_t addr) {
	if (!addr.guestAddr) return CELL_EINVAL;

	std::lock_guard lock{ mMcLock };
	const auto& pair{ mMemAllocations.find(addr.guestAddr) };
	if (pair == mMemAllocations.end()) return CELL_ESRCH;

	//TODO: If mmapper mappings contains(addr.guestAddr) return CELL_EINVAL;

	const Allocation alloc{ pair->second };
	MemoryContainer container{};
	if (alloc.cid == 0) container = mDefaultContainer;
	else {
		container = *GetMemContainer(alloc.cid);
	}

	container.Free(alloc.range.size);
	mMemory.Free(alloc.range.address.guestAddr, alloc.range.size);
	mMemAllocations.erase(pair);

	return CELL_OK;
}

GuestMem&
MemoryManager::GetMemory() {
	return mMemory;
}

const std::shared_ptr<MemoryContainer>
MemoryManager::GetMemContainer(uint32_t id) {
	std::lock_guard lock{ mMcLock };
	return mMemContainers.Get(id);
}

const MemoryContainer&
MemoryManager::GetDefaultContainer() {
	std::lock_guard lock{ mMcLock };
	return mDefaultContainer;
}
