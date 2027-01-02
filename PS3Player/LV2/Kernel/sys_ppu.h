#pragma once
#include <PS3Player/LV2/Kernel/SysTypes.h>

typedef uint32_t sys_ppu_thread_t;

int sys_ppu_thread_create(
	PPUThread& thread,
	be<sys_ppu_thread_t>* thread_id, 
	void* entry, 
	uint64_t arg, 
	uint64_t nullValue,//0? 
	int prio, 
	uint64_t stacksize, 
	uint64_t flags, 
	const char* threadname);

int sys_ppu_thread_start(
	PPUThread& thread,
	sys_ppu_thread_t thread_id);
