#include <PS3Player/LV2/Kernel/sys_event.h>
#include <PS3Player/Emu/PPU/PPU.h>

#include <deque>

struct eventQueue {
	uint32_t    id{};
	uint32_t    capacity{};
	uint32_t    protocol{};
	uint32_t    type{};
	uint64_t    key{};

	std::deque<sys_event_t> events{};
	std::mutex              mutex{};
	std::condition_variable cv{};
};

std::unordered_map<uint32_t, std::shared_ptr<eventQueue>>   gQueues{};
std::mutex                                                  gLock{};
uint32_t                                                    gNextQueueId{ 1 };

int
sys_event_flag_create(
	PPUThread& thread,
	be<sys_event_flag_t>* id,
	sys_event_flag_attribute_t* attr,
	uint64_t init) {
#if LV2_ENABLE_ARG_LOGGING
	printf("sys_event_flag_create()\n");
#endif

	GuestMem& mem{ *thread.guestMem };

	if (!(id && attr)) return CELL_EFAULT;
	if (!(mem.IsCommitted(id, sizeof(sys_event_flag_t))
		&& mem.IsCommitted(attr, sizeof(sys_event_flag_attribute_t)))) return CELL_EFAULT;

	sys_event_flag_t flagId{};

	const int r{ thread.kernel.mEvent.EventFlagCreate(flagId, attr, init) };
	if (r != CELL_OK) return r;

	*id = flagId;

	return CELL_OK;
}

int
sys_event_flag_destroy(
	PPUThread& thread,
	sys_event_flag_t id) {
	return thread.kernel.mEvent.EventFlagDestroy(id);
}

int
sys_event_flag_wait(
	PPUThread& thread, 
	sys_event_flag_t id, 
	uint64_t bitptn, 
	uint32_t mode, 
	be<uint64_t>* result, 
	usecond_t timeout) {
#if LV2_ENABLE_ARG_LOGGING
	printf("sys_event_flag_wait()\n");
#endif

	GuestMem& mem{ *thread.guestMem };

	if (!result) return CELL_EFAULT;
	if (!mem.IsCommitted(result, sizeof(uint64_t))) return CELL_EFAULT;

	uint64_t res{};

	const int r{ thread.kernel.mEvent.EventFlagWait(id, bitptn, mode, res, timeout) };
	if (r != CELL_OK) return r;

	*result = res;

	return CELL_OK;
}

int sys_event_flag_trywait(PPUThread& thread, sys_event_flag_t id, uint64_t bitptn, uint32_t mode, be<uint64_t>* result)
{
	return 0;
}

int
sys_event_queue_create(
	PPUThread& thread,
	be<sys_event_queue_t>* equeue_id,
	sys_event_queue_attribute_t* attr,
	sys_ipc_key_t event_queue_key,
	int size) {
#if LV2_ENABLE_ARG_LOGGING
	printf("sys_event_queue_create(size: %i)\n", size);
#endif
	GuestMem& mem{ *thread.guestMem };

	if (!(equeue_id && attr)) return CELL_EFAULT;
	if (!(mem.IsCommitted(equeue_id, sizeof(sys_event_queue_t))
		&& mem.IsCommitted(attr, sizeof(sys_event_queue_attribute_t)))) return CELL_EFAULT;

	sys_event_queue_t queueId{};

	const int r{ thread.kernel.mEvent.EventQueueCreate(queueId, attr, event_queue_key, size) };
	if (r != CELL_OK) return r;

	*equeue_id = queueId;

	return CELL_OK;
}

int
sys_event_queue_destroy(
	PPUThread& thread,
	sys_event_queue_t equeue_id,
	int mode) {
#if LV2_ENABLE_ARG_LOGGING
	printf("sys_event_queue_destroy(equeue_id:%u)\n", equeue_id);
#endif

	return thread.kernel.mEvent.EventQueueDestroy(equeue_id, mode);
}

