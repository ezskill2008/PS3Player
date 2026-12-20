#pragma once
#include <PS3Player/LV2/Kernel/SysTypes.h>

#define SYS_MEMORY_PAGE_SIZE_64K	0x200
#define SYS_MEMORY_PAGE_SIZE_1M		0x400

TODO("FILE: Very rough implementation!")

struct sys_memory_info_t {
	uint32_t		total_user_memory;
	uint32_t		available_user_memory;
};

int sys_memory_allocate(
	PPUThread& thread,
	size_t size, 
	uint64_t flags, 
	addr_t alloc_addr);

int sys_memory_free(
	PPUThread& thread,
	addr_t start_addr);

int sys_memory_get_user_memory_size(
	PPUThread& thread,
	ptr_t<sys_memory_info_t> mem_info);
