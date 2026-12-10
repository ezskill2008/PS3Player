#pragma once
#include <libPs3Core/Include/LibCore.h>

struct FirmwareVersion {
	uint8_t		major{};
	uint8_t		minor{};
};

LPS_API bool LpsFirmwareUpdate(
	const char* file,
	const char* keyFile,
	const char* fwDirectory);

LPS_API FirmwareVersion LpsFirmwareGetInstalledVersion(
	const char* fwDirectory);