int
sys_event_queue_receive(
	PPUThread& thread,
	sys_event_queue_t equeue_id,
	sys_event_t* event,
	usecond_t timeout) {
#if LV2_ENABLE_ARG_LOGGING
	printf("sys_event_queue_receive(equeue_id:%u)\n", equeue_id);
#endif

	return CELL_OK;
}

int
sys_event_port_create(
	PPUThread& thread,
	be<sys_event_port_t>* eport_id,
	int port_type,
	uint64_t name) {
#if LV2_ENABLE_ARG_LOGGING
	printf("sys_event_port_create(port_type:%i, name:%llu)\n", port_type, name);
#endif

	return CELL_OK;
}

int
sys_event_port_connect_local(
	PPUThread& thread,
	sys_event_port_t event_port_id,
	sys_event_queue_t event_queue_id) {
#if LV2_ENABLE_ARG_LOGGING
	printf("sys_event_port_connect_local(event_port_id:%u, event_queue_id:%u)\n", event_port_id, event_queue_id);
#endif

	return CELL_OK;
}

int
sys_event_port_send(
	PPUThread& thread,
	sys_event_port_t eport_id,
	uint64_t data1,
	uint64_t data2,
	uint64_t data3) {
#if LV2_ENABLE_ARG_LOGGING
	printf("sys_event_port_send(eport_id:%u, data:%llu, %llu, %llu)\n", eport_id, data1, data2, data3);
#endif

	return CELL_OK;
}

int
sys_event_port_connect_ipc(
	PPUThread& thread,
	sys_event_port_t eport_id,
	sys_ipc_key_t event_queue_key) {
#if LV2_ENABLE_ARG_LOGGING
	printf("sys_event_port_connect_ipc(eport_id:%u, event_queue_key:%llu)\n", eport_id, event_queue_key);
#endif

	return CELL_OK;
}

int
EventManager::EventFlagCreate(
	sys_event_flag_t& id,
	const sys_event_flag_attribute_t* const attr,
	uint64_t init) {

	auto flag{ std::make_shared<EventFlag>() };
	flag->protocol = attr->protocol;
	flag->type = attr->type;
	flag->pattern = init;
	memcpy(&flag->name[0], &attr->name[0], 8);

	std::lock_guard lock{ mMutex };
	id = mFlags.Add(flag);

#if LV2_ENABLE_OBJ_LOGGING
	printf("EventManager::EventFlagCreate(): Id:%u, Name:%8s\n", id, flag->name);
#endif

	return CELL_OK;
}

int
EventManager::EventFlagDestroy(
	sys_event_flag_t id) {
	std::lock_guard lock{ mMutex };

	auto obj{ mFlags.Get(id) };
	if (!obj.get()) return CELL_ESRCH;

	mFlags.Remove(id);

#if LV2_ENABLE_OBJ_LOGGING
	printf("EventManager::EventFlagDestroy(): Id:%u, Name:%8s\n", id, obj->name);
#endif

	return CELL_OK;
}

int
EventManager::EventFlagWait(
	sys_event_flag_t id,
	uint64_t bitptn,
	uint32_t mode,
	uint64_t& result,
	usecond_t timeout) {
	std::shared_ptr<EventFlag> obj;

	{
		std::lock_guard lock{ mMutex };

		obj = mFlags.Get(id);

		if (!obj) return CELL_ESRCH;
	}

	const uint32_t wait_mode = mode & 0x03;
	const uint32_t clear_mode = mode & 0x30;

	if ((wait_mode != SYS_EVENT_FLAG_WAIT_AND &&
		wait_mode != SYS_EVENT_FLAG_WAIT_OR) ||
		(clear_mode != 0 &&
			clear_mode != SYS_EVENT_FLAG_WAIT_CLEAR &&
			clear_mode != SYS_EVENT_FLAG_WAIT_CLEAR_ALL)) return CELL_EINVAL;

	std::unique_lock lock{ obj->mutex };

	auto predicate = [&]() {
			if (wait_mode == SYS_EVENT_FLAG_WAIT_AND)
				return (obj->pattern & bitptn) == bitptn;

			return (obj->pattern & bitptn) != 0;
		};

	bool success{};

	if (timeout == SYS_NO_TIMEOUT) {
		obj->cv.wait(lock, predicate);
		success = true;
	}
	else {
		success = obj->cv.wait_for(
			lock,
			std::chrono::microseconds(timeout),
			predicate
		);
	}

	if (!success) return CELL_ETIMEDOUT;

	result = obj->pattern;

	if (clear_mode == SYS_EVENT_FLAG_WAIT_CLEAR_ALL) obj->pattern = 0;
	else if (clear_mode == SYS_EVENT_FLAG_WAIT_CLEAR) obj->pattern &= ~bitptn;

	return CELL_OK;
}

