#pragma once
#include <PS3Player/LV2/Memory/GuestMem.h>

class StubAllocator {
public:
    bool Initialize(
            GuestMem& mem,
            uint32_t base,
            uint32_t size) {
        if (!size || !mem.IsCommitted(base, size))
            return false;

        mMem = &mem;
        mBase = base;
        mSize = size;
        mOffset = 0;

        return true;
    }

    uint32_t Allocate(
            uint32_t size,
            uint32_t alignment = 4) {
        if (!mMem || !alignment ||
            (alignment & (alignment - 1)))
            return 0;

        const uint64_t aligned{
            (static_cast<uint64_t>(mOffset) + alignment - 1)
            & ~(static_cast<uint64_t>(alignment) - 1)
        };

        if (aligned + size > mSize)
            return 0;

        mOffset = static_cast<uint32_t>(aligned + size);

        return mBase + static_cast<uint32_t>(aligned);
    }

private:
    GuestMem*   mMem{ nullptr };
    uint32_t    mBase{ 0 };
    uint32_t    mSize{ 0 };
    uint32_t    mOffset{ 0 };
};
