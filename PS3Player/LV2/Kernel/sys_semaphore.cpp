#include <PS3Player/LV2/Kernel/sys_semaphore.h>
#include <PS3Player/Emu/PPU/PPU.h>

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <memory>

// Longer waits are clamped, so the chrono conversion can't overflow (30 days in us).
constexpr uint64_t	kMaxSemTimeoutUs{ 30ull * 24 * 60 * 60 * 1000000 };

struct SemWaiter {
	std::condition_variable	cv{};
	int32_t					priority{ 0 };
	bool					woken{ false };
};

struct Semaphore {
	std::mutex				lock{};			// protects everything below
	std::deque<SemWaiter*>	waiters{};
	uint32_t				protocol{ 0 };	// 1 FIFO, 2 priority
	int32_t					value{ 0 };		// always 0 while threads are waiting
	int32_t					maxValue{ 0 };
	bool					destroyed{ false };
	uint64_t				name{ 0 };
};

std::mutex													semLock{};
std::unordered_map<uint32_t, std::shared_ptr<Semaphore>>	semObjects{};
uint32_t													semNextId{ 1 };

static std::shared_ptr<Semaphore>
getSemaphore(sys_semaphore_t id) {
	std::lock_guard lock{ semLock };

	auto it{ semObjects.find(id) };
	return it != semObjects.end() ? it->second : nullptr;
}

// sem.lock must be held and there must be at least one waiter.
static SemWaiter*
popSemWaiter(Semaphore& sem) {
	auto it{ sem.waiters.begin() };

	// Lower value runs first, equal priorities stay FIFO.
	if (sem.protocol != 1) {
		it = std::min_element(
			sem.waiters.begin(),
			sem.waiters.end(),
			[](const SemWaiter* a, const SemWaiter* b) {
				return a->priority < b->priority;
			});
	}

	SemWaiter* waiter{ *it };
	sem.waiters.erase(it);

	return waiter;
}

int
sys_semaphore_create(
	PPUThread& thread,
	be<sys_semaphore_t>* sem_id,
	sys_semaphore_attribute_t* attr,
	sys_semaphore_value_t initial_val,
	sys_semaphore_value_t max_val) {
#if LV2_ENABLE_ARG_LOGGING
	printf("sys_semaphore_create(initial:%d, max:%d)\n", initial_val, max_val);
#endif
	if (!(sem_id && attr)) return CELL_EFAULT;

	const uint32_t protocol{ attr->protocol };

	if (protocol < 1 || protocol > 2) return CELL_EINVAL;
	if (max_val <= 0 || initial_val < 0 || initial_val > max_val) return CELL_EINVAL;

	auto sem{ std::make_shared<Semaphore>() };
	sem->protocol = protocol;
	sem->value = initial_val;
	sem->maxValue = max_val;
	sem->name = attr->name;

	sys_semaphore_t id{};

	{
		std::lock_guard lock{ semLock };

		do {
			id = semNextId++;
		} while (id == 0 || semObjects.contains(id));

		semObjects.emplace(id, sem);
	}

	*sem_id = id;

	return CELL_OK;
}

int
sys_semaphore_destroy(
	PPUThread& thread,
	sys_semaphore_t sem_id) {
#if LV2_ENABLE_ARG_LOGGING
	printf("sys_semaphore_destroy(sem_id:%u)\n", sem_id);
#endif
	std::lock_guard tableLock{ semLock };

	auto it{ semObjects.find(sem_id) };
	if (it == semObjects.end()) return CELL_ESRCH;

	const std::shared_ptr<Semaphore> sem{ it->second };
	std::lock_guard lock{ sem->lock };

	if (!sem->waiters.empty()) return CELL_EBUSY;

	sem->destroyed = true;
	semObjects.erase(it);

	return CELL_OK;
}

int
sys_semaphore_wait(
	PPUThread& thread,
	sys_semaphore_t sem_id,
	uint64_t timeout) {
#if LV2_ENABLE_ARG_LOGGING
	printf("sys_semaphore_wait(sem_id:%u, timeout:%llu)\n", sem_id, timeout);
#endif
	auto sem{ getSemaphore(sem_id) };
	if (!sem) return CELL_ESRCH;

	SemWaiter waiter{};
	waiter.priority = static_cast<int32_t>(thread.threadPriority);

	std::unique_lock lock{ sem->lock };

	if (sem->destroyed) return CELL_ESRCH;

	if (sem->value > 0) {
		--sem->value;
		return CELL_OK;
	}

	sem->waiters.push_back(&waiter);

	const auto woken{ [&waiter]() { return waiter.woken; } };

	if (timeout == 0) {
		waiter.cv.wait(lock, woken);
	}
	else if (!waiter.cv.wait_for(lock,
		std::chrono::microseconds{ std::min(timeout, kMaxSemTimeoutUs) }, woken)) {
		std::erase(sem->waiters, &waiter);
		return CELL_ETIMEDOUT;
	}

	// The posting thread has already given us one count.
	return CELL_OK;
}

int
sys_semaphore_trywait(
	PPUThread& thread,
	sys_semaphore_t sem_id) {
#if LV2_ENABLE_ARG_LOGGING
	printf("sys_semaphore_trywait(sem_id:%u)\n", sem_id);
#endif
	auto sem{ getSemaphore(sem_id) };
	if (!sem) return CELL_ESRCH;

	std::lock_guard lock{ sem->lock };

	if (sem->destroyed) return CELL_ESRCH;
	if (sem->value <= 0) return CELL_EBUSY;

	--sem->value;

	return CELL_OK;
}

int
sys_semaphore_post(
	PPUThread& thread,
	sys_semaphore_t sem_id,
	sys_semaphore_value_t count) {
#if LV2_ENABLE_ARG_LOGGING
	printf("sys_semaphore_post(sem_id:%u, count:%d)\n", sem_id, count);
#endif
	auto sem{ getSemaphore(sem_id) };
	if (!sem) return CELL_ESRCH;
	if (count < 0) return CELL_EINVAL;

	std::lock_guard lock{ sem->lock };

	if (sem->destroyed) return CELL_ESRCH;

	// Counts handed to waiters don't add to the value.
	const int64_t result{ int64_t{ sem->value } + count - static_cast<int64_t>(sem->waiters.size()) };
	if (result > sem->maxValue) return CELL_EBUSY;

	for (; count > 0 && !sem->waiters.empty(); --count) {
		SemWaiter* waiter{ popSemWaiter(*sem) };
		waiter->woken = true;
		waiter->cv.notify_one();
	}

	sem->value += count;

	return CELL_OK;
}

int
sys_semaphore_get_value(
	PPUThread& thread,
	sys_semaphore_t sem_id,
	be<sys_semaphore_value_t>* value) {
#if LV2_ENABLE_ARG_LOGGING
	printf("sys_semaphore_get_value(sem_id:%u)\n", sem_id);
#endif
	auto sem{ getSemaphore(sem_id) };
	if (!sem) return CELL_ESRCH;
	if (!value) return CELL_EFAULT;

	std::lock_guard lock{ sem->lock };

	if (sem->destroyed) return CELL_ESRCH;

	*value = sem->value;

	return CELL_OK;
}
