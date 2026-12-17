#pragma once
#include <libPs3Core/Include/CoreTypes.h>

struct TlsTemplate {
	addr_t		guestAddr;
	uint32_t	fileSize;
	uint32_t	memorySize;
	uint32_t	alignment;
};
