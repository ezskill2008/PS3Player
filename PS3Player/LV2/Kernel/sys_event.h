#pragma once
#include <PS3Player/LV2/Kernel/SysTypes.h>

#include <deque>

#define SYS_NO_TIMEOUT 0

#define SYS_SYNC_FIFO 1
#define SYS_SYNC_PRIORITY 2
#define SYS_SYNC_WAITER_SINGLE
#define SYS_SYNC_WAITER_MULTIPLE

#define SYS_EVENT_FLAG_WAIT_AND			0x01
#define SYS_EVENT_FLAG_WAIT_OR			0x02
#define SYS_EVENT_FLAG_WAIT_CLEAR		0x10
#define SYS_EVENT_FLAG_WAIT_CLEAR_ALL	0x20

typedef uint32_t sys_event_flag_t;
typedef uint32_t sys_event_queue_t;
typedef uint32_t sys_event_port_t;
typedef uint32_t sys_event_type_t;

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

int sys_event_flag_destroy(
	PPUThread& thread,
	sys_event_flag_t id);

int sys_event_flag_wait(
	PPUThread& thread,
	sys_event_flag_t id, 
	uint64_t bitptn, 
	uint32_t mode, 
	be<uint64_t>* result,
	usecond_t timeout);

int sys_event_flag_trywait(
	PPUThread& thread,
	sys_event_flag_t id, 
	uint64_t bitptn, 
	uint32_t mode, 
	be<uint64_t>* result);

int sys_event_flag_set(
	PPUThread& thread,
	sys_event_flag_t id, 
	uint64_t bitptn);

int sys_event_queue_create(
	PPUThread& thread,
	be<sys_event_queue_t>* equeue_id,
	sys_event_queue_attribute_t* attr,
	sys_ipc_key_t event_queue_key,
	int size);

int sys_event_queue_destroy(
	PPUThread& thread,
	sys_event_queue_t equeue_id, 
	int mode);

int sys_event_queue_receive(
	PPUThread& thread,
	sys_event_queue_t equeue_id, 
	sys_event_t* event, 
	usecond_t timeout);

int sys_event_port_create(
	PPUThread& thread,
	be<sys_event_port_t>* eport_id, 
	int port_type, 
	uint64_t name);

int sys_event_port_connect_local(
	PPUThread& thread,
	sys_event_port_t event_port_id, 
	sys_event_queue_t event_queue_id);

int sys_event_port_send(
	PPUThread& thread,
	sys_event_port_t eport_id, 
	uint64_t data1, 
	uint64_t data2, 
	uint64_t data3);

int sys_event_port_connect_ipc(
	PPUThread& thread,
	sys_event_port_t eport_id, 
	sys_ipc_key_t event_queue_key);

struct EventQueue {
	uint32_t				id{};
	uint32_t				capacity{};
	uint32_t				protocol{};
	uint32_t				type{};
	uint64_t				key{};
	char					name[8]{};
	std::deque<sys_event_t> events{};
	std::mutex              mutex{};
	std::condition_variable cv{};
};

struct EventFlag {
	uint32_t				id{};
	uint32_t				protocol{};
	uint32_t				type{};
	uint64_t				pattern{};
	char					name[8]{};
	std::mutex              mutex{};
	std::condition_variable cv{};
};

class EventManager {
public:
	int EventFlagCreate(
		sys_event_flag_t& id,
		const sys_event_flag_attribute_t* const attr,
		uint64_t init);

	int EventFlagDestroy(
		sys_event_flag_t id);

	int EventFlagWait(
		sys_event_flag_t id,
		uint64_t bitptn,
		uint32_t mode,
		uint64_t& result,
		usecond_t timeout);

	int EventFlagTryWait(
		sys_event_flag_t id,
		uint64_t bitptn,
		uint32_t mode,
		uint64_t& result);

	int EventFlagSet(
		sys_event_flag_t id,
		uint64_t bitptn);

	int EventQueueCreate(
		sys_event_queue_t& id,
		const sys_event_queue_attribute_t* const attr,
		sys_ipc_key_t event_queue_key,
		int size);

	//TODO: Add mode
	int EventQueueDestroy(
		sys_event_queue_t id,
		int mode);

private:
	KernelObjectStorage<EventQueue>	mQueues{};
	KernelObjectStorage<EventFlag>	mFlags{};
	std::mutex						mMutex{};
};
