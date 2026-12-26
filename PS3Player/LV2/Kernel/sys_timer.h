#pragma once
#include <PS3Player/LV2/Kernel/SysTypes.h>

typedef uint64_t sys_time_sec_t;
typedef uint64_t sys_time_nsec_t;

int sys_timer_usleep(
	PPUThread& thread,
	usecond_t sleep_time);

int sys_timer_sleep(
	PPUThread& thread,
	second_t sleep_time);

int sys_time_get_current_time(
	PPUThread& thread,
	be<sys_time_sec_t>* sec, 
	be<sys_time_nsec_t>* nsec);

uint64_t sys_time_get_timebase_frequency(
	PPUThread& thread);
