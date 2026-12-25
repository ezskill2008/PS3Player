#include <PS3Player/LV2/Kernel/sys_cond.h>
#include <PS3Player/LV2/Kernel/sys_mutex.h>

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>
#include <unordered_map>

constexpr uint64_t kMaxTimeoutUs{
    30ull * 24 * 60 * 60 * 1000000
};

struct CondWaiter {
    std::condition_variable cv{};
    uint32_t                threadId{};
    int32_t                 priority{};
    bool                    woken{ false };
};

struct ConditionVariable {
    std::mutex              lock{};
    std::deque<CondWaiter*> waiters{};
    sys_mutex_t             mutexId{};
    uint32_t                activeWaiters{ 0 };
    bool                    destroyed{ false };
};

std::mutex gCondLock{};
std::unordered_map<uint32_t, std::shared_ptr<ConditionVariable>> gConds{};
uint32_t gCondNextId{ 1 };

static std::shared_ptr<ConditionVariable>
getCondition(sys_cond_t id) {
    std::lock_guard lock{ gCondLock };

    auto it{ gConds.find(id) };
    return it != gConds.end() ? it->second : nullptr;
}

static CondWaiter*
selectCondWaiter(ConditionVariable& cond) {
    if (cond.waiters.empty())
        return nullptr;

    CondWaiter* waiter{ cond.waiters.front() };
    cond.waiters.pop_front();

    return waiter;
}

// ---------------------------------------------------------------- sys_cond

int
sys_cond_create(
    PPUThread& thread,
    be<sys_cond_t>* cond_id,
    sys_mutex_t mutex_id,
    sys_cond_attribute_t* attr) {

#if LV2_ENABLE_ARG_LOGGING
    printf("sys_cond_create(mutex_id:%u)\n", mutex_id);
#endif

    if (!cond_id || !attr || !mutex_id)
        return CELL_EINVAL;

    GuestMem& mem{ *thread.guestMem };

    if (!mem.IsCommitted(cond_id, sizeof(*cond_id)) ||
        !mem.IsCommitted(attr, sizeof(*attr)))
        return CELL_EFAULT;

    // Verify that the associated mutex exists and attach to it.
    if (!attachConditionVariable(mutex_id))
        return CELL_ESRCH;

    auto cond{ std::make_shared<ConditionVariable>() };
    cond->mutexId = mutex_id;

    sys_cond_t id{};

    {
        std::lock_guard lock{ gCondLock };

        do {
            id = gCondNextId++;
        } while (id == 0 || gConds.contains(id));

        gConds.emplace(id, cond);
    }

    *cond_id = id;

    return CELL_OK;
}

int
sys_cond_destroy(
    PPUThread& thread,
    sys_cond_t cond_id) {

#if LV2_ENABLE_ARG_LOGGING
    printf("sys_cond_destroy(cond_id:%u)\n", cond_id);
#endif

    if (!cond_id)
        return CELL_EINVAL;

    std::shared_ptr<ConditionVariable> cond{};

    {
        std::lock_guard tableLock{ gCondLock };

        auto it{ gConds.find(cond_id) };
        if (it == gConds.end())
            return CELL_ESRCH;

        cond = it->second;

        std::lock_guard lock{ cond->lock };

        if (cond->destroyed)
            return CELL_ESRCH;

        if (cond->activeWaiters != 0)
            return CELL_EBUSY;

        cond->destroyed = true;

        gConds.erase(it);
    }

    // Release the reference held on the associated mutex.
    detachConditionVariable(cond->mutexId);

    return CELL_OK;
}

