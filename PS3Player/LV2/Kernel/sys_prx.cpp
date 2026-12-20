#include <PS3Player/LV2/Kernel/sys_prx.h>

int
sys_prx_stub_462(
	PPUThread& thread,
	addr_t block) {
	return CELL_OK;
}

int
sys_prx_register_module(
	ptr_t<char> name,
	const ptr_t<sys_prx_register_module_option_t> pOpt) {

	return CELL_EABORT;
}
