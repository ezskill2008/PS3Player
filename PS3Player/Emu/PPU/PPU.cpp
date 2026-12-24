#include <PS3Player/Emu/PPU/PPU.h>
#include <PS3Player/Emu/PPU/PPUFetch.h>
#include <PS3Player/Emu/PPU/PPUVmx.h>
#include <PS3Player/LV2/Kernel/Syscall.h>
#include <PS3Player/Emu/Process.h>
#include <PS3Player/DissAsm/DissAsm.h>

#include <tuple>
#include <utility>
#include <cstddef>
#include <intrin.h>

namespace detail {
template <typename Arr, std::size_t... I>
constexpr auto ops_val_impl(const Arr& a, std::index_sequence<I...>) {
	return std::tuple{ a[I]... };
}
template <std::size_t N, typename Arr>
constexpr auto ops_val(const Arr& a) {
	return ops_val_impl(a, std::make_index_sequence<N>{});
}
}

#define OPS_EXPAND(x) x
#define OPS_NARGS_(_1,_2,_3,_4,_5,_6,_7,_8,N,...) N
#define OPS_NARGS(...) OPS_EXPAND(OPS_NARGS_(__VA_ARGS__,8,7,6,5,4,3,2,1,0))

#define DEFINE_OPS(...) \
    [[maybe_unused]] const auto [__VA_ARGS__] = \
        detail::ops_val<OPS_NARGS(__VA_ARGS__)>(ppu.operands)

#define XER_SO static_cast<uint64_t>(1ull << 31)
#define XER_OV static_cast<uint64_t>(1 << 30)
#define XER_CA static_cast<uint64_t>(1 << 29)
#define CR_LT static_cast<uint8_t>(0b1000)
#define CR_GT static_cast<uint8_t>(0b0100)
#define CR_EQ static_cast<uint8_t>(0b0010)
#define CR_SO static_cast<uint8_t>(0b0001)

typedef void(*instructionOp)(PPUThread& ppu);

namespace rot {
inline uint64_t
rotl32dup(uint64_t x, uint64_t n) {
	const uint64_t w{ x & 0xFFFFFFFFull };
	return std::rotl((w << 32) | w, static_cast<int>(n & 31));
}

inline uint64_t
mask64(uint64_t mb, uint64_t me) {
	const uint64_t begin{ ~0ull >> mb };
	const uint64_t end{ ~0ull << (63 - me) };
	return (mb <= me) ? (begin & end) : (begin | end);
}
}
namespace cr {
inline void
setCRField(PPUThread& ppu, uint32_t field, uint8_t bits) {
	const uint32_t shift{ (7 - field) * 4 };
	ppu.reg.cr = (ppu.reg.cr & ~(0xFu << shift))
		| (static_cast<uint32_t>(bits & 0xF) << shift);
}

inline uint8_t
getCRField(const PPUThread& ppu, uint32_t field) {
	const uint32_t shift{ (7 - field) * 4 };
	return static_cast<uint8_t>((ppu.reg.cr >> shift) & 0xF);
}

inline bool
getCRBit(const PPUThread& ppu, uint32_t bit) {
	return ((ppu.reg.cr >> (31 - bit)) & 1u) != 0;
}

inline void
setCRBit(PPUThread& ppu, uint32_t bit, bool value) {
	const uint32_t shift{ 31 - bit };
	const uint32_t mask{ 1u << shift };

	ppu.reg.cr = (ppu.reg.cr & ~mask)
		| (static_cast<uint32_t>(value) << shift);
}

inline void
setCRFixedPoint(PPUThread& ppu, int64_t value, bool SO) {
	uint8_t bits{ value < 0 ? CR_LT : value > 0 ? CR_GT : CR_EQ };
	if (SO) bits |= CR_SO;
	setCRField(ppu, 0, bits);
}

inline void
setCRFixedPoint(PPUThread& ppu, uint32_t field, int64_t value, bool SO) {
	uint8_t bits{ value < 0 ? CR_LT : value > 0 ? CR_GT : CR_EQ };
	if (SO) bits |= CR_SO;
	setCRField(ppu, field, bits);
}

inline void
setCRUnsigned(PPUThread& ppu, uint32_t field, uint64_t a, uint64_t b, bool SO) {
	uint8_t bits{ a < b ? CR_LT : a > b ? CR_GT : CR_EQ };
	if (SO) bits |= CR_SO;
	setCRField(ppu, field, bits);
}

inline void
updateRc(PPUThread& ppu, uint64_t r) {
	if (ppu.inst.rc) {
		cr::setCRFixedPoint(ppu, static_cast<int64_t>(r), (ppu.reg.xer & XER_SO) != 0);
	}
}
}
namespace trap {
inline bool
check32(uint8_t to, uint32_t a, uint32_t b) {
	const int32_t sa{ std::bit_cast<int32_t>(a) };
	const int32_t sb{ std::bit_cast<int32_t>(b) };

	return
		((to & 0x10) && sa < sb) ||
		((to & 0x08) && sa > sb) ||
		((to & 0x04) && a == b) ||
		((to & 0x02) && a < b) ||
		((to & 0x01) && a > b);
}

inline bool
check64(uint8_t to, uint64_t a, uint64_t b) {
	const int64_t sa{ std::bit_cast<int64_t>(a) };
	const int64_t sb{ std::bit_cast<int64_t>(b) };

	return
		((to & 0x10) && sa < sb) ||
		((to & 0x08) && sa > sb) ||
		((to & 0x04) && a == b) ||
		((to & 0x02) && a < b) ||
		((to & 0x01) && a > b);
}

// Connect this to PPU's synchronous Program exception handling.
void
raiseProgramTrap(PPUThread& ppu) {
	printf("Trap hit at CIA 0x%08X\n", ppu.cia);
	ppu.exitReq = 1;
}
}

namespace xer {
inline void
setCA(PPUThread& ppu, bool ca) {
	if (ca) {
		ppu.reg.xer |= XER_CA;
	}
	else {
		ppu.reg.xer &= ~XER_CA;
	}
}

inline void
setOV(PPUThread& ppu, bool ov) {
	if (ov) {
		ppu.reg.xer |= (XER_OV | XER_SO);   // set OV, and SO is sticky
	}
	else {
		ppu.reg.xer &= ~XER_OV;             // clear OV only; SO is never cleared here
	}
}

inline uint8_t
getCA(const PPUThread& ppu) {
	return (ppu.reg.xer & XER_CA) != 0 ? 1 : 0;
}
}
namespace arith {
inline void
finishXo(PPUThread& ppu, int64_t crValue, bool ov) {
	if (ppu.inst.oe) {
		xer::setOV(ppu, ov);
	}
	if (ppu.inst.rc) {
		cr::setCRFixedPoint(ppu, crValue, (ppu.reg.xer & XER_SO) != 0);
	}
}

inline void
addExtended(PPUThread& ppu, uint64_t rd, uint64_t x, uint64_t y, uint8_t cin) {
	uint64_t r{ 0 };
	const uint8_t cout{ _addcarry_u64(cin, x, y, &r) };

	ppu.reg.gpr[rd] = r;
	xer::setCA(ppu, cout != 0);
	finishXo(ppu, static_cast<int64_t>(r), (((x ^ r) & (y ^ r)) >> 63) != 0);
}
}

namespace atomic {
#pragma region load and reserve / store conditional
// EA = (RA|0) + RB. Misaligned reservation accesses raise an alignment interrupt on
// hardware, so stop the emulator here.
inline bool
calcEa(PPUThread& ppu, uint64_t ra, uint64_t rb, uint32_t size, uint32_t& ea) {
	const uint64_t b{ ra == 0 ? 0 : ppu.reg.gpr[ra] };
	ea = static_cast<uint32_t>(b + ppu.reg.gpr[rb]);

	if (ea & (size - 1)) {
		printf("Misaligned reservation access at 0x%08X (CIA 0x%08X)\n", ea, ppu.cia);
		ppu.exitReq = 1;
		return false;
	}

	return true;
}

// CR0 = 0b00 || success || XER[SO]
inline void
setCR0(PPUThread& ppu, bool success) {
	uint8_t bits{ 0 };
	if (success) bits |= CR_EQ;
	if (ppu.reg.xer & XER_SO) bits |= CR_SO;

	cr::setCRField(ppu, 0, bits);
}

void
lwarx(PPUThread& ppu) {
	DEFINE_OPS(rd, ra, rb);
	uint32_t ea{ 0 };
	if (!calcEa(ppu, ra, rb, 4, ea)) return;

	const uint32_t v{ ppu.guestMem->Read32(ea) };

	ppu.resAddr = ea;
	ppu.resValue = v;
	ppu.resValid = true;
	ppu.reg.gpr[rd] = v;
}

void
ldarx(PPUThread& ppu) {
	DEFINE_OPS(rd, ra, rb);
	uint32_t ea{ 0 };
	if (!calcEa(ppu, ra, rb, 8, ea)) return;

	const uint64_t v{ ppu.guestMem->Read64(ea) };

	ppu.resAddr = ea;
	ppu.resValue = v;
	ppu.resValid = true;
	ppu.reg.gpr[rd] = v;
}

void
stwcx(PPUThread& ppu) {
	DEFINE_OPS(rs, ra, rb);
	uint32_t ea{ 0 };
	if (!calcEa(ppu, ra, rb, 4, ea)) return;

	bool success{ false };

	if (ppu.resValid && ppu.resAddr == ea) {
		// Guest memory is stored big endian, so swap the values to host layout and
		// let the host do an atomic compare-exchange against the value lwarx saw.
		volatile long* p{ reinterpret_cast<volatile long*>(ppu.guestMem->Base() + ea)};
		const long expected{ static_cast<long>(_byteswap_ulong(static_cast<uint32_t>(ppu.resValue))) };
		const long desired{ static_cast<long>(_byteswap_ulong(static_cast<uint32_t>(ppu.reg.gpr[rs]))) };

		success = _InterlockedCompareExchange(p, desired, expected) == expected;
	}

	ppu.resValid = false;	// the reservation is always lost, hit or miss
	setCR0(ppu, success);
}

void
stdcx(PPUThread& ppu) {
	DEFINE_OPS(rs, ra, rb);
	uint32_t ea{ 0 };
	if (!calcEa(ppu, ra, rb, 8, ea)) return;

	bool success{ false };

	if (ppu.resValid && ppu.resAddr == ea) {
		volatile int64_t* p{ reinterpret_cast<volatile int64_t*>(ppu.guestMem->Base() + ea)};
		const int64_t expected{ static_cast<int64_t>(_byteswap_uint64(ppu.resValue)) };
		const int64_t desired{ static_cast<int64_t>(_byteswap_uint64(ppu.reg.gpr[rs])) };

		success = _InterlockedCompareExchange64(p, desired, expected) == expected;
	}

	ppu.resValid = false;
	setCR0(ppu, success);
}
#pragma endregion
}

