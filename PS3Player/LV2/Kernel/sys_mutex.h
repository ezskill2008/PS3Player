#pragma once
#include <PS3Player/LV2/Kernel/SysTypes.h>

#include <deque>

#define SYS_LWMUTEX_ATTR_PROTOCOL		0x0002
#define SYS_LWMUTEX_ATTR_RECURSIVE		0x0010

#define SYS_LWMUTEX_ATTR_RECURSIVE		0x0010
#define SYS_LWMUTEX_ATTR_NOT_RECURSIVE	0x0020

#define SYS_LWMUTEX_PROTOCOL_FIFO				1
#define SYS_LWMUTEX_PROTOCOL_PRIO				2
#define SYS_LWMUTEX_PROTOCOL_PRIO_INHERIT		3
#define SYS_LWMUTEX_PROTOCOL_RETRY		        4

typedef uint32_t sys_lwmutex_pseudo_id_t;

typedef struct sys_lwmutex_t {
    be<uint32_t> owner;
    be<uint32_t> waiter;
    be<uint32_t> attribute;
    be<uint32_t> recursive_count;
    be<uint32_t> sleep_queue;
    be<uint32_t> pad;
} sys_lwmutex_t;

UNTESTED("Not yet hit during testing.")
int _sys_lwmutex_create(
    PPUThread& thread,
    be<sys_lwmutex_pseudo_id_t>* lwmutex,
    uint32_t protocol,
    sys_lwmutex_t* control,
    int has_name,
    uint64_t name);

UNTESTED("Not yet hit during testing.")
int _sys_lwmutex_destroy(
    PPUThread& thread,
    sys_lwmutex_pseudo_id_t lwmutex);

UNTESTED("Not yet hit during testing.")
int _sys_lwmutex_lock(
    PPUThread& thread,
    sys_lwmutex_pseudo_id_t lwmutex,
    uint64_t timeout);

UNTESTED("Not yet hit during testing.")
int _sys_lwmutex_unlock(
    PPUThread& thread,
    sys_lwmutex_pseudo_id_t lwmutex);

PARTIAL("Does not yet work")
int _sys_lwmutex_trylock(
    PPUThread& thread,
    sys_lwmutex_pseudo_id_t lwmutex);

typedef uint32_t sys_mutex_t;

typedef struct sys_mutex_attribute_t {
    be<uint32_t>    protocol;
    be<uint32_t>    recursive;
    be<int32_t>     pshared;
    be<int32_t>     adaptive;
    be<uint64_t>    ipc_key;
    be<uint32_t>    flags;
    be<uint32_t>    pad;
    be<uint64_t>    name;
} sys_mutex_attribute_t;

TODO("Validate results.")
int sys_mutex_create(
    PPUThread& thread,
    be<sys_mutex_t>* mutex_id,
    sys_mutex_attribute_t* attr);

UNTESTED("Not yet hit during testing.")
int sys_mutex_destroy(
    PPUThread& thread,
    sys_mutex_t mutex_id);

UNTESTED("Not yet hit during testing.")
int sys_mutex_lock(
    PPUThread& thread,
    sys_mutex_t mutex_id,
    uint64_t timeout);

UNTESTED("Not yet hit during testing.")
int sys_mutex_trylock(
    PPUThread& thread,
    sys_mutex_t mutex_id);

UNTESTED("Not yet hit during testing.")
int sys_mutex_unlock(
    PPUThread& thread,
    sys_mutex_t mutex_id);

struct LwWaiter {
    std::condition_variable cv{};
    uint32_t threadId{ 0 };
    int32_t priority{ 0 };
    int32_t result{ CELL_OK };
    bool woken{ false };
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

std::shared_ptr<LwMutexQueue> getLwMutexQueue(sys_lwmutex_pseudo_id_t id);

// Also returns the mutex protocol, which decides the wake order of the cond.
bool attachConditionVariable(
    sys_mutex_t mutex_id,
    uint32_t& protocol);

void detachConditionVariable(
    sys_mutex_t mutex_id);

// Releases every recursion level and returns it in 'count'.
int releaseMutexForWait(
    sys_mutex_t mutex_id,
    uint32_t threadId,
    uint32_t& count);

// Blocks until the mutex is owned again, then restores the recursion level.
void reacquireMutexAfterWait(
    sys_mutex_t mutex_id,
    uint32_t threadId,
    int32_t priority,
    uint32_t count);
