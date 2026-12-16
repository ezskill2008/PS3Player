#include <PS3Player/LV2/Kernel/SysSync.h>

#include <mutex>
#include <deque>
#include <unordered_map>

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

std::mutex													lwLock;
std::unordered_map<uint32_t, std::shared_ptr<LwMutexQueue>>	lwQueues;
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

	auto it = queue.waiters.begin();

	if (queue.protocol == 3) {
		// Lower PPU priority value means higher scheduling priority.
		it = std::min_element(
			queue.waiters.begin(),
			queue.waiters.end(),
			[](const LwWaiter* a, const LwWaiter* b) {
				return a->priority < b->priority;
			});
	}

	LwWaiter* waiter = *it;
	queue.waiters.erase(it);

	return waiter;
}

int
_sys_lwmutex_create(
	PPUThread& thread,
	ptr_t<sys_lwmutex_pseudo_id_t> lwmutex,
	uint32_t protocol,
	ptr_t<sys_lwmutex_t> control,
	int has_name,
	uint64_t name) {
	if (!(lwmutex.guestAddr && control.guestAddr)) return CELL_EINVAL;
	if (protocol == 0 || protocol > 3) return CELL_EINVAL;

	GuestMem& mem{ *thread.guestMem };
	if (!(mem.IsMapped(lwmutex.guestAddr, lwmutex.ptrSize)
		&& mem.IsMapped(control.guestAddr, control.ptrSize))) return CELL_EACCES;

	auto queue = std::make_shared<LwMutexQueue>();

	queue->protocol = protocol;
	queue->controlAddr = control.guestAddr;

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

	mem.Write32(lwmutex.guestAddr, id);

	return CELL_OK;
}


int
_sys_lwmutex_destroy(
	PPUThread& thread,
	sys_lwmutex_pseudo_id_t lwmutex) {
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
			std::chrono::microseconds(timeout),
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
	if (!lwmutex) return CELL_EINVAL;

	auto queue{ getLwMutexQueue(lwmutex) };

	if (!queue) return CELL_ESRCH;

	std::lock_guard lock{ queue->lock };

	if (queue->destroyed) return CELL_ESRCH;

	if (LwWaiter* waiter = selectLwMutexWaiter(*queue)) {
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


int
sys_mutex_create(
	PPUThread& thread,
	ptr_t<sys_mutex_t> mutex_id,
	ptr_t<sys_mutex_attribute_t> attr) {
	return CELL_ENOSYS;
}

int
sys_mutex_destroy(
	PPUThread& thread,
	sys_mutex_t mutex_id) {
	return CELL_ENOSYS;
}

int
sys_mutex_lock(
	sys_mutex_t mutex_id,
	uint64_t timeout) {
	return CELL_ENOSYS;
}

int
sys_mutex_trylock(
	sys_mutex_t mutex_id) {
	return CELL_ENOSYS;
}

int
sys_mutex_unlock(
	sys_mutex_t mutex_id) {
	return CELL_ENOSYS;
}
