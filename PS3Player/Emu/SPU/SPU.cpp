#include <PS3Player/Emu/SPU/SPU.h>

namespace spu {
enum class AddrForm {
	D,	// RA + (I10 << 4):   lqd, stqd
	X,	// RA + RB:           lqx, stqx
	A,	// I16 << 2:          lqa, stqa
	R	// PC + (I16 << 2):   lqr, stqr
};

constexpr uint32_t kQuadMask{ SpuLocalStorage::kLocalStorageMask & ~0xFu };

Vr& rt(SPUThread& s) { return s.gpr[s.inst.rt.Get()]; }
Vr& ra(SPUThread& s) { return s.gpr[s.inst.ra.Get()]; }
Vr& rb(SPUThread& s) { return s.gpr[s.inst.rb.Get()]; }

constexpr auto kAdd{ [](auto a, auto b) { return a + b; } };
constexpr auto kSubFrom{ [](auto a, auto b) { return b - a; } };	// sf is rb - ra
constexpr auto kAnd{ [](auto a, auto b) { return a & b; } };
constexpr auto kEq{ [] <typename T>(T a, T b) { return a == b ? static_cast<T>(~T{ 0 }) : T{ 0 }; } };

template<typename T, auto Op>
void
rr(SPUThread& s) {
	vec::binary<T>(rt(s), ra(s), rb(s), Op);
}

template<typename T, auto Op>
void
ri10(SPUThread& s) {
	const T imm{ static_cast<T>(s.inst.i10.Get()) };	// sign-extends
	vec::unary<T>(rt(s), ra(s), [imm](T a) { return Op(a, imm); });
}

void
il(SPUThread& s) {
	const uint32_t imm{ static_cast<uint32_t>(s.inst.i16.Get()) };
	vec::unary<uint32_t>(rt(s), rt(s), [imm](uint32_t) { return imm; });
}

void
selb(SPUThread& s) {		// RRR: the destination is rtrrr, the third source is rc
	vec::ternary<uint64_t>(s.gpr[s.inst.rtrrr.Get()], ra(s), rb(s), s.gpr[s.inst.rc.Get()],
		[](uint64_t a, uint64_t b, uint64_t c) { return (a & ~c) | (b & c); });
}

template<AddrForm Form>
uint32_t
effectiveAddress(const SPUThread& s) {
	uint32_t ea{ 0 };

	// Addresses come from word element 0 of a register.
	if constexpr (Form == AddrForm::D) {
		const int32_t disp{ static_cast<int32_t>(s.inst.i10.Get()) * 16 };
		ea = vec::get<uint32_t>(s.gpr[s.inst.ra.Get()], 0) + static_cast<uint32_t>(disp);
	}
	else if constexpr (Form == AddrForm::X) {
		ea = vec::get<uint32_t>(s.gpr[s.inst.ra.Get()], 0)
			+ vec::get<uint32_t>(s.gpr[s.inst.rb.Get()], 0);
	}
	else {
		const int32_t disp{ static_cast<int32_t>(s.inst.i16.Get()) * 4 };
		ea = static_cast<uint32_t>(disp);
		if constexpr (Form == AddrForm::R) ea += s.pc;
	}

	return ea & kQuadMask;
}

template<AddrForm Form>
void
loadq(SPUThread& s) {
	s.gpr[s.inst.rt.Get()] = s.memory.Read128(effectiveAddress<Form>(s));
}

template<AddrForm Form>
void
storeq(SPUThread& s) {
	s.memory.Write128(effectiveAddress<Form>(s), s.gpr[s.inst.rt.Get()]);
}
}

typedef void(*instructionOp)(SPUThread& spu);

using InstTable = std::array<instructionOp, static_cast<size_t>(SpuMnemonic::Count)>;

