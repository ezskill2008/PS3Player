#pragma once
#include <PS3Player/Emu/PPU/PPU.h>

typedef void(*PPUWrapFunc)(PPUThread&);

template<typename T>
T readFunctionArg(PPUThread& thread, size_t index) {
    const uint64_t raw{ thread.reg.gpr[3 + index] };

    if constexpr (std::is_pointer_v<T>) {
        const uint32_t addr{ static_cast<uint32_t>(raw) };

        // Guest NULL must stay NULL, not become Base()
        if (!addr) return nullptr;

        return reinterpret_cast<T>(thread.guestMem->Base() + addr);
    }
    else {
        return static_cast<T>(raw);
    }
}

template<typename T>
bool validFunctionArg(PPUThread& thread, size_t index) {
    if constexpr (std::is_pointer_v<T>) {
        using Pointee = std::remove_pointer_t<T>;

        const uint32_t addr{ static_cast<uint32_t>(thread.reg.gpr[3 + index]) };
        if (!addr) return true;   // the handler decides if NULL is allowed

        // void* has no size, so only the first byte can be checked here
        uint32_t size{ 1 };
        if constexpr (!std::is_void_v<Pointee>)
            size = static_cast<uint32_t>(sizeof(Pointee));

        return thread.guestMem->IsCommitted(addr, size);
    }
    else {
        return true;
    }
}

template<typename T>
uint64_t functionReturn(T value) {
    if constexpr (std::is_signed_v<T> && sizeof(T) < sizeof(uint64_t))
        return static_cast<uint64_t>(static_cast<int64_t>(value));

    return static_cast<uint64_t>(value);
}

template<typename Ret, typename... Args, size_t... I>
void invokeFunctionImpl(
    PPUThread& thread,
    Ret(*function)(PPUThread&, Args...),
    std::index_sequence<I...>) {
    if (!(validFunctionArg<Args>(thread, I) && ...)) {
        thread.reg.gpr[3] = functionReturn(static_cast<int32_t>(CELL_EFAULT));
        return;
    }

    if constexpr (std::is_void_v<Ret>) {
        function(thread, readFunctionArg<Args>(thread, I)...);
    }
    else {
        const Ret result{ function(thread, readFunctionArg<Args>(thread, I)...) };

        thread.reg.gpr[3] = functionReturn(result);
    }
}

template<typename Ret, typename... Args>
void invokeFunction(
    PPUThread& thread,
    Ret(*function)(PPUThread&, Args...)) {
    static_assert(sizeof...(Args) <= 8,
        "Too many register-passed syscall arguments");

    invokeFunctionImpl(
        thread,
        function,
        std::index_sequence_for<Args...>{});
}

//TODO: Print function when called?
template<auto Function>
void functionBinding(PPUThread& thread) {
    invokeFunction(thread, Function);
}
