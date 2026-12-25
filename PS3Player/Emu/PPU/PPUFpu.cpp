#include <PS3Player/Emu/PPU/PPUFpu.h>

#include <immintrin.h>

#include <bit>
#include <cmath>
#include <limits>

#ifdef _MSC_VER
#pragma fenv_access(on)		// the handlers change rounding mode and read exception flags
#endif

// Arithmetic runs on the host SSE unit with the guest rounding mode loaded into MXCSR,
// and the host exception flags are folded back into the FPSCR.
// fmadd and friends use FMA3.
//
// Not emulated: program interrupts for enabled exceptions, and the exponent adjustment
// for enabled overflow/underflow. The estimates (fres, frsqrte, ...) are exact results.

namespace fpu {
namespace {
// ---- FPSCR (bit 0 is the most significant) ------------------------------------------
constexpr uint32_t Bit(uint32_t n) { return 1u << (31 - n); }

constexpr uint32_t FX{ Bit(0) }, FEX{ Bit(1) }, VX{ Bit(2) }, OX{ Bit(3) };
constexpr uint32_t UX{ Bit(4) }, ZX{ Bit(5) }, XX{ Bit(6) }, VXSNAN{ Bit(7) };
constexpr uint32_t VXISI{ Bit(8) }, VXIDI{ Bit(9) }, VXZDZ{ Bit(10) }, VXIMZ{ Bit(11) };
constexpr uint32_t VXVC{ Bit(12) }, FR{ Bit(13) }, FI{ Bit(14) };
constexpr uint32_t VXSOFT{ Bit(21) }, VXSQRT{ Bit(22) }, VXCVI{ Bit(23) };
constexpr uint32_t VE{ Bit(24) }, OE{ Bit(25) }, UE{ Bit(26) }, ZE{ Bit(27) }, XE{ Bit(28) };

constexpr uint32_t kAllVx{ VXSNAN | VXISI | VXIDI | VXZDZ | VXIMZ | VXVC | VXSOFT | VXSQRT | VXCVI };
constexpr uint32_t kSticky{ OX | UX | ZX | XX | kAllVx };
constexpr uint32_t kFprfShift{ 12 };
constexpr uint32_t kFprfMask{ 0x1Fu << kFprfShift };
constexpr uint32_t kFpccMask{ 0x0Fu << kFprfShift };

constexpr uint64_t kSignBit{ 0x8000000000000000ull };
constexpr uint64_t kQuietBit{ 0x0008000000000000ull };
constexpr uint64_t kDefaultNan{ 0x7FF8000000000000ull };

// VX and FEX are summaries of other bits.
void
updateSummary(uint32_t& fpscr) {
	fpscr &= ~(VX | FEX);
	if (fpscr & kAllVx) fpscr |= VX;

	if (((fpscr & VX) && (fpscr & VE)) || ((fpscr & OX) && (fpscr & OE)) ||
		((fpscr & UX) && (fpscr & UE)) || ((fpscr & ZX) && (fpscr & ZE)) ||
		((fpscr & XX) && (fpscr & XE))) fpscr |= FEX;
}

void
raise(PPUThread& ppu, uint32_t bits) {
	if (bits & kSticky & ~ppu.reg.fpscr) ppu.reg.fpscr |= FX;
	ppu.reg.fpscr |= bits;
	updateSummary(ppu.reg.fpscr);
}

// Record forms copy FX, FEX, VX, OX into CR1.
void
updateCr1(PPUThread& ppu) {
	if (ppu.inst.rc)
		ppu.reg.cr = (ppu.reg.cr & ~0x0F000000u) | ((ppu.reg.fpscr >> 28) << 24);
}

// ---- host floating point environment ------------------------------------------------
constexpr uint32_t kMxcsrMasked{ 0x1F80 };	// all exceptions masked, no FTZ/DAZ
constexpr uint32_t kHostInvalid{ 0x01 }, kHostZeroDiv{ 0x04 }, kHostOverflow{ 0x08 };
constexpr uint32_t kHostUnderflow{ 0x10 }, kHostInexact{ 0x20 };
constexpr uint32_t kRoundZero{ 1 };			// FPSCR[RN] value

class HostEnv {
public:
	HostEnv() : mSaved{ _mm_getcsr() } {}
	~HostEnv() { _mm_setcsr(mSaved); }

