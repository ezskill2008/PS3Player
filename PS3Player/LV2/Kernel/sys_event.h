#pragma once
#include <PS3Player/LV2/Kernel/SysTypes.h>

#define SYS_SYNC_FIFO 1
#define SYS_SYNC_PRIORITY 2

typedef uint32_t sys_event_queue_t;
typedef uint32_t sys_event_flag_t;

typedef struct sys_event_queue_attribute_t {
	be<uint32_t>		protocol;
	be<int32_t>			type;
	char				name[8];
} sys_event_queue_attribute_t;

typedef struct sys_event_flag_attribute_t {
	be<uint32_t>		protocol;
	be<int32_t>			type;
	char				name[8];
} sys_event_flag_attribute_t;

struct sys_event_t {
	be<uint64_t> source;
	be<uint64_t> data1;
	be<uint64_t> data2;
	be<uint64_t> data3;
};

typedef uint64_t sys_ipc_key_t;

int sys_event_flag_create(
	PPUThread& thread,
	be<sys_event_flag_t>* id, 
	sys_event_flag_attribute_t* attr, 
	uint64_t init);

int sys_event_queue_create(
	PPUThread& thread,
	be<sys_event_queue_t>* equeue_id,
	sys_event_queue_attribute_t* attr,
	sys_ipc_key_t event_queue_key,
	int size);
