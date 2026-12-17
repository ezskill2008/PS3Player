#include <PS3Player/LV2/Kernel/Syscall.h>

#include <PS3Player/LV2/Kernel/memory.h>
#include <PS3Player/LV2/Kernel/mutex.h>
#include <PS3Player/LV2/Kernel/sprocess.h>
#include <PS3Player/LV2/Kernel/tty.h>

#include <array>
#include <cstdint>
#include <type_traits>
#include <utility>

typedef void(*systemCallFunc)(PPUThread& ppu);

template<typename T>
T readSyscallArg(PPUThread& thread, size_t index) {
    return static_cast<T>(thread.reg.gpr[3 + index]);
}

template<typename T>
uint64_t
syscallReturn(T value)
{
    if constexpr (sizeof(T) < sizeof(uint64_t))
        return static_cast<uint64_t>(
            static_cast<std::make_unsigned_t<T>>(value));

    return static_cast<uint64_t>(value);
}

template<typename Ret, typename... Args, size_t... I>
void invokeSyscallImpl(
    PPUThread& thread,
    Ret(*function)(PPUThread&, Args...),
    std::index_sequence<I...>) {
    if constexpr (std::is_void_v<Ret>) {
        function(thread, readSyscallArg<Args>(thread, I)...);
    }
    else {
        const Ret result{ function(thread, readSyscallArg<Args>(thread, I)...) };

        thread.reg.gpr[3] = syscallReturn(result);
    }
}

template<typename Ret, typename... Args>
void invokeSyscall(
    PPUThread& thread,
    Ret(*function)(PPUThread&, Args...)) {
    static_assert(sizeof...(Args) <= 8,
        "Too many register-passed syscall arguments");

    invokeSyscallImpl(
        thread,
        function,
        std::index_sequence_for<Args...>{});
}

template<auto Function>
void syscallBinding(PPUThread& thread) {
    invokeSyscall(thread, Function);
}

constexpr std::array<systemCallFunc, 1024> getFunctionTable() {
    std::array<systemCallFunc, 1024> arr{};

    arr[22] = &syscallBinding<sys_process_exit2>;
    
    arr[100] = &syscallBinding<sys_mutex_create>;
    arr[101] = &syscallBinding<sys_mutex_destroy>;
    arr[102] = &syscallBinding<sys_mutex_lock>;
    arr[103] = &syscallBinding<sys_mutex_trylock>;
    arr[104] = &syscallBinding<sys_mutex_unlock>;

    arr[348] = &syscallBinding<sys_memory_allocate>;
    arr[349] = &syscallBinding<sys_memory_free>;

    arr[403] = &syscallBinding<sys_tty_write>;

    return arr;
}

constexpr auto gSystemFuncs{ getFunctionTable() };

bool
Syscall(PPUThread& ppu) {
    const uint64_t scNum{ ppu.reg.gpr[11] };
    if (scNum >= 1024) return false;

    systemCallFunc scFunc{ gSystemFuncs[scNum] };
    if (!scFunc) {
        printf("Syscall %u not implemented!\n", static_cast<uint32_t>(scNum));
        ppu.reg.gpr[3] = static_cast<uint64_t>(CELL_ENOSYS);
        return false;
    }

    scFunc(ppu);

    return true;
}
