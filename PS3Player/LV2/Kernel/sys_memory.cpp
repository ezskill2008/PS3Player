#include <PS3Player/LV2/Kernel/sys_memory.h>

#include <map>
#include <unordered_map>
#include <mutex>
#include <limits>
#include <Windows.h>

struct allocation {
    uint32_t start{};
    uint32_t size{};
};

struct SharedMem {
    HANDLE section{};
    uint32_t size{};
    uint32_t mapCount{};
};

struct Mapping {
    uint32_t memId{};
    uint32_t size{};
};

std::map<uint32_t, allocation>          gMemAllocations{};
std::mutex                              gMutex{};

std::unordered_map<uint32_t, SharedMem> gMmShared{};
std::unordered_map<uint32_t, Mapping>   gMmMappings{};
std::mutex                              gMmLock{};

uint32_t                                gMmNextId{ 1 };

int
sys_mmapper_allocate_address(
    PPUThread& thread,
    uint32_t size,
    uint64_t flags,
    uint32_t alignment,
    be<uint32_t>* alloc_addr) {

    if (!size)
        return CELL_EINVAL;

    if (!thread.guestMem->IsCommitted(
        alloc_addr, sizeof(uint32_t)))
        return CELL_EFAULT;

    if (!alignment)
        alignment = GuestMem::kPageSize;

    const uint32_t addr{
        thread.guestMem->ReserveArea(size, alignment)
    };

    if (!addr)
        return CELL_ENOMEM;

    {
        std::lock_guard lock{ gMutex };

        gMemAllocations.emplace(
            addr,
            allocation{ addr, size }
        );
    }

#if LV2_ENABLE_ARG_LOGGING
    printf("sys_mmapper_allocate_address(%u)->%08X\n", size, addr);
#endif

    *alloc_addr = addr;

    return CELL_OK;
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

    const uint64_t page{
        (flags & SYS_MEMORY_PAGE_SIZE_64K)
            ? 0x10000ull
            : 0x100000ull
    };

    if (!size || size % page || size > 0x10000000ull)
        return CELL_EINVAL;

    if (!thread.guestMem->IsCommitted(memId, sizeof(sys_memory_t)))
        return CELL_EFAULT;

    HANDLE section{
        CreateFileMappingW(
            INVALID_HANDLE_VALUE,
            nullptr,
            PAGE_READWRITE,
            0,
            static_cast<DWORD>(size),
            nullptr
        )
    };

    if (!section)
        return CELL_ENOMEM;

    std::lock_guard lock{ gMmLock };

    const uint32_t id{ gMmNextId++ };

    gMmShared.emplace(
        id,
        SharedMem{
            section,
            static_cast<uint32_t>(size),
            0
        }
    );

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

    std::scoped_lock lock{ gMutex, gMmLock };

    auto shmIt{ gMmShared.find(memId) };

    if (shmIt == gMmShared.end())
        return CELL_ESRCH;

    auto allocIt{ gMemAllocations.find(addr) };

    if (allocIt == gMemAllocations.end())
        return CELL_EINVAL;

    if (allocIt->second.size < shmIt->second.size)
        return CELL_EINVAL;

    if (gMmMappings.contains(addr))
        return CELL_EINVAL;

    SharedMem& shm{ shmIt->second };

    if (!thread.guestMem->MapShared(
        addr, shm.section, shm.size))
        return CELL_EINVAL;

    gMmMappings.emplace(
        addr,
        Mapping{ memId, shm.size }
    );

    ++shm.mapCount;

    return CELL_OK;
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

    std::scoped_lock lock{ gMutex, gMmLock };

    auto mapIt{ gMmMappings.find(addr) };

    if (mapIt == gMmMappings.end())
        return CELL_EINVAL;

    const Mapping mapping{ mapIt->second };

    auto shmIt{ gMmShared.find(mapping.memId) };

    if (shmIt == gMmShared.end())
        return CELL_EINVAL;

    auto allocIt{ gMemAllocations.find(addr) };

    if (allocIt == gMemAllocations.end())
        return CELL_EINVAL;

    const uint32_t reservedSize{ allocIt->second.size };

    if (!thread.guestMem->UnmapShared(addr, mapping.size))
        return CELL_EINVAL;

    // Release the original reservation as well.
    if (!thread.guestMem->ReleasePages(addr, reservedSize))
        return CELL_EINVAL;

    if (shmIt->second.mapCount)
        --shmIt->second.mapCount;

    gMemAllocations.erase(allocIt);
    gMmMappings.erase(mapIt);

    *memId = mapping.memId;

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

    constexpr uint64_t kAlignment{ 0x10000 };
    constexpr uint64_t kAddressLimit{ 0x100000000ull };

    if (!thread.guestMem->IsCommitted(alloc_addr, sizeof(uint32_t)))
        return CELL_EFAULT;

    std::scoped_lock lock{ gMutex, gMmLock };

    auto shmIt{ gMmShared.find(mem_id) };

    if (shmIt == gMmShared.end())
        return CELL_ESRCH;

    SharedMem& shm{ shmIt->second };

    if (!shm.section || !shm.size)
        return CELL_EINVAL;

    const uint64_t size{ shm.size };

    uint64_t candidate{
        (static_cast<uint64_t>(start_addr) + kAlignment - 1)
        & ~(kAlignment - 1)
    };

    auto area{ gMemAllocations.upper_bound(start_addr) };
    if (area == gMemAllocations.begin())
        return CELL_EINVAL;
    --area;

    const uint64_t end{ uint64_t{ area->first } + area->second.size };

    for (uint64_t at{ (uint64_t{ start_addr } + kAlignment - 1) & ~(kAlignment - 1) };
        at + size <= end; at += kAlignment) {
        const uint32_t addr{ static_cast<uint32_t>(at) };

        // fails unless the whole range is unmapped Area pages
        if (!thread.guestMem->MapShared(addr, shm.section, shm.size))
            continue;

        gMmMappings.emplace(addr, Mapping{ mem_id, shm.size });
        ++shm.mapCount;
        *alloc_addr = addr;
        return CELL_OK;
    }

    return CELL_ENOMEM;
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

    GuestMem& mem{ *thread.guestMem };

    if (!size || size > UINT32_MAX)
        return CELL_EINVAL;

    if (!mem.IsCommitted(alloc_addr, sizeof(uint32_t)))
        return CELL_EFAULT;

    const uint32_t allocSize{
        static_cast<uint32_t>(size)
    };

    const uint32_t align{
        (flags & SYS_MEMORY_PAGE_SIZE_64K)
            ? GuestMem::kMemoryAlign64K
            : GuestMem::kMemoryAlign1M
    };

    const uint32_t addr{
        mem.ReservePages(allocSize, align)
    };

    if (!addr)
        return CELL_ENOMEM;

    if (!mem.CommitPages(addr, allocSize)) {
        mem.ReleasePages(addr, allocSize);
        return CELL_ENOMEM;
    }

    {
        std::lock_guard lock{ gMutex };

        gMemAllocations.emplace(
            addr,
            allocation{ addr, allocSize }
        );
    }

    *alloc_addr = addr;

    return CELL_OK;
}