namespace branch {
#pragma region branch
void
b(PPUThread& ppu) {
	if (ppu.inst.lk) {
		ppu.reg.lr = ppu.cia + 4;
	}

	ppu.reg.pc = ppu.inst.BranchTargetLI(ppu.cia);
}

void
bc(PPUThread& ppu) {
	DEFINE_OPS(bo, bi);

	const bool noCtr{ (bo & 0x04) != 0 };    // BO_2: don't decrement CTR
	const bool ctrZero{ (bo & 0x02) != 0 };  // BO_3: branch if CTR == 0 (else if != 0)
	const bool noCond{ (bo & 0x10) != 0 };   // BO_0: ignore the CR bit
	const bool condVal{ (bo & 0x08) != 0 };  // BO_1: required value of CR[BI]

	if (!noCtr) {
		ppu.reg.ctr -= 1;
	}

	const bool crBit{ ((ppu.reg.cr >> (31 - bi)) & 1) != 0 };
	const bool ctrOk{ noCtr || ((ppu.reg.ctr != 0) != ctrZero) };
	const bool condOk{ noCond || (crBit == condVal) };

	if (ppu.inst.lk) {
		ppu.reg.lr = ppu.cia + 4;
	}

	if (ctrOk && condOk) {
		ppu.reg.pc = ppu.inst.BranchTargetBD(ppu.cia);
	}
}

void
bclr(PPUThread& ppu) {
	DEFINE_OPS(bo, bi);

	const bool noCtr{ (bo & 0x04) != 0 };
	const bool ctrZero{ (bo & 0x02) != 0 };
	const bool noCond{ (bo & 0x10) != 0 };
	const bool condVal{ (bo & 0x08) != 0 };
	const uint32_t target{ static_cast<uint32_t>(ppu.reg.lr) & ~3u };

	if (!noCtr) {
		ppu.reg.ctr -= 1;
	}

	const bool crBit{ ((ppu.reg.cr >> (31 - bi)) & 1) != 0 };
	const bool ctrOk{ noCtr || ((ppu.reg.ctr != 0) != ctrZero) };
	const bool condOk{ noCond || (crBit == condVal) };

	if (ppu.inst.lk) {
		ppu.reg.lr = ppu.cia + 4;
	}

	if (ctrOk && condOk) {
		ppu.reg.pc = target;
	}
}

void
bcctr(PPUThread& ppu) {
	DEFINE_OPS(bo, bi);

	const bool noCond{ (bo & 0x10) != 0 };   // BO_0: ignore the CR bit
	const bool condVal{ (bo & 0x08) != 0 };  // BO_1: required value of CR[BI]
	const bool crBit{ ((ppu.reg.cr >> (31 - bi)) & 1) != 0 };
	const bool condOk{ noCond || (crBit == condVal) };
	const uint32_t target{ static_cast<uint32_t>(ppu.reg.ctr & ~static_cast<uint64_t>(3)) };

	if (ppu.inst.lk) {
		ppu.reg.lr = ppu.cia + 4;
	}

	if (condOk) {
		ppu.reg.pc = target;
	}
}

void
sc(PPUThread& ppu) {
	DEFINE_OPS(lev);

	if (!Syscall(ppu)) {
		printf("Unimplemented syscall: %llu\n",
			static_cast<unsigned long long>(ppu.reg.gpr[11]));
		ppu.exitReq = 1;
	}

	//PrintInstruction(ppu);
}

#pragma endregion
#pragma region condition register logical instructions

void
crand(PPUThread& ppu) {
	DEFINE_OPS(bt, ba, bb);

	const bool a{ cr::getCRBit(ppu, static_cast<uint32_t>(ba)) };
	const bool b{ cr::getCRBit(ppu, static_cast<uint32_t>(bb)) };

	cr::setCRBit(ppu, static_cast<uint32_t>(bt), a && b);
}

void
crandc(PPUThread& ppu) {
	DEFINE_OPS(bt, ba, bb);

	const bool a{ cr::getCRBit(ppu, static_cast<uint32_t>(ba)) };
	const bool b{ cr::getCRBit(ppu, static_cast<uint32_t>(bb)) };

	cr::setCRBit(ppu, static_cast<uint32_t>(bt), a && !b);
}

void
creqv(PPUThread& ppu) {
	DEFINE_OPS(bt, ba, bb);

	const bool a{ cr::getCRBit(ppu, static_cast<uint32_t>(ba)) };
	const bool b{ cr::getCRBit(ppu, static_cast<uint32_t>(bb)) };

	cr::setCRBit(ppu, static_cast<uint32_t>(bt), !(a ^ b));
}

void
crnand(PPUThread& ppu) {
	DEFINE_OPS(bt, ba, bb);

	const bool a{ cr::getCRBit(ppu, static_cast<uint32_t>(ba)) };
	const bool b{ cr::getCRBit(ppu, static_cast<uint32_t>(bb)) };

	cr::setCRBit(ppu, static_cast<uint32_t>(bt), !(a && b));
}

void
crnor(PPUThread& ppu) {
	DEFINE_OPS(bt, ba, bb);

	const bool a{ cr::getCRBit(ppu, static_cast<uint32_t>(ba)) };
	const bool b{ cr::getCRBit(ppu, static_cast<uint32_t>(bb)) };

	cr::setCRBit(ppu, static_cast<uint32_t>(bt), !(a || b));
}

void
cror(PPUThread& ppu) {
	DEFINE_OPS(bt, ba, bb);

	const bool a{ cr::getCRBit(ppu, static_cast<uint32_t>(ba)) };
	const bool b{ cr::getCRBit(ppu, static_cast<uint32_t>(bb)) };

	cr::setCRBit(ppu, static_cast<uint32_t>(bt), a || b);
}

void
crorc(PPUThread& ppu) {
	DEFINE_OPS(bt, ba, bb);

	const bool a{ cr::getCRBit(ppu, static_cast<uint32_t>(ba)) };
	const bool b{ cr::getCRBit(ppu, static_cast<uint32_t>(bb)) };

	cr::setCRBit(ppu, static_cast<uint32_t>(bt), a || !b);
}

void
crxor(PPUThread& ppu) {
	DEFINE_OPS(bt, ba, bb);

	const bool a{ cr::getCRBit(ppu, static_cast<uint32_t>(ba)) };
	const bool b{ cr::getCRBit(ppu, static_cast<uint32_t>(bb)) };

	cr::setCRBit(ppu, static_cast<uint32_t>(bt), a ^ b);
}

void
crmove(PPUThread& ppu) {
	DEFINE_OPS(bt, ba, bb);

	const bool a{ cr::getCRBit(ppu, static_cast<uint32_t>(ba)) };

	cr::setCRBit(ppu, static_cast<uint32_t>(bt), a);
}

void
crnot(PPUThread& ppu) {
	DEFINE_OPS(bt, ba, bb);

	const bool a{ cr::getCRBit(ppu, static_cast<uint32_t>(ba)) };

	cr::setCRBit(ppu, static_cast<uint32_t>(bt), !a);
}

#pragma endregion
}

