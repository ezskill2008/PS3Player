#pragma once
#include <PS3Player/LV2/Kernel/SysTypes.h>

TODO("Not based on anything, just printf")
int sys_tty_write(
	PPUThread& thread,
	uint32_t ch, 
	const ptr_t<void> buf, 
	uint32_t len, 
	ptr_t<uint32_t> pwritelen);