constexpr InstTable
makeInstTable() {
	InstTable t{};
	const auto set{ [&t](SpuMnemonic m, instructionOp op) { t[static_cast<size_t>(m)] = op; } };
	using enum SpuMnemonic;

	set(Lqd, spu::loadq<spu::AddrForm::D>);		// RI10, 0x34
	set(Lqx, spu::loadq<spu::AddrForm::X>);		// RR,   0x1C4
	set(Lqa, spu::loadq<spu::AddrForm::A>);		// RI16, 0x061
	set(Lqr, spu::loadq<spu::AddrForm::R>);		// RI16, 0x067
	set(Stqd, spu::storeq<spu::AddrForm::D>);	// RI10, 0x24
	set(Stqx, spu::storeq<spu::AddrForm::X>);	// RR,   0x144
	set(Stqa, spu::storeq<spu::AddrForm::A>);	// RI16, 0x041
	set(Stqr, spu::storeq<spu::AddrForm::R>);	// RI16, 0x047
	set(A, spu::rr<uint32_t, spu::kAdd>);
	set(Absdb, nullptr);
	set(Addx, nullptr);
	set(Ah, nullptr);
	set(Ahi, nullptr);
	set(Ai, nullptr);
	set(And, nullptr);
	set(Andbi, nullptr);
	set(Andc, nullptr);
	set(Andhi, nullptr);
	set(Andi, nullptr);
	set(Avgb, nullptr);
	set(Bg, nullptr);
	set(Bgx, nullptr);
	set(Bi, nullptr);
	set(Bihnz, nullptr);
	set(Bihz, nullptr);
	set(Binz, nullptr);
	set(Bisl, nullptr);
	set(Bisled, nullptr);
	set(Biz, nullptr);
	set(Br, nullptr);
	set(Bra, nullptr);
	set(Brasl, nullptr);
	set(Brhnz, nullptr);
	set(Brhz, nullptr);
	set(Brnz, nullptr);
	set(Brsl, nullptr);
	set(Brz, nullptr);
	set(Cbd, nullptr);
	set(Cbx, nullptr);
	set(Cdd, nullptr);
	set(Cdx, nullptr);
	set(Ceq, nullptr);
	set(Ceqb, nullptr);
	set(Ceqbi, nullptr);
	set(Ceqh, nullptr);
	set(Ceqhi, nullptr);
	set(Ceqi, nullptr);
	set(Cflts, nullptr);
	set(Cfltu, nullptr);
	set(Cg, nullptr);
	set(Cgt, nullptr);
	set(Cgtb, nullptr);
	set(Cgtbi, nullptr);
	set(Cgth, nullptr);
	set(Cgthi, nullptr);
	set(Cgti, nullptr);
	set(Cgx, nullptr);
	set(Chd, nullptr);
	set(Chx, nullptr);
	set(Clgt, nullptr);
	set(Clgtb, nullptr);
	set(Clgtbi, nullptr);
	set(Clgth, nullptr);
	set(Clgthi, nullptr);
	set(Clgti, nullptr);
	set(Clz, nullptr);
	set(Cntb, nullptr);
	set(Csflt, nullptr);
	set(Cuflt, nullptr);
	set(Cwd, nullptr);
	set(Cwx, nullptr);
	set(Dfa, nullptr);
	set(Dfceq, nullptr);
	set(Dfcgt, nullptr);
	set(Dfcmeq, nullptr);
	set(Dfcmgt, nullptr);
	set(Dfm, nullptr);
	set(Dfma, nullptr);
	set(Dfms, nullptr);
	set(Dfnma, nullptr);
	set(Dfnms, nullptr);
	set(Dfs, nullptr);
	set(Dftsv, nullptr);
	set(Dsync, nullptr);
	set(Eqv, nullptr);
	set(Fa, nullptr);
	set(Fceq, nullptr);
	set(Fcgt, nullptr);
	set(Fcmeq, nullptr);
	set(Fcmgt, nullptr);
	set(Fesd, nullptr);
	set(Fi, nullptr);
	set(Fm, nullptr);
	set(Fma, nullptr);
	set(Fms, nullptr);
	set(Fnms, nullptr);
	set(Frds, nullptr);
	set(Frest, nullptr);
	set(Frsqest, nullptr);
	set(Fs, nullptr);
	set(Fscrrd, nullptr);
	set(Fscrwr, nullptr);
	set(Fsm, nullptr);
	set(Fsmb, nullptr);
	set(Fsmbi, nullptr);
	set(Fsmh, nullptr);
	set(Gb, nullptr);
	set(Gbb, nullptr);
	set(Gbh, nullptr);
	set(Hbr, nullptr);
	set(Hbra, nullptr);
	set(Hbrr, nullptr);
	set(Heq, nullptr);
	set(Heqi, nullptr);
	set(Hgt, nullptr);
	set(Hgti, nullptr);
	set(Hlgt, nullptr);
	set(Hlgti, nullptr);
	set(Il, spu::il);
	set(Ila, nullptr);
	set(Ilh, nullptr);
	set(Ilhu, nullptr);
	set(Iohl, nullptr);
	set(Iret, nullptr);
	set(Lnop, nullptr);
	set(Mfspr, nullptr);
	set(Mpy, nullptr);
	set(Mpya, nullptr);
	set(Mpyh, nullptr);
	set(Mpyhh, nullptr);
	set(Mpyhha, nullptr);
	set(Mpyhhau, nullptr);
	set(Mpyhhu, nullptr);
	set(Mpyi, nullptr);
	set(Mpys, nullptr);
	set(Mpyu, nullptr);
	set(Mpyui, nullptr);
	set(Mtspr, nullptr);
	set(Nand, nullptr);
	set(Nop, nullptr);
	set(Nor, nullptr);
	set(Or, nullptr);
	set(Orbi, nullptr);
	set(Orc, nullptr);
	set(Orhi, nullptr);
	set(Ori, nullptr);
	set(Orx, nullptr);
	set(Rchcnt, nullptr);
	set(Rdch, nullptr);
	set(Rot, nullptr);
	set(Roth, nullptr);
	set(Rothi, nullptr);
	set(Rothm, nullptr);
	set(Rothmi, nullptr);
	set(Roti, nullptr);
	set(Rotm, nullptr);
	set(Rotma, nullptr);
	set(Rotmah, nullptr);
	set(Rotmahi, nullptr);
	set(Rotmai, nullptr);
	set(Rotmi, nullptr);
	set(Rotqbi, nullptr);
	set(Rotqbii, nullptr);
	set(Rotqby, nullptr);
	set(Rotqbybi, nullptr);
	set(Rotqbyi, nullptr);
	set(Rotqmbi, nullptr);
	set(Rotqmbii, nullptr);
	set(Rotqmby, nullptr);
	set(Rotqmbybi, nullptr);
	set(Rotqmbyi, nullptr);
	set(Selb, spu::selb);
	set(Sf, nullptr);
	set(Sfh, nullptr);
	set(Sfhi, nullptr);
	set(Sfi, nullptr);
	set(Sfx, nullptr);
	set(Shl, nullptr);
	set(Shlh, nullptr);
	set(Shlhi, nullptr);
	set(Shli, nullptr);
	set(Shlqbi, nullptr);
	set(Shlqbii, nullptr);
	set(Shlqby, nullptr);
	set(Shlqbybi, nullptr);
	set(Shlqbyi, nullptr);
	set(Shufb, nullptr);
	set(Stop, nullptr);
	set(Stopd, nullptr);
	set(Sumb, nullptr);
	set(Sync, nullptr);
	set(Wrch, nullptr);
	set(Xor, nullptr);
	set(Xorbi, nullptr);
	set(Xorhi, nullptr);
	set(Xori, nullptr);
	set(Xsbh, nullptr);
	set(Xshw, nullptr);
	set(Xswd, nullptr);

	return t;
}

constexpr static InstTable insts{ makeInstTable() };