namespace fixedp {
#pragma region fixed point load
void
lbz(PPUThread& ppu) {
	DEFINE_OPS(rd, d, ra);
	auto& gpr{ ppu.reg.gpr };
	const uint64_t b{ ra == 0 ? 0 : gpr[ra] };
	const uint64_t ea{ b + static_cast<int64_t>(static_cast<int16_t>(d)) };

	if (!ppu.guestMem->IsCommitted(static_cast<uint32_t>(ea), sizeof(uint8_t))) {
		ppu.memAccess = 1;
		return;
	}

	gpr[rd] = static_cast<uint64_t>(ppu.guestMem->Read8(static_cast<uint32_t>(ea)));
}

void
lbzu(PPUThread& ppu) {
	DEFINE_OPS(rd, d, ra);
	auto& gpr{ ppu.reg.gpr };
	const uint64_t b{ gpr[ra] };
	const uint64_t ea{ b + static_cast<int64_t>(static_cast<int16_t>(d)) };

	if (!ppu.guestMem->IsCommitted(static_cast<uint32_t>(ea), sizeof(uint8_t))) {
		ppu.memAccess = 1;
		return;
	}

	gpr[rd] = static_cast<uint64_t>(ppu.guestMem->Read8(static_cast<uint32_t>(ea)));
	gpr[ra] = ea;
}

void
lbzx(PPUThread& ppu) {
	DEFINE_OPS(rd, ra, rb);
	auto& gpr{ ppu.reg.gpr };
	const uint64_t b{ ra == 0 ? 0 : gpr[ra] };
	const uint64_t ea{ b + gpr[rb] };
	
	if (!ppu.guestMem->IsCommitted(static_cast<uint32_t>(ea), sizeof(uint8_t))) {
		ppu.memAccess = 1;
		return;
	}

	gpr[rd] = static_cast<uint64_t>(ppu.guestMem->Read8(static_cast<uint32_t>(ea)));
}

void
lbzux(PPUThread& ppu) {
	DEFINE_OPS(rd, ra, rb);
	auto& gpr{ ppu.reg.gpr };
	const uint64_t b{ gpr[ra] };
	const uint64_t ea{ b + gpr[rb] };

	if (!ppu.guestMem->IsCommitted(static_cast<uint32_t>(ea), sizeof(uint8_t))) {
		ppu.memAccess = 1;
		return;
	}

	gpr[rd] = static_cast<uint64_t>(ppu.guestMem->Read8(static_cast<uint32_t>(ea)));
	gpr[ra] = ea;
}

void
lhz(PPUThread& ppu) {
	DEFINE_OPS(rd, d, ra);
	auto& gpr{ ppu.reg.gpr };
	const uint64_t b{ ra == 0 ? 0 : gpr[ra] };
	const uint64_t ea{ b + static_cast<int64_t>(static_cast<int16_t>(d)) };

	if (!ppu.guestMem->IsCommitted(static_cast<uint32_t>(ea), sizeof(uint16_t))) {
		ppu.memAccess = 1;
		return;
	}

	gpr[rd] = static_cast<uint64_t>(ppu.guestMem->Read16(static_cast<uint32_t>(ea)));
}

void
lhzu(PPUThread& ppu) {
	DEFINE_OPS(rd, d, ra);
	auto& gpr{ ppu.reg.gpr };
	const uint64_t b{ gpr[ra] };
	const uint64_t ea{ b + static_cast<int64_t>(static_cast<int16_t>(d)) };
	
	if (!ppu.guestMem->IsCommitted(static_cast<uint32_t>(ea), sizeof(uint16_t))) {
		ppu.memAccess = 1;
		return;
	}

	gpr[rd] = static_cast<uint64_t>(ppu.guestMem->Read16(static_cast<uint32_t>(ea)));
	gpr[ra] = ea;
}

void
lhzx(PPUThread& ppu) {
	DEFINE_OPS(rd, ra, rb);
	auto& gpr{ ppu.reg.gpr };
	const uint64_t b{ ra == 0 ? 0 : gpr[ra] };
	const uint64_t ea{ b + gpr[rb] };

	if (!ppu.guestMem->IsCommitted(static_cast<uint32_t>(ea), sizeof(uint16_t))) {
		ppu.memAccess = 1;
		return;
	}

	gpr[rd] = static_cast<uint64_t>(ppu.guestMem->Read16(static_cast<uint32_t>(ea)));
}

void
lhzux(PPUThread& ppu) {
	DEFINE_OPS(rd, ra, rb);
	auto& gpr{ ppu.reg.gpr };
	const uint64_t b{ gpr[ra] };
	const uint64_t ea{ b + gpr[rb] };

	if (!ppu.guestMem->IsCommitted(static_cast<uint32_t>(ea), sizeof(uint16_t))) {
		ppu.memAccess = 1;
		return;
	}

	gpr[rd] = static_cast<uint64_t>(ppu.guestMem->Read16(static_cast<uint32_t>(ea)));
	gpr[ra] = ea;
}

void
lha(PPUThread& ppu) {
	DEFINE_OPS(rd, d, ra);
	auto& gpr{ ppu.reg.gpr };
	const uint64_t b{ ra == 0 ? 0 : gpr[ra] };
	const uint64_t ea{ b + static_cast<int64_t>(static_cast<int16_t>(d)) };

	if (!ppu.guestMem->IsCommitted(static_cast<uint32_t>(ea), sizeof(uint16_t))) {
		ppu.memAccess = 1;
		return;
	}

	gpr[rd] = static_cast<uint64_t>(static_cast<int64_t>(static_cast<int16_t>(
		ppu.guestMem->Read16(static_cast<uint32_t>(ea))
		)));
}

void
lhau(PPUThread& ppu) {
	DEFINE_OPS(rd, d, ra);
	auto& gpr{ ppu.reg.gpr };
	const uint64_t b{ gpr[ra] };
	const uint64_t ea{ b + static_cast<int64_t>(static_cast<int16_t>(d)) };

	if (!ppu.guestMem->IsCommitted(static_cast<uint32_t>(ea), sizeof(uint16_t))) {
		ppu.memAccess = 1;
		return;
	}

	gpr[rd] = static_cast<uint64_t>(static_cast<int64_t>(static_cast<int16_t>(
		ppu.guestMem->Read16(static_cast<uint32_t>(ea))
		)));
	gpr[ra] = ea;
}

void
lhax(PPUThread& ppu) {
	DEFINE_OPS(rd, ra, rb);
	auto& gpr{ ppu.reg.gpr };
	const uint64_t b{ ra == 0 ? 0 : gpr[ra] };
	const uint64_t ea{ b + gpr[rb] };

	if (!ppu.guestMem->IsCommitted(static_cast<uint32_t>(ea), sizeof(uint16_t))) {
		ppu.memAccess = 1;
		return;
	}

	gpr[rd] = static_cast<uint64_t>(static_cast<int64_t>(static_cast<int16_t>(
		ppu.guestMem->Read16(static_cast<uint32_t>(ea))
		)));
}

void
lhaux(PPUThread& ppu) {
	DEFINE_OPS(rd, ra, rb);
	auto& gpr{ ppu.reg.gpr };
	const uint64_t b{ gpr[ra] };
	const uint64_t ea{ b + gpr[rb] };

	if (!ppu.guestMem->IsCommitted(static_cast<uint32_t>(ea), sizeof(uint16_t))) {
		ppu.memAccess = 1;
		return;
	}

	gpr[rd] = static_cast<uint64_t>(static_cast<int64_t>(static_cast<int16_t>(
		ppu.guestMem->Read16(static_cast<uint32_t>(ea))
		)));
	gpr[ra] = ea;
}

void
lwz(PPUThread& ppu) {
	DEFINE_OPS(rd, d, ra);
	auto& gpr{ ppu.reg.gpr };
	const uint64_t b{ ra == 0 ? 0 : gpr[ra] };
	const uint64_t ea{ b + static_cast<int64_t>(static_cast<int16_t>(d)) };

	if (!ppu.guestMem->IsCommitted(static_cast<uint32_t>(ea), sizeof(uint32_t))) {
		ppu.memAccess = 1;
		return;
	}

	gpr[rd] = static_cast<uint64_t>(ppu.guestMem->Read32(static_cast<uint32_t>(ea)));
}

void
lwzu(PPUThread& ppu) {
	DEFINE_OPS(rd, d, ra);
	auto& gpr{ ppu.reg.gpr };
	const uint64_t b{ gpr[ra] };
	const uint64_t ea{ b + static_cast<int64_t>(static_cast<int16_t>(d)) };

	if (!ppu.guestMem->IsCommitted(static_cast<uint32_t>(ea), sizeof(uint32_t))) {
		ppu.memAccess = 1;
		return;
	}

	gpr[rd] = static_cast<uint64_t>(ppu.guestMem->Read32(static_cast<uint32_t>(ea)));
	gpr[ra] = ea;
}

void
lwzx(PPUThread& ppu) {
	DEFINE_OPS(rd, ra, rb);
	auto& gpr{ ppu.reg.gpr };
	const uint64_t b{ ra == 0 ? 0 : gpr[ra] };
	const uint64_t ea{ b + gpr[rb] };

	if (!ppu.guestMem->IsCommitted(static_cast<uint32_t>(ea), sizeof(uint32_t))) {
		ppu.memAccess = 1;
		return;
	}

	gpr[rd] = static_cast<uint64_t>(ppu.guestMem->Read32(static_cast<uint32_t>(ea)));
}

void
lwzux(PPUThread& ppu) {
	DEFINE_OPS(rd, ra, rb);
	auto& gpr{ ppu.reg.gpr };
	const uint64_t b{ gpr[ra] };
	const uint64_t ea{ b + gpr[rb] };

	if (!ppu.guestMem->IsCommitted(static_cast<uint32_t>(ea), sizeof(uint32_t))) {
		ppu.memAccess = 1;
		return;
	}

	gpr[rd] = static_cast<uint64_t>(ppu.guestMem->Read32(static_cast<uint32_t>(ea)));
	gpr[ra] = ea;
}

void
lwa(PPUThread& ppu) {
	DEFINE_OPS(rd, ra, ds);
	auto& gpr{ ppu.reg.gpr };
	const uint64_t b{ ra == 0 ? 0 : gpr[ra] };
	const uint64_t ea{ b + static_cast<uint64_t>(static_cast<int64_t>(ppu.inst.DispDS())) };

	if (!ppu.guestMem->IsCommitted(static_cast<uint32_t>(ea), sizeof(uint32_t))) {
		ppu.memAccess = 1;
		return;
	}

	gpr[rd] = static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(
		ppu.guestMem->Read32(static_cast<uint32_t>(ea))
		)));
}

void
lwax(PPUThread& ppu) {
	DEFINE_OPS(rd, ra, rb);
	auto& gpr{ ppu.reg.gpr };
	const uint64_t b{ ra == 0 ? 0 : gpr[ra] };
	const uint64_t ea{ b + gpr[rb] };

	if (!ppu.guestMem->IsCommitted(static_cast<uint32_t>(ea), sizeof(uint32_t))) {
		ppu.memAccess = 1;
		return;
	}

	gpr[rd] = static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(
		ppu.guestMem->Read32(static_cast<uint32_t>(ea))
		)));
}

void
lwaux(PPUThread& ppu) {
	DEFINE_OPS(rd, ra, rb);
	auto& gpr{ ppu.reg.gpr };
	const uint64_t b{ gpr[ra] };
	const uint64_t ea{ b + gpr[rb] };

	if (!ppu.guestMem->IsCommitted(static_cast<uint32_t>(ea), sizeof(uint32_t))) {
		ppu.memAccess = 1;
		return;
	}

	gpr[rd] = static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(
		ppu.guestMem->Read32(static_cast<uint32_t>(ea))
		)));
	gpr[ra] = ea;
}

void
ld(PPUThread& ppu) {
	DEFINE_OPS(rd, ra, ds);
	auto& gpr{ ppu.reg.gpr };
	const uint64_t b{ ra == 0 ? 0 : gpr[ra] };
	const uint64_t ea{ b + static_cast<uint64_t>(static_cast<int64_t>(ppu.inst.DispDS())) };

	if (!ppu.guestMem->IsCommitted(static_cast<uint32_t>(ea), sizeof(uint64_t))) {
		ppu.memAccess = 1;
		return;
	}

	gpr[rd] = ppu.guestMem->Read64(static_cast<uint32_t>(ea));
}

void
ldu(PPUThread& ppu) {
	DEFINE_OPS(rd, ra, ds);
	auto& gpr{ ppu.reg.gpr };
	const uint64_t b{ gpr[ra] };
	const uint64_t ea{ b + static_cast<uint64_t>(static_cast<int64_t>(ppu.inst.DispDS())) };

	if (!ppu.guestMem->IsCommitted(static_cast<uint32_t>(ea), sizeof(uint64_t))) {
		ppu.memAccess = 1;
		return;
	}

	gpr[rd] = ppu.guestMem->Read64(static_cast<uint32_t>(ea));
	gpr[ra] = ea;
}

void
ldx(PPUThread& ppu) {
	DEFINE_OPS(rd, ra, rb);
	auto& gpr{ ppu.reg.gpr };
	const uint64_t b{ ra == 0 ? 0 : gpr[ra] };
	const uint64_t ea{ b + gpr[rb] };

	if (!ppu.guestMem->IsCommitted(static_cast<uint32_t>(ea), sizeof(uint64_t))) {
		ppu.memAccess = 1;
		return;
	}

	gpr[rd] = ppu.guestMem->Read64(static_cast<uint32_t>(ea));
}

void
ldux(PPUThread& ppu) {
	DEFINE_OPS(rd, ra, rb);
	auto& gpr{ ppu.reg.gpr };
	const uint64_t b{ gpr[ra] };
	const uint64_t ea{ b + gpr[rb] };

	if (!ppu.guestMem->IsCommitted(static_cast<uint32_t>(ea), sizeof(uint64_t))) {
		ppu.memAccess = 1;
		return;
	}

	gpr[rd] = ppu.guestMem->Read64(static_cast<uint32_t>(ea));
	gpr[ra] = ea;
}

#pragma endregion
#pragma region fixed point store
void
stb(PPUThread& ppu) {
	DEFINE_OPS(rs, d, ra);
	auto& gpr{ ppu.reg.gpr };
	const uint64_t b{ ra == 0 ? 0 : gpr[ra] };
	const uint64_t ea{ b + static_cast<uint64_t>(static_cast<int64_t>(static_cast<int16_t>(d))) };

	if (!ppu.guestMem->IsCommitted(static_cast<uint32_t>(ea), sizeof(uint8_t))) {
		ppu.memAccess = 1;
		return;
	}

	ppu.guestMem->Write8(static_cast<uint32_t>(ea), static_cast<uint8_t>(gpr[rs]));
}

void
stbu(PPUThread& ppu) {
	DEFINE_OPS(rs, d, ra);
	auto& gpr{ ppu.reg.gpr };
	const uint64_t b{ gpr[ra] };
	const uint64_t ea{ b + static_cast<uint64_t>(static_cast<int64_t>(static_cast<int16_t>(d))) };

	if (!ppu.guestMem->IsCommitted(static_cast<uint32_t>(ea), sizeof(uint8_t))) {
		ppu.memAccess = 1;
		return;
	}

	ppu.guestMem->Write8(static_cast<uint32_t>(ea), static_cast<uint8_t>(gpr[rs]));
	gpr[ra] = ea;
}

void
stbx(PPUThread& ppu) {
	DEFINE_OPS(rs, ra, rb);
	auto& gpr{ ppu.reg.gpr };
	const uint64_t b{ ra == 0 ? 0 : gpr[ra] };
	const uint64_t ea{ b + gpr[rb] };

	if (!ppu.guestMem->IsCommitted(static_cast<uint32_t>(ea), sizeof(uint8_t))) {
		ppu.memAccess = 1;
		return;
	}

	ppu.guestMem->Write8(static_cast<uint32_t>(ea), static_cast<uint8_t>(gpr[rs]));
}

