#pragma once
#include <PS3Player/LV2/Kernel/SysTypes.h>
#include <PS3Player/LV2/Kernel/sys_event.h>

typedef uint32_t sys_spu_thread_group_t;
typedef uint32_t sys_spu_thread_t;

typedef struct sys_spu_thread_group_attribute_t {
} sys_spu_thread_group_attribute_t;

typedef struct sys_spu_thread_attribute_t {
} sys_spu_thread_attribute_t;

typedef struct sys_spu_thread_argument_t {
} sys_spu_thread_argument_t;

typedef struct sys_spu_segment {
	int        type;        /* SYS_SPU_SEGMENT_TYPE_{COPY,FILL,INFO} */
	uint32_t   ls_start;    /* LS offset where this segment lands */
	int        size;        /* segment size, 128 byte..16 KiB */
	union {
		sys_addr_t pa_start; /* COPY: main-memory source EA (128-byte aligned) */
		uint32_t   value;    /* FILL: 32-bit pattern */
		uint64_t   pad;
	} src;
} sys_spu_segment_t;

typedef struct sys_spu_image {
	uint32_t           type;        /* SYS_SPU_IMAGE_TYPE_USER / KERNEL */
	uint32_t           entry_point; /* ELF e_entry */
	sys_spu_segment_t* segs;		/* segment array (caller-allocated for OPEN); 32-bit as lv2 reads it */
	int                nsegs;       /* number of valid segments */
} sys_spu_image_t;

int sys_spu_thread_group_create(
	PPUThread& thread,
	be<sys_spu_thread_group_t>* id,
	uint32_t num,
	int prio,
	sys_spu_thread_group_attribute_t* attr);

int sys_spu_thread_initialize(
	PPUThread& thread,
	sys_spu_thread_t* spuThread, 
	sys_spu_thread_group_t group, 
	uint32_t spu_num, 
	sys_spu_image_t* img, 
	sys_spu_thread_attribute_t* attr, 
	sys_spu_thread_argument_t* arg);

int sys_spu_thread_group_connect_event(
	PPUThread& thread,
	sys_spu_thread_group_t id,
	sys_event_queue_t eq,
	sys_event_type_t et);

int sys_spu_thread_group_connect_event_all_threads(
	PPUThread& thread,
	sys_spu_thread_group_t id,
	sys_event_queue_t eq,
	uint64_t req,
	uint8_t* spup);

class SpuManager {
public:

private:
};
