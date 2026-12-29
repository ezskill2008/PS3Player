#include <PS3Player/Emu/SPU/SPU.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <limits>

// Element 0 is the most significant one (ISA numbering), see VecHelpers.h.
// The "preferred slot" is word element 0.
//
// Floating point notes:
//  - Single precision follows the SPU rules (truncation, denormals are zero, no Inf/NaN).
//  - frest/frsqest/fi are not bit exact.
//  - Double precision always rounds to nearest, and no FPSCR flags are recorded.

namespace spu {
enum class AddrForm {
	D,	// RA + (I10 << 4):   lqd, stqd
	X,	// RA + RB:           lqx, stqx
	A,	// I16 << 2:          lqa, stqa
	R	// PC + (I16 << 2):   lqr, stqr
};

constexpr uint32_t kQuadMask{ SpuLocalStorage::kLocalStorageMask & ~0xFu };
constexpr uint32_t kInstMask{ SpuLocalStorage::kLocalStorageMask & ~0x3u };

Vr& rt(SPUThread& s) { return s.gpr[s.inst.rt.Get()]; }
Vr& ra(SPUThread& s) { return s.gpr[s.inst.ra.Get()]; }
Vr& rb(SPUThread& s) { return s.gpr[s.inst.rb.Get()]; }
Vr& rc(SPUThread& s) { return s.gpr[s.inst.rc.Get()]; }
Vr& rtrrr(SPUThread& s) { return s.gpr[s.inst.rtrrr.Get()]; }	// RRR form destination

uint32_t word0(const Vr& v) { return vec::get<uint32_t>(v, 0); }

void
setPreferred(Vr& d, uint32_t x) {
	d = Vr{};
	vec::set<uint32_t>(d, 0, x);
}

// ============================================================================ immediates
constexpr auto kI7{ [](const SPUThread& s) { return static_cast<int32_t>(s.inst.i7.Get()); } };
constexpr auto kI10{ [](const SPUThread& s) { return static_cast<int32_t>(s.inst.i10.Get()); } };
constexpr auto kI16{ [](const SPUThread& s) { return static_cast<int32_t>(s.inst.i16.Get()); } };
constexpr auto kU16{ [](const SPUThread& s) { return static_cast<uint32_t>(s.inst.i16.Get()) & 0xFFFFu; } };
constexpr auto kU16High{ [](const SPUThread& s) { return static_cast<uint32_t>(s.inst.i16.Get()) << 16; } };
constexpr auto kU18{ [](const SPUThread& s) { return static_cast<uint32_t>(s.inst.i18.Get()) & 0x3FFFFu; } };

// ============================================================================ generic forms
// Op(a)
template<typename T, auto Op>
void
r1(SPUThread& s) {
	vec::unary<T>(rt(s), ra(s), Op);
}

// Op(a, b)
template<typename T, auto Op>
void
rr(SPUThread& s) {
	vec::binary<T>(rt(s), ra(s), rb(s), Op);
}

// Op(a, b, t): RT is also the third source
template<typename T, auto Op>
void
rrt(SPUThread& s) {
	vec::ternary<T>(rt(s), ra(s), rb(s), rt(s), Op);
}

// Op(a, b, c): RRR form
template<typename T, auto Op>
void
rrr(SPUThread& s) {
	vec::ternary<T>(rtrrr(s), ra(s), rb(s), rc(s), Op);
}

// Op(a, imm), the immediate is sign extended or truncated to T
template<typename T, auto Op, auto Imm>
void
ri(SPUThread& s) {
	const T imm{ static_cast<T>(Imm(s)) };
	vec::unary<T>(rt(s), ra(s), [imm](T a) { return Op(a, imm); });
}

template<typename T, auto Op>
constexpr auto ri7{ &ri<T, Op, kI7> };
template<typename T, auto Op>
constexpr auto ri10{ &ri<T, Op, kI10> };

// Every element = Imm
template<typename T, auto Imm>
void
splat(SPUThread& s) {
	const T imm{ static_cast<T>(Imm(s)) };
	vec::unary<T>(rt(s), rt(s), [imm](T) { return imm; });
}

// ============================================================================ element ops
template<typename T>
constexpr uint32_t kBits{ sizeof(T) * 8 };

template<typename T>
constexpr T kTrue{ static_cast<T>(~T{ 0 }) };

constexpr auto kAdd{ [](auto a, auto b) { return a + b; } };
constexpr auto kSubFrom{ [](auto a, auto b) { return b - a; } };	// sf is rb - ra
constexpr auto kAnd{ [](auto a, auto b) { return a & b; } };
constexpr auto kAndc{ [](auto a, auto b) { return a & ~b; } };
constexpr auto kOr{ [](auto a, auto b) { return a | b; } };
constexpr auto kOrc{ [](auto a, auto b) { return a | ~b; } };
constexpr auto kXor{ [](auto a, auto b) { return a ^ b; } };
constexpr auto kNand{ [](auto a, auto b) { return ~(a & b); } };
constexpr auto kNor{ [](auto a, auto b) { return ~(a | b); } };
constexpr auto kEqv{ [](auto a, auto b) { return ~(a ^ b); } };

constexpr auto kEq{ [] <typename T>(T a, T b) { return a == b ? kTrue<T> : T{ 0 }; } };
constexpr auto kGt{ [] <typename T>(T a, T b) { return a > b ? kTrue<T> : T{ 0 }; } };	// signedness from T

constexpr auto kAvg{ [](uint8_t a, uint8_t b) { return (a + b + 1) >> 1; } };
constexpr auto kAbsDiff{ [](uint8_t a, uint8_t b) { return a > b ? a - b : b - a; } };

// ---- carry / borrow
constexpr auto kCarry{ [](uint32_t a, uint32_t b) { return static_cast<uint32_t>((uint64_t{ a } + b) >> 32); } };
constexpr auto kCarryX{ [](uint32_t a, uint32_t b, uint32_t t) {
	return static_cast<uint32_t>((uint64_t{ a } + b + (t & 1)) >> 32); } };
constexpr auto kAddX{ [](uint32_t a, uint32_t b, uint32_t t) { return a + b + (t & 1); } };
// Borrow generate: 1 means "no borrow".
constexpr auto kBorrow{ [](uint32_t a, uint32_t b) { return b >= a ? 1u : 0u; } };
constexpr auto kBorrowX{ [](uint32_t a, uint32_t b, uint32_t t) { return ((t & 1) ? b >= a : b > a) ? 1u : 0u; } };
constexpr auto kSubFromX{ [](uint32_t a, uint32_t b, uint32_t t) { return b + ~a + (t & 1); } };

// ---- shifts and rotates, b holds the count (same op for the register and immediate forms)
constexpr auto kShl{ [] <typename T>(T a, T b) {
	const uint32_t n{ b & (2 * kBits<T> - 1) };
	return n < kBits<T> ? static_cast<T>(a << n) : T{ 0 };
} };
constexpr auto kRotl{ [] <typename T>(T a, T b) { return std::rotl(a, static_cast<int>(b & (kBits<T> - 1))); } };
// "rotate and mask": a logical right shift by the negated count
constexpr auto kShr{ [] <typename T>(T a, T b) {
	const uint32_t n{ (0u - b) & (2 * kBits<T> - 1) };
	return n < kBits<T> ? static_cast<T>(a >> n) : T{ 0 };
} };
constexpr auto kSar{ [] <typename T>(T a, T b) {
	using S = std::make_signed_t<T>;
	const uint32_t n{ (0u - b) & (2 * kBits<T> - 1) };
	return static_cast<T>(static_cast<S>(a) >> std::min(n, kBits<T> - 1));
} };

// ---- multiplies: 16 x 16 -> 32 inside each word
int32_t lo16s(uint32_t x) { return static_cast<int16_t>(x); }
int32_t hi16s(uint32_t x) { return static_cast<int16_t>(x >> 16); }
uint32_t lo16u(uint32_t x) { return x & 0xFFFF; }
uint32_t hi16u(uint32_t x) { return x >> 16; }

constexpr auto kMpy{ [](uint32_t a, uint32_t b) { return lo16s(a) * lo16s(b); } };
constexpr auto kMpyu{ [](uint32_t a, uint32_t b) { return lo16u(a) * lo16u(b); } };
constexpr auto kMpyh{ [](uint32_t a, uint32_t b) { return (hi16u(a) * lo16u(b)) << 16; } };
constexpr auto kMpys{ [](uint32_t a, uint32_t b) { return (lo16s(a) * lo16s(b)) >> 16; } };
constexpr auto kMpyhh{ [](uint32_t a, uint32_t b) { return hi16s(a) * hi16s(b); } };
constexpr auto kMpyhhu{ [](uint32_t a, uint32_t b) { return hi16u(a) * hi16u(b); } };
constexpr auto kMpya{ [](uint32_t a, uint32_t b, uint32_t c) { return static_cast<uint32_t>(lo16s(a) * lo16s(b)) + c; } };
constexpr auto kMpyhha{ [](uint32_t a, uint32_t b, uint32_t t) { return static_cast<uint32_t>(hi16s(a) * hi16s(b)) + t; } };
constexpr auto kMpyhhau{ [](uint32_t a, uint32_t b, uint32_t t) { return hi16u(a) * hi16u(b) + t; } };

// ---- bit counting / extension / select
constexpr auto kClz{ [](uint32_t a) { return std::countl_zero(a); } };
constexpr auto kCntb{ [](uint8_t a) { return std::popcount(a); } };
template<typename From>
constexpr auto kSext{ [](auto a) { return static_cast<From>(a); } };
constexpr auto kSelb{ [](uint64_t a, uint64_t b, uint64_t c) { return (a & ~c) | (b & c); } };

// sumb: each word = (byte sum of rb word) : (byte sum of ra word)
constexpr auto kSumb{ [](uint32_t a, uint32_t b) {
	const auto sum{ [](uint32_t x) { return (x >> 24) + ((x >> 16) & 0xFF) + ((x >> 8) & 0xFF) + (x & 0xFF); } };
	return (sum(b) << 16) | sum(a);
} };

// ============================================================================ whole register
void
orx(SPUThread& s) {
	const Vr a{ ra(s) };
	uint32_t r{ 0 };
	for (int i{ 0 }; i < 4; ++i) r |= vec::get<uint32_t>(a, i);
	setPreferred(rt(s), r);
}

void
shufb(SPUThread& s) {
	const Vr a{ ra(s) };
	const Vr b{ rb(s) };
	const Vr c{ rc(s) };
	Vr r{};

	for (int i{ 0 }; i < 16; ++i) {
		const uint8_t sel{ vec::get<uint8_t>(c, i) };
		uint8_t x{};

		if ((sel & 0xC0) == 0x80) x = 0x00;
		else if ((sel & 0xE0) == 0xC0) x = 0xFF;
		else if ((sel & 0xE0) == 0xE0) x = 0x80;
		else x = vec::get<uint8_t>((sel & 0x10) ? b : a, sel & 0x0F);

		vec::set<uint8_t>(r, i, x);
	}

	rtrrr(s) = r;
}

// fsm*: one mask bit per element, the rightmost bit belongs to the last element.
template<typename T, auto Mask>
void
formSelectMask(SPUThread& s) {
	constexpr int n{ vec::kCount<T, Vr> };
	const uint32_t mask{ Mask(s) };
	for (int i{ 0 }; i < n; ++i)
		vec::set<T>(rt(s), i, ((mask >> (n - 1 - i)) & 1) ? kTrue<T> : T{ 0 });
}

constexpr auto kRaWord{ [](SPUThread& s) { return word0(ra(s)); } };

// gb*: collects the least significant bit of every element into the preferred slot.
template<typename T>
void
gatherBits(SPUThread& s) {
	const Vr a{ ra(s) };
	uint32_t mask{ 0 };
	for (int i{ 0 }; i < vec::kCount<T, Vr>; ++i)
		mask = (mask << 1) | (vec::get<T>(a, i) & 1u);
	setPreferred(rt(s), mask);
}

// c?d / c?x: shufb control that inserts the preferred element of RA at an address.
template<typename T, bool Indexed>
void
generateControl(SPUThread& s) {
	const uint32_t offset{ Indexed ? word0(rb(s)) : static_cast<uint32_t>(kI7(s)) };
	const uint32_t ea{ word0(ra(s)) + offset };

	// bytes of the preferred scalar inside the first source of shufb
	constexpr T pattern{ static_cast<T>(
		sizeof(T) == 1 ? 0x03ull :
		sizeof(T) == 2 ? 0x0203ull :
		sizeof(T) == 4 ? 0x00010203ull : 0x0001020304050607ull) };

	Vr r{};
	for (int i{ 0 }; i < 16; ++i)
		vec::set<uint8_t>(r, i, static_cast<uint8_t>(0x10 + i));	// keep the second source
	vec::set<T>(r, static_cast<int>((ea & 15) / sizeof(T)), pattern);
	rt(s) = r;
}

// ============================================================================ quadword shifts
enum class Quad { ShiftLeft, ShiftRight, Rotate };

// n is in bytes.
template<Quad Kind>
Vr
quadBytes(const Vr& a, uint32_t n) {
	Vr r{};
	for (uint32_t i{ 0 }; i < 16; ++i) {
		int from{ -1 };
		if constexpr (Kind == Quad::ShiftLeft) { if (i + n < 16) from = static_cast<int>(i + n); }
		else if constexpr (Kind == Quad::ShiftRight) { if (i >= n) from = static_cast<int>(i - n); }
		else from = static_cast<int>((i + n) & 15);

		if (from >= 0) vec::set<uint8_t>(r, static_cast<int>(i), vec::get<uint8_t>(a, from));
	}
	return r;
}

// n is 0..7 bits.
template<Quad Kind>
Vr
quadBits(const Vr& a, uint32_t n) {
	if (!n) return a;

	const uint64_t hi{ vec::get<uint64_t>(a, 0) };
	const uint64_t lo{ vec::get<uint64_t>(a, 1) };
	uint64_t rhi{};
	uint64_t rlo{};

	if constexpr (Kind == Quad::ShiftRight) {
		rhi = hi >> n;
		rlo = (lo >> n) | (hi << (64 - n));
	}
	else {
		rhi = (hi << n) | (lo >> (64 - n));
		rlo = lo << n;
		if constexpr (Kind == Quad::Rotate) rlo |= hi >> (64 - n);
	}

	Vr r{};
	vec::set<uint64_t>(r, 0, rhi);
	vec::set<uint64_t>(r, 1, rlo);
	return r;
}

// Count sources
constexpr auto kCountRb{ [](SPUThread& s) { return word0(rb(s)); } };
constexpr auto kCountRbBytes{ [](SPUThread& s) { return word0(rb(s)) >> 3; } };	// *bybi forms
constexpr auto kCountI7{ [](SPUThread& s) { return static_cast<uint32_t>(kI7(s)); } };

// Right shifts take the negated count.
template<Quad Kind, uint32_t Mask, auto Count>
uint32_t
quadCount(SPUThread& s) {
	const uint32_t n{ Count(s) };
	if constexpr (Kind == Quad::ShiftRight) return (0u - n) & Mask;
	else return n & Mask;
}

template<Quad Kind, auto Count>
void
shiftQuadBits(SPUThread& s) {
	rt(s) = quadBits<Kind>(ra(s), quadCount<Kind, 7, Count>(s));
}

template<Quad Kind, auto Count>
void
shiftQuadBytes(SPUThread& s) {
	constexpr uint32_t mask{ Kind == Quad::Rotate ? 0x0Fu : 0x1Fu };
	rt(s) = quadBytes<Kind>(ra(s), quadCount<Kind, mask, Count>(s));
}

// ============================================================================ load / store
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

// ============================================================================ halt / stop
void
halt(SPUThread& s) {
	s.stopped = true;
	s.halted = true;
}

// Compares the preferred slots, T decides signedness.
template<typename T, auto Cmp, bool Immediate>
void
haltIf(SPUThread& s) {
	const T a{ static_cast<T>(word0(ra(s))) };
	T b{};
	if constexpr (Immediate) b = static_cast<T>(kI10(s));
	else b = static_cast<T>(word0(rb(s)));

	if (Cmp(a, b)) halt(s);
}

constexpr auto kIsEq{ [](auto a, auto b) { return a == b; } };
constexpr auto kIsGt{ [](auto a, auto b) { return a > b; } };

// The signal to the PPU (thread group exit status, event queues, mailboxes) belongs to the
// SPU thread manager: once it exists it should look at stopped/stopCode after each instruction.
void
stop(SPUThread& s) {
	s.stopCode = s.inst.raw & 0x3FFF;
	s.stopped = true;
}

// stopd: stop and signal with dependencies, always signals type 0x3FFF.
void
stopd(SPUThread& s) {
	s.stopCode = 0x3FFF;
	s.stopped = true;
}

// ============================================================================ branches
enum class Target { Relative, Absolute, Register };
enum class Cond { Always, Zero, NotZero, HalfZero, HalfNotZero };

// Indirect branches: the D bit disables and the E bit enables interrupts.
void
applyInterruptBits(SPUThread& s) {
	const bool disable{ (s.inst.raw & (1u << 19)) != 0 };	// instruction bit 12
	const bool enable{ (s.inst.raw & (1u << 18)) != 0 };	// instruction bit 13

	if (enable && !disable) s.interruptsEnabled = true;
	else if (disable && !enable) s.interruptsEnabled = false;
}

template<Target Kind>
uint32_t
branchTarget(SPUThread& s) {
	if constexpr (Kind == Target::Register) return word0(ra(s)) & kInstMask;
	else {
		const uint32_t disp{ static_cast<uint32_t>(kI16(s) * 4) };
		return (Kind == Target::Relative ? s.pc + disp : disp) & kInstMask;
	}
}

template<Cond C>
bool
condition(SPUThread& s) {
	if constexpr (C == Cond::Always) return true;
	else if constexpr (C == Cond::Zero) return word0(rt(s)) == 0;
	else if constexpr (C == Cond::NotZero) return word0(rt(s)) != 0;
	// halfword forms test the low halfword of the preferred slot
	else if constexpr (C == Cond::HalfZero) return (word0(rt(s)) & 0xFFFF) == 0;
	else return (word0(rt(s)) & 0xFFFF) != 0;
}

template<Target Kind, Cond C = Cond::Always, bool Link = false>
void
branch(SPUThread& s) {
	// Read the target first, RT may be the same register as RA.
	const uint32_t target{ branchTarget<Kind>(s) };
	const bool taken{ condition<C>(s) };

	if constexpr (Link) setPreferred(rt(s), (s.pc + 4) & kInstMask);

	if (taken) {
		s.npc = target;
		if constexpr (Kind == Target::Register) applyInterruptBits(s);
	}
}

// bisled: branch indirect and set link if external data.
// The link is always written. It should branch to RA (and apply D/E) only when the SPU event
// facility has a pending event, i.e. channel SPU_RdEventStat has a non-zero count.
// Event sources are MFC tag completion, mailboxes, signals and the decrementer, none of which
// exist yet, so the branch is never taken.
void
bisled(SPUThread& s) {
	setPreferred(rt(s), (s.pc + 4) & kInstMask);
}

void
iret(SPUThread& s) {
	s.npc = s.srr0 & kInstMask;
	applyInterruptBits(s);
}

// ============================================================================ hints / sync
// nop, lnop, hbr, hbra, hbrr: pipeline filler and branch prediction hints, no visible effect.
void noOp(SPUThread&) {}

// sync: waits for all earlier loads, stores and channel accesses before fetching the next
// instruction. Needs the MFC: should order local storage accesses against DMA done by other
// threads. sync.c (bit 11) also orders channel writes. A recompiler must additionally drop
// translated blocks here, this is how SPU code publishes self modified or DMA loaded code.
void
sync(SPUThread&) {
}

// dsync: forces all earlier loads, stores and channel accesses to complete before later ones
// start. Needs the MFC for the same reason as sync (no instruction refetch).
void
dsync(SPUThread&) {
}

// ============================================================================ SPRs / channels
// The CBE defines no architected SPRs for the SPU, so these just use the register file.
void mfspr(SPUThread& s) { rt(s) = s.spr[s.inst.ra.Get()]; }
void mtspr(SPUThread& s) { s.spr[s.inst.ra.Get()] = rt(s); }

// Channels (number is in the RA field):
//   0-2   SPU event status / mask / ack          3-4   signal notification 1, 2
//   7-8   decrementer write / read               9, 11, 12  MFC sync, event mask, tag mask read
//   13-15 machine status, SRR0 write / read      16-21 MFC LSA, EAH, EAL, size, tag, command
//   22-27 tag mask / update / status, list stall, atomic status
//   28-30 outbound mailbox, inbound mailbox, outbound interrupt mailbox

// rchcnt: RT preferred slot = number of items that can be read from / written to the channel
// without stalling (mailbox depth, free MFC queue entries, completed tag status...).
// Needs the MFC and mailboxes.
void
rchcnt(SPUThread&) {
}

// rdch: reads a channel into the RT preferred slot, blocking while its count is zero.
// Needs the MFC, mailboxes, signal registers, events and the decrementer.
void
rdch(SPUThread&) {
}

// wrch: writes the RT preferred slot to a channel, blocking while it is full. Writing
// MFC_Cmd queues the DMA described by channels 16-20 between local and main storage.
// Needs the MFC, mailboxes, events and the decrementer.
void
wrch(SPUThread&) {
}

// ============================================================================ single precision
// SPU singles have no Inf/NaN (exponent 255 is an ordinary value) and no denormals, so every
// one of them is exactly representable as a double.
double
fromSpu(uint32_t x) {
	const uint64_t sign{ uint64_t{ x & 0x80000000u } << 32 };
	const uint32_t exp{ (x >> 23) & 0xFF };
	if (!exp) return std::bit_cast<double>(sign);

	return std::bit_cast<double>(sign | (uint64_t{ exp + 896u } << 52) | (uint64_t{ x & 0x7FFFFFu } << 29));
}

// Truncates toward zero, clamps to the largest magnitude, flushes underflow to +0.
uint32_t
toSpu(double v) {
	const uint64_t x{ std::bit_cast<uint64_t>(v) };
	const uint32_t sign{ static_cast<uint32_t>(x >> 32) & 0x80000000u };
	const int exp{ static_cast<int>((x >> 52) & 0x7FF) - 896 };

	if (exp <= 0) return 0;
	if (exp > 255) return sign | 0x7FFFFFFFu;

	return sign | (static_cast<uint32_t>(exp) << 23) | static_cast<uint32_t>((x >> 29) & 0x7FFFFF);
}

// a + b rounded toward zero in double, so the later truncation to single is exact.
double
addTruncated(double a, double b) {
	const double sum{ a + b };
	const double bv{ sum - a };
	const double error{ (a - (sum - bv)) + (b - bv) };	// TwoSum

	if (error != 0.0 && std::signbit(error) != std::signbit(sum))
		return std::nextafter(sum, 0.0);

	return sum;
}

constexpr auto kFa{ [](uint32_t a, uint32_t b) { return toSpu(addTruncated(fromSpu(a), fromSpu(b))); } };
constexpr auto kFs{ [](uint32_t a, uint32_t b) { return toSpu(addTruncated(fromSpu(a), -fromSpu(b))); } };
constexpr auto kFm{ [](uint32_t a, uint32_t b) { return toSpu(fromSpu(a) * fromSpu(b)); } };	// exact
// The products are exact in double, so these are true fused operations.
constexpr auto kFma{ [](uint32_t a, uint32_t b, uint32_t c) {
	return toSpu(addTruncated(fromSpu(a) * fromSpu(b), fromSpu(c))); } };
constexpr auto kFms{ [](uint32_t a, uint32_t b, uint32_t c) {
	return toSpu(addTruncated(fromSpu(a) * fromSpu(b), -fromSpu(c))); } };
constexpr auto kFnms{ [](uint32_t a, uint32_t b, uint32_t c) {
	return toSpu(addTruncated(fromSpu(c), -(fromSpu(a) * fromSpu(b)))); } };

constexpr auto kFceq{ [](uint32_t a, uint32_t b) { return fromSpu(a) == fromSpu(b) ? ~0u : 0u; } };
constexpr auto kFcgt{ [](uint32_t a, uint32_t b) { return fromSpu(a) > fromSpu(b) ? ~0u : 0u; } };
constexpr auto kFcmeq{ [](uint32_t a, uint32_t b) { return std::fabs(fromSpu(a)) == std::fabs(fromSpu(b)) ? ~0u : 0u; } };
constexpr auto kFcmgt{ [](uint32_t a, uint32_t b) { return std::fabs(fromSpu(a)) > std::fabs(fromSpu(b)) ? ~0u : 0u; } };

// Estimates: hardware returns a base/step pair that fi interpolates. Here frest/frsqest return
// the full result directly and fi passes it through, so the usual fi + Newton-Raphson
// sequences converge, but results are not bit exact.
constexpr auto kFrest{ [](uint32_t a) {
	const double x{ fromSpu(a) };
	if (x == 0.0) return (a & 0x80000000u) | 0x7FFFFFFFu;
	return toSpu(1.0 / x);
} };
constexpr auto kFrsqest{ [](uint32_t a) {
	const double x{ std::fabs(fromSpu(a)) };
	if (x == 0.0) return 0x7FFFFFFFu;
	return toSpu(1.0 / std::sqrt(x));
} };
constexpr auto kFi{ [](uint32_t, uint32_t b) { return b; } };

// ---- conversions, the I8 field holds a biased power of two scale
void
csflt(SPUThread& s) {
	const int scale{ 155 - static_cast<int>(s.inst.i8.Get()) };
	vec::unary<uint32_t>(rt(s), ra(s), [scale](uint32_t a) {
		return toSpu(std::ldexp(static_cast<double>(static_cast<int32_t>(a)), -scale)); });
}

void
cuflt(SPUThread& s) {
	const int scale{ 155 - static_cast<int>(s.inst.i8.Get()) };
	vec::unary<uint32_t>(rt(s), ra(s), [scale](uint32_t a) {
		return toSpu(std::ldexp(static_cast<double>(a), -scale)); });
}

// Saturating conversion to I.
template<typename I>
void
floatToInt(SPUThread& s) {
	const int scale{ 173 - static_cast<int>(s.inst.i8.Get()) };
	vec::unary<uint32_t>(rt(s), ra(s), [scale](uint32_t a) {
		constexpr double lo{ static_cast<double>(std::numeric_limits<I>::min()) };
		constexpr double hi{ static_cast<double>(std::numeric_limits<I>::max()) };
		const double v{ std::clamp(std::ldexp(fromSpu(a), scale), lo, hi) };
		return static_cast<uint32_t>(static_cast<I>(v));
		});
}

// ============================================================================ double precision
constexpr uint64_t kSign64{ 0x8000000000000000ull };
constexpr uint64_t kExp64{ 0x7FF0000000000000ull };
constexpr uint64_t kFrac64{ 0x000FFFFFFFFFFFFFull };
constexpr uint64_t kDefaultNan{ 0x7FF8000000000000ull };

// Denormal inputs are treated as zero.
double
fromDp(uint64_t x) {
	if (!(x & kExp64)) x &= kSign64;
	return std::bit_cast<double>(x);
}

uint64_t
toDp(double v) {
	return std::isnan(v) ? kDefaultNan : std::bit_cast<uint64_t>(v);
}

// negation that leaves NaN alone
uint64_t
negateDp(double v) {
	return std::isnan(v) ? kDefaultNan : std::bit_cast<uint64_t>(v) ^ kSign64;
}

constexpr auto kDfa{ [](uint64_t a, uint64_t b) { return toDp(fromDp(a) + fromDp(b)); } };
constexpr auto kDfs{ [](uint64_t a, uint64_t b) { return toDp(fromDp(a) - fromDp(b)); } };
constexpr auto kDfm{ [](uint64_t a, uint64_t b) { return toDp(fromDp(a) * fromDp(b)); } };
constexpr auto kDfma{ [](uint64_t a, uint64_t b, uint64_t t) {
	return toDp(std::fma(fromDp(a), fromDp(b), fromDp(t))); } };
constexpr auto kDfms{ [](uint64_t a, uint64_t b, uint64_t t) {
	return toDp(std::fma(fromDp(a), fromDp(b), -fromDp(t))); } };
constexpr auto kDfnma{ [](uint64_t a, uint64_t b, uint64_t t) {
	return negateDp(std::fma(fromDp(a), fromDp(b), fromDp(t))); } };
constexpr auto kDfnms{ [](uint64_t a, uint64_t b, uint64_t t) {
	return negateDp(std::fma(fromDp(a), fromDp(b), -fromDp(t))); } };

// The double compares and dftsv do not exist on the PS3's Cell BE (PowerXCell 8i only).
constexpr auto kDfceq{ [](uint64_t a, uint64_t b) { return fromDp(a) == fromDp(b) ? ~0ull : 0ull; } };
constexpr auto kDfcgt{ [](uint64_t a, uint64_t b) { return fromDp(a) > fromDp(b) ? ~0ull : 0ull; } };
constexpr auto kDfcmeq{ [](uint64_t a, uint64_t b) { return std::fabs(fromDp(a)) == std::fabs(fromDp(b)) ? ~0ull : 0ull; } };
constexpr auto kDfcmgt{ [](uint64_t a, uint64_t b) { return std::fabs(fromDp(a)) > std::fabs(fromDp(b)) ? ~0ull : 0ull; } };

// dftsv: I7 selects the classes to test for.
void
dftsv(SPUThread& s) {
	const uint32_t tests{ static_cast<uint32_t>(kI7(s)) & 0x7F };
	vec::unary<uint64_t>(rt(s), ra(s), [tests](uint64_t a) {
		const bool neg{ (a & kSign64) != 0 };
		const uint64_t exp{ a & kExp64 };
		const uint64_t frac{ a & kFrac64 };
		uint32_t cls{ 0 };

		if (exp == kExp64) cls = frac ? 0x40u : (neg ? 0x10u : 0x20u);
		else if (!exp) cls = frac ? (neg ? 0x01u : 0x02u) : (neg ? 0x04u : 0x08u);

		return (cls & tests) ? ~0ull : 0ull;
		});
}

// frds: double -> single into word elements 0 and 2, the other words are cleared.
void
frds(SPUThread& s) {
	const Vr a{ ra(s) };
	Vr r{};
	for (int i{ 0 }; i < 2; ++i) {
		float f{ static_cast<float>(fromDp(vec::get<uint64_t>(a, i))) };
		if (std::fpclassify(f) == FP_SUBNORMAL) f = std::copysign(0.0f, f);
		vec::set<uint32_t>(r, i * 2, std::isnan(f) ? 0x7FC00000u : std::bit_cast<uint32_t>(f));
	}
	rt(s) = r;
}

// fesd: single in word elements 0 and 2 -> double.
void
fesd(SPUThread& s) {
	const Vr a{ ra(s) };
	Vr r{};
	for (int i{ 0 }; i < 2; ++i) {
		uint32_t w{ vec::get<uint32_t>(a, i * 2) };
		if (!(w & 0x7F800000u)) w &= 0x80000000u;
		vec::set<uint64_t>(r, i, toDp(static_cast<double>(std::bit_cast<float>(w))));
	}
	rt(s) = r;
}

void fscrrd(SPUThread& s) { rt(s) = s.fpscr; }
void fscrwr(SPUThread& s) { s.fpscr = ra(s); }
}

