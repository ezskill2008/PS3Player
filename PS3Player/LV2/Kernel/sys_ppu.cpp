#include <PS3Player/LV2/Kernel/sys_ppu.h>

int
sys_ppu_thread_create(
	PPUThread& thread,
	be<sys_ppu_thread_t>* thread_id, 
	void* entry, 
	uint64_t arg, 
	uint64_t nullValue, 
	int prio, 
	uint64_t stacksize,
	uint64_t flags, 
	const char* threadname) {
#if LV2_ENABLE_ARG_LOGGING
	printf("sys_ppu_thread_create(arg:%llu, prio:%i, stackSize:%llu, flags:%llu, threadName:%s)\n",
		arg, prio, stacksize, flags, threadname);
#endif

	return CELL_OK;
}

int
sys_ppu_thread_start(
	PPUThread& thread,
	sys_ppu_thread_t thread_id) {
#if LV2_ENABLE_ARG_LOGGING
	printf("sys_ppu_thread_start(thread_id:%u)\n", thread_id);
#endif

	return CELL_OK;
}
