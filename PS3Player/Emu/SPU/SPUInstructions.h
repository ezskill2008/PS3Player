#pragma once
#include <libPs3Core/Include/BitTypes.h>

template<uint32_t First, uint32_t Last, typename T, typename Storage = uint32_t>
using PpcBits = BitField<(sizeof(Storage) * 8 - 1) - Last, Last - First + 1, T, Storage>;

union SpuInstField {
	uint32_t	raw{};

	PpcBits<0, 10, uint32_t>	op10;
	PpcBits<0, 8, uint32_t>		op8;
	PpcBits<0, 7, uint32_t>		op7;
	PpcBits<0, 6, uint32_t>		op6;
	PpcBits<0, 3, uint32_t>		op3;

	PpcBits<11, 17, uint32_t>	rb;
	PpcBits<18, 24, uint32_t>	ra;
	PpcBits<25, 31, uint32_t>	rt;
	PpcBits<25, 31, uint32_t>	rc;
	PpcBits<4, 10, uint32_t>	rtrrr;

	PpcBits<11, 17, int8_t>		i7;
	PpcBits<8, 17, int16_t>		i10;
	PpcBits<9, 24, int16_t>		i16;
	PpcBits<7, 24, int32_t>		i18;
};

enum class SpuMnemonic {
	Lqd = 0,
};
