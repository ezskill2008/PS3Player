#include <PS3Player/LV2/Kernel/sys_mutex.h>

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <memory>

struct LwWaiter {
	std::condition_variable	cv;
	uint32_t				threadId{ 0 };
	int32_t					priority{ 0 };
	bool					woken{ false };
};

struct LwMutexQueue {
	std::mutex				lock;
	std::deque<LwWaiter*>	waiters;
	uint32_t				protocol{ 0 };	// 1 FIFO, 2 priority, 3 retry
	bool					signaled{ false };
	bool					destroyed{ false };
	uint64_t				name{ 0 };
	uint32_t				controlAddr{ 0 };
};

std::mutex													lwLock{};
std::unordered_map<uint32_t, std::shared_ptr<LwMutexQueue>>	lwQueues{};
uint32_t													lwNextId{ 1 };

std::shared_ptr<LwMutexQueue>
getLwMutexQueue(sys_lwmutex_pseudo_id_t id) {
	std::lock_guard lock{ lwLock };

	auto it{ lwQueues.find(id) };
	return it != lwQueues.end() ? it->second : nullptr;
}

LwWaiter*
selectLwMutexWaiter(LwMutexQueue& queue) {
	if (queue.waiters.empty())
		return nullptr;

	auto it{ queue.waiters.begin() };

	if (queue.protocol == SYS_LWMUTEX_PROTOCOL_PRIO) {
		// Lower PPU priority value means higher scheduling priority.
		it = std::min_element(
			queue.waiters.begin(),
			queue.waiters.end(),
			[](const LwWaiter* a, const LwWaiter* b) {
				return a->priority < b->priority;
			});
	}

	LwWaiter* waiter{ *it };
	queue.waiters.erase(it);

	return waiter;
}

int
_sys_lwmutex_create(
	PPUThread& thread,
	be<sys_lwmutex_pseudo_id_t>* lwmutex,
	uint32_t protocol,
	sys_lwmutex_t* control,
	int has_name,
	uint64_t name) {
#if LV2_ENABLE_ARG_LOGGING
	printf("_sys_lwmutex_create(protocol:%u)\n", protocol);
#endif

	if (!(lwmutex && control)) return CELL_EINVAL;
	if (protocol == 3 || protocol > 4) return CELL_EINVAL;

	auto queue{ std::make_shared<LwMutexQueue>() };

	queue->protocol = protocol;
	queue->controlAddr = thread.guestMem->ToGuest(control);

	// LV2 convention: a negative has_name indicates a supplied name.
	if (has_name < 0) queue->name = name;

	sys_lwmutex_pseudo_id_t id{};

	{
		std::lock_guard lock{ lwLock };

		// Avoid zero and existing IDs.
		do {
			id = lwNextId++;
		} while (id == 0 || lwQueues.contains(id));

		lwQueues.emplace(id, queue);
	}

	*lwmutex = id;

	return CELL_OK;
}

int
_sys_lwmutex_destroy(
	PPUThread& thread,
	sys_lwmutex_pseudo_id_t lwmutex) {
#if LV2_ENABLE_ARG_LOGGING
	printf("_sys_lwmutex_destroy(lwmutex:%u)\n", lwmutex);
#endif
	if (!lwmutex) return CELL_EINVAL;

	auto queue{ getLwMutexQueue(lwmutex) };

	if (!queue) return CELL_ESRCH;

	{
		std::lock_guard queue_lock{ queue->lock };

		if (queue->destroyed) return CELL_ESRCH;
		if (!queue->waiters.empty()) return CELL_EBUSY;

		queue->destroyed = true;
	}

	{
		std::lock_guard lock{ lwLock };

		auto it{ lwQueues.find(lwmutex) };

		if (it == lwQueues.end() || it->second != queue) return CELL_ESRCH;

		lwQueues.erase(it);
	}

	return CELL_OK;
}

