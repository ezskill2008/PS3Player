#pragma once
#include <PS3Player/LV2/Kernel/SysTypes.h>
#include <PS3Player/Emu/Tls.h>

typedef uint32_t sys_pid_t;

sys_pid_t sys_process_getpid(
	PPUThread& thread);

int sys_process_is_spu_lock_line_reservation_address(
	PPUThread& thread,
	void* addr, 
	uint64_t flags);

void sys_process_exit2(
	PPUThread& thread,
	int error_code);

int sys_process_get_sdk_version(
	PPUThread& thread,
	sys_pid_t pid, 
	be<uint32_t>* sdk_version);

//sizeof(buffer) = 0x40
int _sys_process_get_paramsfo(
	PPUThread& thread,
	uint8_t* buffer);

//Custom

int _sys_init_tls_memory(
	PPUThread& thread);

int _sys_release_tls_memory(
	PPUThread& thread);

int _sys_load_tls(
	PPUThread& thread,
	addr_t tls,
	uint32_t memSize,
	uint32_t fileSize,
	uint32_t alignment);
