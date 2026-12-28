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