int
sys_memory_free(
    PPUThread& thread,
    void* start_addr) {

    const uint32_t addr{
        thread.guestMem->ToGuest(start_addr)
    };

#if LV2_ENABLE_ARG_LOGGING
    printf("sys_memory_free(%08X)\n", addr);
#endif

    if (!start_addr)
        return CELL_EINVAL;

    std::lock_guard lock{ gMutex };

    auto it{ gMemAllocations.find(addr) };

    if (it == gMemAllocations.end())
        return CELL_EINVAL;

    // Shared mappings must be unmapped through mmapper.
    {
        std::lock_guard mmLock{ gMmLock };

        if (gMmMappings.contains(addr))
            return CELL_EINVAL;
    }

    const allocation alloc{ it->second };

    GuestMem& mem{ *thread.guestMem };

    if (!mem.DecommitPages(alloc.start, alloc.size))
        return CELL_EINVAL;

    if (!mem.ReleasePages(alloc.start, alloc.size))
        return CELL_EINVAL;

    gMemAllocations.erase(it);

    return CELL_OK;
}

/////////////////////// FINAL //////////////////////////////////

int
sys_memory_container_create(
    PPUThread& thread, 
    be<sys_memory_container_t>* cid, 
    size_t yield_size) {
    if (!thread.mem.IsCommitted(cid, sizeof(sys_memory_container_t))) return CELL_EACCES;
    
    sys_memory_container_t id{};

    const int r{ thread.kernel.mMemory.MemContainerCreate(&id, yield_size) };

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
