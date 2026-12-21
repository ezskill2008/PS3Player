#pragma once
#include <PS3Player/LV2/Kernel/SysTypes.h>

typedef uint32_t sys_prx_id_t;
typedef uint32_t sys_prx_flags_t;

typedef struct sys_prx_load_module_option_t {
	uint64_t size;//MUST be sizeof(sys_prx_load_module_option_t) = 8
} sys_prx_load_module_option_t;

typedef struct sys_prx_start_t {

} sys_prx_start_t;

typedef struct sys_prx_register_module_option_t {

} sys_prx_register_module_option_t;

typedef struct sys_prx_library_t {

} sys_prx_library_t;

int sys_prx_stub_462(
	PPUThread& thread,
	addr_t block);

//pOpt can be 0 (maybe even always?)
STUB("Only prints")
sys_prx_id_t sys_prx_load_module(
	PPUThread& thread,
	ptr_t<const char> path,
	sys_prx_flags_t flags,
	ptr_t<sys_prx_load_module_option_t> pOpt);

STUB("Only prints")
int sys_prx_start_module(
	PPUThread& thread,
	sys_prx_id_t id,
	sys_prx_flags_t flags,
	ptr_t<sys_prx_start_t> pOpt);

STUB("Only prints")
int sys_prx_register_module(
	PPUThread& thread,
	ptr_t<char> name, 
	const ptr_t<sys_prx_register_module_option_t> pOpt);

STUB("Only prints")
int sys_prx_register_library(
	PPUThread& thread,
	sys_prx_id_t id,
	ptr_t<sys_prx_library_t> library_ptr);