	// rn: 0 nearest, 1 toward zero, 2 toward +inf, 3 toward -inf. Clears the flags.
	void Set(uint32_t rn) {
		constexpr uint32_t rc[4]{ 0x0000, 0x6000, 0x4000, 0x2000 };
		_mm_setcsr(kMxcsrMasked | rc[rn & 3]);
	}
	uint32_t Flags() const { return _mm_getcsr() & 0x3F; }

private:
	uint32_t mSaved{ 0 };
};

double asDouble(uint64_t v) { return std::bit_cast<double>(v); }
uint64_t asBits(double v) { return std::bit_cast<uint64_t>(v); }

bool isNan(uint64_t v) { return (v & ~kSignBit) > 0x7FF0000000000000ull; }
bool isSNan(uint64_t v) { return isNan(v) && !(v & kQuietBit); }
bool isInf(uint64_t v) { return (v & ~kSignBit) == 0x7FF0000000000000ull; }
bool isZero(uint64_t v) { return (v & ~kSignBit) == 0; }

// FPRF result class. 'single' decides where the denormal range starts.
uint32_t
classify(uint64_t v, bool single) {
	const bool neg{ (v & kSignBit) != 0 };
	if (isNan(v)) return 0x11;
	if (isInf(v)) return neg ? 0x09 : 0x05;
	if (isZero(v)) return neg ? 0x12 : 0x02;

	const double minNormal{ single ? 0x1p-126 : 0x1p-1022 };
	if (std::fabs(asDouble(v)) < minNormal) return neg ? 0x18 : 0x14;
	return neg ? 0x08 : 0x04;
}

void
setFprf(PPUThread& ppu, uint64_t v, bool single) {
	ppu.reg.fpscr = (ppu.reg.fpscr & ~kFprfMask) | (classify(v, single) << kFprfShift);
}

// ---- arithmetic core ----------------------------------------------------------------
struct Result {
	uint64_t	bits{ 0 };
	uint32_t	flags{ 0 };		// host exception flags
	bool		rounded{ false };	// FR: the magnitude was rounded up
};

double
toDouble(__m128d v) { return _mm_cvtsd_f64(v); }

// op() does one double precision SSE operation on values hidden behind volatile.
template<typename Op>
Result
roundDouble(uint32_t rn, Op op) {
	HostEnv env{};

	env.Set(kRoundZero);
	volatile double truncated{ op() };

	env.Set(rn);
	volatile double value{ op() };
	const uint32_t flags{ env.Flags() };

	return { asBits(value), flags, std::fabs(value) > std::fabs(truncated) };
}

// Single precision: compute in double with "round to odd", then round once to float.
// This gives the correctly rounded result, also for fused multiply-add.
template<typename Op>
Result
roundSingle(uint32_t rn, Op op) {
	HostEnv env{};

	env.Set(kRoundZero);
	volatile double truncated{ op() };
	const uint32_t first{ env.Flags() };

	uint64_t odd{ asBits(truncated) };
	if ((first & kHostInexact) && !isInf(odd)) odd |= 1;

	env.Set(rn);
	volatile double wide{ asDouble(odd) };
	volatile float narrow{ _mm_cvtss_f32(_mm_cvtsd_ss(_mm_setzero_ps(), _mm_set_sd(wide))) };
	const uint32_t flags{ first & (kHostInvalid | kHostZeroDiv | kHostInexact) };
	const uint32_t conv{ env.Flags() };

	const double value{ static_cast<double>(narrow) };
	return { asBits(value), flags | conv, std::fabs(value) > std::fabs(truncated) };
}

// Writes FPSCR and frD. vx holds the invalid-operation causes found by the caller.
void
commit(PPUThread& ppu, const Result& r, uint32_t vx, bool single, bool negate = false) {
	uint32_t bits{ vx };
	if (r.flags & kHostZeroDiv) bits |= ZX;
	if (r.flags & kHostOverflow) bits |= OX;
	if (r.flags & kHostUnderflow) bits |= UX;

	ppu.reg.fpscr &= ~(FR | FI);
	if (r.flags & kHostInexact) {
		bits |= XX;
		ppu.reg.fpscr |= FI;
		if (r.rounded) ppu.reg.fpscr |= FR;
	}
	raise(ppu, bits);

	// An enabled invalid or zero-divide exception leaves the target unchanged.
	const bool suppressed{ (vx && (ppu.reg.fpscr & VE)) ||
		((r.flags & kHostZeroDiv) && (ppu.reg.fpscr & ZE)) };

	if (!suppressed) {
		uint64_t value{ r.bits };
		if (negate && !isNan(value)) value ^= kSignBit;
		ppu.reg.fpr[ppu.inst.frd.Get()] = value;
		setFprf(ppu, value, single);
	}
	updateCr1(ppu);
}

// PowerPC picks the NaN from frA, then frB, then frC, and quiets it.
void
commitNan(PPUThread& ppu, uint64_t nan, uint32_t vx, bool single) {
	nan |= kQuietBit;
	if (single) nan &= ~0x1FFFFFFFull;
	commit(ppu, Result{ nan }, vx, single);
}

uint64_t fprA(const PPUThread& p) { return p.reg.fpr[p.inst.fra.Get()]; }
uint64_t fprB(const PPUThread& p) { return p.reg.fpr[p.inst.frb.Get()]; }
uint64_t fprC(const PPUThread& p) { return p.reg.fpr[p.inst.frc.Get()]; }
uint32_t roundingMode(const PPUThread& p) { return p.reg.fpscr & 3; }

template<bool Single, typename Op>
Result
rounded(const PPUThread& ppu, Op op) {
	if constexpr (Single) return roundSingle(roundingMode(ppu), op);
	else return roundDouble(roundingMode(ppu), op);
}

enum class Bin { Add, Sub, Mul, Div };

// add/sub/div use frA and frB, mul uses frA and frC.
template<Bin Kind, bool Single>
void
binary(PPUThread& ppu) {
	const uint64_t a{ fprA(ppu) };
	const uint64_t b{ Kind == Bin::Mul ? fprC(ppu) : fprB(ppu) };

	uint32_t vx{ (isSNan(a) || isSNan(b)) ? VXSNAN : 0u };
	if (isNan(a) || isNan(b)) return commitNan(ppu, isNan(a) ? a : b, vx, Single);

	volatile double x{ asDouble(a) };
	volatile double y{ asDouble(b) };

	Result r{ rounded<Single>(ppu, [&] {
		const __m128d l{ _mm_set_sd(x) };
		const __m128d m{ _mm_set_sd(y) };
		if constexpr (Kind == Bin::Add) return toDouble(_mm_add_sd(l, m));
		else if constexpr (Kind == Bin::Sub) return toDouble(_mm_sub_sd(l, m));
		else if constexpr (Kind == Bin::Mul) return toDouble(_mm_mul_sd(l, m));
		else return toDouble(_mm_div_sd(l, m));
		}) };

	if (r.flags & kHostInvalid) {
		if constexpr (Kind == Bin::Mul) vx |= VXIMZ;
		else if constexpr (Kind == Bin::Div) vx |= isZero(a) ? VXZDZ : VXIDI;
		else vx |= VXISI;
		r.bits = kDefaultNan;
	}
	commit(ppu, r, vx, Single);
}

// (frA * frC) +/- frB, optionally negated.
template<bool Subtract, bool Negate, bool Single>
void
fused(PPUThread& ppu) {
	const uint64_t a{ fprA(ppu) };
	const uint64_t b{ fprB(ppu) };
	const uint64_t c{ fprC(ppu) };

	uint32_t vx{ (isSNan(a) || isSNan(b) || isSNan(c)) ? VXSNAN : 0u };
	if ((isInf(a) && isZero(c)) || (isZero(a) && isInf(c))) vx |= VXIMZ;

	if (isNan(a) || isNan(b) || isNan(c))
		return commitNan(ppu, isNan(a) ? a : isNan(b) ? b : c, vx, Single);

	volatile double x{ asDouble(a) };
	volatile double y{ asDouble(c) };
	volatile double z{ asDouble(Subtract ? b ^ kSignBit : b) };

	Result r{ rounded<Single>(ppu, [&] {
		return toDouble(_mm_fmadd_sd(_mm_set_sd(x), _mm_set_sd(y), _mm_set_sd(z)));
		}) };

	if ((r.flags & kHostInvalid) || (vx & VXIMZ)) {
		if (!(vx & VXIMZ)) vx |= VXISI;
		r.bits = kDefaultNan;
		r.flags = 0;
	}
	commit(ppu, r, vx, Single, Negate);
}

enum class Un { Sqrt, Reciprocal, RecipSqrt };

template<Un Kind, bool Single>
void
unary(PPUThread& ppu) {
	const uint64_t b{ fprB(ppu) };
	uint32_t vx{ isSNan(b) ? VXSNAN : 0u };
	if (isNan(b)) return commitNan(ppu, b, vx, Single);

	volatile double x{ asDouble(b) };
	Result r{ rounded<Single>(ppu, [&] {
		const __m128d v{ _mm_set_sd(x) };
		const __m128d one{ _mm_set_sd(1.0) };
		if constexpr (Kind == Un::Sqrt) return toDouble(_mm_sqrt_sd(v, v));
		else if constexpr (Kind == Un::Reciprocal) return toDouble(_mm_div_sd(one, v));
		else return toDouble(_mm_div_sd(one, _mm_sqrt_sd(v, v)));
		}) };

	if (r.flags & kHostInvalid) {
		vx |= VXSQRT;
		r.bits = kDefaultNan;
	}
	commit(ppu, r, vx, Single);
}

// ---- rounding and conversion --------------------------------------------------------
void
frsp(PPUThread& ppu) {
	const uint64_t b{ fprB(ppu) };
	if (isNan(b)) return commitNan(ppu, b, isSNan(b) ? VXSNAN : 0u, true);

	volatile double x{ asDouble(b) };
	commit(ppu, roundSingle(roundingMode(ppu), [&] { return static_cast<double>(x); }), 0, true);
}

void
fcfid(PPUThread& ppu) {
	volatile int64_t v{ static_cast<int64_t>(fprB(ppu)) };
	commit(ppu, roundDouble(roundingMode(ppu), [&] {
		return toDouble(_mm_cvtsi64_sd(_mm_setzero_pd(), v));
		}), 0, false);
}

template<typename I, bool Truncate>
void
toInteger(PPUThread& ppu) {
	constexpr int64_t lo{ std::numeric_limits<I>::min() };
	constexpr int64_t hi{ std::numeric_limits<I>::max() };

	const uint64_t b{ fprB(ppu) };
	uint32_t bits{ isSNan(b) ? VXSNAN : 0u };
	int64_t value{ lo };
	bool inexact{ false };
	bool up{ false };

	if (isNan(b)) {
		bits |= VXCVI;
	}
	else {
		const double x{ asDouble(b) };

		if (x >= 0x1p63) { value = hi; bits |= VXCVI; }
		else if (x < -0x1p63) { value = lo; bits |= VXCVI; }
		else {
			HostEnv env{};
			env.Set(Truncate ? kRoundZero : roundingMode(ppu));
			volatile double v{ x };
			const int64_t n{ _mm_cvtsd_si64(_mm_set_sd(v)) };

			if (n > hi) { value = hi; bits |= VXCVI; }
			else if (n < lo) { value = lo; bits |= VXCVI; }
			else {
				value = n;
				inexact = (env.Flags() & kHostInexact) != 0;
				up = inexact && std::fabs(static_cast<double>(n)) > std::fabs(x);
			}
		}
	}

	ppu.reg.fpscr &= ~(FR | FI);
	if (inexact) {
		bits |= XX;
		ppu.reg.fpscr |= up ? (FI | FR) : FI;
	}
	raise(ppu, bits);

	// The word forms leave the upper half undefined, it is sign extended here.
	if (!((bits & (VXSNAN | VXCVI)) && (ppu.reg.fpscr & VE)))
		ppu.reg.fpr[ppu.inst.frd.Get()] = static_cast<uint64_t>(value);
	updateCr1(ppu);
}

// ---- compare, select, move ----------------------------------------------------------
template<bool Ordered>
void
compare(PPUThread& ppu) {
	const uint64_t a{ fprA(ppu) };
	const uint64_t b{ fprB(ppu) };
	uint32_t c{ 0x1 };	// unordered

	if (!isNan(a) && !isNan(b)) {
		const double x{ asDouble(a) };
		const double y{ asDouble(b) };
		c = x < y ? 0x8 : x > y ? 0x4 : 0x2;
	}

	const uint32_t shift{ (7 - ppu.inst.crfd.Get()) * 4 };
	ppu.reg.cr = (ppu.reg.cr & ~(0xFu << shift)) | (c << shift);
	ppu.reg.fpscr = (ppu.reg.fpscr & ~kFpccMask) | (c << kFprfShift);

	const bool signaling{ isSNan(a) || isSNan(b) };
	uint32_t bits{ signaling ? VXSNAN : 0u };
	if (Ordered && c == 0x1 && (!signaling || !(ppu.reg.fpscr & VE))) bits |= VXVC;
	raise(ppu, bits);
}

void
fsel(PPUThread& ppu) {
	const uint64_t a{ fprA(ppu) };
	const bool useC{ !isNan(a) && asDouble(a) >= 0.0 };
	ppu.reg.fpr[ppu.inst.frd.Get()] = useC ? fprC(ppu) : fprB(ppu);
	updateCr1(ppu);
}

template<uint64_t Keep, uint64_t Set, uint64_t Flip>
void
move(PPUThread& ppu) {
	ppu.reg.fpr[ppu.inst.frd.Get()] = ((fprB(ppu) & Keep) | Set) ^ Flip;
	updateCr1(ppu);
}

// ---- FPSCR --------------------------------------------------------------------------
void
mffs(PPUThread& ppu) {
	ppu.reg.fpr[ppu.inst.frd.Get()] = ppu.reg.fpscr;
	updateCr1(ppu);
}

void
mcrfs(PPUThread& ppu) {
	const uint32_t from{ (7 - ppu.inst.crfs.Get()) * 4 };
	const uint32_t to{ (7 - ppu.inst.crfd.Get()) * 4 };
	const uint32_t field{ (ppu.reg.fpscr >> from) & 0xF };

	ppu.reg.cr = (ppu.reg.cr & ~(0xFu << to)) | (field << to);
	ppu.reg.fpscr &= ~((0xFu << from) & (FX | kSticky));	// copied exception bits are cleared
	updateSummary(ppu.reg.fpscr);
}

void
mtfsb0(PPUThread& ppu) {
	ppu.reg.fpscr &= ~(Bit(ppu.inst.crbd.Get()) & ~(FEX | VX));
	updateSummary(ppu.reg.fpscr);
	updateCr1(ppu);
}

void
mtfsb1(PPUThread& ppu) {
	raise(ppu, Bit(ppu.inst.crbd.Get()) & ~(FEX | VX));
	updateCr1(ppu);
}

// Explicit writes: FX takes the new value, FEX and VX stay derived.
void
writeFpscr(PPUThread& ppu, uint32_t mask, uint32_t value) {
	mask &= ~(FEX | VX);
	ppu.reg.fpscr = (ppu.reg.fpscr & ~mask) | (value & mask);
	updateSummary(ppu.reg.fpscr);
	updateCr1(ppu);
}

void
mtfsfi(PPUThread& ppu) {
	const uint32_t shift{ (7 - ppu.inst.crfd.Get()) * 4 };
	const uint32_t imm{ (ppu.inst.raw >> 12) & 0xF };
	writeFpscr(ppu, 0xFu << shift, imm << shift);
}

void
mtfsf(PPUThread& ppu) {
	uint32_t mask{ 0 };
	for (uint32_t i{ 0 }; i < 8; ++i)
		if (ppu.inst.fm.Get() & (0x80u >> i)) mask |= 0xFu << (28 - 4 * i);

	writeFpscr(ppu, mask, static_cast<uint32_t>(fprB(ppu)));
}

// ---- loads / stores -----------------------------------------------------------------
// lfs: widen without touching NaN payloads.
uint64_t
singleToDouble(uint32_t w) {
	const uint64_t sign{ uint64_t{ w & 0x80000000u } << 32 };
	const uint32_t exp{ (w >> 23) & 0xFF };
	uint64_t frac{ w & 0x007FFFFFu };

	if (exp == 0xFF) return sign | (0x7FFull << 52) | (frac << 29);
	if (exp != 0) return sign | (uint64_t{ exp + 896u } << 52) | (frac << 29);
	if (!frac) return sign;

	uint32_t e{ 897 };
	while (!(frac & 0x00800000u)) {
		frac <<= 1;
		--e;
	}
	return sign | (uint64_t{ e } << 52) | ((frac & 0x007FFFFFu) << 29);
}

// stfs: the manual's SINGLE() conversion, which does not round.
uint32_t
doubleToSingle(uint64_t v) {
	const uint32_t exp{ static_cast<uint32_t>((v >> 52) & 0x7FF) };
	const uint32_t sign{ static_cast<uint32_t>(v >> 32) & 0x80000000u };

	if (exp > 896 || !(v & ~kSignBit))
		return (static_cast<uint32_t>(v >> 32) & 0xC0000000u) |
			(static_cast<uint32_t>(v >> 29) & 0x3FFFFFFFu);

	if (exp >= 874) {
		const uint64_t mant{ (1ull << 52) | (v & 0x000FFFFFFFFFFFFFull) };
		return sign | static_cast<uint32_t>((mant >> (897 - exp)) >> 29);
	}
	return sign;
}

enum class Fmt { Single, Double, IntWord };

// D-form: (RA|0) + d. X-form: (RA|0) + RB. Update forms write the address to RA.
template<bool Store, Fmt Format, bool Indexed, bool Update>
void
memoryOp(PPUThread& ppu) {
	auto& gpr{ ppu.reg.gpr };
	const uint32_t ra{ ppu.inst.ra.Get() };
	const uint64_t base{ (!Update && ra == 0) ? 0 : gpr[ra] };
	const uint64_t offset{ Indexed
		? gpr[ppu.inst.rb.Get()]
		: static_cast<uint64_t>(static_cast<int64_t>(ppu.inst.simm.Get())) };
	const uint64_t ea{ base + offset };
	const uint32_t addr{ static_cast<uint32_t>(ea) };
	constexpr uint32_t size{ Format == Fmt::Double ? 8u : 4u };

	if (!ppu.guestMem->IsCommitted(addr, size)) {
		ppu.memAccess = 1;
		return;
	}

	uint64_t& f{ ppu.reg.fpr[ppu.inst.frd.Get()] };	// same field as frS

	if constexpr (Store) {
		if constexpr (Format == Fmt::Double) ppu.guestMem->Write64(addr, f);
		else if constexpr (Format == Fmt::Single) ppu.guestMem->Write32(addr, doubleToSingle(f));
		else ppu.guestMem->Write32(addr, static_cast<uint32_t>(f));
	}
	else {
		if constexpr (Format == Fmt::Double) f = ppu.guestMem->Read64(addr);
		else f = singleToDouble(ppu.guestMem->Read32(addr));
	}

	if constexpr (Update) gpr[ra] = ea;
}
}
}

