#include <PS3Player/Emu/PPU/PPUVmx.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <type_traits>

// Guest element i of type T means the same as in the PowerPC manuals (element 0 is the
// most significant one). See the Vr comment in PPU.h for the host layout.

namespace vmx {
namespace {
constexpr uint32_t kVscrSat{ 0x00000001 };
constexpr uint32_t kVscrNj{ 0x00010000 };

template<typename T>
constexpr int kCount{ static_cast<int>(16 / sizeof(T)) };

template<typename T>
T
get(const Vr& v, int i) {
	T x{};
	std::memcpy(&x, v.b + 16 - (i + 1) * sizeof(T), sizeof(T));
	return x;
}

template<typename T>
void
set(Vr& v, int i, T x) {
	std::memcpy(v.b + 16 - (i + 1) * sizeof(T), &x, sizeof(T));
}

Vr& vD(PPUThread& ppu) { return ppu.reg.vmx[ppu.inst.vd.Get()]; }	// also vS
Vr  vA(PPUThread& ppu) { return ppu.reg.vmx[ppu.inst.va.Get()]; }
Vr  vB(PPUThread& ppu) { return ppu.reg.vmx[ppu.inst.vb.Get()]; }
Vr  vC(PPUThread& ppu) { return ppu.reg.vmx[ppu.inst.vc.Get()]; }

// Clamps to the range of T and records the saturation in VSCR[SAT].
template<typename T>
T
sat(PPUThread& ppu, int64_t v) {
	const int64_t lo{ std::numeric_limits<T>::min() };
	const int64_t hi{ std::numeric_limits<T>::max() };
	if (v < lo || v > hi) ppu.reg.vscr |= kVscrSat;
	return static_cast<T>(std::clamp(v, lo, hi));
}

// Sources are copied first, so vD may be the same register as a source.
template<typename T, typename F>
void
unary(PPUThread& ppu, F f) {
	const Vr b{ vB(ppu) };
	Vr r{};
	for (int i{ 0 }; i < kCount<T>; ++i)
		set<T>(r, i, static_cast<T>(f(get<T>(b, i))));
	vD(ppu) = r;
}

template<typename T, typename F>
void
binary(PPUThread& ppu, F f) {
	const Vr a{ vA(ppu) };
	const Vr b{ vB(ppu) };
	Vr r{};
	for (int i{ 0 }; i < kCount<T>; ++i)
		set<T>(r, i, static_cast<T>(f(get<T>(a, i), get<T>(b, i))));
	vD(ppu) = r;
}

template<typename T, typename F>
void
ternary(PPUThread& ppu, F f) {
	const Vr a{ vA(ppu) };
	const Vr b{ vB(ppu) };
	const Vr c{ vC(ppu) };
	Vr r{};
	for (int i{ 0 }; i < kCount<T>; ++i)
		set<T>(r, i, static_cast<T>(f(get<T>(a, i), get<T>(b, i), get<T>(c, i))));
	vD(ppu) = r;
}

template<typename T> void addSat(PPUThread& p) { binary<T>(p, [&](T a, T b) { return sat<T>(p, int64_t{ a } + b); }); }
template<typename T> void subSat(PPUThread& p) { binary<T>(p, [&](T a, T b) { return sat<T>(p, int64_t{ a } - b); }); }
template<typename T> void maxOp(PPUThread& p) { binary<T>(p, [](T a, T b) { return std::max(a, b); }); }
template<typename T> void minOp(PPUThread& p) { binary<T>(p, [](T a, T b) { return std::min(a, b); }); }
template<typename T> void avg(PPUThread& p) { binary<T>(p, [](T a, T b) { return (int64_t{ a } + b + 1) >> 1; }); }

// ---- shifts: the amount is taken modulo the element width. T decides logical/arithmetic.
template<typename T> constexpr uint32_t kShiftMask{ sizeof(T) * 8 - 1 };

template<typename T> void shl(PPUThread& p) {
	binary<T>(p, [](T a, T b) { return static_cast<uint32_t>(a) << (b & kShiftMask<T>); });
}
template<typename T> void shr(PPUThread& p) {
	binary<T>(p, [](T a, T b) { return a >> (static_cast<uint32_t>(b) & kShiftMask<T>); });
}
template<typename T> void rotate(PPUThread& p) {
	binary<T>(p, [](T a, T b) { return std::rotl(a, static_cast<int>(b & kShiftMask<T>)); });
}

// ---- compares ----------------------------------------------------------------------
void
setCR6(PPUThread& ppu, uint32_t bits) {
	ppu.reg.cr = (ppu.reg.cr & ~0x000000F0u) | (bits << 4);
}

template<typename T, typename F>
void
compare(PPUThread& ppu, F f) {
	using U = std::conditional_t<sizeof(T) == 1, uint8_t,
		std::conditional_t<sizeof(T) == 2, uint16_t, uint32_t>>;
	const Vr a{ vA(ppu) };
	const Vr b{ vB(ppu) };
	Vr r{};
	bool all{ true };
	bool none{ true };

	for (int i{ 0 }; i < kCount<T>; ++i) {
		const bool hit{ f(get<T>(a, i), get<T>(b, i)) };
		set<U>(r, i, hit ? static_cast<U>(~U{ 0 }) : U{ 0 });
		all = all && hit;
		none = none && !hit;
	}

	vD(ppu) = r;
	if (ppu.inst.vrc) setCR6(ppu, (all ? 0b1000u : 0u) | (none ? 0b0010u : 0u));
}

template<typename T> void cmpEq(PPUThread& p) { compare<T>(p, [](T a, T b) { return a == b; }); }
template<typename T> void cmpGt(PPUThread& p) { compare<T>(p, [](T a, T b) { return a > b; }); }

// ---- merge / pack / unpack ---------------------------------------------------------
template<typename T>
void
merge(PPUThread& ppu, int first) {
	const Vr a{ vA(ppu) };
	const Vr b{ vB(ppu) };
	Vr r{};
	for (int i{ 0 }; i < kCount<T> / 2; ++i) {
		set<T>(r, 2 * i, get<T>(a, first + i));
		set<T>(r, 2 * i + 1, get<T>(b, first + i));
	}
	vD(ppu) = r;
}

// The result is A's elements followed by B's, each narrowed from S to D.
template<typename S, typename D, bool Saturate>
void
pack(PPUThread& ppu) {
	const Vr a{ vA(ppu) };
	const Vr b{ vB(ppu) };
	Vr r{};
	for (int i{ 0 }; i < kCount<D>; ++i) {
		const S s{ i < kCount<S> ? get<S>(a, i) : get<S>(b, i - kCount<S>) };
		if constexpr (Saturate) set<D>(r, i, sat<D>(ppu, static_cast<int64_t>(s)));
		else set<D>(r, i, static_cast<D>(s));
	}
	vD(ppu) = r;
}

template<typename S, typename D>
void
unpack(PPUThread& ppu, int first) {
	const Vr b{ vB(ppu) };
	Vr r{};
	for (int i{ 0 }; i < kCount<D>; ++i)
		set<D>(r, i, static_cast<D>(get<S>(b, first + i)));
	vD(ppu) = r;
}

void
unpackPixel(PPUThread& ppu, int first) {
	const Vr b{ vB(ppu) };
	Vr r{};
	for (int i{ 0 }; i < 4; ++i) {
		const uint32_t h{ get<uint16_t>(b, first + i) };
		set<uint32_t>(r, i,
			((h & 0x8000) ? 0xFF000000u : 0u) |
			(((h >> 10) & 0x1F) << 16) | (((h >> 5) & 0x1F) << 8) | (h & 0x1F));
	}
	vD(ppu) = r;
}

// ---- multiply / sum ----------------------------------------------------------------
template<typename S, typename D>
void
multiply(PPUThread& ppu, int odd) {
	const Vr a{ vA(ppu) };
	const Vr b{ vB(ppu) };
	Vr r{};
	for (int i{ 0 }; i < kCount<D>; ++i)
		set<D>(r, i, static_cast<D>(int64_t{ get<S>(a, 2 * i + odd) } * get<S>(b, 2 * i + odd)));
	vD(ppu) = r;
}

// Each word of the result = C word + the products of the A and B elements inside it.
template<typename SA, typename SB, typename D, bool Saturate>
void
multiplySum(PPUThread& ppu) {
	constexpr int n{ static_cast<int>(4 / sizeof(SA)) };
	const Vr a{ vA(ppu) };
	const Vr b{ vB(ppu) };
	const Vr c{ vC(ppu) };
	Vr r{};
	for (int w{ 0 }; w < 4; ++w) {
		int64_t sum{ get<D>(c, w) };
		for (int i{ 0 }; i < n; ++i)
			sum += int64_t{ get<SA>(a, w * n + i) } * get<SB>(b, w * n + i);

		if constexpr (Saturate) set<D>(r, w, sat<D>(ppu, sum));
		else set<D>(r, w, static_cast<D>(sum));
	}
	vD(ppu) = r;
}

// vsum4*: each word = B word + the A elements inside it, saturated.
template<typename S, typename D>
void
sum4(PPUThread& ppu) {
	constexpr int n{ static_cast<int>(4 / sizeof(S)) };
	const Vr a{ vA(ppu) };
	const Vr b{ vB(ppu) };
	Vr r{};
	for (int w{ 0 }; w < 4; ++w) {
		int64_t sum{ get<D>(b, w) };
		for (int i{ 0 }; i < n; ++i) sum += get<S>(a, w * n + i);
		set<D>(r, w, sat<D>(ppu, sum));
	}
	vD(ppu) = r;
}

// ---- floating point ----------------------------------------------------------------
float
maxFloat(float a, float b) {
	if (std::isnan(a) || std::isnan(b)) return a + b;
	if (a == b) return std::signbit(a) ? b : a;		// max(-0, +0) = +0
	return a > b ? a : b;
}

float
minFloat(float a, float b) {
	if (std::isnan(a) || std::isnan(b)) return a + b;
	if (a == b) return std::signbit(a) ? a : b;		// min(-0, +0) = -0
	return a < b ? a : b;
}

template<typename I>
void
fromInt(PPUThread& ppu) {
	const Vr b{ vB(ppu) };
	const int scale{ static_cast<int>(ppu.inst.vuimm.Get()) };
	Vr r{};
	for (int i{ 0 }; i < 4; ++i)
		set<float>(r, i, std::ldexp(static_cast<float>(get<I>(b, i)), -scale));
	vD(ppu) = r;
}

template<typename I>
void
toInt(PPUThread& ppu) {
	const Vr b{ vB(ppu) };
	const int scale{ static_cast<int>(ppu.inst.vuimm.Get()) };
	Vr r{};
	for (int i{ 0 }; i < 4; ++i) {
		double v{ std::ldexp(static_cast<double>(get<float>(b, i)), scale) };
		if (std::isnan(v)) v = 0.0;
		// Clamp in floating point first: converting an out of range value is undefined.
		v = std::clamp(std::trunc(v), -1e18, 1e18);
		set<I>(r, i, sat<I>(ppu, static_cast<int64_t>(v)));
	}
	vD(ppu) = r;
}

// ---- memory ------------------------------------------------------------------------
uint32_t
effectiveAddress(const PPUThread& ppu) {
	const uint32_t ra{ ppu.inst.ra.Get() };
	const uint64_t base{ ra == 0 ? 0 : ppu.reg.gpr[ra] };
	return static_cast<uint32_t>(base + ppu.reg.gpr[ppu.inst.rb.Get()]);
}

// Returns the host pointer for a guest range, or nullptr after flagging the fault.
uint8_t*
access(PPUThread& ppu, uint32_t addr, uint32_t size) {
	if (!ppu.guestMem->IsCommitted(addr, size)) {
		ppu.memAccess = 1;
		return nullptr;
	}
	return ppu.guestMem->Base() + addr;
}

// Guest bytes [first, first + count) of the register <-> memory at addr.
void
loadBytes(PPUThread& ppu, uint32_t addr, int first, int count) {
	Vr r{};
	if (count) {
		const uint8_t* src{ access(ppu, addr, count) };
		if (!src) return;
		for (int i{ 0 }; i < count; ++i) r.b[15 - (first + i)] = src[i];
	}
	vD(ppu) = r;
}

void
storeBytes(PPUThread& ppu, uint32_t addr, int first, int count) {
	if (!count) return;
	uint8_t* dst{ access(ppu, addr, count) };
	if (!dst) return;
	const Vr s{ vD(ppu) };
	for (int i{ 0 }; i < count; ++i) dst[i] = s.b[15 - (first + i)];
}

void
storeElement(PPUThread& ppu, uint32_t size) {
	const uint32_t ea{ effectiveAddress(ppu) & ~(size - 1) };
	storeBytes(ppu, ea, ea & 15, size);
}

void
shiftVector(PPUThread& ppu, uint32_t first) {
	Vr r{};
	for (int i{ 0 }; i < 16; ++i) set<uint8_t>(r, i, static_cast<uint8_t>(first + i));
	vD(ppu) = r;
}

// ============================================================================ handlers
// ---- integer add/sub
void Vaddubm(PPUThread& p) { binary<uint8_t>(p, [](auto a, auto b) { return a + b; }); }
void Vadduhm(PPUThread& p) { binary<uint16_t>(p, [](auto a, auto b) { return a + b; }); }
void Vadduwm(PPUThread& p) { binary<uint32_t>(p, [](auto a, auto b) { return a + b; }); }
void Vaddcuw(PPUThread& p) { binary<uint32_t>(p, [](auto a, auto b) { return (uint64_t{ a } + b) >> 32; }); }
void Vaddubs(PPUThread& p) { addSat<uint8_t>(p); }
void Vadduhs(PPUThread& p) { addSat<uint16_t>(p); }
void Vadduws(PPUThread& p) { addSat<uint32_t>(p); }
void Vaddsbs(PPUThread& p) { addSat<int8_t>(p); }
void Vaddshs(PPUThread& p) { addSat<int16_t>(p); }
void Vaddsws(PPUThread& p) { addSat<int32_t>(p); }
void Vsububm(PPUThread& p) { binary<uint8_t>(p, [](auto a, auto b) { return a - b; }); }
void Vsubuhm(PPUThread& p) { binary<uint16_t>(p, [](auto a, auto b) { return a - b; }); }
void Vsubuwm(PPUThread& p) { binary<uint32_t>(p, [](auto a, auto b) { return a - b; }); }
void Vsubcuw(PPUThread& p) { binary<uint32_t>(p, [](auto a, auto b) { return a >= b ? 1 : 0; }); }
void Vsububs(PPUThread& p) { subSat<uint8_t>(p); }
void Vsubuhs(PPUThread& p) { subSat<uint16_t>(p); }
void Vsubuws(PPUThread& p) { subSat<uint32_t>(p); }
void Vsubsbs(PPUThread& p) { subSat<int8_t>(p); }
void Vsubshs(PPUThread& p) { subSat<int16_t>(p); }
void Vsubsws(PPUThread& p) { subSat<int32_t>(p); }

// ---- max / min / average
void Vmaxub(PPUThread& p) { maxOp<uint8_t>(p); }
void Vmaxuh(PPUThread& p) { maxOp<uint16_t>(p); }
void Vmaxuw(PPUThread& p) { maxOp<uint32_t>(p); }
void Vmaxsb(PPUThread& p) { maxOp<int8_t>(p); }
void Vmaxsh(PPUThread& p) { maxOp<int16_t>(p); }
void Vmaxsw(PPUThread& p) { maxOp<int32_t>(p); }
void Vminub(PPUThread& p) { minOp<uint8_t>(p); }
void Vminuh(PPUThread& p) { minOp<uint16_t>(p); }
void Vminuw(PPUThread& p) { minOp<uint32_t>(p); }
void Vminsb(PPUThread& p) { minOp<int8_t>(p); }
void Vminsh(PPUThread& p) { minOp<int16_t>(p); }
void Vminsw(PPUThread& p) { minOp<int32_t>(p); }
void Vavgub(PPUThread& p) { avg<uint8_t>(p); }
void Vavguh(PPUThread& p) { avg<uint16_t>(p); }
void Vavguw(PPUThread& p) { avg<uint32_t>(p); }
void Vavgsb(PPUThread& p) { avg<int8_t>(p); }
void Vavgsh(PPUThread& p) { avg<int16_t>(p); }
void Vavgsw(PPUThread& p) { avg<int32_t>(p); }

// ---- rotate / shift
void Vrlb(PPUThread& p) { rotate<uint8_t>(p); }
void Vrlh(PPUThread& p) { rotate<uint16_t>(p); }
void Vrlw(PPUThread& p) { rotate<uint32_t>(p); }
void Vslb(PPUThread& p) { shl<uint8_t>(p); }
void Vslh(PPUThread& p) { shl<uint16_t>(p); }
void Vslw(PPUThread& p) { shl<uint32_t>(p); }
void Vsrb(PPUThread& p) { shr<uint8_t>(p); }
void Vsrh(PPUThread& p) { shr<uint16_t>(p); }
void Vsrw(PPUThread& p) { shr<uint32_t>(p); }
void Vsrab(PPUThread& p) { shr<int8_t>(p); }
void Vsrah(PPUThread& p) { shr<int16_t>(p); }
void Vsraw(PPUThread& p) { shr<int32_t>(p); }

// Whole register shifted by 0-7 bits.
void
Vsl(PPUThread& p) {
	const Vr a{ vA(p) };
	const uint32_t n{ static_cast<uint32_t>(vB(p).b[0] & 7) };
	const uint64_t hi{ get<uint64_t>(a, 0) };
	const uint64_t lo{ get<uint64_t>(a, 1) };
	set<uint64_t>(vD(p), 0, n ? (hi << n) | (lo >> (64 - n)) : hi);
	set<uint64_t>(vD(p), 1, lo << n);
}

void
Vsr(PPUThread& p) {
	const Vr a{ vA(p) };
	const uint32_t n{ static_cast<uint32_t>(vB(p).b[0] & 7) };
	const uint64_t hi{ get<uint64_t>(a, 0) };
	const uint64_t lo{ get<uint64_t>(a, 1) };
	set<uint64_t>(vD(p), 0, hi >> n);
	set<uint64_t>(vD(p), 1, n ? (lo >> n) | (hi << (64 - n)) : lo);
}

// Whole register shifted by 0-15 bytes.
void
Vslo(PPUThread& p) {
	const Vr a{ vA(p) };
	const int n{ (vB(p).b[0] >> 3) & 15 };
	Vr r{};
	for (int i{ 0 }; i + n < 16; ++i) set<uint8_t>(r, i, get<uint8_t>(a, i + n));
	vD(p) = r;
}

void
Vsro(PPUThread& p) {
	const Vr a{ vA(p) };
	const int n{ (vB(p).b[0] >> 3) & 15 };
	Vr r{};
	for (int i{ n }; i < 16; ++i) set<uint8_t>(r, i, get<uint8_t>(a, i - n));
	vD(p) = r;
}

// ---- logical
void Vand(PPUThread& p) { binary<uint64_t>(p, [](auto a, auto b) { return a & b; }); }
void Vandc(PPUThread& p) { binary<uint64_t>(p, [](auto a, auto b) { return a & ~b; }); }
void Vor(PPUThread& p) { binary<uint64_t>(p, [](auto a, auto b) { return a | b; }); }
void Vxor(PPUThread& p) { binary<uint64_t>(p, [](auto a, auto b) { return a ^ b; }); }
void Vnor(PPUThread& p) { binary<uint64_t>(p, [](auto a, auto b) { return ~(a | b); }); }

// ---- VSCR
void
Mfvscr(PPUThread& p) {
	Vr r{};
	set<uint32_t>(r, 3, p.reg.vscr);
	vD(p) = r;
}

void Mtvscr(PPUThread& p) { p.reg.vscr = get<uint32_t>(vB(p), 3) & (kVscrNj | kVscrSat); }

// ---- multiply / sum across
void Vmuloub(PPUThread& p) { multiply<uint8_t, uint16_t>(p, 1); }
void Vmulouh(PPUThread& p) { multiply<uint16_t, uint32_t>(p, 1); }
void Vmulosb(PPUThread& p) { multiply<int8_t, int16_t>(p, 1); }
void Vmulosh(PPUThread& p) { multiply<int16_t, int32_t>(p, 1); }
void Vmuleub(PPUThread& p) { multiply<uint8_t, uint16_t>(p, 0); }
void Vmuleuh(PPUThread& p) { multiply<uint16_t, uint32_t>(p, 0); }
void Vmulesb(PPUThread& p) { multiply<int8_t, int16_t>(p, 0); }
void Vmulesh(PPUThread& p) { multiply<int16_t, int32_t>(p, 0); }
void Vsum4ubs(PPUThread& p) { sum4<uint8_t, uint32_t>(p); }
void Vsum4sbs(PPUThread& p) { sum4<int8_t, int32_t>(p); }
void Vsum4shs(PPUThread& p) { sum4<int16_t, int32_t>(p); }

void
Vsum2sws(PPUThread& p) {
	const Vr a{ vA(p) };
	const Vr b{ vB(p) };
	Vr r{};
	for (int i{ 1 }; i < 4; i += 2)
		set<int32_t>(r, i, sat<int32_t>(p,
			int64_t{ get<int32_t>(a, i - 1) } + get<int32_t>(a, i) + get<int32_t>(b, i)));
	vD(p) = r;
}

void
Vsumsws(PPUThread& p) {
	const Vr a{ vA(p) };
	int64_t sum{ get<int32_t>(vB(p), 3) };
	for (int i{ 0 }; i < 4; ++i) sum += get<int32_t>(a, i);
	Vr r{};
	set<int32_t>(r, 3, sat<int32_t>(p, sum));
	vD(p) = r;
}

// ---- floating point
void Vaddfp(PPUThread& p) { binary<float>(p, [](float a, float b) { return a + b; }); }
void Vsubfp(PPUThread& p) { binary<float>(p, [](float a, float b) { return a - b; }); }
void Vmaxfp(PPUThread& p) { binary<float>(p, maxFloat); }
void Vminfp(PPUThread& p) { binary<float>(p, minFloat); }
void Vrefp(PPUThread& p) { unary<float>(p, [](float b) { return 1.0f / b; }); }
void Vrsqrtefp(PPUThread& p) { unary<float>(p, [](float b) { return 1.0f / std::sqrt(b); }); }
void Vexptefp(PPUThread& p) { unary<float>(p, [](float b) { return std::exp2(b); }); }
void Vlogefp(PPUThread& p) { unary<float>(p, [](float b) { return std::log2(b); }); }
void Vrfin(PPUThread& p) { unary<float>(p, [](float b) { return std::nearbyint(b); }); }
void Vrfiz(PPUThread& p) { unary<float>(p, [](float b) { return std::trunc(b); }); }
void Vrfip(PPUThread& p) { unary<float>(p, [](float b) { return std::ceil(b); }); }
void Vrfim(PPUThread& p) { unary<float>(p, [](float b) { return std::floor(b); }); }

// vD = vA * vC + vB, and -(vA * vC - vB). vA/vB/vC are passed here as a/b/c.
void Vmaddfp(PPUThread& p) { ternary<float>(p, [](float a, float b, float c) { return std::fma(a, c, b); }); }
void Vnmsubfp(PPUThread& p) { ternary<float>(p, [](float a, float b, float c) { return -std::fma(a, c, -b); }); }

// ---- conversions
void Vcfux(PPUThread& p) { fromInt<uint32_t>(p); }
void Vcfsx(PPUThread& p) { fromInt<int32_t>(p); }
void Vctuxs(PPUThread& p) { toInt<uint32_t>(p); }
void Vctsxs(PPUThread& p) { toInt<int32_t>(p); }

// ---- merge / pack / unpack
void Vmrghb(PPUThread& p) { merge<uint8_t>(p, 0); }
void Vmrghh(PPUThread& p) { merge<uint16_t>(p, 0); }
void Vmrghw(PPUThread& p) { merge<uint32_t>(p, 0); }
void Vmrglb(PPUThread& p) { merge<uint8_t>(p, 8); }
void Vmrglh(PPUThread& p) { merge<uint16_t>(p, 4); }
void Vmrglw(PPUThread& p) { merge<uint32_t>(p, 2); }
void Vpkuhum(PPUThread& p) { pack<uint16_t, uint8_t, false>(p); }
void Vpkuwum(PPUThread& p) { pack<uint32_t, uint16_t, false>(p); }
void Vpkuhus(PPUThread& p) { pack<uint16_t, uint8_t, true>(p); }
void Vpkuwus(PPUThread& p) { pack<uint32_t, uint16_t, true>(p); }
void Vpkshus(PPUThread& p) { pack<int16_t, uint8_t, true>(p); }
void Vpkswus(PPUThread& p) { pack<int32_t, uint16_t, true>(p); }
void Vpkshss(PPUThread& p) { pack<int16_t, int8_t, true>(p); }
void Vpkswss(PPUThread& p) { pack<int32_t, int16_t, true>(p); }

void
Vpkpx(PPUThread& p) {
	const Vr a{ vA(p) };
	const Vr b{ vB(p) };
	Vr r{};
	for (int i{ 0 }; i < 8; ++i) {
		const uint32_t w{ i < 4 ? get<uint32_t>(a, i) : get<uint32_t>(b, i - 4) };
		set<uint16_t>(r, i, static_cast<uint16_t>(
			(((w >> 24) & 1) << 15) | (((w >> 19) & 0x1F) << 10) |
			(((w >> 11) & 0x1F) << 5) | ((w >> 3) & 0x1F)));
	}
	vD(p) = r;
}

void Vupkhsb(PPUThread& p) { unpack<int8_t, int16_t>(p, 0); }
void Vupkhsh(PPUThread& p) { unpack<int16_t, int32_t>(p, 0); }
void Vupklsb(PPUThread& p) { unpack<int8_t, int16_t>(p, 8); }
void Vupklsh(PPUThread& p) { unpack<int16_t, int32_t>(p, 4); }
void Vupkhpx(PPUThread& p) { unpackPixel(p, 0); }
void Vupklpx(PPUThread& p) { unpackPixel(p, 4); }

// ---- splat
void
Vspltb(PPUThread& p) {
	const uint8_t v{ get<uint8_t>(vB(p), p.inst.vuimm.Get() & 15) };
	std::memset(vD(p).b, v, 16);
}

void
Vsplth(PPUThread& p) {
	const uint16_t v{ get<uint16_t>(vB(p), p.inst.vuimm.Get() & 7) };
	for (int i{ 0 }; i < 8; ++i) set<uint16_t>(vD(p), i, v);
}

void
Vspltw(PPUThread& p) {
	const uint32_t v{ get<uint32_t>(vB(p), p.inst.vuimm.Get() & 3) };
	for (int i{ 0 }; i < 4; ++i) set<uint32_t>(vD(p), i, v);
}

void Vspltisb(PPUThread& p) { for (int i{ 0 }; i < 16; ++i) set<int8_t>(vD(p), i, static_cast<int8_t>(p.inst.vsimm.Get())); }
void Vspltish(PPUThread& p) { for (int i{ 0 }; i < 8; ++i) set<int16_t>(vD(p), i, static_cast<int16_t>(p.inst.vsimm.Get())); }
void Vspltisw(PPUThread& p) { for (int i{ 0 }; i < 4; ++i) set<int32_t>(vD(p), i, p.inst.vsimm.Get()); }

// ---- compare
void Vcmpequb(PPUThread& p) { cmpEq<uint8_t>(p); }
void Vcmpequh(PPUThread& p) { cmpEq<uint16_t>(p); }
void Vcmpequw(PPUThread& p) { cmpEq<uint32_t>(p); }
void Vcmpeqfp(PPUThread& p) { cmpEq<float>(p); }
void Vcmpgefp(PPUThread& p) { compare<float>(p, [](float a, float b) { return a >= b; }); }
void Vcmpgtub(PPUThread& p) { cmpGt<uint8_t>(p); }
void Vcmpgtuh(PPUThread& p) { cmpGt<uint16_t>(p); }
void Vcmpgtuw(PPUThread& p) { cmpGt<uint32_t>(p); }
void Vcmpgtfp(PPUThread& p) { cmpGt<float>(p); }
void Vcmpgtsb(PPUThread& p) { cmpGt<int8_t>(p); }
void Vcmpgtsh(PPUThread& p) { cmpGt<int16_t>(p); }
void Vcmpgtsw(PPUThread& p) { cmpGt<int32_t>(p); }

// Bounds compare: bit 0 = above B, bit 1 = below -B. CR6 only reports "all in bounds".
void
Vcmpbfp(PPUThread& p) {
	const Vr a{ vA(p) };
	const Vr b{ vB(p) };
	Vr r{};
	bool inside{ true };
	for (int i{ 0 }; i < 4; ++i) {
		const float x{ get<float>(a, i) };
		const float y{ get<float>(b, i) };
		const uint32_t bits{ (x <= y ? 0u : 0x80000000u) | (x >= -y ? 0u : 0x40000000u) };
		set<uint32_t>(r, i, bits);
		inside = inside && !bits;
	}
	vD(p) = r;
	if (p.inst.vrc) setCR6(p, inside ? 0b0010u : 0u);
}

// ---- three source integer
void
Vmhaddshs(PPUThread& p) {
	ternary<int16_t>(p, [&](int16_t a, int16_t b, int16_t c) {
		return sat<int16_t>(p, ((int32_t{ a } * b) >> 15) + c);
		});
}

void
Vmhraddshs(PPUThread& p) {
	ternary<int16_t>(p, [&](int16_t a, int16_t b, int16_t c) {
		return sat<int16_t>(p, ((int32_t{ a } * b + 0x4000) >> 15) + c);
		});
}

void
Vmladduhm(PPUThread& p) {
	ternary<uint16_t>(p, [](uint16_t a, uint16_t b, uint16_t c) { return uint32_t{ a } * b + c; });
}

void Vmsumubm(PPUThread& p) { multiplySum<uint8_t, uint8_t, uint32_t, false>(p); }
void Vmsummbm(PPUThread& p) { multiplySum<int8_t, uint8_t, int32_t, false>(p); }
void Vmsumuhm(PPUThread& p) { multiplySum<uint16_t, uint16_t, uint32_t, false>(p); }
void Vmsumuhs(PPUThread& p) { multiplySum<uint16_t, uint16_t, uint32_t, true>(p); }
void Vmsumshm(PPUThread& p) { multiplySum<int16_t, int16_t, int32_t, false>(p); }
void Vmsumshs(PPUThread& p) { multiplySum<int16_t, int16_t, int32_t, true>(p); }

void
Vsel(PPUThread& p) {
	ternary<uint64_t>(p, [](uint64_t a, uint64_t b, uint64_t c) { return (a & ~c) | (b & c); });
}

void
Vperm(PPUThread& p) {
	const Vr a{ vA(p) };
	const Vr b{ vB(p) };
	const Vr c{ vC(p) };
	Vr r{};
	for (int i{ 0 }; i < 16; ++i) {
		const int n{ get<uint8_t>(c, i) & 31 };
		set<uint8_t>(r, i, n < 16 ? get<uint8_t>(a, n) : get<uint8_t>(b, n - 16));
	}
	vD(p) = r;
}

void
Vsldoi(PPUThread& p) {
	const Vr a{ vA(p) };
	const Vr b{ vB(p) };
	const int sh{ static_cast<int>(p.inst.vsh.Get()) };
	Vr r{};
	for (int i{ 0 }; i < 16; ++i) {
		const int n{ i + sh };
		set<uint8_t>(r, i, n < 16 ? get<uint8_t>(a, n) : get<uint8_t>(b, n - 16));
	}
	vD(p) = r;
}

// ---- loads
void Lvsl(PPUThread& p) { shiftVector(p, effectiveAddress(p) & 15); }
void Lvsr(PPUThread& p) { shiftVector(p, 16 - (effectiveAddress(p) & 15)); }
void Lvx(PPUThread& p) { loadBytes(p, effectiveAddress(p) & ~15u, 0, 16); }
void Lvxl(PPUThread& p) { Lvx(p); }
// The other elements are undefined on hardware, so loading the whole quadword is valid.
void Lvebx(PPUThread& p) { Lvx(p); }
void Lvehx(PPUThread& p) { Lvx(p); }
void Lvewx(PPUThread& p) { Lvx(p); }

// Cell unaligned loads: left part / right part of an unaligned quadword.
void
Lvlx(PPUThread& p) {
	const uint32_t ea{ effectiveAddress(p) };
	loadBytes(p, ea, 0, 16 - (ea & 15));
}

void
Lvrx(PPUThread& p) {
	const uint32_t ea{ effectiveAddress(p) };
	const int n{ static_cast<int>(ea & 15) };
	loadBytes(p, ea & ~15u, 16 - n, n);
}

void Lvlxl(PPUThread& p) { Lvlx(p); }
void Lvrxl(PPUThread& p) { Lvrx(p); }

// ---- stores
void Stvebx(PPUThread& p) { storeElement(p, 1); }
void Stvehx(PPUThread& p) { storeElement(p, 2); }
void Stvewx(PPUThread& p) { storeElement(p, 4); }
void Stvx(PPUThread& p) { storeBytes(p, effectiveAddress(p) & ~15u, 0, 16); }
void Stvxl(PPUThread& p) { Stvx(p); }

void
Stvlx(PPUThread& p) {
	const uint32_t ea{ effectiveAddress(p) };
	storeBytes(p, ea, 0, 16 - (ea & 15));
}

void
Stvrx(PPUThread& p) {
	const uint32_t ea{ effectiveAddress(p) };
	const int n{ static_cast<int>(ea & 15) };
	storeBytes(p, ea & ~15u, 16 - n, n);
}

void Stvlxl(PPUThread& p) { Stvlx(p); }
void Stvrxl(PPUThread& p) { Stvrx(p); }

// ---- cache hints: nothing to emulate
void Dst(PPUThread&) {}
void Dstst(PPUThread&) {}
void Dss(PPUThread&) {}
}
}

void(*GetVmxOp(InstMnemonic mnemonic))(PPUThread&) {
	static constexpr void(*table[])(PPUThread&) {
#define VMX_OP(id, ...) &vmx::id,
#include <PS3Player/Emu/PPU/PPUVmx.inl>
#undef VMX_OP
	};

	const size_t index{ static_cast<size_t>(mnemonic) - static_cast<size_t>(InstMnemonic::Vaddubm) };
	return index < std::size(table) ? table[index] : nullptr;
}
