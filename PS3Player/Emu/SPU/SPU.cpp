#include <PS3Player/Emu/SPU/SPU.h>

enum class AddrForm { D, X, A };

	

template<AddrForm Form, bool InstRela = false>
uint32_t
effaddr(SPUThread& spu) {
	if constexpr (Form == AddrForm::D) {
		return static_cast<uint32_t>(static_cast<int32_t>(spu.inst.i10)) & SpuLocalStorage::kLocalStorageMask & 0xFFFFFFF0;
	}
	else if constexpr (Form == AddrForm::X) {
		//TODO
	}

	return 0;
}

template<AddrForm Form, bool InstRela = false>
void
loadq(SPUThread& spu) {
	const uint32_t ea{ effaddr<Form, InstRela>(spu) };
	spu.gpr[spu.inst.rt] = spu.memory.Read128(ea);
}

template<AddrForm Form, bool InstRela = false>
void
storeq(SPUThread& spu) {
	const uint32_t ea{ effaddr<Form, InstRela>(spu) };
	spu.memory.Write128(ea, spu.gpr[spu.inst.rt]);
}

