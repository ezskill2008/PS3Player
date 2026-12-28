#include <PS3Player/LV2/Memory/MemoryManager.h>

int
MemoryManager::VmMemoryMap(
	uint64_t vsize, 
	uint64_t psize, 
	sys_memory_container_t cid, 
	uint64_t flags, 
	uint64_t policy, 
	addr_t* addr) {
	return 0;
}

int
MemoryManager::MemContainerCreate(
	sys_memory_container_t* cid, 
	uint64_t yieldSize) {
	auto container{ std::make_shared<MemoryContainer>() };
	if (!container.get()) return CELL_ENOMEM;

	container->totalSize = yieldSize;
	
	std::lock_guard lock{ mMcLock };

	*cid = mMemContainers.Add(container);

	return CELL_OK;;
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
