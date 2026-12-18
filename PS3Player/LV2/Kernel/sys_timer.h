#pragma once
#include <PS3Player/LV2/Kernel/SysTypes.h>

int sys_timer_usleep(
	PPUThread& thread,
	usecond_t sleep_time);

int sys_timer_sleep(
	PPUThread& thread,
	second_t sleep_time);

uint64_t sys_time_get_timebase_frequency(
	PPUThread& thread);
