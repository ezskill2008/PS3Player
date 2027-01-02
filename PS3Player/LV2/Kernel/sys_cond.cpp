#include <PS3Player/LV2/Kernel/sys_cond.h>
#include <PS3Player/Emu/PPU/PPU.h>

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <memory>

// Longer waits are clamped, so the chrono conversion can't overflow (30 days in us).
constexpr uint64_t	kMaxCondTimeoutUs{ 30ull * 24 * 60 * 60 * 1000000 };

struct CondWaiter {
	std::condition_variable	cv{};
	uint32_t				threadId{ 0 };
	int32_t					priority{ 0 };
	bool					woken{ false };
};

struct Cond {
	std::mutex				lock{};			// protects everything below
	std::deque<CondWaiter*>	waiters{};
	sys_mutex_t				mutexId{ 0 };
	uint32_t				protocol{ 0 };	// taken from the mutex
	bool					destroyed{ false };
};

std::mutex											condLock{};
std::unordered_map<uint32_t, std::shared_ptr<Cond>>	condObjects{};
uint32_t											condNextId{ 1 };

static std::shared_ptr<Cond>
getCond(sys_cond_t id) {
	std::lock_guard lock{ condLock };

	auto it{ condObjects.find(id) };
	return it != condObjects.end() ? it->second : nullptr;
}

// cond.lock must be held.
static void
wakeCondWaiter(Cond& cond, std::deque<CondWaiter*>::iterator it) {
	CondWaiter* waiter{ *it };
	cond.waiters.erase(it);

	waiter->woken = true;
	waiter->cv.notify_one();
}

// cond.lock must be held and there must be at least one waiter.
static std::deque<CondWaiter*>::iterator
nextCondWaiter(Cond& cond) {
	if (cond.protocol == 1) return cond.waiters.begin();	// FIFO

	return std::min_element(
		cond.waiters.begin(),
		cond.waiters.end(),
		[](const CondWaiter* a, const CondWaiter* b) {
			return a->priority < b->priority;
		});
}

