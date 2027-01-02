#pragma once
#include <PS3Player/LV2/Kernel/SysTypes.h>

typedef uint32_t sys_prx_id_t;
typedef uint32_t sys_prx_flags_t;

typedef struct sys_prx_load_module_list_option_t {

} sys_prx_load_module_list_option_t;

typedef struct sys_prx_load_module_option_t {
	be<uint64_t>	size;//MUST be sizeof(sys_prx_load_module_option_t) = 8
} sys_prx_load_module_option_t;

typedef struct sys_prx_start_t {
	be<uint64_t>	size;
	be<uint64_t>	cmd;
	be<uint64_t>	entry;
	be<uint64_t>	res;
	be<uint64_t>	entry2;
} sys_prx_start_t;

typedef struct sys_prx_register_module_option_t {
} sys_prx_register_module_option_t;

typedef struct sys_prx_library_t {
} sys_prx_library_t;

typedef struct sys_prx_get_module_list_t {
	be<uint64_t> size;
	be<uint32_t> pad;
	be<uint32_t> max;
	be<uint32_t> count;
	be<uint32_t> idlist;
	be<uint32_t> levellist;
} sys_prx_get_module_list_t;

typedef struct sys_prx_get_module_id_by_name_option_t {

} sys_prx_get_module_id_by_name_option_t;

int sys_prx_stub_462(
	PPUThread& thread,
	uint8_t* block);

int sys_prx_load_module_list(
	PPUThread& thread,
	int n,
	const be<uint64_t>* path_list,
	uint64_t flags,
	sys_prx_load_module_list_option_t* pOpt,
	be<sys_prx_id_t>* idlist);

//pOpt can be 0 (maybe even always?)
STUB("Only prints")
sys_prx_id_t sys_prx_load_module(
	PPUThread& thread,
	const char* path,
	sys_prx_flags_t flags,
	sys_prx_load_module_option_t* pOpt);

STUB("Only prints")
int sys_prx_start_module(
	PPUThread& thread,
	sys_prx_id_t id,
	sys_prx_flags_t flags,
	sys_prx_start_t* pOpt);

STUB("Only prints, can stay no-op because prxmanager handles registration automatically!")
int sys_prx_register_module(
	PPUThread& thread,
	char* name, 
	const sys_prx_register_module_option_t* pOpt);

STUB("Only prints, can stay no-op because prxmanager handles registration automatically!")
int sys_prx_register_library(
	PPUThread& thread,
	sys_prx_id_t id,
	sys_prx_library_t* library_ptr);

int sys_prx_get_module_list(
	PPUThread& thread,
	uint64_t flags,
	sys_prx_get_module_list_t* pInfo);

sys_prx_id_t sys_prx_get_module_id_by_name(
	PPUThread& thread,
	const char* name,
	sys_prx_flags_t flags,
	sys_prx_get_module_id_by_name_option_t* pOpt);
