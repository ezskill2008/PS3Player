#include <PS3Player/Emu/PPU/PPU.h>
#include <PS3Player/Emu/PPU/PPUFetch.h>
#include <PS3Player/Emu/PPU/PPUFpu.h>
#include <PS3Player/Emu/PPU/PPUVmx.h>
#include <PS3Player/LV2/Kernel/Syscall.h>
#include <PS3Player/Emu/Process.h>
#include <PS3Player/DissAsm/DissAsm.h>

#include <array>
#include <tuple>
#include <utility>
#include <cstddef>
#include <cstring>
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
	if (!ppu.inst.rc)
		return;

	const int64_t value{ std::bit_cast<int64_t>(r) };

	uint8_t bits{
		value < 0 ? CR_LT :
		value > 0 ? CR_GT :
					CR_EQ
	};

	if (ppu.reg.xer & XER_SO)
		bits |= CR_SO;

	setCRField(ppu, 0, bits);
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

	cr::updateRc(ppu, crValue);
}

inline void
addExtended(
	PPUThread& ppu,
	uint64_t rd,
	uint64_t x,
	uint64_t y,
	uint8_t cin,
	bool updateCA = true) {

	uint64_t r{ 0 };
	const uint8_t cout{ _addcarry_u64(cin, x, y, &r) };

	ppu.reg.gpr[rd] = r;

	if (updateCA) {
		xer::setCA(ppu, cout != 0);
	}

	finishXo(ppu, static_cast<int64_t>(r),
		(((x ^ r) & (y ^ r)) >> 63) != 0);
}
}

enum class AddrForm { D, DS, X };

template<AddrForm Form, bool Update>
inline uint64_t
effaddr(const PPUThread& ppu) {
	const uint32_t ra{ ppu.inst.ra.Get() };
	const uint64_t base{ (!Update && ra == 0) ? 0 : ppu.reg.gpr[ra] };

	// Signed displacements are sign-extended by the conversion to uint64_t.
	if constexpr (Form == AddrForm::X)
		return base + ppu.reg.gpr[ppu.inst.rb.Get()];
	else if constexpr (Form == AddrForm::DS)
		return base + static_cast<uint64_t>(ppu.inst.DispDS());
	else
		return base + static_cast<uint64_t>(ppu.inst.simm.Get());
}

namespace atomic {
#pragma region load and reserve / store conditional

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
	uint32_t ea{ static_cast<uint32_t>(effaddr<AddrForm::X, false>(ppu)) };
	if (!ea) return;

	if (!ppu.guestMem->IsCommitted(ea, 4)) {
		ppu.memAccess = 1;
		return;
	}

	const uint32_t v{ ppu.guestMem->Read32(ea) };

	ppu.resAddr = ea;
	ppu.resValue = v;
	ppu.resValid = true;
	ppu.reg.gpr[rd] = v;
}

void
ldarx(PPUThread& ppu) {
	DEFINE_OPS(rd, ra, rb);
	uint32_t ea{ static_cast<uint32_t>(effaddr<AddrForm::X, false>(ppu)) };
	if (!ea) return;

	if (!ppu.guestMem->IsCommitted(ea, 8)) {
		ppu.memAccess = 1;
		return;
	}

	const uint64_t v{ ppu.guestMem->Read64(ea) };

	ppu.resAddr = ea;
	ppu.resValue = v;
	ppu.resValid = true;
	ppu.reg.gpr[rd] = v;
}

