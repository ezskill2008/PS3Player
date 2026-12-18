#pragma once
#include <PS3Player/LV2/Kernel/SysTypes.h>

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
    uint32_t    owner;            // thread ID, or 0xFFFFFFFF when free
    uint32_t    waiter;           // number of waiting threads
    uint32_t    attribute;        // protocol | recursive flag
    uint32_t    recursive_count;
    uint32_t    sleep_queue;      // ID from _sys_lwmutex_create
    uint32_t    pad;
} sys_lwmutex_t;

UNTESTED("Not yet hit during testing.")
int _sys_lwmutex_create(
    PPUThread& thread,
    ptr_t<sys_lwmutex_pseudo_id_t> lwmutex,
    uint32_t protocol,
    ptr_t<sys_lwmutex_t> control,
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
    uint32_t            protocol;
    int32_t             recursive;
    int32_t             pshared;
    int32_t             adaptive;
    uint64_t            ipc_key;
    uint32_t            flags;
    uint32_t            pad;
    char                name[8];
} sys_mutex_attribute_t;

TODO("Validate results.")
int sys_mutex_create(
    PPUThread& thread,
    ptr_t<sys_mutex_t> mutex_id,
    ptr_t<sys_mutex_attribute_t> attr);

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
