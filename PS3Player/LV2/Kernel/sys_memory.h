#pragma once
#include <PS3Player/LV2/Kernel/SysTypes.h>
#include <PS3Player/LV2/Memory/GuestMem.h>

#include <map>

#define SYS_MEMORY_PAGE_SIZE_64K	0x200
#define SYS_MEMORY_PAGE_SIZE_1M		0x400

typedef uint32_t sys_memory_t;
typedef uint32_t sys_memory_container_t;

struct sys_memory_info_t {
	be<uint32_t>	total_user_memory;
	be<uint32_t>	available_user_memory;
};

int sys_memory_container_create(
	PPUThread& thread,
	be<sys_memory_container_t>* cid,
	size_t yield_size);

int sys_memory_container_destroy(
	PPUThread& thread,
	sys_memory_container_t cid);

int sys_mmapper_free_shared_memory(
	PPUThread& thread,
	sys_memory_t id);

int sys_mmapper_allocate_address(
	PPUThread& thread,
	uint32_t size,
	uint64_t flags,
	uint32_t alignment,
	be<uint32_t>* alloc_addr);

int sys_mmapper_free_address(
	PPUThread& thread,
	sys_addr_t start_addr);

int sys_mmapper_allocate_shared_memory(
	PPUThread& thread,
	uint64_t shmem_key, 
	size_t size, 
	size_t alignment, 
	be<sys_memory_t>* mem_id);

int sys_mmapper_map_shared_memory(
	PPUThread& thread,
	uint32_t addr,
	uint32_t memId,
	uint64_t flags);

int sys_mmapper_unmap_shared_memory(
	PPUThread& thread,
	uint32_t addr,
	be<sys_memory_t>* memId);

int sys_mmapper_search_and_map(
	PPUThread& thread,
	uint32_t start_addr, 
	sys_memory_t mem_id, 
	uint64_t flags, 
	be<uint32_t>* alloc_addr);

int sys_memory_container_get_size(
	PPUThread& thread,
	sys_memory_info_t* mem_info, 
	sys_memory_container_t cid);

int sys_memory_allocate(
	PPUThread& thread,
	size_t size, 
	uint64_t flags, 
	be<uint32_t>* alloc_addr);

int sys_memory_free(
	PPUThread& thread,
	uint32_t start_addr);

int sys_memory_allocate_from_container(
	PPUThread& thread,
	size_t size, 
	sys_memory_container_t container, 
	uint64_t flags, 
	be<uint32_t>* alloc_addr);

int sys_memory_get_user_memory_size(
	PPUThread& thread,
	sys_memory_info_t* mem_info);

int sys_mmapper_allocate_memory_from_container(
	PPUThread& thread,
	size_t size, 
	sys_memory_container_t container, 
	uint64_t flags, 
	be<sys_memory_t>* mem_id);

struct MemoryContainer {
    uint64_t    totalSize{};
    uint64_t    usedSize{};

    constexpr inline uint64_t Available() const {
        return totalSize - usedSize;
    }

    bool TryAllocate(uint64_t psize) {
        if (psize > Available()) return false;

        usedSize += psize;

        return true;
    }

    void Free(uint64_t psize) {
        if (psize > usedSize) {
            printf("Invalid MemoryContainer::Free(%llu)\n", psize);
            return;
        }

        usedSize -= psize;
    }
};

struct SharedMemoryObj {
    sys_memory_container_t  cid{};
    HANDLE                  section{};
    uint64_t                key{};
    uint32_t                mapCount{};
    GuestMemoryRange        range{};    // size + page size, a shared object has no address

    SharedMemoryObj() = default;
    SharedMemoryObj(const SharedMemoryObj&) = delete;
    SharedMemoryObj& operator=(const SharedMemoryObj&) = delete;

    ~SharedMemoryObj() {
        if (section) CloseHandle(section);
    }
};

struct SharedMemoryMapping {
    sys_memory_t            memoryId{};
    addr_t                  address{};
    uint32_t                size{};
};

struct Allocation {
    GuestMemoryRange        range{};
    sys_memory_container_t  cid{};
};

class MemoryManager {
public:
    MemoryManager();

    int VmMemoryMap(
        uint64_t vsize,
        uint64_t psize,
        sys_memory_container_t cid,
        uint64_t flags,
        uint64_t policy,
        addr_t& addr);

    int MMapperAllocateAddress(
        uint64_t size,
        uint64_t flags,
        uint64_t align,
        addr_t& addr);

    int MMapperFreeAddress(
        addr_t addr);

    int MMapperAllocateSharedMemory(
        uint64_t shMemKey,
        uint64_t size,
        uint64_t align,
        sys_memory_t& id);

    int MMapperAllocateSharedMemoryFromContainer(
        uint64_t size,
        sys_memory_container_t cid,
        uint64_t align,
        sys_memory_t& id);

    int MMapperFreeSharedMemory(
        sys_memory_t id);

    int MMapperMapSharedMemory(
        addr_t addr,
        sys_memory_t memId,
        uint64_t flags);

    int MMapperSearchAndMap(
        addr_t startAddr,
        sys_memory_t memId,
        uint64_t flags,
        addr_t& addr);

    int MMapperUnMapSharedMemory(
        addr_t addr,
        sys_memory_t* memId);

    int MMapperChangeAccessRight(
        addr_t addr,
        uint64_t flags);

    //int MMapperEnablePageFaultNotification(
    //    addr_t addr,
    //    event_queue);

    int MemContainerCreate(
        sys_memory_container_t& cid,
        uint64_t yieldSize);

    int MemContainerDestroy(
        sys_memory_container_t cid);

    int MemAllocate(
        uint64_t size,
        uint64_t align,
        addr_t& addr);

    int MemAllocateFromContainer(
        uint64_t size,
        sys_memory_container_t cid,
        uint64_t align,
        addr_t& addr);

    int MemFree(
        addr_t addr);

    GuestMem& GetMemory();

    const std::shared_ptr<MemoryContainer> GetMemContainer(uint32_t id);

    const MemoryContainer& GetDefaultContainer();

private:
    // Both expect mLock to be held.
    int createShared(
        MemoryContainer& container,
        sys_memory_container_t cid,
        uint64_t key,
        uint64_t size,
        uint64_t align,
        sys_memory_t& id);

    bool mapShared(
        uint32_t addr,
        sys_memory_t memId,
        SharedMemoryObj& obj);

    GuestMem                                        mMemory{};
    std::mutex                                      mLock{};    // guards everything below
    KernelObjectStorage<MemoryContainer>            mMemContainers{};
    MemoryContainer                                 mDefaultContainer{ 0x10000000 };
    std::map<uint32_t, Allocation>                  mMemAllocations{};

    KernelObjectStorage<SharedMemoryObj>            mSharedMemObjs{};
    std::map<uint32_t, GuestMemoryRange>            mMmReservations{};
    std::map<uint32_t, SharedMemoryMapping>         mMappings{};
};