void
stwcx(PPUThread& ppu) {
	DEFINE_OPS(rs, ra, rb);
	uint32_t ea{ static_cast<uint32_t>(effaddr<AddrForm::X, false>(ppu)) };
	if (!ea) return;

	bool success{ false };

	if (ppu.resValid && ppu.resAddr == ea) {
		// Guest memory is stored big endian, so swap the values to host layout and
		// let the host do an atomic compare-exchange against the value lwarx saw.
		volatile long* p{ reinterpret_cast<volatile long*>(ppu.guestMem->Base() + ea) };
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
	uint32_t ea{ static_cast<uint32_t>(effaddr<AddrForm::X, false>(ppu)) };
	if (!ea) return;

	bool success{ false };

	if (ppu.resValid && ppu.resAddr == ea) {
		volatile int64_t* p{ reinterpret_cast<volatile int64_t*>(ppu.guestMem->Base() + ea) };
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

template<auto Op>
void
crLogical(PPUThread& ppu) {
	const bool a{ cr::getCRBit(ppu, static_cast<uint32_t>(ppu.inst.crba.Get())) };
	const bool b{ cr::getCRBit(ppu, static_cast<uint32_t>(ppu.inst.crbb.Get())) };
	printf("cr\n");
	cr::setCRBit(ppu, static_cast<uint32_t>(ppu.inst.crbd.Get()), Op(a, b));
}

void
mcrf(PPUThread& ppu) {
	cr::setCRField(ppu, ppu.inst.crfd.Get(), cr::getCRField(ppu, ppu.inst.crfs.Get()));
}
#pragma endregion
}

namespace fixedp {
template<typename T, AddrForm Form, bool Update = false>
void
load(PPUThread& ppu) {
	auto& gpr{ ppu.reg.gpr };
	const uint64_t ea{ effaddr<Form, Update>(ppu) };
	const uint32_t addr{ static_cast<uint32_t>(ea) };

	if (!ppu.guestMem->IsCommitted(addr, sizeof(T))) {
		ppu.memAccess = 1;
		return;
	}

	const T value{ ppu.guestMem->Load<T>(addr) };
	gpr[ppu.inst.rd.Get()] = static_cast<uint64_t>(value);

	if constexpr (Update) gpr[ppu.inst.ra.Get()] = ea;
}

template<typename T, AddrForm Form, bool Update = false>
void
store(PPUThread& ppu) {
	auto& gpr{ ppu.reg.gpr };
	const uint64_t ea{ effaddr<Form, Update>(ppu) };
	const uint32_t addr{ static_cast<uint32_t>(ea) };

	if (!ppu.guestMem->IsCommitted(addr, sizeof(T))) {
		ppu.memAccess = 1;
		return;
	}

	ppu.guestMem->Store(addr, static_cast<T>(gpr[ppu.inst.rs.Get()]));

	if constexpr (Update) gpr[ppu.inst.ra.Get()] = ea;
}

template<typename T>
T byteswap(T value) {
	if constexpr (sizeof(T) == 1) return value;
	else if constexpr (sizeof(T) == 2) return _byteswap_ushort(value);
	else if constexpr (sizeof(T) == 3) return _byteswap_ulong(value);
	else return static_cast<T>(_byteswap_uint64(value));
}

template<typename T>
void
loadbr(PPUThread& ppu) {
	auto& gpr{ ppu.reg.gpr };
	const uint64_t ea{ effaddr<AddrForm::X, false>(ppu) };
	const uint32_t addr{ static_cast<uint32_t>(ea) };

	if (!ppu.guestMem->IsCommitted(addr, sizeof(T))) {
		ppu.memAccess = 1;
		return;
	}

	const T value{ byteswap(ppu.guestMem->Load<T>(addr)) };
	gpr[ppu.inst.rd.Get()] = static_cast<uint64_t>(value);
}

template<typename T>
void
storebr(PPUThread& ppu) {
	auto& gpr{ ppu.reg.gpr };
	const uint64_t ea{ effaddr<AddrForm::X, false>(ppu) };
	const uint32_t addr{ static_cast<uint32_t>(ea) };

	if (!ppu.guestMem->IsCommitted(addr, sizeof(T))) {
		ppu.memAccess = 1;
		return;
	}

	ppu.guestMem->Store(addr, static_cast<T>(byteswap(gpr[ppu.inst.rs.Get()])));
}

template<auto Op>
void
logical(PPUThread& ppu) {
	auto& gpr{ ppu.reg.gpr };
	const uint64_t r{ Op(gpr[ppu.inst.rs.Get()], gpr[ppu.inst.rb.Get()]) };

	gpr[ppu.inst.ra.Get()] = r;
	cr::updateRc(ppu, r);
}

template<auto Op, uint32_t Shift>
void
logicalImm(PPUThread& ppu) {
	auto& gpr{ ppu.reg.gpr };
	const uint64_t imm{ uint64_t{ ppu.inst.uimm.Get() } << Shift };
	const uint64_t r{ Op(gpr[ppu.inst.rs.Get()], imm) };

	gpr[ppu.inst.ra.Get()] = r;
	cr::updateRc(ppu, r);
}

void
neg(PPUThread& ppu) {
	const auto& inst{ ppu.inst };
	arith::addExtended(ppu, inst.rd, ~ppu.reg.gpr[inst.ra], 0, 1, false);
}

void
mulli(PPUThread& ppu) {
	const auto& inst{ ppu.inst };

	const int64_t imm{
		static_cast<int16_t>(inst.simm)
	};

	ppu.reg.gpr[inst.rd] =
		ppu.reg.gpr[inst.ra] * static_cast<uint64_t>(imm);
}

template<bool Neg, bool Shifted, bool UpdateCA, bool Record>
void
addSubImm(PPUThread& ppu) {
	const auto& inst{ ppu.inst };
	const auto& gpr{ ppu.reg.gpr };

	const uint64_t a{ inst.ra ? gpr[inst.ra] : 0 };
	uint64_t b{ static_cast<uint64_t>(static_cast<int64_t>(
			static_cast<int16_t>(inst.simm))) };

	if constexpr (Shifted) {
		b <<= 16;
	}

	if constexpr (Neg) {
		arith::addExtended(ppu, inst.rd, ~a, b, 1, UpdateCA);
	}
	else {
		arith::addExtended(ppu, inst.rd, a, b, 0, UpdateCA);
	}

	if constexpr (Record) {
		cr::updateRc(ppu, gpr[inst.rd]);
	}
}

template<bool Neg, bool updateCA = true>
void
addSub(PPUThread& ppu) {
	const auto& inst{ ppu.inst };
	const auto& gpr{ ppu.reg.gpr };

	if constexpr (Neg) {
		arith::addExtended(ppu,
			inst.rd,
			~gpr[inst.ra],
			gpr[inst.rb],
			1,
			updateCA);
	}
	else {
		arith::addExtended(ppu,
			inst.rd,
			gpr[inst.ra],
			gpr[inst.rb],
			0,
			updateCA);
	}
}

template<bool Neg, uint64_t Imm, bool UseCA = false>
void
addSubImmReg(PPUThread& ppu) {
	const auto& inst{ ppu.inst };
	const auto& gpr{ ppu.reg.gpr };

	const uint8_t cin{
		UseCA ? xer::getCA(ppu) : static_cast<uint8_t>(Neg)
	};

	if constexpr (Neg) {
		arith::addExtended(ppu,
			inst.rd,
			~gpr[inst.ra],
			Imm,
			cin);
	}
	else {
		arith::addExtended(ppu,
			inst.rd,
			gpr[inst.ra],
			Imm,
			cin);
	}
}

template<bool Signed, bool High = false, bool CheckOverflow = false>
void
mul32(PPUThread& ppu) {
	const auto& inst{ ppu.inst };
	auto& gpr{ ppu.reg.gpr };

	uint64_t r{};

	if constexpr (Signed) {
		const int64_t a{ static_cast<int32_t>(gpr[inst.ra]) };
		const int64_t b{ static_cast<int32_t>(gpr[inst.rb]) };
		const int64_t product{ a * b };

		if constexpr (High) {
			r = static_cast<uint64_t>(product >> 32);
		}
		else {
			r = static_cast<uint32_t>(product);
		}

		if constexpr (CheckOverflow) {
			gpr[inst.rd] = r;

			arith::finishXo(ppu, static_cast<int32_t>(r),
				product != static_cast<int64_t>(static_cast<int32_t>(product)));
		}
		else {
			gpr[inst.rd] = r;
			cr::updateRc(ppu, r);
		}
	}
	else {
		const uint64_t a{ static_cast<uint32_t>(gpr[inst.ra]) };
		const uint64_t b{ static_cast<uint32_t>(gpr[inst.rb]) };

		const uint64_t product{ a * b };

		if constexpr (High) {
			r = product >> 32;
		}
		else {
			r = static_cast<uint32_t>(product);
		}

		gpr[inst.rd] = r;
		cr::updateRc(ppu, r);
	}
}

template<bool Signed, bool High = false, bool CheckOverflow = false>
void
mul64(PPUThread& ppu) {
	const auto& inst{ ppu.inst };
	auto& gpr{ ppu.reg.gpr };

	uint64_t hi{};

	if constexpr (Signed) {
		const int64_t lo{
			_mul128(
				static_cast<int64_t>(gpr[inst.ra]),
				static_cast<int64_t>(gpr[inst.rb]),
				reinterpret_cast<int64_t*>(&hi))
		};

		if constexpr (High) {
			// The high half is signed.
			int64_t signedHi{};
			_mul128(
				static_cast<int64_t>(gpr[inst.ra]),
				static_cast<int64_t>(gpr[inst.rb]),
				&signedHi);

			gpr[inst.rd] = static_cast<uint64_t>(signedHi);
		}
		else {
			gpr[inst.rd] = static_cast<uint64_t>(lo);

			if constexpr (CheckOverflow) {
				arith::finishXo(ppu, lo, hi != (lo >> 63));
				return;
			}
		}
	}
	else {
		const uint64_t lo{
			_umul128(gpr[inst.ra], gpr[inst.rb], &hi)
		};

		if constexpr (High) {
			gpr[inst.rd] = hi;
		}
		else {
			gpr[inst.rd] = lo;
		}
	}

	cr::updateRc(ppu, gpr[inst.rd]);
}

template<bool Signed, bool Word>
void
div(PPUThread& ppu) {
	const auto& inst{ ppu.inst };
	auto& gpr{ ppu.reg.gpr };

	bool ov{};
	uint64_t r{};

	if constexpr (Word) {
		if constexpr (Signed) {
			const int32_t a{ static_cast<int32_t>(gpr[inst.ra]) };
			const int32_t b{ static_cast<int32_t>(gpr[inst.rb]) };

			ov = b == 0 || (a == INT32_MIN && b == -1);

			if (!ov) {
				r = static_cast<uint32_t>(a / b);
			}

			r = static_cast<uint64_t>(
				static_cast<int64_t>(static_cast<int32_t>(r)));
		}
		else {
			const uint32_t a{ static_cast<uint32_t>(gpr[inst.ra]) };
			const uint32_t b{ static_cast<uint32_t>(gpr[inst.rb]) };

			ov = b == 0;
			r = ov ? 0 : a / b;
		}
	}
	else {
		if constexpr (Signed) {
			const int64_t a{ static_cast<int64_t>(gpr[inst.ra]) };
			const int64_t b{ static_cast<int64_t>(gpr[inst.rb]) };

			ov = b == 0 || (a == INT64_MIN && b == -1);
			r = ov ? 0 : static_cast<uint64_t>(a / b);
		}
		else {
			const uint64_t a{ gpr[inst.ra] };
			const uint64_t b{ gpr[inst.rb] };

			ov = b == 0;
			r = ov ? 0 : a / b;
		}
	}

	gpr[inst.rd] = r;
	arith::finishXo(ppu, static_cast<int64_t>(r), ov);
}

template<typename T>
void
extendSign(PPUThread& ppu) {
	DEFINE_OPS(ra, rs);
	auto& gpr{ ppu.reg.gpr };
	const uint64_t r{ static_cast<uint64_t>(static_cast<int64_t>(static_cast<T>(gpr[rs]))) };

	gpr[ra] = r;

	cr::updateRc(ppu, r);
}

template<typename T, bool Immediate = false>
void
trap(PPUThread& ppu) {
	using S = std::make_signed_t<T>;

	const auto& gpr{ ppu.reg.gpr };
	const uint32_t to{ ppu.inst.to.Get() };

	const T a{ static_cast<T>(gpr[ppu.inst.ra.Get()]) };
	T b{};

	// simm is signed, so converting it to T sign-extends it.
	if constexpr (Immediate) b = static_cast<T>(ppu.inst.simm.Get());
	else b = static_cast<T>(gpr[ppu.inst.rb.Get()]);

	const S sa{ static_cast<S>(a) };
	const S sb{ static_cast<S>(b) };

	if (((to & 0x10) && sa < sb) ||
		((to & 0x08) && sa > sb) ||
		((to & 0x04) && a == b) ||
		((to & 0x02) && a < b) ||
		((to & 0x01) && a > b)) {
		printf("Trap hit at CIA 0x%08X\n", ppu.cia);
		ppu.exitReq = 1;
	}
}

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
#pragma region string, byte reversed doubleword, cache block
// Moves 'count' bytes between memory and the low words of successive registers,
// most significant byte first, wrapping from r31 to r0.
inline void
moveString(PPUThread& ppu, uint32_t ea, uint32_t count, bool store) {
	if (!count) return;
	if (!ppu.guestMem->IsCommitted(ea, count)) {
		ppu.memAccess = 1;
		return;
	}

	uint32_t r{ ppu.inst.rd.Get() };
	for (uint32_t i{ 0 }; i < count; ++i) {
		const uint32_t shift{ 24 - (i & 3) * 8 };

		if (store) {
			ppu.guestMem->Write8(ea + i, static_cast<uint8_t>(ppu.reg.gpr[r] >> shift));
		}
		else {
			if (!(i & 3)) ppu.reg.gpr[r] = 0;
			ppu.reg.gpr[r] |= static_cast<uint64_t>(ppu.guestMem->Read8(ea + i)) << shift;
		}

		if ((i & 3) == 3) r = (r + 1) & 31;
	}
}

// (RA|0), and (RA|0) + RB
inline uint32_t
baseEa(const PPUThread& ppu) {
	const uint32_t ra{ ppu.inst.ra.Get() };
	return static_cast<uint32_t>(ra == 0 ? 0 : ppu.reg.gpr[ra]);
}

inline uint32_t
indexedEa(const PPUThread& ppu) {
	return baseEa(ppu) + static_cast<uint32_t>(ppu.reg.gpr[ppu.inst.rb.Get()]);
}

inline uint32_t
nbCount(const PPUThread& ppu) {
	const uint32_t nb{ ppu.inst.nb.Get() };
	return nb ? nb : 32;
}

void lswi(PPUThread& ppu) { moveString(ppu, baseEa(ppu), nbCount(ppu), false); }
void stswi(PPUThread& ppu) { moveString(ppu, baseEa(ppu), nbCount(ppu), true); }
void lswx(PPUThread& ppu) { moveString(ppu, indexedEa(ppu), static_cast<uint32_t>(ppu.reg.xer & 0x7F), false); }
void stswx(PPUThread& ppu) { moveString(ppu, indexedEa(ppu), static_cast<uint32_t>(ppu.reg.xer & 0x7F), true); }

void
ldbrx(PPUThread& ppu) {
	const uint32_t ea{ indexedEa(ppu) };
	if (!ppu.guestMem->IsCommitted(ea, sizeof(uint64_t))) {
		ppu.memAccess = 1;
		return;
	}
	ppu.reg.gpr[ppu.inst.rd.Get()] = _byteswap_uint64(ppu.guestMem->Read64(ea));
}

void
stdbrx(PPUThread& ppu) {
	const uint32_t ea{ indexedEa(ppu) };
	if (!ppu.guestMem->IsCommitted(ea, sizeof(uint64_t))) {
		ppu.memAccess = 1;
		return;
	}
	ppu.guestMem->Write64(ea, _byteswap_uint64(ppu.reg.gpr[ppu.inst.rs.Get()]));
}

// The Cell PPU's cache block is 128 bytes.
void
dcbz(PPUThread& ppu) {
	const uint32_t ea{ indexedEa(ppu) & ~127u };
	if (!ppu.guestMem->IsCommitted(ea, 128)) {
		ppu.memAccess = 1;
		return;
	}
	std::memset(ppu.guestMem->Base() + ea, 0, 128);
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
		result = negative ? ~0ull : 0;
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

void
mcrxr(PPUThread& ppu) {
	const uint32_t bits{ static_cast<uint32_t>(ppu.reg.xer >> 28) & 0xF };	// SO OV CA 0
	cr::setCRField(ppu, ppu.inst.crfd.Get(), static_cast<uint8_t>(bits));
	ppu.reg.xer &= ~0xF0000000ull;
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

void
eieio(PPUThread&) {
	std::atomic_thread_fence(std::memory_order_seq_cst);
}

// dcbf, dcbst, dcbt, dcbtst, icbi: nothing to do without an emulated cache.
// A recompiler must invalidate translated blocks on icbi.
void
cacheHint(PPUThread&) {}
}

namespace misc {
// eciwx / ecowx: external control is not available to PS3 programs.
void
externalControl(PPUThread& ppu) {
	printf("eciwx/ecowx at CIA 0x%08X\n", ppu.cia);
	ppu.exitReq = 1;
}

void
mftb(PPUThread& ppu) {
	DEFINE_OPS(rt, tbr);

	const uint64_t tb{ ppu.reg.timeBase };

	switch (tbr) {
	case 268:
		ppu.reg.gpr[rt] = static_cast<uint32_t>(tb);
		break;

	case 269:
		ppu.reg.gpr[rt] = static_cast<uint32_t>(tb >> 32);
		break;
	default:  ppu.reg.gpr[rt] = 0; break;
	}
}
}

using InstTable = std::array<instructionOp, static_cast<size_t>(InstMnemonic::Vaddubm)>;

constexpr InstTable
makeInstTable() {
	InstTable t{};
	const auto set{ [&t](InstMnemonic m, instructionOp op) { t[static_cast<size_t>(m)] = op; } };
	using enum InstMnemonic;

	set(Tdi,	fixedp::trap<uint64_t, true>);
	set(Twi,	fixedp::trap<uint32_t, true>);
	set(Mulli,	fixedp::mulli);
	set(Subfic,	fixedp::addSubImm<true,  false, true, false>);
	set(Cmpli,	fixedp::cmpli);
	set(Cmpi,	fixedp::cmpi);
	set(Addic,	fixedp::addSubImm<false, false, true,  false>);
	set(Addicd, fixedp::addSubImm<false, false, true,  true>);
	set(Addi,	fixedp::addSubImm<false, false, false, false>);
	set(Addis,	fixedp::addSubImm<false, true,  false, false>);
	set(Bc,		branch::bc);
	set(Sc,		branch::sc);
	set(B,		branch::b);
	set(Rlwimi, fixedp::rlwimi);
	set(Rlwinm, fixedp::rlwinm);
	set(Rlwnm,	fixedp::rlwnm);
	set(Ori,	fixedp::logicalImm<[](uint64_t s, uint64_t i) { return s | i; }, 0>);
	set(Oris,	fixedp::logicalImm<[](uint64_t s, uint64_t i) { return s | i; }, 16>);
	set(Xori,	fixedp::logicalImm<[](uint64_t s, uint64_t i) { return s ^ i; }, 0>);
	set(Xoris,	fixedp::logicalImm<[](uint64_t s, uint64_t i) { return s ^ i; }, 16>);
	set(Andi,	fixedp::logicalImm<[](uint64_t s, uint64_t i) { return s & i; }, 0>);
	set(Andis,	fixedp::logicalImm<[](uint64_t s, uint64_t i) { return s & i; }, 16>);
	set(Lwz,	fixedp::load<uint32_t, AddrForm::D>);
	set(Lwzu,	fixedp::load<uint32_t, AddrForm::D, true>);
	set(Lbz,	fixedp::load<uint8_t, AddrForm::D>);
	set(Lbzu,	fixedp::load<uint8_t, AddrForm::D, true>);
	set(Stw,	fixedp::store<uint32_t, AddrForm::D>);
	set(Stwu,	fixedp::store<uint32_t, AddrForm::D, true>);
	set(Stb,	fixedp::store<uint8_t, AddrForm::D>);
	set(Stbu,	fixedp::store<uint8_t, AddrForm::D, true>);
	set(Lhz,	fixedp::load<uint16_t, AddrForm::D>);
	set(Lhzu,	fixedp::load<uint16_t, AddrForm::D, true>);
	set(Lha,	fixedp::load<int16_t, AddrForm::D>);
	set(Lhau,	fixedp::load<int16_t, AddrForm::D, true>);
	set(Sth,	fixedp::store<uint16_t, AddrForm::D>);
	set(Sthu,	fixedp::store<uint16_t, AddrForm::D, true>);
	set(Lmw,	fixedp::lmw);
	set(Stmw,	fixedp::stmw);
	set(Ld,		fixedp::load<uint64_t, AddrForm::DS>);
	set(Ldu,	fixedp::load<uint64_t, AddrForm::DS, true>);
	set(Lwa,	fixedp::load<int32_t, AddrForm::DS>);
	set(Std,	fixedp::store<uint64_t, AddrForm::DS>);
	set(Stdu,	fixedp::store<uint64_t, AddrForm::DS, true>);
	set(Mcrf,	branch::mcrf);
	set(Bclr,	branch::bclr);
	set(Crnor,	branch::crLogical < [](bool a, bool b) { return !(a || b); } > );
	set(Crandc,	branch::crLogical < [](bool a, bool b) { return a && !b; } > );
	set(Crxor,	branch::crLogical < [](bool a, bool b) { return a ^ b; } > );
	set(Crnand,	branch::crLogical < [](bool a, bool b) { return !(a && b); } > );
	set(Crand,	branch::crLogical < [](bool a, bool b) { return a && b; } > );
	set(Creqv,	branch::crLogical < [](bool a, bool b) { return !(a ^ b); } > );
	set(Crorc,	branch::crLogical < [](bool a, bool b) { return a || !b; } > );
	set(Cror,	branch::crLogical < [](bool a, bool b) { return a || b; } > );
	set(Bcctr,	branch::bcctr);
	set(Rldicl, fixedp::rldicl);
	set(Rldicr, fixedp::rldicr);
	set(Rldic,	fixedp::rldic);
	set(Rldimi, fixedp::rldimi);
	set(Rldcl,	fixedp::rldcl);
	set(Rldcr,	fixedp::rldcr);
	set(Cmp,	fixedp::cmp);
	set(Cmpl,	fixedp::cmpl);
	set(Tw,		fixedp::trap<uint32_t>);
	set(Td,		fixedp::trap<uint64_t>);
	set(Lbzx,	fixedp::load<uint8_t, AddrForm::X>);
	set(Lbzux,	fixedp::load<uint8_t, AddrForm::X, true>);
	set(Lhzx,	fixedp::load<uint16_t, AddrForm::X>);
	set(Lhzux,	fixedp::load<uint16_t, AddrForm::X, true>);
	set(Lhax,	fixedp::load<int16_t, AddrForm::X>);
	set(Lhaux,	fixedp::load<int16_t, AddrForm::X, true>);
	set(Lwzx,	fixedp::load<uint32_t, AddrForm::X>);
	set(Lwzux,	fixedp::load<uint32_t, AddrForm::X, true>);
	set(Lwax,	fixedp::load<int32_t, AddrForm::X>);
	set(Lwaux,	fixedp::load<int32_t, AddrForm::X, true>);
	set(Ldx,	fixedp::load<uint64_t, AddrForm::X>);
	set(Ldux,	fixedp::load<uint64_t, AddrForm::X, true>);
	set(Stbx,	fixedp::store<uint8_t, AddrForm::X>);
	set(Stbux,	fixedp::store<uint8_t, AddrForm::X, true>);
	set(Sthx,	fixedp::store<uint16_t, AddrForm::X>);
	set(Sthux,	fixedp::store<uint16_t, AddrForm::X, true>);
	set(Stwx,	fixedp::store<uint32_t, AddrForm::X>);
	set(Stwux,	fixedp::store<uint32_t, AddrForm::X, true>);
	set(Stdx,	fixedp::store<uint64_t, AddrForm::X>);
	set(Stdux,	fixedp::store<uint64_t, AddrForm::X, true>);
	set(Lhbrx,	fixedp::loadbr<uint16_t>);
	set(Lwbrx,	fixedp::loadbr<uint32_t>);
	set(Sthbrx,	fixedp::storebr<uint16_t>);
	set(Stwbrx,	fixedp::storebr<uint32_t>);
	set(Lswi,	fixedp::lswi);
	set(Lswx,	fixedp::lswx);
	set(Stswi,	fixedp::stswi);
	set(Stswx,	fixedp::stswx);
	set(Add,	fixedp::addSub<false, false>);
	set(Addc,	fixedp::addSub<false>);
	set(Adde,	fixedp::addSubImmReg<false, 0, true>);
	set(Addme,	fixedp::addSubImmReg<false, ~0ull, true>);
	set(Addze,	fixedp::addSubImmReg<false, 0ull, true>);
	set(Subf,	fixedp::addSub<true, false>);
	set(Subfc,	fixedp::addSub<true, true>);
	set(Subfe,	fixedp::addSubImmReg<true, 0, true>);
	set(Subfme, fixedp::addSubImmReg<true, ~0ull, true>);
	set(Subfze, fixedp::addSubImmReg<true, 0ull, true>);
	set(Neg,	fixedp::neg);
	set(Mullw,	fixedp::mul32<true, false, true>);
	set(Mulld,	fixedp::mul64<true, false, true>);
	set(Mulhw,	fixedp::mul32<true, true>);
	set(Mulhwu,	fixedp::mul32<false, true>);
	set(Mulhd,	fixedp::mul64<true, true>);
	set(Mulhdu,	fixedp::mul64<false, true>);
	set(Divw,	fixedp::div<true, true>);
	set(Divwu,	fixedp::div<false, true>);
	set(Divd,	fixedp::div<true, false>);
	set(Divdu,	fixedp::div<false, false>);
	set(And,	fixedp::logical < [](uint64_t s, uint64_t b) { return   s & b; } > );
	set(Andc,	fixedp::logical < [](uint64_t s, uint64_t b) { return   s & ~b; } > );
	set(Or,		fixedp::logical < [](uint64_t s, uint64_t b) { return   s | b; } > );
	set(Orc,	fixedp::logical < [](uint64_t s, uint64_t b) { return   s | ~b; } > );
	set(Xor,	fixedp::logical < [](uint64_t s, uint64_t b) { return   s ^ b; } > );
	set(Nand,	fixedp::logical < [](uint64_t s, uint64_t b) { return ~(s & b); } > );
	set(Nor,	fixedp::logical < [](uint64_t s, uint64_t b) { return ~(s | b); } > );
	set(Eqv,	fixedp::logical < [](uint64_t s, uint64_t b) { return ~(s ^ b); } > );
	set(Extsb,	fixedp::extendSign<int8_t>);
	set(Extsh,	fixedp::extendSign<int16_t>);
	set(Extsw,	fixedp::extendSign<int32_t>);
	set(Cntlzw, fixedp::cntlzw);
	set(Cntlzd, fixedp::cntlzd);
	set(Slw,	fixedp::slw);
	set(Srw,	fixedp::srw);
	set(Sraw,	fixedp::sraw);
	set(Srawi,	fixedp::srawi);
	set(Sld,	fixedp::sld);
	set(Srd,	fixedp::srd);
	set(Srad,	fixedp::srad);
	set(Sradi,	fixedp::sradi);
	set(Mfspr,	fixedp::mfspr);
	set(Mtspr,	fixedp::mtspr);
	set(Mfcr,	fixedp::mfcr);
	set(Mtcrf,	fixedp::mtcrf);
	set(Mfocrf,	fixedp::mfcr);//TODO: WRONG FUNCTION!
	set(Mtocrf,	fixedp::mtcrf);//TODO: WRONG FUNCTION!
	set(Mcrxr,	fixedp::mcrxr);
	set(Sync,	memory::sync);
	set(Isync,	memory::isync);
	set(Lwarx,	atomic::lwarx);
	set(Ldarx,	atomic::ldarx);
	set(Stwcx,	atomic::stwcx);
	set(Stdcx,	atomic::stdcx);
	set(Dcbf,	memory::cacheHint);
	set(Dcbst,	memory::cacheHint);
	set(Dcbt,	memory::cacheHint);
	set(Dcbtst,	memory::cacheHint);
	set(Dcbz,	fixedp::dcbz);
	set(Icbi,	memory::cacheHint);
	set(Eciwx,	misc::externalControl);
	set(Ecowx,	misc::externalControl);
	set(Mftb,	misc::mftb);
	set(Eieio,	memory::eieio);
	set(Ldbrx,	fixedp::loadbr<uint64_t>);
	set(Stdbrx, fixedp::storebr<uint64_t>);
	set(Popcntb,fixedp::popcntb);

	return t;
}

constexpr static InstTable insts{ makeInstTable() };

bool
PPUCycle(
	PPUThread& ppu) {
	ppu.cia = ppu.reg.pc;
	ppu.inst = ppu.guestMem->Read32(ppu.cia);

	ppu.trace[ppu.traceCount++ & (PPUThread::kTraceSize - 1)] =
		PPUTraceEntry{ ppu.cia, ppu.inst.raw };

	const bool isHleCall{ ppu.inst.opcd == 1 };
	const uint32_t hleIndex{ ppu.inst.raw & 0x03FFFFFF };

#if 0
	//PrintInstruction(ppu);
	static PPUInstructionLogger logger{};
	if (!logger.isOpen()) logger.open("codeDump.txt");

	logger.log(ppu.cia, ppu.inst.raw, ppu);
#endif

	ppu.reg.pc = ppu.cia + 4;

	if (isHleCall) {
		return ppu.process->mPrx.CallHle(hleIndex, ppu);
	}

	if (!DecodeInstruction(ppu.inst, ppu.instData)) {
		printf("Failed to decode instruction!\n");
		return false;
	}

	PPUFetchOperands(ppu);

	const InstMnemonic mnemonic{ ppu.instData.mnemonic };
	instructionOp op{ mnemonic >= InstMnemonic::Vaddubm
		? GetVmxOp(mnemonic)
		: insts[static_cast<uint32_t>(mnemonic)] };
	if (!op) op = GetFpuOp(mnemonic);
	if (!op) {
		printf("Above instruction is not implemented!");
		return false;
	}

	op(ppu);
	++ppu.reg.timeBase;

	if (ppu.exitReq) {
		return false;
	}

	if (ppu.memAccess) {
		printf("Invalid memory access!\n");
		return false;
	}

	return true;
}
