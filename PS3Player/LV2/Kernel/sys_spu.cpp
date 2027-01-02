#include <PS3Player/LV2/Kernel/sys_spu.h>

int
sys_spu_thread_group_create(
	PPUThread& thread,
	be<sys_spu_thread_group_t>* id,
	uint32_t num,
	int prio,
	sys_spu_thread_group_attribute_t* attr) {
#if LV2_ENABLE_ARG_LOGGING
	printf("sys_spu_thread_group_create(num:%u, prio:%i)\n", num, prio);
#endif

	return CELL_OK;
}


int
sys_spu_thread_initialize(
	PPUThread& thread,
	sys_spu_thread_t* spuThread,
	sys_spu_thread_group_t group,
	uint32_t spu_num,
	sys_spu_image_t* img,
	sys_spu_thread_attribute_t* attr,
	sys_spu_thread_argument_t* arg) {
#if LV2_ENABLE_ARG_LOGGING
	printf("sys_spu_thread_initialize(group:%u, spu_num:%u)\n", group, spu_num);
#endif

	return CELL_OK;
}

int
sys_spu_thread_group_connect_event(
	PPUThread& thread, 
	sys_spu_thread_group_t id, 
	sys_event_queue_t eq, 
	sys_event_type_t et) {
#if LV2_ENABLE_ARG_LOGGING
	printf("sys_spu_thread_group_connect_event(id:%u, eq:%u, et:%u)\n", id, eq, et);
#endif

	return CELL_OK;
}

int
sys_spu_thread_group_connect_event_all_threads(
	PPUThread& thread, 
	sys_spu_thread_group_t id, 
	sys_event_queue_t eq, 
	uint64_t req, 
	uint8_t* spup) {
#if LV2_ENABLE_ARG_LOGGING
	printf("sys_spu_thread_group_connect_event_all_threads(group:%u, eq:%u, req:%llu)\n", id, eq, req);
#endif

	return CELL_OK;
}
