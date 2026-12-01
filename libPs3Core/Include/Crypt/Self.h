#pragma once
#include <libPs3Core/Include/LibCore.h>
#include <libPs3Core/Include/Crypt/KeyLoader.h>

/*
DecryptSELF.h
A minimalist implementation to convert decrypted
.SELF into usable .ELF using a self key.
*/

/* Decrypts a SELF (memory in, memory out) into a plain ELF.
   If elfOutCapacity is too small, returns false and sets elfSize to the
   required size. On other failures elfSize is 0. selfIn and elfOut must not overlap. */
LPS_API bool LpsSelfToElf(
	KeyStorage keys,
	const void* selfIn,
	size_t selfSize,
	void* elfOut,
	size_t elfOutCapacity,
	size_t& elfSize);