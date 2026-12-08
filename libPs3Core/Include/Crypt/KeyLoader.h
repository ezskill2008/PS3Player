#pragma once
#include <libPs3Core/Include/CoreTypes.h>
#include <libPs3Core/Include/Crypt/AesCtr.h>

typedef struct KeyStorage_T* KeyStorage;

enum class KeyCategory { 
	Self, 
	Pkg, 
	Rvk, 
	Spp, 
	Other 
};

LPS_API bool LpsLoadKeyStorage(
	const char* path,
	KeyStorage& storage);

LPS_API void LpsUnloadKeyStorage(
	KeyStorage& storage);

LPS_API bool LpsGetKeyFromStorage(
	KeyStorage storage,
	KeyCategory catergory,
	uint32_t type,
	uint16_t revision,
	KeyValue& key);
