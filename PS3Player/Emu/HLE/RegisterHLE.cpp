#include <PS3Player/Emu/HLE/RegisterHLE.h>

#include <PS3Player/Prx/libsysutil/Include/SysUtil.h>

int
cellSysutilCheckCallback(PPUThread& ppu) {
	printf("TEST HIT!\n");

	return CELL_OK;
}

const HLELibrary sysutil{ "cellSysutil", 0, 0, {
	{ 0x189A74DA, functionBinding<cellSysutilCheckCallback> },
	{ 0x9D98AFA0, functionBinding<cellSysutilRegisterCallback> },
} };

bool
RegisterHLELibs(
	PRXManager& manager) {

	if (manager.RegisterHLELibrary(sysutil) != PrxStatus::Success) return false;

	return true;
}
