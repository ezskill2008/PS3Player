#pragma once
#include <libPs3Core/Include/LibCore.h>

typedef void (*sysutilCallback)(uint64_t status, uint64_t param, void* usrdata);

int cellSysutilRegisterCallback(
	int32_t slot,
	void* callback,
	void* userData);
