#pragma once
#include <PS3Player/LV2/Kernel/SysTypes.h>

TODO("Not based on anything, just printf")
int sys_tty_write(
	PPUThread& thread,
	uint32_t ch, 
	char* buf, 
	uint32_t len, 
	be<uint32_t>* pwritelen);