void
stbux(PPUThread& ppu) {
	DEFINE_OPS(rs, ra, rb);
	auto& gpr{ ppu.reg.gpr };
	const uint64_t b{ gpr[ra] };
	const uint64_t ea{ b + gpr[rb] };

	if (!ppu.guestMem->IsCommitted(static_cast<uint32_t>(ea), sizeof(uint8_t))) {
		ppu.memAccess = 1;
		return;
	}

	ppu.guestMem->Write8(static_cast<uint32_t>(ea), static_cast<uint8_t>(gpr[rs]));
	gpr[ra] = ea;
}

void
sth(PPUThread& ppu) {
	DEFINE_OPS(rs, d, ra);
	auto& gpr{ ppu.reg.gpr };
	const uint64_t b{ ra == 0 ? 0 : gpr[ra] };
	const uint64_t ea{ b + static_cast<uint64_t>(static_cast<int64_t>(static_cast<int16_t>(d))) };

	if (!ppu.guestMem->IsCommitted(static_cast<uint32_t>(ea), sizeof(uint16_t))) {
		ppu.memAccess = 1;
		return;
	}

	ppu.guestMem->Write16(static_cast<uint32_t>(ea), static_cast<uint16_t>(gpr[rs]));
}

void
sthu(PPUThread& ppu) {
	DEFINE_OPS(rs, d, ra);
	auto& gpr{ ppu.reg.gpr };
	const uint64_t b{ gpr[ra] };
	const uint64_t ea{ b + static_cast<uint64_t>(static_cast<int64_t>(static_cast<int16_t>(d))) };
	
	if (!ppu.guestMem->IsCommitted(static_cast<uint32_t>(ea), sizeof(uint16_t))) {
		ppu.memAccess = 1;
		return;
	}

	ppu.guestMem->Write16(static_cast<uint32_t>(ea), static_cast<uint16_t>(gpr[rs]));
	gpr[ra] = ea;
}

void
sthx(PPUThread& ppu) {
	DEFINE_OPS(rs, ra, rb);
	auto& gpr{ ppu.reg.gpr };
	const uint64_t b{ ra == 0 ? 0 : gpr[ra] };
	const uint64_t ea{ b + gpr[rb] };

	if (!ppu.guestMem->IsCommitted(static_cast<uint32_t>(ea), sizeof(uint16_t))) {
		ppu.memAccess = 1;
		return;
	}

	ppu.guestMem->Write16(static_cast<uint32_t>(ea), static_cast<uint16_t>(gpr[rs]));
}

void
sthux(PPUThread& ppu) {
	DEFINE_OPS(rs, ra, rb);
	auto& gpr{ ppu.reg.gpr };
	const uint64_t b{ gpr[ra] };
	const uint64_t ea{ b + gpr[rb] };

	if (!ppu.guestMem->IsCommitted(static_cast<uint32_t>(ea), sizeof(uint16_t))) {
		ppu.memAccess = 1;
		return;
	}

	ppu.guestMem->Write16(static_cast<uint32_t>(ea), static_cast<uint16_t>(gpr[rs]));
	gpr[ra] = ea;
}

void
stw(PPUThread& ppu) {
	DEFINE_OPS(rs, d, ra);
	auto& gpr{ ppu.reg.gpr };
	const uint64_t b{ ra == 0 ? 0 : gpr[ra] };
	const uint64_t ea{ b + static_cast<uint64_t>(static_cast<int64_t>(static_cast<int16_t>(d))) };

	if (!ppu.guestMem->IsCommitted(static_cast<uint32_t>(ea), sizeof(uint32_t))) {
		ppu.memAccess = 1;
		return;
	}

	ppu.guestMem->Write32(static_cast<uint32_t>(ea), static_cast<uint32_t>(gpr[rs]));
}

void
stwu(PPUThread& ppu) {
	DEFINE_OPS(rs, d, ra);
	auto& gpr{ ppu.reg.gpr };
	const uint64_t b{ gpr[ra] };
	const uint64_t ea{ b + static_cast<uint64_t>(static_cast<int64_t>(static_cast<int16_t>(d))) };

	if (!ppu.guestMem->IsCommitted(static_cast<uint32_t>(ea), sizeof(uint32_t))) {
		ppu.memAccess = 1;
		return;
	}

	ppu.guestMem->Write32(static_cast<uint32_t>(ea), static_cast<uint32_t>(gpr[rs]));
	gpr[ra] = ea;
}

void
stwx(PPUThread& ppu) {
	DEFINE_OPS(rs, ra, rb);
	auto& gpr{ ppu.reg.gpr };
	const uint64_t b{ ra == 0 ? 0 : gpr[ra] };
	const uint64_t ea{ b + gpr[rb] };

	if (!ppu.guestMem->IsCommitted(static_cast<uint32_t>(ea), sizeof(uint32_t))) {
		ppu.memAccess = 1;
		return;
	}

	ppu.guestMem->Write32(static_cast<uint32_t>(ea), static_cast<uint32_t>(gpr[rs]));
}

void
stwux(PPUThread& ppu) {
	DEFINE_OPS(rs, ra, rb);
	auto& gpr{ ppu.reg.gpr };
	const uint64_t b{ gpr[ra] };
	const uint64_t ea{ b + gpr[rb] };

	if (!ppu.guestMem->IsCommitted(static_cast<uint32_t>(ea), sizeof(uint32_t))) {
		ppu.memAccess = 1;
		return;
	}

	ppu.guestMem->Write32(static_cast<uint32_t>(ea), static_cast<uint32_t>(gpr[rs]));
	gpr[ra] = ea;
}

void
std(PPUThread& ppu) {
	DEFINE_OPS(rs, ra, ds);
	auto& gpr{ ppu.reg.gpr };
	const uint64_t b{ ra == 0 ? 0 : gpr[ra] };
	const uint64_t ea{ b + static_cast<uint64_t>(static_cast<int64_t>(ppu.inst.DispDS())) };

	if (!ppu.guestMem->IsCommitted(static_cast<uint32_t>(ea), sizeof(uint64_t))) {
		ppu.memAccess = 1;
		return;
	}

	ppu.guestMem->Write64(static_cast<uint32_t>(ea), gpr[rs]);
}

void
stdu(PPUThread& ppu) {
	DEFINE_OPS(rs, ra, ds);
	auto& gpr{ ppu.reg.gpr };
	const uint64_t b{ gpr[ra] };
	const uint64_t ea{ b + static_cast<uint64_t>(static_cast<int64_t>(ppu.inst.DispDS())) };

	if (!ppu.guestMem->IsCommitted(static_cast<uint32_t>(ea), sizeof(uint64_t))) {
		ppu.memAccess = 1;
		return;
	}

	ppu.guestMem->Write64(static_cast<uint32_t>(ea), gpr[rs]);
	gpr[ra] = ea;
}


void
stdx(PPUThread& ppu) {
	DEFINE_OPS(rs, ra, rb);
	auto& gpr{ ppu.reg.gpr };
	const uint64_t b{ ra == 0 ? 0 : gpr[ra] };
	const uint64_t ea{ b + gpr[rb] };

	if (!ppu.guestMem->IsCommitted(static_cast<uint32_t>(ea), sizeof(uint64_t))) {
		ppu.memAccess = 1;
		return;
	}

	ppu.guestMem->Write64(static_cast<uint32_t>(ea), gpr[rs]);
}

void
stdux(PPUThread& ppu) {
	DEFINE_OPS(rs, ra, rb);
	auto& gpr{ ppu.reg.gpr };
	const uint64_t b{ gpr[ra] };
	const uint64_t ea{ b + gpr[rb] };
	
	if (!ppu.guestMem->IsCommitted(static_cast<uint32_t>(ea), sizeof(uint64_t))) {
		ppu.memAccess = 1;
		return;
	}

	ppu.guestMem->Write64(static_cast<uint32_t>(ea), gpr[rs]);
	gpr[ra] = ea;
}
#pragma endregion
#pragma region fixed point load/store byte reversed
void
lhbrx(PPUThread& ppu) {
	DEFINE_OPS(rd, ra, rb);
	auto& gpr{ ppu.reg.gpr };

	const uint64_t b{ ra == 0 ? 0 : gpr[ra] };
	const uint64_t ea{ b + gpr[rb] };

	gpr[rd] = _byteswap_ushort(ppu.guestMem->Read16(static_cast<uint32_t>(ea)));
}

void
lwbrx(PPUThread& ppu) {
	DEFINE_OPS(rd, ra, rb);
	auto& gpr{ ppu.reg.gpr };

	const uint64_t b{ ra == 0 ? 0 : gpr[ra] };
	const uint64_t ea{ b + gpr[rb] };

	gpr[rd] = _byteswap_ulong(ppu.guestMem->Read32(static_cast<uint32_t>(ea)));
}

void
sthbrx(PPUThread& ppu) {
	DEFINE_OPS(rd, ra, rb);
	auto& gpr{ ppu.reg.gpr };

	const uint64_t b{ ra == 0 ? 0 : gpr[ra] };
	const uint64_t ea{ b + gpr[rb] };

	ppu.guestMem->Write16(static_cast<uint32_t>(ea), _byteswap_ushort(static_cast<uint16_t>(gpr[rd])));
}

void
stwbrx(PPUThread& ppu) {
	DEFINE_OPS(rd, ra, rb);
	auto& gpr{ ppu.reg.gpr };

	const uint64_t b{ ra == 0 ? 0 : gpr[ra] };
	const uint64_t ea{ b + gpr[rb] };

	ppu.guestMem->Write32(static_cast<uint32_t>(ea), _byteswap_ulong(static_cast<uint32_t>(gpr[rd])));
}

#pragma endregion
#pragma region fixed point load/store multiple
void
lmw(PPUThread& ppu) {
	DEFINE_OPS(rt, simm, ra);

	auto& gpr{ ppu.reg.gpr };
	auto& mem{ ppu.guestMem };

	// Calculate effective address before modifying any GPRs.
	uint64_t ea{
		(ra ? gpr[ra] : 0) +
		static_cast<int64_t>(simm)
	};

	// Word-aligned access required.
	if (ea & 3)
		return; // Replace with alignment exception.

	for (uint32_t r{ static_cast<uint32_t>(rt) }; r < 32; ++r, ea += 4) {
		if (!mem->IsCommitted(static_cast<uint32_t>(ea), 4))
			return; // Replace with data storage exception.

		gpr[r] = mem->Read32(static_cast<uint32_t>(ea));
	}
}

void
stmw(PPUThread& ppu) {
	DEFINE_OPS(rs, simm, ra);

	const auto& gpr{ ppu.reg.gpr };
	auto& mem{ ppu.guestMem };

	uint64_t ea{
		(ra ? gpr[ra] : 0) +
		static_cast<int64_t>(simm)
	};

	if (ea & 3)
		return; // Replace with alignment exception.

	for (uint32_t r{ static_cast<uint32_t>(rs) }; r < 32; ++r, ea += 4) {
		if (!mem->IsCommitted(static_cast<uint32_t>(ea), 4))
			return; // Replace with data storage exception.

		mem->Write32(static_cast<uint32_t>(ea), static_cast<uint32_t>(gpr[r]));
	}
}