int
_sys_lwmutex_lock(
	PPUThread& thread,
	sys_lwmutex_pseudo_id_t lwmutex,
	uint64_t timeout) {
#if LV2_ENABLE_ARG_LOGGING
	printf("_sys_lwmutex_lock(lwmutex:%u, timeout:%llu)\n", lwmutex, timeout);
#endif
	if (!lwmutex) return CELL_EINVAL;

	auto queue{ getLwMutexQueue(lwmutex) };

	if (!queue) return CELL_ESRCH;

	LwWaiter waiter{};
	waiter.threadId = thread.threadId;
	waiter.priority = thread.threadPriority;

	std::unique_lock lock{ queue->lock };

	if (queue->destroyed) return CELL_ESRCH;

	// Consume an available kernel-side signal.
	if (queue->signaled) {
		queue->signaled = false;
		return CELL_OK;
	}

	// Register this PPU thread in the sleep queue.
	queue->waiters.emplace_back(&waiter);

	bool awakened{ true };

	if (timeout) {
		awakened = waiter.cv.wait_for(
			lock,
			std::chrono::microseconds{ std::min(timeout, uint64_t{ 30ull * 24 * 60 * 60 * 1000000 }) },
			[&waiter]() {
				return waiter.woken;
			});
	}
	else {
		waiter.cv.wait(lock, [&waiter]() {
			return waiter.woken;
			});
	}

	if (!awakened) {
		// The timeout and unlock paths are serialized by queue->lock.
		auto it{ std::find(
			queue->waiters.begin(),
			queue->waiters.end(),
			&waiter) };

		if (it != queue->waiters.end()) {
			queue->waiters.erase(it);
			return CELL_ETIMEDOUT;
		}

		// If it was already removed, an unlock selected it.
		// Ownership/handoff must take precedence over timeout.
		return CELL_OK;
	}

	return CELL_OK;
}

int
_sys_lwmutex_unlock(
	PPUThread& thread,
	sys_lwmutex_pseudo_id_t lwmutex) {
#if LV2_ENABLE_ARG_LOGGING
	printf("_sys_lwmutex_unlock(lwmutex:%u)\n", lwmutex);
#endif
	if (!lwmutex) return CELL_EINVAL;

	auto queue{ getLwMutexQueue(lwmutex) };

	if (!queue) return CELL_ESRCH;

	std::lock_guard lock{ queue->lock };

	if (queue->destroyed) return CELL_ESRCH;

	if (LwWaiter* waiter{ selectLwMutexWaiter(*queue) }; waiter) {
		// Direct handoff to the selected waiter.
		waiter->woken = true;
		waiter->cv.notify_one();
	}
	else {
		// No kernel-side waiters: leave a signal for the next lock.
		queue->signaled = true;
	}

	return CELL_OK;
}

int
_sys_lwmutex_trylock(
	PPUThread& thread,
	sys_lwmutex_pseudo_id_t lwmutex) {
#if LV2_ENABLE_ARG_LOGGING
	printf("_sys_lwmutex_trylock(lwmutex:%u)\n", lwmutex);
#endif
	if (!lwmutex) return CELL_EINVAL;

	auto queue{ getLwMutexQueue(lwmutex) };

	if (!queue) return CELL_ESRCH;

	std::lock_guard lock{ queue->lock };

	if (queue->destroyed) return CELL_ESRCH;

	// A kernel-side waiter or pending handoff takes precedence.
	if (!queue->waiters.empty() || queue->signaled) return CELL_EBUSY;

	// Trylock must never enqueue or block.
	// The guest-side lock_var fast path must be checked/updated
	// using the appropriate atomic operation.

	return CELL_EBUSY;
}


// ---------------------------------------------------------------- sys_mutex

constexpr uint32_t	kMutexRecursive{ 0x10 };
constexpr uint32_t	kMutexNotRecursive{ 0x20 };
// Longer waits are clamped, so the chrono conversion can't overflow (30 days in us).
constexpr uint64_t	kMaxTimeoutUs{ 30ull * 24 * 60 * 60 * 1000000 };

struct Mutex {
	std::mutex				lock{};			// protects everything below
	std::deque<LwWaiter*>	waiters{};
	uint32_t				protocol{ 0 };	// 1 FIFO, 2 priority, 3 priority inheritance
	bool					recursive{ false };
	uint32_t				owner{ 0 };
	uint32_t				count{ 0 };		// 0 = free
	uint32_t				condRefs{ 0 };	// attached condition variables
	bool					destroyed{ false };
	uint64_t				name{ 0 };
};

