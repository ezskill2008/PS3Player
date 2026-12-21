#include <PS3Player/LV2/Kernel/sys_prx.h>
#include <PS3Player/Emu/Process.h>

int
sys_prx_stub_462(
	PPUThread& thread,
	addr_t block) {
	return CELL_OK;
}

sys_prx_id_t
sys_prx_load_module(
	PPUThread& thread,
	ptr_t<const char> path,
	sys_prx_flags_t flags, 
	ptr_t<sys_prx_load_module_option_t> pOpt) {
	GuestMem& mem{ *thread.guestMem };
	std::string str{ mem.ReadString(path.guestAddr) };

#if LV2_ENABLE_ARG_LOGGING
	printf("sys_prx_load_module(%s)\n", str.c_str());
#endif

	return 0;
}

int
sys_prx_start_module(
	PPUThread& thread, 
	sys_prx_id_t id, 
	sys_prx_flags_t flags, 
	ptr_t<sys_prx_start_t> pOpt) {
	return CELL_OK;
}

int
sys_prx_register_module(
	PPUThread& thread,
	ptr_t<char> name,
	const ptr_t<sys_prx_register_module_option_t> pOpt) {
	GuestMem& mem{ *thread.guestMem };
	std::string str{ mem.ReadString(name.guestAddr) };

#if LV2_ENABLE_ARG_LOGGING
	printf("sys_prx_register_module(%s)\n", str.c_str());
#endif

	return CELL_OK;
}

int 
sys_prx_register_library(
	PPUThread& thread,
	sys_prx_id_t id,
	ptr_t<sys_prx_library_t> library_ptr) {
	GuestMem& mem{ *thread.guestMem };

#if LV2_ENABLE_ARG_LOGGING
	printf("sys_prx_register_library(%u)\n", id);
#endif

	return CELL_OK;
}
