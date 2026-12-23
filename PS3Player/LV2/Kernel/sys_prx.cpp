#include <PS3Player/LV2/Kernel/sys_prx.h>
#include <PS3Player/Emu/Process.h>

int
prxStatusToCellErr(PrxStatus status) {
	switch (status) {
	case PrxStatus::Success:			return CELL_OK;
	case PrxStatus::InvalidModule:		return CELL_ESRCH;
	case PrxStatus::ModuleInUse:		return CELL_EBUSY;
	case PrxStatus::AlreadyStarted:
	case PrxStatus::AlreadyStopped:		return CELL_OK;	// nothing left to do
	default:							return CELL_EINVAL;
	}
}

int
sys_prx_stub_462(
	PPUThread& thread,
	uint8_t* block) {
	return CELL_OK;
}

sys_prx_id_t
sys_prx_load_module(
	PPUThread& thread,
	const char* path,
	sys_prx_flags_t flags,
	sys_prx_load_module_option_t* pOpt) {
	Process& proc{ *thread.process };
	const std::string str{ path };

#if LV2_ENABLE_ARG_LOGGING
	printf("sys_prx_load_module(%s)\n", str.c_str());
#endif

	if (str.empty()) return CELL_EINVAL;

	LoadResult lr{ proc.LoadModule(str.c_str()) };
	if (!lr) return 0;

	// The new module may have imports nobody provides.
	if (proc.mPrx.BindMissingImports() != PrxStatus::Success) return CELL_ENOMEM;

	return static_cast<sys_prx_id_t>(lr.id);
}

int
sys_prx_start_module(
	PPUThread& thread,
	sys_prx_id_t id,
	sys_prx_flags_t flags,
	sys_prx_start_t* pOpt) {
	return prxStatusToCellErr(thread.process->mPrx.StartModule(thread, id));
}

int
sys_prx_stop_module(
	PPUThread& thread,
	sys_prx_id_t id,
	sys_prx_flags_t flags,
	sys_prx_start_t* pOpt) {
	return prxStatusToCellErr(thread.process->mPrx.StopModule(thread, id));
}

int
sys_prx_unload_module(
	PPUThread& thread,
	sys_prx_id_t id,
	sys_prx_flags_t flags,
	sys_prx_start_t* pOpt) {
	return prxStatusToCellErr(thread.process->mPrx.UnloadModule(id));
}

int
sys_prx_register_module(
	PPUThread& thread,
	char* name,
	const sys_prx_register_module_option_t* pOpt) {

#if LV2_ENABLE_ARG_LOGGING
	printf("sys_prx_register_module(%s)\n", name);
#endif

	return CELL_OK;
}

int 
sys_prx_register_library(
	PPUThread& thread,
	sys_prx_id_t id,
	sys_prx_library_t* library_ptr) {

#if LV2_ENABLE_ARG_LOGGING
	printf("sys_prx_register_library(%u)\n", id);
#endif

	return CELL_OK;
}