std::mutex												mtxLock{};
std::unordered_map<uint32_t, std::shared_ptr<Mutex>>	mtxObjects{};
uint32_t												mtxNextId{ 1 };

std::shared_ptr<Mutex>
getMutex(sys_mutex_t id) {
	std::lock_guard lock{ mtxLock };

	auto it{ mtxObjects.find(id) };
	return it != mtxObjects.end() ? it->second : nullptr;
}

// mutex.lock must be held. Takes a free mutex or handles a relock by the owner.
// Returns CELL_EBUSY if another thread owns it.
static int
tryAcquire(Mutex& mutex, uint32_t threadId) {
	if (mutex.count == 0) {
		mutex.owner = threadId;
		mutex.count = 1;
		return CELL_OK;
	}

	if (mutex.owner != threadId) return CELL_EBUSY;
	if (!mutex.recursive) return CELL_EDEADLK;
	if (mutex.count == UINT32_MAX) return CELL_EKRESOURCE;

	++mutex.count;
	return CELL_OK;
}

// mutex.lock must be held and there must be at least one waiter.
static LwWaiter*
popMutexWaiter(Mutex& mutex) {
	auto it{ mutex.waiters.begin() };

	// Priority inheritance is treated as plain priority. Lower value runs first,
	// equal priorities stay FIFO.
	if (mutex.protocol != 1) {
		it = std::min_element(
			mutex.waiters.begin(),
			mutex.waiters.end(),
			[](const LwWaiter* a, const LwWaiter* b) {
				return a->priority < b->priority;
			});
	}

	LwWaiter* waiter{ *it };
	mutex.waiters.erase(it);

	return waiter;
}

// mutex.lock must be held. Frees the mutex or hands it to the next waiter.
static void
releaseOwnership(Mutex& mutex) {
	mutex.count = 0;
	mutex.owner = 0;

	if (mutex.waiters.empty()) return;

	// Direct handoff: the waiter owns the mutex before it even wakes.
	LwWaiter* waiter{ popMutexWaiter(mutex) };
	mutex.owner = waiter->threadId;
	mutex.count = 1;
	waiter->woken = true;
	waiter->cv.notify_one();
}

int
sys_mutex_create(
	PPUThread& thread,
	be<sys_mutex_t>* mutex_id,
	sys_mutex_attribute_t* attr) {
#if LV2_ENABLE_ARG_LOGGING
	printf("sys_mutex_create()\n");
#endif
	if (!(mutex_id && attr)) return CELL_EFAULT;

	const uint32_t protocol{ attr->protocol };
	const uint32_t recursive{ attr->recursive };

	if (protocol < 1 || protocol > 3) return CELL_EINVAL;
	if (recursive != kMutexRecursive && recursive != kMutexNotRecursive) return CELL_EINVAL;

	auto mutex{ std::make_shared<Mutex>() };
	mutex->protocol = protocol;
	mutex->recursive = recursive == kMutexRecursive;
	mutex->name = attr->name;

	sys_mutex_t id{};

	{
		std::lock_guard lock{ mtxLock };

		do {
			id = mtxNextId++;
		} while (id == 0 || mtxObjects.contains(id));

		mtxObjects.emplace(id, mutex);
	}

	*mutex_id = id;

	return CELL_OK;
}

int
sys_mutex_destroy(
	PPUThread& thread,
	sys_mutex_t mutex_id) {
#if LV2_ENABLE_ARG_LOGGING
	printf("sys_mutex_destroy(mutex_id:%u)\n", mutex_id);
#endif
	std::lock_guard tableLock{ mtxLock };

	auto it{ mtxObjects.find(mutex_id) };
	if (it == mtxObjects.end()) return CELL_ESRCH;

	const std::shared_ptr<Mutex> mutex{ it->second };
	std::lock_guard lock{ mutex->lock };

	if (mutex->count || !mutex->waiters.empty()) return CELL_EBUSY;
	if (mutex->condRefs) return CELL_EPERM;

	mutex->destroyed = true;
	mtxObjects.erase(it);

	return CELL_OK;
}