int
EventManager::EventFlagTryWait(
	sys_event_flag_t id,
	uint64_t bitptn,
	uint32_t mode,
	uint64_t& result) {
	std::shared_ptr<EventFlag> obj{};

	{
		std::lock_guard lock{ mMutex };

		obj = mFlags.Get(id);

		if (!obj) return CELL_ESRCH;
	}

	const uint32_t wait_mode{ mode & 0x03 };
	const uint32_t clear_mode{ mode & 0x30 };

	if ((wait_mode != SYS_EVENT_FLAG_WAIT_AND &&
		wait_mode != SYS_EVENT_FLAG_WAIT_OR) ||
		(clear_mode != 0 &&
			clear_mode != SYS_EVENT_FLAG_WAIT_CLEAR &&
			clear_mode != SYS_EVENT_FLAG_WAIT_CLEAR_ALL)) return CELL_EINVAL;

	std::lock_guard lock{ obj->mutex };

	bool matched{ false };

	if (wait_mode == SYS_EVENT_FLAG_WAIT_AND)
		matched = (obj->pattern & bitptn) == bitptn;
	else
		matched = (obj->pattern & bitptn) != 0;

	if (!matched) return CELL_EBUSY;

	result = obj->pattern;

	if (clear_mode == SYS_EVENT_FLAG_WAIT_CLEAR_ALL)
		obj->pattern = 0;
	else if (clear_mode == SYS_EVENT_FLAG_WAIT_CLEAR)
		obj->pattern &= ~bitptn;

	return CELL_OK;
}

int
EventManager::EventFlagSet(
	sys_event_flag_t id, 
	uint64_t bitptn) {
	std::shared_ptr<EventFlag> obj{};

	{
		std::lock_guard lock{ mMutex };

		obj = mFlags.Get(id);

		if (!obj) return CELL_ESRCH;
	}

	std::lock_guard lock{ obj->mutex };
	obj->pattern = bitptn;

	return CELL_OK;
}

int
EventManager::EventQueueCreate(
	sys_event_queue_t& id,
	const sys_event_queue_attribute_t* const attr,
	sys_ipc_key_t event_queue_key,
	int size) {

	auto queue{ std::make_shared<EventQueue>() };
	queue->capacity = size;
	queue->protocol = attr->protocol;
	queue->type = attr->type;
	queue->key = event_queue_key;
	memcpy(&queue->name[0], &attr->name[0], 8);

	std::lock_guard lock{ mMutex };
	id = mQueues.Add(queue);

#if LV2_ENABLE_OBJ_LOGGING
	printf("EventManager::EventQueueCreate(): Id:%u, Name:%8s\n", id, queue->name);
#endif


	return CELL_OK;
}

int
EventManager::EventQueueDestroy(
	sys_event_queue_t id,
	int mode) {
	std::lock_guard lock{ mMutex };

	auto obj{ mQueues.Get(id) };
	if (!obj.get()) return CELL_ESRCH;

	mQueues.Remove(id);

#if LV2_ENABLE_OBJ_LOGGING
	printf("EventManager::EventQueueDestroy(): Id:%u, Name:%8s\n", id, obj->name);
#endif

	return CELL_ENODEV;
}
