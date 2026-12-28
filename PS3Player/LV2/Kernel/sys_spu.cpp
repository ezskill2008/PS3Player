#include <PS3Player/LV2/Kernel/sys_spu.h>

int
sys_spu_thread_group_create(
	PPUThread& thread,
	be<sys_spu_thread_group_t>* id,
	uint32_t num,
	int prio,
	sys_spu_thread_group_attribute_t* attr) {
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


	return CELL_OK;
}
