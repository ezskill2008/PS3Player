#pragma once
#include <PS3Player/LV2/Kernel/SysTypes.h>
#include <PS3Player/LV2/Memory/MemoryManager.h>

#define SYS_MEMORY_PAGE_SIZE_64K	0x200
#define SYS_MEMORY_PAGE_SIZE_1M		0x400

TODO("FILE: Very rough implementation!")

struct sys_memory_info_t {
	be<uint32_t>	total_user_memory;
	be<uint32_t>	available_user_memory;
};

int sys_memory_container_create(
	PPUThread& thread,
	be<sys_memory_container_t>* cid,
	size_t yield_size);

int sys_memory_container_destroy(
	PPUThread& thread,
	sys_memory_container_t cid);

int sys_mmapper_free_shared_memory(
	PPUThread& thread,
	sys_memory_t id);

int sys_mmapper_allocate_address(
	PPUThread& thread,
	uint32_t size,
	uint64_t flags,
	uint32_t alignment,
	be<uint32_t>* alloc_addr);

int sys_mmapper_free_address(
	PPUThread& thread,
	sys_addr_t start_addr);

int sys_mmapper_allocate_shared_memory(
	PPUThread& thread,
	uint64_t shmem_key, 
	size_t size, 
	size_t alignment, 
	be<sys_memory_t>* mem_id);

int sys_mmapper_map_shared_memory(
	PPUThread& thread,
	uint32_t addr,
	uint32_t memId,
	uint64_t flags);

int sys_mmapper_unmap_shared_memory(
	PPUThread& thread,
	uint32_t addr,
	be<sys_memory_t>* memId);

int sys_mmapper_search_and_map(
	PPUThread& thread,
	uint32_t start_addr, 
	sys_memory_t mem_id, 
	uint64_t flags, 
	be<uint32_t>* alloc_addr);

int sys_memory_container_get_size(
	PPUThread& thread,
	sys_memory_info_t* mem_info, 
	sys_memory_container_t cid);

int sys_memory_allocate(
	PPUThread& thread,
	size_t size, 
	uint64_t flags, 
	be<uint32_t>* alloc_addr);

int sys_memory_free(
	PPUThread& thread,
	uint32_t start_addr);

int sys_memory_allocate_from_container(
	PPUThread& thread,
	size_t size, 
	sys_memory_container_t container, 
	uint64_t flags, 
	be<uint32_t>* alloc_addr);

int sys_memory_get_user_memory_size(
	PPUThread& thread,
	sys_memory_info_t* mem_info);

int sys_mmapper_allocate_memory_from_container(
	PPUThread& thread,
	size_t size, 
	sys_memory_container_t container, 
	uint64_t flags, 
	be<sys_memory_t>* mem_id);
