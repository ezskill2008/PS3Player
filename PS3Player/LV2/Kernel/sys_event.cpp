#include <PS3Player/LV2/Kernel/sys_event.h>
#include <deque>

struct eventQueue {
    uint32_t    id;
    uint32_t    capacity;
    uint32_t    protocol;
    uint32_t    type;
    uint64_t    key;

    std::deque<sys_event_t> events;
    std::mutex              mutex;
    std::condition_variable cv;
};

std::unordered_map<uint32_t, std::shared_ptr<eventQueue>>   gQueues{};
std::mutex                                  gLock{};
uint32_t                                    gNextQueueId{ 1 };

int
sys_event_queue_create(
    PPUThread& thread,
	be<sys_event_queue_t>* equeue_id,
	sys_event_queue_attribute_t* attr,
	sys_ipc_key_t event_queue_key,
	int size) {
    GuestMem& mem{ *thread.guestMem };

    if (!(equeue_id && attr)) return CELL_EFAULT;
    if (!(mem.IsCommitted(equeue_id, sizeof(sys_event_queue_t))
        && mem.IsCommitted(attr, sizeof(sys_event_queue_attribute_t)))) return CELL_EFAULT;
    
    auto queue{ std::make_shared<eventQueue>() };
    queue->capacity = size;
    queue->protocol = attr->protocol;
    queue->type = attr->type;
    queue->key = event_queue_key;
    queue->events.resize(size);

    std::lock_guard lock{ gLock };
    queue->id = gNextQueueId++;
    gQueues[queue->id] = queue;

    return CELL_OK;
}