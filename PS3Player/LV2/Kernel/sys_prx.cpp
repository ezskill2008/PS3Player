#include <PS3Player/LV2/Kernel/sys_prx.h>
#include <PS3Player/Emu/Process.h>

#include <algorithm>

constexpr std::string_view kHleModules[]{
	"libsysutil.sprx",
	"libsysutil_np_trophy.sprx",
	"libgcm_sys.sprx",
};

int
prxStatusToCellErr
(PrxStatus status) {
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

int
sys_prx_load_module_list(
	PPUThread& thread,
	int n,
	const be<uint64_t>* path_list,
	uint64_t flags,
	sys_prx_load_module_list_option_t* pOpt,
	be<sys_prx_id_t>* idlist) {
	GuestMem& mem{ *thread.guestMem };
	
#if LV2_ENABLE_ARG_LOGGING
	printf("sys_prx_load_module_list(n:%d)\n", n);
#endif

	if (n < 0) return CELL_EINVAL;
	if (n && !(path_list && idlist)) return CELL_EFAULT;

	const uint32_t listAddr{ mem.ToGuest(path_list) };
	const uint32_t idAddr{ mem.ToGuest(idlist) };

	for (int i{ 0 }; i < n; ++i) {
		if (!mem.IsCommitted(listAddr + i * 8, 8)) return CELL_EFAULT;
		if (!mem.IsCommitted(idAddr + i * 4, 4)) return CELL_EFAULT;

		const uint32_t strAddr{ static_cast<uint32_t>(uint64_t{ path_list[i] }) };
		if (!strAddr || !mem.IsCommitted(strAddr, 1)) return CELL_EFAULT;

		const std::string path{ mem.ReadString(strAddr) };

		idlist[i] = sys_prx_load_module(thread, path.c_str(), static_cast<sys_prx_flags_t>(flags), nullptr);
	}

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

	const std::string file{ str.substr(str.find_last_of('/') + 1) };

	if (std::find(std::begin(kHleModules), std::end(kHleModules), file) != std::end(kHleModules))
		return static_cast<sys_prx_id_t>(proc.mPrx.LoadHleModule(file));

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
	ModuleInfo* module{ thread.process->mPrx.GetModule(id) };
	if (!module) return CELL_ESRCH;
	if (!pOpt) return CELL_EINVAL;

	const uint64_t cmd{ uint64_t{ pOpt->cmd } & 0xF };

	if (cmd == 1) {	// guest asks what to call
#if LV2_ENABLE_ARG_LOGGING
		printf("start_module: %s %08X-%08X\n", module->name.c_str(),
			module->elf.base, module->elf.base + module->elf.imageSize);
		fflush(nullptr);
#endif
		const bool run{ module->state != ModuleState::Started && module->start.guestAddr };

		pOpt->entry = run ? uint64_t{ module->start.guestAddr } : ~0ull;
		pOpt->entry2 = ~0ull;

		return CELL_OK;
	}

	if (cmd == 2) {	// guest reports module_start's result
		const uint64_t res{ pOpt->res };
		if (res == 0) module->state = ModuleState::Started;
		else if (res == 1) module->state = ModuleState::Stopped;	// NO_RESIDENT
		return CELL_OK;
	}

	return CELL_EINVAL;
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

int
sys_prx_get_module_list(
	PPUThread& thread,
	uint64_t flags,
	sys_prx_get_module_list_t* pInfo) {
	if (!pInfo) return CELL_EFAULT;

	pInfo->count = 0;

	return CELL_OK;
}

sys_prx_id_t
sys_prx_get_module_id_by_name(
	PPUThread& thread, 
	const char* name, 
	sys_prx_flags_t flags, 
	sys_prx_get_module_id_by_name_option_t* pOpt) {
#if LV2_ENABLE_ARG_LOGGING
	printf("sys_prx_get_module_id_by_name(name:%s, flags:%u)\n", name, flags);
#endif

	auto id{ thread.kernel.mPrx.FindModule(name) };
	if (!id.has_value()) return CELL_PRX_ERROR_UNKNOWN_MODULE;
	
	return id.value();
}