typedef void(*instructionOp)(SPUThread& spu);

using InstTable = std::array<instructionOp, static_cast<size_t>(SpuMnemonic::Count)>;

constexpr InstTable
makeInstTable() {
	using namespace spu;

	InstTable t{};
	const auto set{ [&t](SpuMnemonic m, instructionOp op) { t[static_cast<size_t>(m)] = op; } };
	using enum SpuMnemonic;

	// ---- load / store
	set(Lqd,	loadq<AddrForm::D>);
	set(Lqx,	loadq<AddrForm::X>);
	set(Lqa,	loadq<AddrForm::A>);
	set(Lqr,	loadq<AddrForm::R>);
	set(Stqd,	storeq<AddrForm::D>);
	set(Stqx,	storeq<AddrForm::X>);
	set(Stqa,	storeq<AddrForm::A>);
	set(Stqr,	storeq<AddrForm::R>);

	// ---- insertion controls
	set(Cbd,	generateControl<uint8_t, false>);
	set(Cbx,	generateControl<uint8_t, true>);
	set(Chd,	generateControl<uint16_t, false>);
	set(Chx,	generateControl<uint16_t, true>);
	set(Cwd,	generateControl<uint32_t, false>);
	set(Cwx,	generateControl<uint32_t, true>);
	set(Cdd,	generateControl<uint64_t, false>);
	set(Cdx,	generateControl<uint64_t, true>);

	// ---- constants
	set(Il,		splat<uint32_t, kI16>);
	set(Ila,	splat<uint32_t, kU18>);
	set(Ilh,	splat<uint16_t, kU16>);
	set(Ilhu,	splat<uint32_t, kU16High>);
	set(Iohl,	[](SPUThread& s) {
		const uint32_t imm{ kU16(s) };
		vec::unary<uint32_t>(rt(s), rt(s), [imm](uint32_t a) { return a | imm; });
		});
	set(Fsmbi,	formSelectMask<uint8_t, kU16>);

	// ---- add / subtract
	set(A,		rr<uint32_t, kAdd>);
	set(Ah,		rr<uint16_t, kAdd>);
	set(Ai,		ri10<uint32_t, kAdd>);
	set(Ahi,	ri10<uint16_t, kAdd>);
	set(Sf,		rr<uint32_t, kSubFrom>);
	set(Sfh,	rr<uint16_t, kSubFrom>);
	set(Sfi,	ri10<uint32_t, kSubFrom>);
	set(Sfhi,	ri10<uint16_t, kSubFrom>);
	set(Addx,	rrt<uint32_t, kAddX>);
	set(Sfx,	rrt<uint32_t, kSubFromX>);
	set(Cg,		rr<uint32_t, kCarry>);
	set(Cgx,	rrt<uint32_t, kCarryX>);
	set(Bg,		rr<uint32_t, kBorrow>);
	set(Bgx,	rrt<uint32_t, kBorrowX>);

	// ---- multiply
	set(Mpy,	rr<uint32_t, kMpy>);
	set(Mpyu,	rr<uint32_t, kMpyu>);
	set(Mpyi,	ri10<uint32_t, kMpy>);
	set(Mpyui,	ri10<uint32_t, kMpyu>);
	set(Mpya,	rrr<uint32_t, kMpya>);
	set(Mpyh,	rr<uint32_t, kMpyh>);
	set(Mpys,	rr<uint32_t, kMpys>);
	set(Mpyhh,	rr<uint32_t, kMpyhh>);
	set(Mpyhhu,	rr<uint32_t, kMpyhhu>);
	set(Mpyhha,	rrt<uint32_t, kMpyhha>);
	set(Mpyhhau, rrt<uint32_t, kMpyhhau>);

	// ---- bytes, counts, masks
	set(Clz,	r1<uint32_t, kClz>);
	set(Cntb,	r1<uint8_t, kCntb>);
	set(Fsmb,	formSelectMask<uint8_t, kRaWord>);
	set(Fsmh,	formSelectMask<uint16_t, kRaWord>);
	set(Fsm,	formSelectMask<uint32_t, kRaWord>);
	set(Gbb,	gatherBits<uint8_t>);
	set(Gbh,	gatherBits<uint16_t>);
	set(Gb,		gatherBits<uint32_t>);
	set(Avgb,	rr<uint8_t, kAvg>);
	set(Absdb,	rr<uint8_t, kAbsDiff>);
	set(Sumb,	rr<uint32_t, kSumb>);
	set(Xsbh,	r1<uint16_t, kSext<int8_t>>);
	set(Xshw,	r1<uint32_t, kSext<int16_t>>);
	set(Xswd,	r1<uint64_t, kSext<int32_t>>);

	// ---- logical
	set(And,	rr<uint64_t, kAnd>);
	set(Andc,	rr<uint64_t, kAndc>);
	set(Andbi,	ri10<uint8_t, kAnd>);
	set(Andhi,	ri10<uint16_t, kAnd>);
	set(Andi,	ri10<uint32_t, kAnd>);
	set(Or,		rr<uint64_t, kOr>);
	set(Orc,	rr<uint64_t, kOrc>);
	set(Orbi,	ri10<uint8_t, kOr>);
	set(Orhi,	ri10<uint16_t, kOr>);
	set(Ori,	ri10<uint32_t, kOr>);
	set(Orx,	orx);
	set(Xor,	rr<uint64_t, kXor>);
	set(Xorbi,	ri10<uint8_t, kXor>);
	set(Xorhi,	ri10<uint16_t, kXor>);
	set(Xori,	ri10<uint32_t, kXor>);
	set(Nand,	rr<uint64_t, kNand>);
	set(Nor,	rr<uint64_t, kNor>);
	set(Eqv,	rr<uint64_t, kEqv>);
	set(Selb,	rrr<uint64_t, kSelb>);
	set(Shufb,	shufb);

	// ---- element shifts and rotates
	set(Shlh,	rr<uint16_t, kShl>);
	set(Shlhi,	ri7<uint16_t, kShl>);
	set(Shl,	rr<uint32_t, kShl>);
	set(Shli,	ri7<uint32_t, kShl>);
	set(Roth,	rr<uint16_t, kRotl>);
	set(Rothi,	ri7<uint16_t, kRotl>);
	set(Rot,	rr<uint32_t, kRotl>);
	set(Roti,	ri7<uint32_t, kRotl>);
	set(Rothm,	rr<uint16_t, kShr>);
	set(Rothmi,	ri7<uint16_t, kShr>);
	set(Rotm,	rr<uint32_t, kShr>);
	set(Rotmi,	ri7<uint32_t, kShr>);
	set(Rotmah,	rr<uint16_t, kSar>);
	set(Rotmahi, ri7<uint16_t, kSar>);
	set(Rotma,	rr<uint32_t, kSar>);
	set(Rotmai,	ri7<uint32_t, kSar>);

	// ---- quadword shifts and rotates
	set(Shlqbi,		shiftQuadBits<Quad::ShiftLeft, kCountRb>);
	set(Shlqbii,	shiftQuadBits<Quad::ShiftLeft, kCountI7>);
	set(Shlqby,		shiftQuadBytes<Quad::ShiftLeft, kCountRb>);
	set(Shlqbyi,	shiftQuadBytes<Quad::ShiftLeft, kCountI7>);
	set(Shlqbybi,	shiftQuadBytes<Quad::ShiftLeft, kCountRbBytes>);
	set(Rotqbi,		shiftQuadBits<Quad::Rotate, kCountRb>);
	set(Rotqbii,	shiftQuadBits<Quad::Rotate, kCountI7>);
	set(Rotqby,		shiftQuadBytes<Quad::Rotate, kCountRb>);
	set(Rotqbyi,	shiftQuadBytes<Quad::Rotate, kCountI7>);
	set(Rotqbybi,	shiftQuadBytes<Quad::Rotate, kCountRbBytes>);
	set(Rotqmbi,	shiftQuadBits<Quad::ShiftRight, kCountRb>);
	set(Rotqmbii,	shiftQuadBits<Quad::ShiftRight, kCountI7>);
	set(Rotqmby,	shiftQuadBytes<Quad::ShiftRight, kCountRb>);
	set(Rotqmbyi,	shiftQuadBytes<Quad::ShiftRight, kCountI7>);
	set(Rotqmbybi,	shiftQuadBytes<Quad::ShiftRight, kCountRbBytes>);

	// ---- compare
	set(Ceqb,	rr<uint8_t, kEq>);
	set(Ceqh,	rr<uint16_t, kEq>);
	set(Ceq,	rr<uint32_t, kEq>);
	set(Ceqbi,	ri10<uint8_t, kEq>);
	set(Ceqhi,	ri10<uint16_t, kEq>);
	set(Ceqi,	ri10<uint32_t, kEq>);
	set(Cgtb,	rr<int8_t, kGt>);
	set(Cgth,	rr<int16_t, kGt>);
	set(Cgt,	rr<int32_t, kGt>);
	set(Cgtbi,	ri10<int8_t, kGt>);
	set(Cgthi,	ri10<int16_t, kGt>);
	set(Cgti,	ri10<int32_t, kGt>);
	set(Clgtb,	rr<uint8_t, kGt>);
	set(Clgth,	rr<uint16_t, kGt>);
	set(Clgt,	rr<uint32_t, kGt>);
	set(Clgtbi,	ri10<uint8_t, kGt>);
	set(Clgthi,	ri10<uint16_t, kGt>);
	set(Clgti,	ri10<uint32_t, kGt>);

	// ---- halt
	set(Heq,	haltIf<uint32_t, kIsEq, false>);
	set(Heqi,	haltIf<uint32_t, kIsEq, true>);
	set(Hgt,	haltIf<int32_t, kIsGt, false>);
	set(Hgti,	haltIf<int32_t, kIsGt, true>);
	set(Hlgt,	haltIf<uint32_t, kIsGt, false>);
	set(Hlgti,	haltIf<uint32_t, kIsGt, true>);

	// ---- branch
	set(Br,		branch<Target::Relative>);
	set(Bra,	branch<Target::Absolute>);
	set(Brsl,	branch<Target::Relative, Cond::Always, true>);
	set(Brasl,	branch<Target::Absolute, Cond::Always, true>);
	set(Bi,		branch<Target::Register>);
	set(Bisl,	branch<Target::Register, Cond::Always, true>);
	set(Brz,	branch<Target::Relative, Cond::Zero>);
	set(Brnz,	branch<Target::Relative, Cond::NotZero>);
	set(Brhz,	branch<Target::Relative, Cond::HalfZero>);
	set(Brhnz,	branch<Target::Relative, Cond::HalfNotZero>);
	set(Biz,	branch<Target::Register, Cond::Zero>);
	set(Binz,	branch<Target::Register, Cond::NotZero>);
	set(Bihz,	branch<Target::Register, Cond::HalfZero>);
	set(Bihnz,	branch<Target::Register, Cond::HalfNotZero>);
	set(Bisled,	bisled);
	set(Iret,	iret);

	// ---- single precision
	set(Fa,		rr<uint32_t, kFa>);
	set(Fs,		rr<uint32_t, kFs>);
	set(Fm,		rr<uint32_t, kFm>);
	set(Fma,	rrr<uint32_t, kFma>);
	set(Fms,	rrr<uint32_t, kFms>);
	set(Fnms,	rrr<uint32_t, kFnms>);
	set(Fceq,	rr<uint32_t, kFceq>);
	set(Fcgt,	rr<uint32_t, kFcgt>);
	set(Fcmeq,	rr<uint32_t, kFcmeq>);
	set(Fcmgt,	rr<uint32_t, kFcmgt>);
	set(Frest,	r1<uint32_t, kFrest>);
	set(Frsqest, r1<uint32_t, kFrsqest>);
	set(Fi,		rr<uint32_t, kFi>);
	set(Csflt,	csflt);
	set(Cuflt,	cuflt);
	set(Cflts,	floatToInt<int32_t>);
	set(Cfltu,	floatToInt<uint32_t>);

	// ---- double precision
	set(Dfa,	rr<uint64_t, kDfa>);
	set(Dfs,	rr<uint64_t, kDfs>);
	set(Dfm,	rr<uint64_t, kDfm>);
	set(Dfma,	rrt<uint64_t, kDfma>);
	set(Dfms,	rrt<uint64_t, kDfms>);
	set(Dfnma,	rrt<uint64_t, kDfnma>);
	set(Dfnms,	rrt<uint64_t, kDfnms>);
	set(Dfceq,	rr<uint64_t, kDfceq>);
	set(Dfcgt,	rr<uint64_t, kDfcgt>);
	set(Dfcmeq,	rr<uint64_t, kDfcmeq>);
	set(Dfcmgt,	rr<uint64_t, kDfcmgt>);
	set(Dftsv,	dftsv);
	set(Frds,	frds);
	set(Fesd,	fesd);
	set(Fscrrd,	fscrrd);
	set(Fscrwr,	fscrwr);

	// ---- control, channels
	set(Stop,	stop);
	set(Stopd,	stopd);
	set(Nop,	noOp);
	set(Lnop,	noOp);
	set(Hbr,	noOp);
	set(Hbra,	noOp);
	set(Hbrr,	noOp);
	set(Sync,	spu::sync);
	set(Dsync,	spu::dsync);
	set(Mfspr,	mfspr);
	set(Mtspr,	mtspr);
	set(Rchcnt,	rchcnt);
	set(Rdch,	rdch);
	set(Wrch,	wrch);

	return t;
}

constexpr static InstTable insts{ makeInstTable() };

// Every mnemonic needs a handler.
static_assert([] {
	for (const instructionOp op : insts)
		if (!op) return false;
	return true;
}());
