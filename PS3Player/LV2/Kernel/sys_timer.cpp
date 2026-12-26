#include <PS3Player/LV2/Kernel/sys_timer.h>

constexpr static uint64_t kTimeBaseFrequency{ 79'800'000 };

int
sys_timer_usleep(
	PPUThread& thread,
	usecond_t sleep_time) {
#if LV2_ENABLE_ARG_LOGGING
	printf("sys_timer_usleep(%llu)\n", sleep_time);
#endif
	std::this_thread::sleep_for(std::chrono::microseconds(sleep_time));
	return CELL_OK;
}

int
sys_timer_sleep(
	PPUThread& thread,
	second_t sleep_time) {
#if LV2_ENABLE_ARG_LOGGING
	printf("sys_timer_sleep(%llu)\n", sleep_time);
#endif
	std::this_thread::sleep_for(std::chrono::seconds(sleep_time));
	return CELL_OK;
}

int
sys_time_get_current_time(
	PPUThread& thread, 
	be<sys_time_sec_t>* sec, 
	be<sys_time_nsec_t>* nsec) {
	auto time{ std::chrono::high_resolution_clock::now() };
	*sec = std::chrono::duration_cast<std::chrono::seconds>(time.time_since_epoch()).count();
	*nsec = std::chrono::duration_cast<std::chrono::nanoseconds>(time.time_since_epoch()).count();

	return 0;
}

uint64_t
sys_time_get_timebase_frequency(
	PPUThread& thread) {
	return kTimeBaseFrequency;
}
