#pragma once
#include <PS3Player/LV2/KernelTypes.h>
#include <PS3Player/LV2/Memory/GuestMem.h>

#include <mutex>

typedef uint32_t sys_memory_container_t;

struct MemoryContainer {
    uint64_t    totalSize{};
    uint64_t    usedSize{};

    constexpr inline uint64_t Available() const {
        return totalSize - usedSize;
    }

    bool Allocate(uint64_t psize) {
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

class MemoryManager {
public:
	int VmMemoryMap(
        uint64_t vsize,
        uint64_t psize,
        sys_memory_container_t cid,
        uint64_t flags,
        uint64_t policy,
        addr_t* addr);

    int MemContainerCreate(
        sys_memory_container_t* cid,
        uint64_t yieldSize);

    int MemContainerDestroy(
        sys_memory_container_t cid);

	GuestMem& GetMemory();

    const std::shared_ptr<MemoryContainer> GetMemContainer(uint32_t id);
    
    const MemoryContainer& GetDefaultContainer();

private:
	GuestMem	                            mMemory{};
    KernelObjectStorage<MemoryContainer>    mMemContainers{};
    MemoryContainer                         mDefaultContainer{ 0x10000000 };
    std::mutex                              mMcLock{};
};
