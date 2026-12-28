#include <PS3Player/LV2/Kernel/sys_cond.h>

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
