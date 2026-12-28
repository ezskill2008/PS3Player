#pragma once
#include <PS3Player/LV2/Kernel/SysTypes.h>
#include <PS3Player/LV2/Kernel/sys_mutex.h>

typedef uint32_t sys_cond_t;

typedef struct sys_cond_attribute_t {
	be<uint32_t>	pshared;
	be<int32_t>		flags;
	be<uint64_t>	ipc_key;
	be<uint64_t>	name;
} sys_cond_attribute_t;

int sys_cond_create(
	PPUThread& thread,
	be<sys_cond_t>* cond_id,
	sys_mutex_t mutex_id,
	sys_cond_attribute_t* attr);

int sys_cond_destroy(
	PPUThread& thread,
	sys_cond_t cond_id);

int sys_cond_wait(
	PPUThread& thread,
	sys_cond_t cond_id,
	uint64_t timeout);

int sys_cond_signal(
	PPUThread& thread,
	sys_cond_t cond_id);

int sys_cond_signal_all(
	PPUThread& thread,
	sys_cond_t cond_id);

int sys_cond_signal_to(
	PPUThread& thread,
	sys_cond_t cond_id,
	uint32_t thread_id);

typedef uint32_t sys_lwcond_pseudo_id_t;

typedef struct sys_lwcond_t {
    be<uint32_t> lwmutex;
    be<uint32_t> lwcond_queue;
} sys_lwcond_t;

int _sys_lwcond_create(
    PPUThread& thread,
    be<sys_lwcond_pseudo_id_t>* lwcond,
    sys_lwmutex_pseudo_id_t lwmutex,
    sys_lwcond_t* control,
    uint64_t name);

int _sys_lwcond_destroy(
    PPUThread& thread,
    sys_lwcond_pseudo_id_t lwcond);

int _sys_lwcond_queue_wait(
    PPUThread& thread,
    sys_lwcond_pseudo_id_t lwcond,
    sys_lwmutex_pseudo_id_t lwmutex,
    uint64_t timeout);

int _sys_lwcond_signal(
    PPUThread& thread,
    sys_lwcond_pseudo_id_t lwcond,
    sys_lwmutex_pseudo_id_t lwmutex,
    uint64_t thread_id,
    uint32_t mode);

int _sys_lwcond_signal_all(
    PPUThread& thread,
    sys_lwcond_pseudo_id_t lwcond,
    sys_lwmutex_pseudo_id_t lwmutex,
    uint32_t mode);
