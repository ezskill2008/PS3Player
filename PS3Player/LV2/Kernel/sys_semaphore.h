#pragma once
#include <PS3Player/LV2/Kernel/SysTypes.h>

typedef uint32_t sys_semaphore_t;
typedef int32_t sys_semaphore_value_t;

typedef struct sys_semaphore_attribute_t {
	be<uint32_t>	protocol;
	be<uint32_t>	pshared;
	be<uint64_t>	ipc_key;
	be<int32_t>		flags;
	be<uint32_t>	pad;
	be<uint64_t>	name;
} sys_semaphore_attribute_t;

int sys_semaphore_create(
	PPUThread& thread,
	be<sys_semaphore_t>* sem_id,
	sys_semaphore_attribute_t* attr,
	sys_semaphore_value_t initial_val,
	sys_semaphore_value_t max_val);

int sys_semaphore_destroy(
	PPUThread& thread,
	sys_semaphore_t sem_id);

int sys_semaphore_wait(
	PPUThread& thread,
	sys_semaphore_t sem_id,
	uint64_t timeout);

int sys_semaphore_trywait(
	PPUThread& thread,
	sys_semaphore_t sem_id);

int sys_semaphore_post(
	PPUThread& thread,
	sys_semaphore_t sem_id,
	sys_semaphore_value_t count);

int sys_semaphore_get_value(
	PPUThread& thread,
	sys_semaphore_t sem_id,
	be<sys_semaphore_value_t>* value);
