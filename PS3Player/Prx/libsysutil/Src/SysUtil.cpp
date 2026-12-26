#include <PS3Player/Prx/libsysutil/Include/SysUtil.h>

int
cellSysutilRegisterCallback(
	PPUThread& thread,
	int32_t slot,
	void* callback,
	void* userData) {
	printf("cellSysutilRegisterCallback(slot: %i, callback:%08X, userData:%08X)\n",
		slot, thread.guestMem->ToGuest(callback), thread.guestMem->ToGuest(userData));

	return CELL_OK;
}
