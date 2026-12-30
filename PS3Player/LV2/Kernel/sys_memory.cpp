#include <PS3Player/LV2/Kernel/sys_memory.h>

#include <Windows.h>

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
    printf("sys_mmapper_allocate_memory_from_container(%llu, u)\n", size, container);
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