#pragma endregion
#pragma region fixed point arithmetic
void
addi(PPUThread& ppu) {
	DEFINE_OPS(rd, ra, simm);
	auto& gpr{ ppu.reg.gpr };
	const uint64_t imm{ static_cast<uint64_t>(static_cast<int64_t>(static_cast<int16_t>(simm))) };

	gpr[rd] = (ra == 0) ? imm : gpr[ra] + imm;
}

void
addis(PPUThread& ppu) {
	DEFINE_OPS(rd, ra, simm);
	auto& gpr{ ppu.reg.gpr };

	const uint64_t imm{ static_cast<uint64_t>(static_cast<int64_t>(static_cast<int16_t>(simm))) << 16 };
	gpr[rd] = (ra == 0) ? imm : gpr[ra] + imm;
}

void
addic(PPUThread& ppu) {
	DEFINE_OPS(rd, ra, simm);
	auto& gpr{ ppu.reg.gpr };

	const uint64_t a{ gpr[ra] };
	const uint64_t b{ static_cast<uint64_t>(static_cast<int64_t>(static_cast<int16_t>(simm))) };

	uint64_t r{ 0 };
	const uint8_t cout{ _addcarry_u64(0, a, b, &r) };

	gpr[rd] = r;

	if (cout) {
		ppu.reg.xer |= XER_CA;
	}
	else {
		ppu.reg.xer &= ~static_cast<uint64_t>(XER_CA);
	}
}

void
addicd(PPUThread& ppu) {
	DEFINE_OPS(rd, ra, simm);
	auto& gpr{ ppu.reg.gpr };

	const uint64_t a{ gpr[ra] };
	const uint64_t b{ static_cast<uint64_t>(static_cast<int64_t>(static_cast<int16_t>(simm))) };

	uint64_t r{ 0 };
	const uint8_t cout{ _addcarry_u64(0, a, b, &r) };

	gpr[rd] = r;

	cr::setCRFixedPoint(ppu,
		static_cast<int64_t>(r),
		(ppu.reg.xer & XER_SO) != 0);

	if (cout) {
		ppu.reg.xer |= XER_CA;
	}
	else {
		ppu.reg.xer &= ~static_cast<uint64_t>(XER_CA);
	}
}

void
add(PPUThread& ppu) {
	DEFINE_OPS(rd, ra, rb);
	auto& gpr{ ppu.reg.gpr };
	const uint64_t a{ gpr[ra] };
	const uint64_t b{ gpr[rb] };
	const uint64_t r{ a + b };

	gpr[rd] = r;

	if (ppu.inst.oe) {
		const bool ov{ ((a ^ r) & (b ^ r)) >> 63 != 0 };
		if (ov) {
			ppu.reg.xer |= (XER_OV | XER_SO);   // set OV, and SO is sticky
		}
		else {
			ppu.reg.xer &= ~XER_OV;             // clear OV only; SO is never cleared here
		}
	}
	if (ppu.inst.rc) {
		cr::setCRFixedPoint(ppu,
			static_cast<int64_t>(r),
			(ppu.reg.xer & XER_SO) != 0);
	}
}

void
subf(PPUThread& ppu) {
	DEFINE_OPS(rd, ra, rb);
	auto& gpr{ ppu.reg.gpr };
	const uint64_t a{ gpr[ra] };
	const uint64_t b{ gpr[rb] };
	const uint64_t r{ ~a + b + 1 };

	gpr[rd] = r;

	if (ppu.inst.oe) {
		const bool ov{ (((a ^ b) & (b ^ r)) >> 63) != 0 };
		if (ov) {
			ppu.reg.xer |= (XER_OV | XER_SO);   // set OV, and SO is sticky
		}
		else {
			ppu.reg.xer &= ~XER_OV;             // clear OV only; SO is never cleared here
		}
	}
	if (ppu.inst.rc) {
		cr::setCRFixedPoint(ppu,
			static_cast<int64_t>(r),
			(ppu.reg.xer & XER_SO) != 0);
	}
}

void
neg(PPUThread& ppu) {
	DEFINE_OPS(rd, ra);
	auto& gpr{ ppu.reg.gpr };
	const uint64_t a{ gpr[ra] };
	const uint64_t r{ ~a + 1 };

	gpr[rd] = r;

	if (ppu.inst.oe) {
		const bool ov{ a == 0x8000000000000000ull };
		if (ov) {
			ppu.reg.xer |= (XER_OV | XER_SO);   // set OV, and SO is sticky
		}
		else {
			ppu.reg.xer &= ~XER_OV;             // clear OV only; SO is never cleared here
		}
	}
	if (ppu.inst.rc) {
		cr::setCRFixedPoint(ppu,
			static_cast<int64_t>(r),
			(ppu.reg.xer & XER_SO) != 0);
	}
}

void
mulli(PPUThread& ppu) {
	DEFINE_OPS(rd, ra, simm);
	auto& gpr{ ppu.reg.gpr };
	const int64_t imm{ static_cast<int16_t>(simm) };

	gpr[rd] = gpr[ra] * static_cast<uint64_t>(imm);
}

void
subfic(PPUThread& ppu) {
	DEFINE_OPS(rd, ra, simm);
	auto& gpr{ ppu.reg.gpr };
	const uint64_t imm{ static_cast<uint64_t>(static_cast<int64_t>(static_cast<int16_t>(simm))) };

	uint64_t r{ 0 };
	const uint8_t cout{ _addcarry_u64(1, ~gpr[ra], imm, &r) };

	gpr[rd] = r;
	xer::setCA(ppu, cout != 0);
}

void
addc(PPUThread& ppu) {
	DEFINE_OPS(rd, ra, rb);
	arith::addExtended(ppu, rd, ppu.reg.gpr[ra], ppu.reg.gpr[rb], 0);
}

void
adde(PPUThread& ppu) {
	DEFINE_OPS(rd, ra, rb);
	arith::addExtended(ppu, rd, ppu.reg.gpr[ra], ppu.reg.gpr[rb], xer::getCA(ppu));
}

void
addme(PPUThread& ppu) {
	DEFINE_OPS(rd, ra);
	arith::addExtended(ppu, rd, ppu.reg.gpr[ra], ~0ull, xer::getCA(ppu));
}

void
addze(PPUThread& ppu) {
	DEFINE_OPS(rd, ra);
	arith::addExtended(ppu, rd, ppu.reg.gpr[ra], 0, xer::getCA(ppu));
}

void
subfc(PPUThread& ppu) {
	DEFINE_OPS(rd, ra, rb);
	arith::addExtended(ppu, rd, ~ppu.reg.gpr[ra], ppu.reg.gpr[rb], 1);
}

void
subfe(PPUThread& ppu) {
	DEFINE_OPS(rd, ra, rb);
	arith::addExtended(ppu, rd, ~ppu.reg.gpr[ra], ppu.reg.gpr[rb], xer::getCA(ppu));
}

void
subfme(PPUThread& ppu) {
	DEFINE_OPS(rd, ra);
	arith::addExtended(ppu, rd, ~ppu.reg.gpr[ra], ~0ull, xer::getCA(ppu));
}

void
subfze(PPUThread& ppu) {
	DEFINE_OPS(rd, ra);
	arith::addExtended(ppu, rd, ~ppu.reg.gpr[ra], 0, xer::getCA(ppu));
}

void
mullw(PPUThread& ppu) {
	DEFINE_OPS(rd, ra, rb);
	auto& gpr{ ppu.reg.gpr };
	const int64_t a{ static_cast<int32_t>(gpr[ra]) };
	const int64_t b{ static_cast<int32_t>(gpr[rb]) };
	const int64_t r{ a * b };

	gpr[rd] = static_cast<uint64_t>(r);
	arith::finishXo(ppu, r, r != static_cast<int64_t>(static_cast<int32_t>(r)));
}

void
mulhw(PPUThread& ppu) {
	DEFINE_OPS(rd, ra, rb);
	auto& gpr{ ppu.reg.gpr };
	const int64_t a{ static_cast<int32_t>(gpr[ra]) };
	const int64_t b{ static_cast<int32_t>(gpr[rb]) };
	const int64_t r{ (a * b) >> 32 };

	gpr[rd] = static_cast<uint64_t>(r);
	cr::updateRc(ppu, gpr[rd]);
}

void
mulhwu(PPUThread& ppu) {
	DEFINE_OPS(rd, ra, rb);
	auto& gpr{ ppu.reg.gpr };
	const uint64_t a{ static_cast<uint32_t>(gpr[ra]) };
	const uint64_t b{ static_cast<uint32_t>(gpr[rb]) };
	const uint64_t r{ (a * b) >> 32 };

	gpr[rd] = r;
	cr::updateRc(ppu, r);
}

void
mulld(PPUThread& ppu) {
	DEFINE_OPS(rd, ra, rb);
	auto& gpr{ ppu.reg.gpr };
	int64_t hi{ 0 };
	const int64_t lo{ _mul128(static_cast<int64_t>(gpr[ra]), static_cast<int64_t>(gpr[rb]), &hi) };

	gpr[rd] = static_cast<uint64_t>(lo);
	arith::finishXo(ppu, lo, hi != (lo >> 63));   // overflow if the 128-bit product doesn't fit in 64
}

void
mulhd(PPUThread& ppu) {
	DEFINE_OPS(rd, ra, rb);
	auto& gpr{ ppu.reg.gpr };
	int64_t hi{ 0 };
	_mul128(static_cast<int64_t>(gpr[ra]), static_cast<int64_t>(gpr[rb]), &hi);

	gpr[rd] = static_cast<uint64_t>(hi);
	cr::updateRc(ppu, gpr[rd]);
}

void
mulhdu(PPUThread& ppu) {
	DEFINE_OPS(rd, ra, rb);
	auto& gpr{ ppu.reg.gpr };
	uint64_t hi{ 0 };
	_umul128(gpr[ra], gpr[rb], &hi);

	gpr[rd] = hi;
	cr::updateRc(ppu, hi);
}

void
divw(PPUThread& ppu) {
	DEFINE_OPS(rd, ra, rb);
	auto& gpr{ ppu.reg.gpr };
	const int32_t a{ static_cast<int32_t>(gpr[ra]) };
	const int32_t b{ static_cast<int32_t>(gpr[rb]) };
	const bool ov{ b == 0 || (a == INT32_MIN && b == -1) };
	const uint32_t r{ ov ? 0u : static_cast<uint32_t>(a / b) };

	gpr[rd] = r;
	arith::finishXo(ppu, static_cast<int32_t>(r), ov);
}

void
divwu(PPUThread& ppu) {
	DEFINE_OPS(rd, ra, rb);
	auto& gpr{ ppu.reg.gpr };
	const uint32_t a{ static_cast<uint32_t>(gpr[ra]) };
	const uint32_t b{ static_cast<uint32_t>(gpr[rb]) };
	const bool ov{ b == 0 };
	const uint32_t r{ ov ? 0u : a / b };

	gpr[rd] = r;
	arith::finishXo(ppu, static_cast<int32_t>(r), ov);
}

