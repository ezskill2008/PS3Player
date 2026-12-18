#include <PS3Player/LV2/Kernel/sys_timer.h>

constexpr static uint64_t kTimeBaseFrequency{ 79'800'000 };

int
sys_timer_usleep(
	PPUThread& thread,
	usecond_t sleep_time) {
	std::this_thread::sleep_for(std::chrono::microseconds(sleep_time));
	return CELL_OK;
}

int
sys_timer_sleep(
	PPUThread& thread,
	second_t sleep_time) {
	std::this_thread::sleep_for(std::chrono::seconds(sleep_time));
	return CELL_OK;
}

uint64_t
sys_time_get_timebase_frequency(
	PPUThread& thread) {
	return kTimeBaseFrequency;
}