int
sys_cond_wait(
    PPUThread& thread,
    sys_cond_t cond_id,
    uint64_t timeout) {

    if (!cond_id)
        return CELL_EINVAL;

    {
        uint32_t sp{ static_cast<uint32_t>(thread.reg.gpr[1]) };
        printf("cond_wait CIA %08X LR %08llX\n", thread.cia, thread.reg.lr);

        for (int i{ 0 }; i < 8; ++i) {
            sp = static_cast<uint32_t>(thread.guestMem->Read64(sp));   // back chain
            if (!sp || !thread.guestMem->IsCommitted(sp, 24)) break;
            printf("  caller %08llX\n", thread.guestMem->Read64(sp + 16));
        }

        if (thread.cia == 0x00E98A90) {
            GuestMem& mem{ *thread.guestMem };
            const uint32_t h{ static_cast<uint32_t>(thread.reg.gpr[29]) };

            printf("index %llu, base %08X, H %08X\n",
                thread.reg.gpr[28], mem.Read32(0x00E9F898), h);
            printf("H[4]=%08X H[16]=%08X H[20]=%08X H[30]=%02X\n",
                mem.Read32(h + 4), mem.Read32(h + 16),
                mem.Read32(h + 20), mem.Read8(h + 30));
            fflush(nullptr);
        }
    }

    auto cond{ getCondition(cond_id) };
    if (!cond)
        return CELL_ESRCH;

#if LV2_ENABLE_ARG_LOGGING
    printf(
        "sys_cond_wait(thread:%u, cond:%u, mutex:%u)\n",
        thread.threadId,
        cond_id,
        cond->mutexId);
#endif

    CondWaiter waiter{};
    waiter.threadId = thread.threadId;
    waiter.priority = static_cast<int32_t>(thread.threadPriority);

    bool awakened{ true };

    {
        std::unique_lock lock{ cond->lock };

        if (cond->destroyed)
            return CELL_ESRCH;

        // Register BEFORE releasing the mutex.
        // This prevents a signal from being lost between
        // releasing the mutex and entering the wait queue.
        cond->waiters.push_back(&waiter);
        ++cond->activeWaiters;

        // Release the associated mutex.
        const int unlockResult{
            sys_mutex_unlock(thread, cond->mutexId)
        };

        if (unlockResult != CELL_OK) {
            std::erase(cond->waiters, &waiter);
            return unlockResult;
        }

        // timeout == 0 means wait indefinitely.
        if (timeout == 0) {
            waiter.cv.wait(lock, [&waiter]() {
                return waiter.woken;
                });
        }
        else {
            awakened = waiter.cv.wait_for(
                lock,
                std::chrono::microseconds{
                    std::min(timeout, kMaxTimeoutUs)
                },
                [&waiter]() {
                    return waiter.woken;
                });
        }

        if (!awakened) {
            // Signal and timeout are serialized by cond->lock.
            auto it{
                std::find(
                    cond->waiters.begin(),
                    cond->waiters.end(),
                    &waiter)
            };

            if (it != cond->waiters.end()) {
                cond->waiters.erase(it);
            }
            else {
                // A signal already selected this waiter.
#if LV2_ENABLE_ARG_LOGGING
                printf(
                    "COND WAKE: thread:%u, cond:%u\n",
                    thread.threadId,
                    cond_id);
#endif
                awakened = true;
            }
        }
    }

    // Always reacquire the associated mutex before returning.
    const int lockResult{
        sys_mutex_lock(thread, cond->mutexId, 0)
    };

    {
        std::lock_guard lock{ cond->lock };
        --cond->activeWaiters;
    }

    if (lockResult != CELL_OK)
        return lockResult;

    return awakened ? CELL_OK : CELL_ETIMEDOUT;
}

int
sys_cond_signal(
    PPUThread& thread,
    sys_cond_t cond_id) {

    if (!cond_id)
        return CELL_EINVAL;

    auto cond{ getCondition(cond_id) };
    if (!cond)
        return CELL_ESRCH;

#if LV2_ENABLE_ARG_LOGGING
    printf(
        "sys_cond_signal(thread:%u, cond:%u, waiters:%zu)\n",
        thread.threadId,
        cond_id,
        cond->waiters.size());
#endif

    std::lock_guard lock{ cond->lock };

    if (cond->destroyed)
        return CELL_ESRCH;

    if (CondWaiter* waiter{ selectCondWaiter(*cond) }; waiter) {
        waiter->woken = true;
        waiter->cv.notify_one();
    }

    return CELL_OK;
}

int
sys_cond_signal_all(
    PPUThread& thread,
    sys_cond_t cond_id) {

#if LV2_ENABLE_ARG_LOGGING
    printf("sys_cond_signal_all(cond_id:%u)\n", cond_id);
#endif

    if (!cond_id)
        return CELL_EINVAL;

    auto cond{ getCondition(cond_id) };
    if (!cond)
        return CELL_ESRCH;

    std::lock_guard lock{ cond->lock };

    if (cond->destroyed)
        return CELL_ESRCH;

    while (!cond->waiters.empty()) {
        CondWaiter* waiter{ selectCondWaiter(*cond) };

        waiter->woken = true;
        waiter->cv.notify_one();
    }

    return CELL_OK;
}