void
divd(PPUThread& ppu) {
	DEFINE_OPS(rd, ra, rb);
	auto& gpr{ ppu.reg.gpr };
	const int64_t a{ static_cast<int64_t>(gpr[ra]) };
	const int64_t b{ static_cast<int64_t>(gpr[rb]) };
	const bool ov{ b == 0 || (a == INT64_MIN && b == -1) };
	const int64_t r{ ov ? 0 : a / b };

	gpr[rd] = static_cast<uint64_t>(r);
	arith::finishXo(ppu, r, ov);
}

void
divdu(PPUThread& ppu) {
	DEFINE_OPS(rd, ra, rb);
	auto& gpr{ ppu.reg.gpr };
	const uint64_t a{ gpr[ra] };
	const uint64_t b{ gpr[rb] };
	const bool ov{ b == 0 };
	const uint64_t r{ ov ? 0 : a / b };

	gpr[rd] = r;
	arith::finishXo(ppu, static_cast<int64_t>(r), ov);
}

#pragma endregion
#pragma region fixed point compare
void
cmpi(PPUThread& ppu) {
	DEFINE_OPS(crfd, l, ra, simm);
	auto& gpr{ ppu.reg.gpr };

	const int64_t a{ l ? static_cast<int64_t>(gpr[ra])
		: static_cast<int32_t>(gpr[ra]) };
	const int64_t b{ static_cast<int16_t>(simm) };

	cr::setCRFixedPoint(ppu, static_cast<uint32_t>(crfd), a < b ? -1 : a > b ? 1 : 0,
		(ppu.reg.xer & XER_SO) != 0);
}

void
cmp(PPUThread& ppu) {
	DEFINE_OPS(crfd, l, ra, rb);
	auto& gpr{ ppu.reg.gpr };

	const int64_t a{ l ? static_cast<int64_t>(gpr[ra])
		: static_cast<int32_t>(gpr[ra]) };
	const int64_t b{ l ? static_cast<int64_t>(gpr[rb])
		: static_cast<int32_t>(gpr[rb]) };

	cr::setCRFixedPoint(ppu, static_cast<uint32_t>(crfd), a < b ? -1 : a > b ? 1 : 0,
		(ppu.reg.xer & XER_SO) != 0);
}

void
cmpli(PPUThread& ppu) {
	DEFINE_OPS(crfd, l, ra, uimm);
	auto& gpr{ ppu.reg.gpr };

	const uint64_t a{ l ? gpr[ra] : static_cast<uint32_t>(gpr[ra]) };
	const uint64_t b{ static_cast<uint16_t>(uimm) };

	cr::setCRUnsigned(ppu, static_cast<uint32_t>(crfd), a, b,
		(ppu.reg.xer & XER_SO) != 0);
}

void
cmpl(PPUThread& ppu) {
	DEFINE_OPS(crfd, l, ra, rb);
	auto& gpr{ ppu.reg.gpr };

	const uint64_t a{ l ? gpr[ra] : static_cast<uint32_t>(gpr[ra]) };
	const uint64_t b{ l ? gpr[rb] : static_cast<uint32_t>(gpr[rb]) };

	cr::setCRUnsigned(ppu, static_cast<uint32_t>(crfd), a, b,
		(ppu.reg.xer & XER_SO) != 0);
}

#pragma endregion
#pragma region fixed point logical
void
andi(PPUThread& ppu) {
	DEFINE_OPS(ra, rs, uimm);
	auto& gpr{ ppu.reg.gpr };
	const uint64_t s{ gpr[rs] };
	const uint64_t ui{ static_cast<uint64_t>(static_cast<uint16_t>(uimm)) };
	const uint64_t r{ s & ui };

	gpr[ra] = r;

	cr::setCRFixedPoint(ppu, static_cast<int64_t>(r), (ppu.reg.xer & XER_SO) != 0);
}

void
andis(PPUThread& ppu) {
	DEFINE_OPS(ra, rs, uimm);
	auto& gpr{ ppu.reg.gpr };
	const uint64_t s{ gpr[rs] };
	const uint64_t ui{ static_cast<uint64_t>(static_cast<uint16_t>(uimm)) << 16 };
	const uint64_t r{ s & ui };

	gpr[ra] = r;

	cr::setCRFixedPoint(ppu, static_cast<int64_t>(r), (ppu.reg.xer & XER_SO) != 0);
}

void
ori(PPUThread& ppu) {
	DEFINE_OPS(ra, rs, uimm);
	auto& gpr{ ppu.reg.gpr };
	const uint64_t s{ gpr[rs] };
	const uint64_t ui{ static_cast<uint64_t>(static_cast<uint16_t>(uimm)) };
	const uint64_t r{ s | ui };

	gpr[ra] = r;
}

void
oris(PPUThread& ppu) {
	DEFINE_OPS(ra, rs, uimm);
	auto& gpr{ ppu.reg.gpr };
	const uint64_t s{ gpr[rs] };
	const uint64_t ui{ static_cast<uint64_t>(static_cast<uint16_t>(uimm)) << 16 };
	const uint64_t r{ s | ui };

	gpr[ra] = r;
}

void
xori(PPUThread& ppu) {
	DEFINE_OPS(ra, rs, uimm);
	auto& gpr{ ppu.reg.gpr };
	const uint64_t s{ gpr[rs] };
	const uint64_t ui{ static_cast<uint64_t>(static_cast<uint16_t>(uimm)) };
	const uint64_t r{ s ^ ui };

	gpr[ra] = r;
}

void
xoris(PPUThread& ppu) {
	DEFINE_OPS(ra, rs, uimm);
	auto& gpr{ ppu.reg.gpr };
	const uint64_t s{ gpr[rs] };
	const uint64_t ui{ static_cast<uint64_t>(static_cast<uint16_t>(uimm)) << 16 };
	const uint64_t r{ s ^ ui };

	gpr[ra] = r;
}

void
andx(PPUThread& ppu) {
	DEFINE_OPS(ra, rs, rb);
	auto& gpr{ ppu.reg.gpr };
	const uint64_t r{ gpr[rs] & gpr[rb] };

	gpr[ra] = r;

	cr::updateRc(ppu, r);
}

void
orx(PPUThread& ppu) {
	DEFINE_OPS(ra, rs, rb);
	auto& gpr{ ppu.reg.gpr };
	const uint64_t r{ gpr[rs] | gpr[rb] };

	gpr[ra] = r;

	cr::updateRc(ppu, r);
}

void
xorx(PPUThread& ppu) {
	DEFINE_OPS(ra, rs, rb);
	auto& gpr{ ppu.reg.gpr };
	const uint64_t r{ gpr[rs] ^ gpr[rb] };

	gpr[ra] = r;

	cr::updateRc(ppu, r);
}

void
nand(PPUThread& ppu) {
	DEFINE_OPS(ra, rs, rb);
	auto& gpr{ ppu.reg.gpr };
	const uint64_t r{ ~(gpr[rs] & gpr[rb]) };

	gpr[ra] = r;

	cr::updateRc(ppu, r);
}

void
nor(PPUThread& ppu) {
	DEFINE_OPS(ra, rs, rb);
	auto& gpr{ ppu.reg.gpr };
	const uint64_t r{ ~(gpr[rs] | gpr[rb]) };

	gpr[ra] = r;

	cr::updateRc(ppu, r);
}

void
andc(PPUThread& ppu) {
	DEFINE_OPS(ra, rs, rb);
	auto& gpr{ ppu.reg.gpr };
	const uint64_t r{ gpr[rs] & ~gpr[rb] };

	gpr[ra] = r;

	cr::updateRc(ppu, r);
}

void
eqv(PPUThread& ppu) {
	DEFINE_OPS(ra, rs, rb);
	auto& gpr{ ppu.reg.gpr };
	const uint64_t r{ ~(gpr[rs] ^ gpr[rb]) };

	gpr[ra] = r;

	cr::updateRc(ppu, r);
}

void
orc(PPUThread& ppu) {
	DEFINE_OPS(ra, rs, rb);
	auto& gpr{ ppu.reg.gpr };
	const uint64_t r{ gpr[rs] | ~gpr[rb] };

	gpr[ra] = r;

	cr::updateRc(ppu, r);
}

void
extsb(PPUThread& ppu) {
	DEFINE_OPS(ra, rs);
	auto& gpr{ ppu.reg.gpr };
	const uint64_t r{ static_cast<uint64_t>(static_cast<int64_t>(static_cast<int8_t>(gpr[rs]))) };

	gpr[ra] = r;

	cr::updateRc(ppu, r);
}

void
extsh(PPUThread& ppu) {
	DEFINE_OPS(ra, rs);
	auto& gpr{ ppu.reg.gpr };
	const uint64_t r{ static_cast<uint64_t>(static_cast<int64_t>(static_cast<int16_t>(gpr[rs]))) };

	gpr[ra] = r;

	cr::updateRc(ppu, r);
}

void
extsw(PPUThread& ppu) {
	DEFINE_OPS(ra, rs);
	auto& gpr{ ppu.reg.gpr };
	const uint64_t r{ static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(gpr[rs]))) };

	gpr[ra] = r;

	cr::updateRc(ppu, r);
}

void
cntlzd(PPUThread& ppu) {
	DEFINE_OPS(ra, rs);
	auto& gpr{ ppu.reg.gpr };
	const uint64_t r{ __lzcnt64(gpr[rs]) };

	gpr[ra] = r;

	cr::updateRc(ppu, r);
}

void
cntlzw(PPUThread& ppu) {
	DEFINE_OPS(ra, rs);
	auto& gpr{ ppu.reg.gpr };
	const uint64_t r{ __lzcnt(static_cast<uint32_t>(gpr[rs])) };

	gpr[ra] = r;

	cr::updateRc(ppu, r);
}

void
popcntb(PPUThread& ppu) {
	DEFINE_OPS(ra, rs);
	auto& gpr{ ppu.reg.gpr };

	uint64_t x{ gpr[rs] };
	x = x - ((x >> 1) & 0x5555555555555555ull);
	x = (x & 0x3333333333333333ull) + ((x >> 2) & 0x3333333333333333ull);
	x = (x + (x >> 4)) & 0x0F0F0F0F0F0F0F0Full;

	gpr[ra] = x;
}

#pragma endregion
#pragma region fixed point trap
void
tw(PPUThread& ppu) {
	DEFINE_OPS(to, ra, rb);

	const auto& gpr{ ppu.reg.gpr };

	const uint32_t a{ static_cast<uint32_t>(gpr[ra]) };
	const uint32_t b{ static_cast<uint32_t>(gpr[rb]) };

	if (trap::check32(static_cast<uint8_t>(to), a, b)) {
		trap::raiseProgramTrap(ppu);
	}
}

void
twi(PPUThread& ppu) {
	DEFINE_OPS(to, ra, simm);

	const auto& gpr{ ppu.reg.gpr };

	const uint32_t a{ static_cast<uint32_t>(gpr[ra]) };
	const uint32_t b{ static_cast<uint32_t>(simm) };

	if (trap::check32(static_cast<uint8_t>(to), a, b)) {
		trap::raiseProgramTrap(ppu);
	}
}

void
td(PPUThread& ppu) {
	DEFINE_OPS(to, ra, rb);

	const auto& gpr{ ppu.reg.gpr };

	const uint64_t a{ gpr[ra] };
	const uint64_t b{ gpr[rb] };

	if (trap::check64(static_cast<uint8_t>(to), a, b)) {
		trap::raiseProgramTrap(ppu);
	}
}

