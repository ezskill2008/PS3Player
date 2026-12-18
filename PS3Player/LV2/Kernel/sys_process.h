#pragma once
#include <PS3Player/LV2/Kernel/SysTypes.h>
#include <PS3Player/Emu/Tls.h>

void sys_process_exit2(
	PPUThread& thread,
	int error_code);

//sizeof(buffer) = 0x40
int _sys_process_get_paramsfo(
	PPUThread& thread,
	ptr_t<uint8_t> buffer);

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
