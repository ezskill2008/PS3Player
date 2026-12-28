#pragma once
#include <cstdint>
#include <cstring>
#include <type_traits>

struct alignas(16) Vr {
	uint8_t b[16]{};
};

namespace vec {
template<typename T, typename Reg>
constexpr int kCount{ static_cast<int>(sizeof(Reg) / sizeof(T)) };

template<typename T, typename Reg>
T
get(const Reg& v, int i) {
	static_assert(std::is_trivially_copyable_v<Reg> && sizeof(T) <= sizeof(Reg));
	T x{};
	std::memcpy(&x, reinterpret_cast<const uint8_t*>(&v) + sizeof(Reg) - (i + 1) * sizeof(T), sizeof(T));
	return x;
}

template<typename T, typename Reg>
void
set(Reg& v, int i, T x) {
	static_assert(std::is_trivially_copyable_v<Reg> && sizeof(T) <= sizeof(Reg));
	std::memcpy(reinterpret_cast<uint8_t*>(&v) + sizeof(Reg) - (i + 1) * sizeof(T), &x, sizeof(T));
}

template<typename T, typename Reg, typename F>
void
unary(Reg& d, Reg a, F f) {
	for (int i{ 0 }; i < kCount<T, Reg>; ++i)
		set<T>(d, i, static_cast<T>(f(get<T>(a, i))));
}

template<typename T, typename Reg, typename F>
void
binary(Reg& d, Reg a, Reg b, F f) {
	for (int i{ 0 }; i < kCount<T, Reg>; ++i)
		set<T>(d, i, static_cast<T>(f(get<T>(a, i), get<T>(b, i))));
}

template<typename T, typename Reg, typename F>
void
ternary(Reg& d, Reg a, Reg b, Reg c, F f) {
	for (int i{ 0 }; i < kCount<T, Reg>; ++i)
		set<T>(d, i, static_cast<T>(f(get<T>(a, i), get<T>(b, i), get<T>(c, i))));
}
}
