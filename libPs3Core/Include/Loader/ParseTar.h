#pragma once
#include <libPs3Core/Include/CoreTypes.h>

typedef struct TarFile_T* TarFile;

LPS_API bool LpsTarLoadFromMemory(
	uint8_t* const memory,
	uint64_t maxSize,
	TarFile& tar);

LPS_API void LpsTarRelease(
	TarFile& tar);