int
sys_mutex_lock(
	PPUThread& thread,
	sys_mutex_t mutex_id,
	uint64_t timeout) {
#if LV2_ENABLE_ARG_LOGGING
	printf("sys_mutex_lock(mutex_id:%u, timeout:%llu)\n", mutex_id, timeout);
#endif
	auto mutex{ getMutex(mutex_id) };
	if (!mutex) return CELL_ESRCH;

	LwWaiter waiter{};
	waiter.threadId = thread.threadId;
	waiter.priority = static_cast<int32_t>(thread.threadPriority);

	std::unique_lock lock{ mutex->lock };

	if (mutex->destroyed) return CELL_ESRCH;

	const int result{ tryAcquire(*mutex, thread.threadId) };
	if (result != CELL_EBUSY) return result;

	mutex->waiters.push_back(&waiter);

	const auto woken{ [&waiter]() { return waiter.woken; } };

	if (timeout == 0) {
		waiter.cv.wait(lock, woken);
	}
	else if (!waiter.cv.wait_for(lock,
		std::chrono::microseconds{ std::min(timeout, kMaxTimeoutUs) }, woken)) {
		std::erase(mutex->waiters, &waiter);
		return CELL_ETIMEDOUT;
	}

	// The unlocking thread has already made us the owner.
	return CELL_OK;
}

int
sys_mutex_trylock(
	PPUThread& thread,
	sys_mutex_t mutex_id) {
#if LV2_ENABLE_ARG_LOGGING
	printf("sys_mutex_trylock(mutex_id:%u)\n", mutex_id);
#endif
	auto mutex{ getMutex(mutex_id) };
	if (!mutex) return CELL_ESRCH;

	std::lock_guard lock{ mutex->lock };

	if (mutex->destroyed) return CELL_ESRCH;

	return tryAcquire(*mutex, thread.threadId);
}

int
sys_mutex_unlock(
	PPUThread& thread,
	sys_mutex_t mutex_id) {
#if LV2_ENABLE_ARG_LOGGING
	printf("sys_mutex_unlock(mutex_id:%u)\n", mutex_id);
#endif
	auto mutex{ getMutex(mutex_id) };
	if (!mutex) return CELL_ESRCH;

	std::lock_guard lock{ mutex->lock };

	if (mutex->destroyed) return CELL_ESRCH;
	if (mutex->count == 0 || mutex->owner != thread.threadId) return CELL_EPERM;

	if (mutex->count > 1) --mutex->count;
	else releaseOwnership(*mutex);

	return CELL_OK;
}

bool
attachConditionVariable(
	sys_mutex_t mutex_id,
	uint32_t& protocol) {
	std::lock_guard tableLock{ mtxLock };

	auto it{ mtxObjects.find(mutex_id) };
	if (it == mtxObjects.end()) return false;

	Mutex& mutex{ *it->second };
	std::lock_guard lock{ mutex.lock };

	if (mutex.destroyed) return false;

	++mutex.condRefs;
	protocol = mutex.protocol;
	return true;
}

void
detachConditionVariable(
	sys_mutex_t mutex_id) {
	auto mutex{ getMutex(mutex_id) };
	if (!mutex) return;

	std::lock_guard lock{ mutex->lock };

	if (mutex->condRefs)
		--mutex->condRefs;
}

int
releaseMutexForWait(
	sys_mutex_t mutex_id,
	uint32_t threadId,
	uint32_t& count) {
	auto mutex{ getMutex(mutex_id) };
	if (!mutex) return CELL_ESRCH;

	std::lock_guard lock{ mutex->lock };

	if (mutex->count == 0 || mutex->owner != threadId) return CELL_EPERM;

	count = mutex->count;
	releaseOwnership(*mutex);

	return CELL_OK;
}

void
reacquireMutexAfterWait(
	sys_mutex_t mutex_id,
	uint32_t threadId,
	int32_t priority,
	uint32_t count) {
	// Can't be destroyed: the condition variable still holds a reference.
	auto mutex{ getMutex(mutex_id) };
	if (!mutex) return;

	LwWaiter waiter{};
	waiter.threadId = threadId;
	waiter.priority = priority;

	std::unique_lock lock{ mutex->lock };

	if (mutex->count == 0) {
		mutex->owner = threadId;
	}
	else {
		mutex->waiters.push_back(&waiter);
		waiter.cv.wait(lock, [&waiter]() { return waiter.woken; });
	}

	mutex->count = count;
}