void(*GetFpuOp(InstMnemonic mnemonic))(PPUThread&) {
	using namespace fpu;
	using M = InstMnemonic;
	constexpr uint64_t kAll{ ~0ull };

	switch (mnemonic) {
		// ---- loads / stores			store, format, indexed, update
	case M::Lfs:	return memoryOp<false, Fmt::Single, false, false>;
	case M::Lfsu:	return memoryOp<false, Fmt::Single, false, true>;
	case M::Lfsx:	return memoryOp<false, Fmt::Single, true, false>;
	case M::Lfsux:	return memoryOp<false, Fmt::Single, true, true>;
	case M::Lfd:	return memoryOp<false, Fmt::Double, false, false>;
	case M::Lfdu:	return memoryOp<false, Fmt::Double, false, true>;
	case M::Lfdx:	return memoryOp<false, Fmt::Double, true, false>;
	case M::Lfdux:	return memoryOp<false, Fmt::Double, true, true>;
	case M::Stfs:	return memoryOp<true, Fmt::Single, false, false>;
	case M::Stfsu:	return memoryOp<true, Fmt::Single, false, true>;
	case M::Stfsx:	return memoryOp<true, Fmt::Single, true, false>;
	case M::Stfsux:	return memoryOp<true, Fmt::Single, true, true>;
	case M::Stfd:	return memoryOp<true, Fmt::Double, false, false>;
	case M::Stfdu:	return memoryOp<true, Fmt::Double, false, true>;
	case M::Stfdx:	return memoryOp<true, Fmt::Double, true, false>;
	case M::Stfdux:	return memoryOp<true, Fmt::Double, true, true>;
	case M::Stfiwx:	return memoryOp<true, Fmt::IntWord, true, false>;

		// ---- single precision
	case M::Fadds:		return binary<Bin::Add, true>;
	case M::Fsubs:		return binary<Bin::Sub, true>;
	case M::Fmuls:		return binary<Bin::Mul, true>;
	case M::Fdivs:		return binary<Bin::Div, true>;
	case M::Fsqrts:		return unary<Un::Sqrt, true>;
	case M::Fres:		return unary<Un::Reciprocal, true>;
	case M::Frsqrtes:	return unary<Un::RecipSqrt, true>;
	case M::Fmadds:		return fused<false, false, true>;
	case M::Fmsubs:		return fused<true, false, true>;
	case M::Fnmadds:	return fused<false, true, true>;
	case M::Fnmsubs:	return fused<true, true, true>;

		// ---- double precision
	case M::Fadd:		return binary<Bin::Add, false>;
	case M::Fsub:		return binary<Bin::Sub, false>;
	case M::Fmul:		return binary<Bin::Mul, false>;
	case M::Fdiv:		return binary<Bin::Div, false>;
	case M::Fsqrt:		return unary<Un::Sqrt, false>;
	case M::Fre:		return unary<Un::Reciprocal, false>;
	case M::Frsqrte:	return unary<Un::RecipSqrt, false>;
	case M::Fmadd:		return fused<false, false, false>;
	case M::Fmsub:		return fused<true, false, false>;
	case M::Fnmadd:		return fused<false, true, false>;
	case M::Fnmsub:		return fused<true, true, false>;

		// ---- compare / convert / select / move
	case M::Fcmpu:		return compare<false>;
	case M::Fcmpo:		return compare<true>;
	case M::Frsp:		return frsp;
	case M::Fctiw:		return toInteger<int32_t, false>;
	case M::Fctiwz:		return toInteger<int32_t, true>;
	case M::Fctid:		return toInteger<int64_t, false>;
	case M::Fctidz:		return toInteger<int64_t, true>;
	case M::Fcfid:		return fcfid;
	case M::Fsel:		return fsel;
	case M::Fmr:		return move<kAll, 0, 0>;
	case M::Fneg:		return move<kAll, 0, kSignBit>;
	case M::Fabs:		return move<~kSignBit, 0, 0>;
	case M::Fnabs:		return move<kAll, kSignBit, 0>;

		// ---- FPSCR
	case M::Mffs:		return mffs;
	case M::Mcrfs:		return mcrfs;
	case M::Mtfsfi:		return mtfsfi;
	case M::Mtfsf:		return mtfsf;
	case M::Mtfsb0:		return mtfsb0;
	case M::Mtfsb1:		return mtfsb1;

	default:			return nullptr;
	}
}
