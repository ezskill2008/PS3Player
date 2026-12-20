#pragma once
#include <PS3Player/LV2/Kernel/SysTypes.h>

typedef struct sys_prx_register_module_option_t {

} sys_prx_register_module_option_t;

int sys_prx_stub_462(
	PPUThread& thread,
	addr_t block);

int sys_prx_register_module(
	ptr_t<char> name, 
	const ptr_t<sys_prx_register_module_option_t> pOpt);
