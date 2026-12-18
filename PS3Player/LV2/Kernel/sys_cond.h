#pragma once
#include <PS3Player/LV2/Kernel/SysTypes.h>
#include <PS3Player/LV2/Kernel/sys_mutex.h>

typedef uint32_t sys_cond_t;

typedef struct sys_cond_attribute_t {
} sys_cond_attribute_t;

UNTESTED("Have been hit but not sure if correct")

int sys_cond_create(
	PPUThread& thread,
	ptr_t<sys_cond_t> cond_id,
	sys_mutex_t mutex_id,
	ptr_t<sys_cond_attribute_t> attr);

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

//int sys_cond_signal_to(
//	sys_cond_t cond_id, 
//	sys_ppu_thread_t thread);
