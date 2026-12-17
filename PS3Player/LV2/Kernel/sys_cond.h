#pragma once
#include <PS3Player/LV2/Kernel/Syscall.h>
#include <PS3Player/LV2/Kernel/sys_mutex.h>

typedef uint32_t sys_cond_t;

typedef struct sys_cond_attribute_t {
} sys_cond_attribute_t;

int sys_cond_create(
	PPUThread& thread,
	ptr_t<sys_cond_t> cond_id,
	sys_mutex_t mutex_id,
	ptr_t<sys_cond_attribute_t> attr);