int
sys_cond_create(
	PPUThread& thread,
	be<sys_cond_t>* cond_id,
	sys_mutex_t mutex_id,
	sys_cond_attribute_t* attr) {
#if LV2_ENABLE_ARG_LOGGING
	printf("sys_cond_create(mutex_id:%u)\n", mutex_id);
#endif
	if (!(cond_id && attr)) return CELL_EFAULT;

	auto cond{ std::make_shared<Cond>() };
	cond->mutexId = mutex_id;

	if (!attachConditionVariable(mutex_id, cond->protocol)) return CELL_ESRCH;

	sys_cond_t id{};

	{
		std::lock_guard lock{ condLock };

		do {
			id = condNextId++;
		} while (id == 0 || condObjects.contains(id));

		condObjects.emplace(id, cond);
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
	sys_mutex_t mutexId{};

	{
		std::lock_guard tableLock{ condLock };

		auto it{ condObjects.find(cond_id) };
		if (it == condObjects.end()) return CELL_ESRCH;

		const std::shared_ptr<Cond> cond{ it->second };
		std::lock_guard lock{ cond->lock };

		if (!cond->waiters.empty()) return CELL_EBUSY;

		cond->destroyed = true;
		mutexId = cond->mutexId;
		condObjects.erase(it);
	}

	detachConditionVariable(mutexId);

	return CELL_OK;
}

int
sys_cond_wait(
	PPUThread& thread,
	sys_cond_t cond_id,
	uint64_t timeout) {
#if LV2_ENABLE_ARG_LOGGING
	printf("sys_cond_wait(cond_id:%u, timeout:%llu)\n", cond_id, timeout);
#endif
	auto cond{ getCond(cond_id) };
	if (!cond) return CELL_ESRCH;

	CondWaiter waiter{};
	waiter.threadId = thread.threadId;
	waiter.priority = static_cast<int32_t>(thread.threadPriority);

	uint32_t	count{ 0 };
	bool		signaled{ true };

	{
		std::unique_lock lock{ cond->lock };

		if (cond->destroyed) return CELL_ESRCH;

		// cond->lock is held until we sleep, so no signal can be lost in between.
		const int result{ releaseMutexForWait(cond->mutexId, thread.threadId, count) };
		if (result != CELL_OK) return result;

		cond->waiters.push_back(&waiter);

		const auto woken{ [&waiter]() { return waiter.woken; } };

		if (timeout == 0) {
			waiter.cv.wait(lock, woken);
		}
		else if (!waiter.cv.wait_for(lock,
			std::chrono::microseconds{ std::min(timeout, kMaxCondTimeoutUs) }, woken)) {
			std::erase(cond->waiters, &waiter);
			signaled = false;
		}
	}

	// The mutex is owned again on return, also after a timeout.
	reacquireMutexAfterWait(cond->mutexId, thread.threadId, waiter.priority, count);

	return signaled ? CELL_OK : CELL_ETIMEDOUT;
}

int
sys_cond_signal(
	PPUThread& thread,
	sys_cond_t cond_id) {
#if LV2_ENABLE_ARG_LOGGING
	printf("sys_cond_signal(cond_id:%u)\n", cond_id);
#endif
	auto cond{ getCond(cond_id) };
	if (!cond) return CELL_ESRCH;

	std::lock_guard lock{ cond->lock };

	if (cond->destroyed) return CELL_ESRCH;

	if (!cond->waiters.empty()) wakeCondWaiter(*cond, nextCondWaiter(*cond));

	return CELL_OK;
}

int
sys_cond_signal_all(
	PPUThread& thread,
	sys_cond_t cond_id) {
#if LV2_ENABLE_ARG_LOGGING
	printf("sys_cond_signal_all(cond_id:%u)\n", cond_id);
#endif
	auto cond{ getCond(cond_id) };
	if (!cond) return CELL_ESRCH;

	std::lock_guard lock{ cond->lock };

	if (cond->destroyed) return CELL_ESRCH;

	while (!cond->waiters.empty()) wakeCondWaiter(*cond, nextCondWaiter(*cond));

	return CELL_OK;
}

int
sys_cond_signal_to(
	PPUThread& thread,
	sys_cond_t cond_id,
	uint32_t thread_id) {
#if LV2_ENABLE_ARG_LOGGING
	printf("sys_cond_signal_to(cond_id:%u, thread:%u)\n", cond_id, thread_id);
#endif
	auto cond{ getCond(cond_id) };
	if (!cond) return CELL_ESRCH;

	std::lock_guard lock{ cond->lock };

	if (cond->destroyed) return CELL_ESRCH;

	auto it{ std::find_if(
		cond->waiters.begin(),
		cond->waiters.end(),
		[thread_id](const CondWaiter* w) { return w->threadId == thread_id; }) };

	if (it == cond->waiters.end()) return CELL_EPERM;	// not waiting on this cond

	wakeCondWaiter(*cond, it);

	return CELL_OK;
}

// ---------------------------------------------------------------- sys_lwcond

struct LwCond {
    std::mutex              lock{};
    std::deque<LwWaiter*>   waiters{};

    sys_lwmutex_pseudo_id_t mutexId{ 0 };
    uint32_t                protocol{ 0 };
    uint64_t                name{ 0 };
    uint32_t                controlAddr{ 0 };

    bool                    destroyed{ false };
};

std::mutex                                              lwcondLock{};
std::unordered_map<uint32_t, std::shared_ptr<LwCond>>   lwcondObjects{};
uint32_t                                                lwcondNextId{ 1 };

static std::shared_ptr<LwCond>
getLwCond(sys_lwcond_pseudo_id_t id) {
    std::lock_guard lock{ lwcondLock };

    auto it{ lwcondObjects.find(id) };
    return it != lwcondObjects.end() ? it->second : nullptr;
}

// lwcond.lock must be held.
static void
wakeLwCondWaiter(
    LwCond& cond,
    std::deque<LwWaiter*>::iterator it,
    int result = CELL_OK) {

    LwWaiter* waiter{ *it };
    cond.waiters.erase(it);

    // Used to communicate special wake-up results.
    waiter->result = result;
    waiter->woken = true;
    waiter->cv.notify_one();
}

// lwcond.lock must be held.
static std::deque<LwWaiter*>::iterator
nextLwCondWaiter(LwCond& cond) {
    if (cond.protocol == SYS_LWMUTEX_PROTOCOL_FIFO)
        return cond.waiters.begin();

    return std::min_element(
        cond.waiters.begin(),
        cond.waiters.end(),
        [](const LwWaiter* a, const LwWaiter* b) {
            return a->priority < b->priority;
        });
}

int
_sys_lwcond_create(
    PPUThread& thread,
    be<sys_lwcond_pseudo_id_t>* lwcond,
    sys_lwmutex_pseudo_id_t lwmutex,
    sys_lwcond_t* control,
    uint64_t name) {
#if LV2_ENABLE_ARG_LOGGING
    printf("_sys_lwcond_create(lwmutex:%u, name:%llu)\n",
        lwmutex, name);
#endif

    if (!(lwcond && control)) return CELL_EFAULT;

    auto mutex{ getLwMutexQueue(lwmutex) };
    if (!mutex) return CELL_ESRCH;

    if (mutex->destroyed) return CELL_ESRCH;

    auto cond{ std::make_shared<LwCond>() };

    cond->mutexId = lwmutex;
    cond->protocol = mutex->protocol;

    // RETRY is not supported by lwcond.
    if (cond->protocol == SYS_LWMUTEX_PROTOCOL_RETRY)
        cond->protocol = SYS_LWMUTEX_PROTOCOL_PRIO;

    cond->name = name;
    cond->controlAddr = thread.guestMem->ToGuest(control);

    sys_lwcond_pseudo_id_t id{};

    {
        std::lock_guard lock{ lwcondLock };

        do {
            id = lwcondNextId++;
        } while (id == 0 || lwcondObjects.contains(id));

        lwcondObjects.emplace(id, cond);
    }

    // Populate the guest-visible control structure.
    control->lwmutex = mutex->controlAddr;
    control->lwcond_queue = id;

    *lwcond = id;

    return CELL_OK;
}

int
_sys_lwcond_destroy(
    PPUThread& thread,
    sys_lwcond_pseudo_id_t lwcond) {
#if LV2_ENABLE_ARG_LOGGING
    printf("_sys_lwcond_destroy(lwcond:%u)\n", lwcond);
#endif

    std::lock_guard tableLock{ lwcondLock };

    auto it{ lwcondObjects.find(lwcond) };
    if (it == lwcondObjects.end()) return CELL_ESRCH;

    const std::shared_ptr<LwCond> cond{ it->second };

    {
        std::lock_guard lock{ cond->lock };

        if (cond->destroyed) return CELL_ESRCH;
        if (!cond->waiters.empty()) return CELL_EBUSY;

        cond->destroyed = true;
    }

    lwcondObjects.erase(it);

    return CELL_OK;
}

int
_sys_lwcond_queue_wait(
    PPUThread& thread,
    sys_lwcond_pseudo_id_t lwcond,
    sys_lwmutex_pseudo_id_t lwmutex,
    uint64_t timeout) {
#if LV2_ENABLE_ARG_LOGGING
    printf("_sys_lwcond_queue_wait(lwcond:%u, lwmutex:%u, timeout:%llu)\n",
        lwcond, lwmutex, timeout);
#endif

    auto cond{ getLwCond(lwcond) };
    if (!cond) return CELL_ESRCH;

    auto mutex{ getLwMutexQueue(lwmutex) };
    if (!mutex) return CELL_ESRCH;

    if (cond->mutexId != lwmutex) return CELL_EINVAL;

    LwWaiter waiter{};
    waiter.threadId = thread.threadId;
    waiter.priority = thread.threadPriority;
    waiter.result = CELL_OK;

    bool awakened{ true };

    {
        std::unique_lock lock{ cond->lock };

        if (cond->destroyed) return CELL_ESRCH;

        // Register before releasing the mutex. This prevents a signal
        // from being lost between releasing the mutex and queueing.
        cond->waiters.push_back(&waiter);

        // Release the associated lightweight mutex.
        const int result{ _sys_lwmutex_unlock(thread, lwmutex) };

        if (result != CELL_OK) {
            std::erase(cond->waiters, &waiter);
            return result;
        }

        const auto woken{ [&waiter]() {
            return waiter.woken;
        } };

        if (timeout == 0) {
            waiter.cv.wait(lock, woken);
        }
        else {
            awakened = waiter.cv.wait_for(
                lock,
                std::chrono::microseconds{
                    timeout
                },
                woken);
        }

        if (!awakened) {
            // Timeout and signal are serialized by cond.lock.
            auto it{ std::find(
                cond->waiters.begin(),
                cond->waiters.end(),
                &waiter) };

            if (it != cond->waiters.end())
                cond->waiters.erase(it);
            else
                awakened = true; // Signal already selected this waiter.
        }
    }

    if (!awakened)
        waiter.result = CELL_ETIMEDOUT;

    // Mode 2 signals wake the waiter with CELL_EBUSY so it can retry
    // acquiring the lightweight mutex.
    if (waiter.result != CELL_EBUSY) {
        const int result{
            _sys_lwmutex_lock(thread, lwmutex, 0)
        };

        if (result != CELL_OK)
            return result;
    }

    return waiter.result;
}

int
_sys_lwcond_signal(
    PPUThread& thread,
    sys_lwcond_pseudo_id_t lwcond,
    sys_lwmutex_pseudo_id_t lwmutex,
    uint64_t thread_id,
    uint32_t mode) {
#if LV2_ENABLE_ARG_LOGGING
    printf("_sys_lwcond_signal(lwcond:%u, lwmutex:%u, thread:%llu, mode:%u)\n",
        lwcond, lwmutex, thread_id, mode);
#endif

    if (mode < 1 || mode > 3) return CELL_EINVAL;

    auto cond{ getLwCond(lwcond) };
    if (!cond) return CELL_ESRCH;

    // Mode 2 does not require the mutex to be validated.
    if (mode != 2) {
        auto mutex{ getLwMutexQueue(lwmutex) };
        if (!mutex) return CELL_ESRCH;
    }

    if (mode != 2 && cond->mutexId != lwmutex)
        return CELL_EINVAL;

    std::lock_guard lock{ cond->lock };

    if (cond->destroyed) return CELL_ESRCH;

    auto it{ cond->waiters.end() };

    if (thread_id != UINT32_MAX) {
        it = std::find_if(
            cond->waiters.begin(),
            cond->waiters.end(),
            [thread_id](const LwWaiter* waiter) {
                return waiter->threadId == thread_id;
            });

        if (it == cond->waiters.end())
            return CELL_EPERM;
    }
    else if (!cond->waiters.empty()) {
        it = nextLwCondWaiter(*cond);
    }

    if (it == cond->waiters.end()) {
        if (mode == 3) return CELL_ENOENT;
        if (mode == 2) return CELL_OK;

        return CELL_EPERM;
    }

    // Mode 2 tells the waiter that it must retry acquiring the mutex.
    wakeLwCondWaiter(
        *cond,
        it,
        mode == 2 ? CELL_EBUSY : CELL_OK);

    return CELL_OK;
}

int
_sys_lwcond_signal_all(
    PPUThread& thread,
    sys_lwcond_pseudo_id_t lwcond,
    sys_lwmutex_pseudo_id_t lwmutex,
    uint32_t mode) {
#if LV2_ENABLE_ARG_LOGGING
    printf("_sys_lwcond_signal_all(lwcond:%u, lwmutex:%u, mode:%u)\n",
        lwcond, lwmutex, mode);
#endif

    if (mode < 1 || mode > 2) return CELL_EINVAL;

    auto cond{ getLwCond(lwcond) };
    if (!cond) return CELL_ESRCH;

    if (mode == 1) {
        auto mutex{ getLwMutexQueue(lwmutex) };
        if (!mutex) return CELL_ESRCH;

        if (cond->mutexId != lwmutex)
            return CELL_EINVAL;
    }

    std::lock_guard lock{ cond->lock };

    if (cond->destroyed) return CELL_ESRCH;

    const uint32_t count{
        static_cast<uint32_t>(cond->waiters.size())
    };

    while (!cond->waiters.empty()) {
        auto it{ nextLwCondWaiter(*cond) };

        wakeLwCondWaiter(
            *cond,
            it,
            mode == 2 ? CELL_EBUSY : CELL_OK);
    }

    // Mode 1 returns the number of awakened threads.
    return mode == 1 ? static_cast<int>(count) : CELL_OK;
}