void
tdi(PPUThread& ppu) {
	DEFINE_OPS(to, ra, simm);

	const auto& gpr{ ppu.reg.gpr };

	const uint64_t a{ gpr[ra] };
	const uint64_t b{ static_cast<uint64_t>(
		static_cast<int64_t>(simm)
	) };

	if (trap::check64(static_cast<uint8_t>(to), a, b)) {
		trap::raiseProgramTrap(ppu);
	}
}
#pragma endregion
#pragma region fixed point rotate and shift
void
rlwinm(PPUThread& ppu) {
	DEFINE_OPS(ra, rs, sh, mb, me);
	auto& gpr{ ppu.reg.gpr };
	const uint64_t r{ rot::rotl32dup(gpr[rs], sh) & rot::mask64(mb + 32, me + 32) };

	gpr[ra] = r;
	cr::updateRc(ppu, r);
}

void
rlwnm(PPUThread& ppu) {
	DEFINE_OPS(ra, rs, rb, mb, me);
	auto& gpr{ ppu.reg.gpr };
	const uint32_t n{ static_cast<uint32_t>(gpr[rb] & 0x1F) };
	const uint64_t r{ rot::rotl32dup(gpr[rs], n) & rot::mask64(mb + 32, me + 32) };

	gpr[ra] = r;
	cr::updateRc(ppu, r);
}

void
rlwimi(PPUThread& ppu) {
	DEFINE_OPS(ra, rs, sh, mb, me);
	auto& gpr{ ppu.reg.gpr };
	const uint64_t m{ rot::mask64(mb + 32, me + 32) };
	const uint64_t r{ (rot::rotl32dup(gpr[rs], sh) & m) | (gpr[ra] & ~m) };

	gpr[ra] = r;
	cr::updateRc(ppu, r);
}

void
rldicl(PPUThread& ppu) {
	DEFINE_OPS(ra, rs);
	auto& gpr{ ppu.reg.gpr };
	const uint32_t sh{ ppu.inst.Sh64() };
	const uint32_t mb{ ppu.inst.Mb64() };
	const uint64_t r{ std::rotl(gpr[rs], static_cast<int32_t>(sh)) & rot::mask64(mb, 63) };

	gpr[ra] = r;
	cr::updateRc(ppu, r);
}

void
rldicr(PPUThread& ppu) {
	DEFINE_OPS(ra, rs);
	auto& gpr{ ppu.reg.gpr };
	const uint32_t sh{ ppu.inst.Sh64() };
	const uint32_t me{ ppu.inst.Me64() };
	const uint64_t r{ std::rotl(gpr[rs], static_cast<int32_t>(sh)) & rot::mask64(0, me) };

	gpr[ra] = r;
	cr::updateRc(ppu, r);
}

void
rldic(PPUThread& ppu) {
	DEFINE_OPS(ra, rs);
	auto& gpr{ ppu.reg.gpr };
	const uint32_t sh{ ppu.inst.Sh64() };
	const uint32_t mb{ ppu.inst.Mb64() };
	const uint64_t r{ std::rotl(gpr[rs], static_cast<int32_t>(sh)) & rot::mask64(mb, 63 - sh) };

	gpr[ra] = r;
	cr::updateRc(ppu, r);
}

void
rldimi(PPUThread& ppu) {
	DEFINE_OPS(ra, rs);
	auto& gpr{ ppu.reg.gpr };
	const uint32_t sh{ ppu.inst.Sh64() };
	const uint32_t mb{ ppu.inst.Mb64() };
	const uint64_t m{ rot::mask64(mb, 63 - sh) };
	const uint64_t r{ (std::rotl(gpr[rs], static_cast<int32_t>(sh)) & m) | (gpr[ra] & ~m) };

	gpr[ra] = r;
	cr::updateRc(ppu, r);
}

void
rldcl(PPUThread& ppu) {
	DEFINE_OPS(ra, rs, rb);
	auto& gpr{ ppu.reg.gpr };
	const uint32_t n{ static_cast<uint32_t>(gpr[rb] & 0x3F) };
	const uint32_t mb{ ppu.inst.Mb64() };
	const uint64_t r{ std::rotl(gpr[rs], static_cast<int32_t>(n)) & rot::mask64(mb, 63) };

	gpr[ra] = r;
	cr::updateRc(ppu, r);
}

void
rldcr(PPUThread& ppu) {
	DEFINE_OPS(ra, rs, rb);
	auto& gpr{ ppu.reg.gpr };
	const uint32_t n{ static_cast<uint32_t>(gpr[rb] & 0x3F) };
	const uint32_t me{ ppu.inst.Me64() };
	const uint64_t r{ std::rotl(gpr[rs], static_cast<int32_t>(n)) & rot::mask64(0, me) };

	gpr[ra] = r;
	cr::updateRc(ppu, r);
}

void
slw(PPUThread& ppu) {
	DEFINE_OPS(ra, rs, rb);
	auto& gpr{ ppu.reg.gpr };

	const uint32_t shift{ static_cast<uint32_t>(gpr[rb] & 0x3F) };
	const uint32_t source{ static_cast<uint32_t>(gpr[rs]) };

	const uint32_t result{
		(shift & 0x20)
			? 0
			: static_cast<uint32_t>(source << shift)
	};

	gpr[ra] = result;

	cr::updateRc(ppu, result);
}

void
srw(PPUThread& ppu) {
	DEFINE_OPS(ra, rs, rb);
	auto& gpr{ ppu.reg.gpr };

	const uint32_t shift{ static_cast<uint32_t>(gpr[rb] & 0x3F) };
	const uint32_t source{ static_cast<uint32_t>(gpr[rs]) };

	const uint32_t result{
		(shift & 0x20)
			? 0
			: source >> shift
	};

	gpr[ra] = result;

	cr::updateRc(ppu, result);
}

void
sld(PPUThread& ppu) {
	DEFINE_OPS(ra, rs, rb);
	auto& gpr{ ppu.reg.gpr };

	const uint32_t shift{ static_cast<uint32_t>(gpr[rb] & 0x7F) };
	const uint64_t source{ gpr[rs] };

	const uint64_t result{
		(shift & 0x40)
			? 0
			: source << shift
	};

	gpr[ra] = result;

	cr::updateRc(ppu, result);
}

void
srd(PPUThread& ppu) {
	DEFINE_OPS(ra, rs, rb);
	auto& gpr{ ppu.reg.gpr };

	const uint32_t shift{ static_cast<uint32_t>(gpr[rb] & 0x7F) };
	const uint64_t source{ gpr[rs] };

	const uint64_t result{
		(shift & 0x40)
			? 0
			: source >> shift
	};

	gpr[ra] = result;

	cr::updateRc(ppu, result);
}

void
sraw(PPUThread& ppu) {
	DEFINE_OPS(ra, rs, rb);
	auto& gpr{ ppu.reg.gpr };

	const uint32_t shift{ static_cast<uint32_t>(gpr[rb] & 0x3F) };
	const uint32_t source{ static_cast<uint32_t>(gpr[rs]) };
	const int32_t signedSource{ static_cast<int32_t>(source) };

	const bool negative{ signedSource < 0 };

	uint32_t result{};
	bool carry{};

	if (shift == 0) {
		result = source;
	}
	else if (shift < 32) {
		const uint32_t mask{ (1u << shift) - 1 };

		carry = negative && ((source & mask) != 0);
		result = static_cast<uint32_t>(signedSource >> shift);
	}
	else {
		carry = negative;
		result = negative ? 0xFFFFFFFFu : 0;
	}

	xer::setCA(ppu, carry);

	const int64_t extendedResult{
		static_cast<int64_t>(static_cast<int32_t>(result))
	};

	gpr[ra] = static_cast<uint64_t>(extendedResult);

	cr::updateRc(ppu, gpr[ra]);
}

void
srawi(PPUThread& ppu) {
	DEFINE_OPS(ra, rs, sh);
	auto& gpr{ ppu.reg.gpr };

	const uint32_t shift{ static_cast<uint32_t>(sh) & 0x1F };
	const uint32_t source{ static_cast<uint32_t>(gpr[rs]) };
	const int32_t signedSource{ static_cast<int32_t>(source) };

	const bool negative{ signedSource < 0 };

	uint32_t result{};
	bool carry{};

	if (shift == 0) {
		result = source;
	}
	else {
		const uint32_t mask{ (1u << shift) - 1 };

		carry = negative && ((source & mask) != 0);
		result = static_cast<uint32_t>(signedSource >> shift);
	}

	xer::setCA(ppu, carry);

	const int64_t extendedResult{
		static_cast<int64_t>(static_cast<int32_t>(result))
	};

	gpr[ra] = static_cast<uint64_t>(extendedResult);

	cr::updateRc(ppu, gpr[ra]);
}

void
srad(PPUThread& ppu) {
	DEFINE_OPS(ra, rs, rb);
	auto& gpr{ ppu.reg.gpr };

	const uint32_t shift{ static_cast<uint32_t>(gpr[rb] & 0x7F) };
	const uint64_t source{ gpr[rs] };
	const int64_t signedSource{ static_cast<int64_t>(source) };

	const bool negative{ signedSource < 0 };

	uint64_t result{};
	bool carry{};

	if (shift == 0) {
		result = source;
	}
	else if (shift < 64) {
		const uint64_t mask{ (1ull << shift) - 1 };

		carry = negative && ((source & mask) != 0);
		result = static_cast<uint64_t>(signedSource >> shift);
	}
	else {
		carry = negative;
		result = negative ? 0xFFFFFFFFu : 0;
	}

	xer::setCA(ppu, carry);

	gpr[ra] = result;

	cr::updateRc(ppu, gpr[ra]);
}

void
sradi(PPUThread& ppu) {
	DEFINE_OPS(ra, rs, sh);
	auto& gpr{ ppu.reg.gpr };

	const uint32_t shift{ static_cast<uint32_t>(sh) & 0x3F };
	const uint64_t source{ gpr[rs] };
	const int64_t signedSource{ static_cast<int64_t>(source) };

	const bool negative{ signedSource < 0 };

	uint64_t result{};
	bool carry{};

	if (shift == 0) {
		result = source;
	}
	else {
		const uint64_t mask{ (1ull << shift) - 1 };

		carry = negative && ((source & mask) != 0);
		result = static_cast<uint64_t>(signedSource >> shift);
	}

	xer::setCA(ppu, carry);

	gpr[ra] = result;

	cr::updateRc(ppu, gpr[ra]);
}

#pragma endregion
#pragma region move to/from system registers
void
mtspr(PPUThread& ppu) {
	DEFINE_OPS(spr, rs);
	auto& gpr{ ppu.reg.gpr };
	const uint64_t n{ ppu.inst.Spr() };
	constexpr uint64_t XER_MASK{ 0xE000007Full };

	switch (n) {
	case 1:   ppu.reg.xer = gpr[rs] & XER_MASK; break;
	case 8:   ppu.reg.lr = gpr[rs]; break;
	case 9:   ppu.reg.ctr = gpr[rs]; break;
	case 256: ppu.reg.vrsave = static_cast<uint32_t>(gpr[rs]); break;
	default: break;
	}
}

