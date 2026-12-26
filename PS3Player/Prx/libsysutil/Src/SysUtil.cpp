#include <PS3Player/Prx/libsysutil/Include/SysUtil.h>

int
cellSysutilRegisterCallback(
	int32_t slot,
	void* callback,
	void* userData) {
	printf("cellSysutilRegisterCallback(slot: %i, callback:%08X, userData:%08X)",
		slot, callback, userData);

	return CELL_OK;
}