void
mfspr(PPUThread& ppu) {
	DEFINE_OPS(rd, spr);
	auto& gpr{ ppu.reg.gpr };
	const uint64_t n{ ppu.inst.Spr() };
	constexpr uint64_t XER_MASK{ 0xE000007Full };

	switch (n) {
	case 1:   gpr[rd] = ppu.reg.xer & XER_MASK; break;
	case 8:   gpr[rd] = ppu.reg.lr; break;
	case 9:   gpr[rd] = ppu.reg.ctr; break;
	case 256: gpr[rd] = ppu.reg.vrsave; break;
	default: break;
	}
}

void
mtcrf(PPUThread& ppu) {
	DEFINE_OPS(crm, rs);
	auto& gpr{ ppu.reg.gpr };

	uint32_t mask{ 0 };
	for (uint32_t i{ 0 }; i < 8; ++i) {
		if (crm & (0x80u >> i)) {
			mask |= 0xFu << (28 - 4 * i);
		}
	}

	const uint32_t value{ static_cast<uint32_t>(gpr[rs]) };
	ppu.reg.cr = (ppu.reg.cr & ~mask) | (value & mask);
}

void
mfcr(PPUThread& ppu) {
	DEFINE_OPS(rd);
	ppu.reg.gpr[rd] = static_cast<uint64_t>(ppu.reg.cr);
}

#pragma endregion
}

namespace memory {
void//TODO: Not correct?
sync(PPUThread& ppu) {
	std::atomic_thread_fence(std::memory_order_seq_cst);
}

void//TODO: Not correct?
isync(PPUThread& ppu) {
	std::atomic_thread_fence(std::memory_order_seq_cst);
}
}

namespace misc {
void
mftb(PPUThread& ppu) {
	DEFINE_OPS(rt, tbr);

	const uint64_t tb{ ppu.reg.timeBase };

	switch (tbr) {
	case 268: ppu.reg.gpr[rt] = tb; break;                                // full TB
	case 269: ppu.reg.gpr[rt] = static_cast<uint32_t>(tb >> 32); break;   // TBU
	default:  ppu.reg.gpr[rt] = 0; break;
	}
}
}

constexpr static instructionOp insts[static_cast<uint32_t>(InstMnemonic::Vaddubm)]{
	nullptr,	//0
	fixedp::tdi,	//1
	fixedp::twi,	//2
	fixedp::mulli,	//3
	fixedp::subfic,	//4
	fixedp::cmpli,	//5
	fixedp::cmpi,	//6
	fixedp::addic,	//7
	fixedp::addicd,	//8
	fixedp::addi,	//9
	fixedp::addis,	//10
	branch::bc,		//11
	branch::sc,		//12
	branch::b,		//13
	fixedp::rlwimi,	//14
	fixedp::rlwinm,	//15
	fixedp::rlwnm,	//16
	fixedp::ori,	//17
	fixedp::oris,	//18
	fixedp::xori,	//19
	fixedp::xoris,	//20
	fixedp::andi,	//21
	fixedp::andis,	//22
	fixedp::lwz,	//23
	fixedp::lwzu,	//24
	fixedp::lbz,	//25
	fixedp::lbzu,	//26
	fixedp::stw,	//27
	fixedp::stwu,	//28
	fixedp::stb,	//29
	fixedp::stbu,	//30
	fixedp::lhz,	//31
	fixedp::lhzu,	//32
	fixedp::lha,	//33
	fixedp::lhau,	//34
	fixedp::sth,	//35
	fixedp::sthu,	//36
	fixedp::lmw,	//37
	fixedp::stmw,	//38
	nullptr,	//39
	nullptr,	//40
	nullptr,	//41
	nullptr,	//42
	nullptr,	//43
	nullptr,	//44
	nullptr,	//45
	nullptr,	//46
	fixedp::ld,		//47
	fixedp::ldu,	//48
	fixedp::lwa,	//49
	fixedp::std,	//50
	fixedp::stdu,	//51
	nullptr,	//52
	branch::bclr,	//53
	branch::crnor,	//54
	branch::crandc,	//55
	branch::crxor,	//56
	branch::crnand,	//57
	branch::crand,	//58
	branch::creqv,	//59
	branch::crorc,	//60
	branch::cror,	//61
	branch::bcctr,	//62
	fixedp::rldicl,	//63
	fixedp::rldicr,	//64
	fixedp::rldic,	//65
	fixedp::rldimi,	//66
	fixedp::rldcl,	//67
	fixedp::rldcr,	//68
	fixedp::cmp,	//69
	fixedp::cmpl,	//70
	fixedp::tw,	//71
	fixedp::td,	//72
	fixedp::lbzx,	//73
	fixedp::lbzux,	//74
	fixedp::lhzx,	//75
	fixedp::lhzux,	//76
	fixedp::lhax,	//77
	fixedp::lhaux,	//78
	fixedp::lwzx,	//79
	fixedp::lwzux,	//80
	fixedp::lwax,	//81
	fixedp::lwaux,	//82
	fixedp::ldx,	//83
	fixedp::ldux,	//84
	fixedp::stbx,	//85
	fixedp::stbux,	//86
	fixedp::sthx,	//87
	fixedp::sthux,	//88
	fixedp::stwx,	//89
	fixedp::stwux,	//90
	fixedp::stdx,	//91
	fixedp::stdux,	//92
	fixedp::lhbrx,	//93
	fixedp::lwbrx,	//94
	fixedp::sthbrx,	//95
	fixedp::stwbrx,	//96
	nullptr,	//97
	nullptr,	//98
	nullptr,	//99
	nullptr,	//100
	fixedp::add,	//101
	fixedp::addc,	//102
	fixedp::adde,	//103
	fixedp::addme,	//104
	fixedp::addze,	//105
	fixedp::subf,	//106
	fixedp::subfc,	//107
	fixedp::subfe,	//108
	fixedp::subfme,	//109
	fixedp::subfze,	//110
	fixedp::neg,	//111
	fixedp::mullw,	//112
	fixedp::mulld,	//113
	fixedp::mulhw,	//114
	fixedp::mulhwu,	//115
	fixedp::mulhd,	//116
	fixedp::mulhdu,	//117
	fixedp::divw,	//118
	fixedp::divwu,	//119
	fixedp::divd,	//120
	fixedp::divdu,	//121
	fixedp::andx,	//122
	fixedp::andc,	//123
	fixedp::orx,	//124
	fixedp::orc,	//125
	fixedp::xorx,	//126
	fixedp::nand,	//127
	fixedp::nor,	//128
	fixedp::eqv,	//129
	fixedp::extsb,	//130
	fixedp::extsh,	//131
	fixedp::extsw,	//132
	fixedp::cntlzw,	//133
	fixedp::cntlzd,	//134
	fixedp::slw,	//135
	fixedp::srw,	//136
	fixedp::sraw,	//137
	fixedp::srawi,	//138
	fixedp::sld,	//139
	fixedp::srd,	//140
	fixedp::srad,	//141
	fixedp::sradi,	//142
	fixedp::mfspr,	//143
	fixedp::mtspr,	//144
	fixedp::mfcr,	//145
	fixedp::mtcrf,	//146
	nullptr,	//147
	nullptr,	//148
	nullptr,	//149
	nullptr,	//150
	nullptr,	//151
	nullptr,	//152
	nullptr,	//153
	nullptr,	//154
	nullptr,	//155
	nullptr,	//156
	nullptr,	//157
	nullptr,	//158
	nullptr,	//159
	nullptr,	//160
	nullptr,	//161
	nullptr,	//162
	nullptr,	//163
	nullptr,	//164
	nullptr,	//165
	nullptr,	//166
	nullptr,	//167
	nullptr,	//168
	nullptr,	//169
	nullptr,	//170
	nullptr,	//171
	nullptr,	//172
	nullptr,	//173
	nullptr,	//174
	nullptr,	//175
	nullptr,	//176
	nullptr,	//177
	nullptr,	//178
	nullptr,	//179
	nullptr,	//180
	nullptr,	//181
	nullptr,	//182
	nullptr,	//183
	nullptr,	//184
	nullptr,	//185
	nullptr,	//186
	nullptr,	//187
	nullptr,	//188
	nullptr,	//189
	nullptr,	//190
	nullptr,	//191
	nullptr,	//192
	nullptr,	//193
	nullptr,	//194
	nullptr,	//195
	nullptr,	//196
	nullptr,	//197
	memory::sync,	//198
	memory::isync,	//199
	atomic::lwarx,	//200
	atomic::ldarx,	//201
	atomic::stwcx,	//202
	atomic::stdcx,	//203
	nullptr,	//204
	nullptr,	//205
	nullptr,	//206
	nullptr,	//207
	nullptr,	//208
	nullptr,	//209
	nullptr,	//210
	nullptr,	//211
	misc::mftb,		//212
	nullptr,	//213
	nullptr,	//214
	nullptr,	//215
	nullptr,	//216
};

// VMX handlers live in PPUVmx.cpp
static_assert(static_cast<size_t>(InstMnemonic::Vaddubm) == _countof(insts));

bool
PPUCycle(
	PPUThread& ppu) {
	ppu.cia = ppu.reg.pc;
	ppu.inst = ppu.guestMem->Read32(ppu.cia);

	ppu.trace[ppu.traceCount++ & (PPUThread::kTraceSize - 1)] =
		PPUTraceEntry{ ppu.cia, ppu.inst.raw };

	const bool isHleCall{ ppu.inst.opcd == 1 };
	const uint32_t hleIndex{ ppu.inst.raw & 0x03FFFFFF };

#if 1
	//PrintInstruction(ppu);
	static PPUInstructionLogger logger{};
	if (!logger.isOpen()) logger.open("codeDump.txt");

	logger.log(ppu.cia, ppu.inst.raw, ppu);

	//if (ppu.reg.pc == 0x005EB260) {
	//	const uint32_t allocator =
	//		static_cast<uint32_t>(ppu.reg.gpr[3]);

	//	for (uint32_t offset = 0; offset < 64; offset += 4) {
	//		printf("+%03X: %08X\n",
	//			offset,
	//			ppu.guestMem->Read32(allocator + offset));
	//	}

	//	printf("Synchronization area:\n");

	//	for (uint32_t offset = 448; offset < 464; offset += 4) {
	//		printf("+%03X: %08X\n",
	//			offset,
	//			ppu.guestMem->Read32(allocator + offset));
	//	}
	//}
#endif

	ppu.reg.pc = ppu.cia + 4;

	if (isHleCall) {
		return ppu.process->mPrx.CallHle(hleIndex, ppu);
	}

	if (!DecodeInstruction(ppu.inst, ppu.instData)) {
		printf("Failed to decode instruction!\n");
		PPUDump(ppu);
		return false;
	}

	PPUFetchOperands(ppu);

	const InstMnemonic mnemonic{ ppu.instData.mnemonic };
	const instructionOp op{ mnemonic >= InstMnemonic::Vaddubm
		? GetVmxOp(mnemonic)
		: insts[static_cast<uint32_t>(mnemonic)] };
	if (!op) {
		printf("Above instruction is not implemented!");
		PPUDump(ppu);
		return false;
	}

	op(ppu);
	++ppu.reg.timeBase;

	if (ppu.exitReq) {
		PPUDump(ppu);
		return false;
	}
	
	if (ppu.memAccess) {
		printf("Invalid memory access!\n");
		PPUDump(ppu);
		return false;
	}

	return true;
}
