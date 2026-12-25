#include <PS3Player/LV2/Kernel/Syscall.h>

#include <PS3Player/LV2/Kernel/sys_cond.h>
#include <PS3Player/LV2/Kernel/sys_dbg.h>
#include <PS3Player/LV2/Kernel/sys_event.h>
#include <PS3Player/LV2/Kernel/sys_memory.h>
#include <PS3Player/LV2/Kernel/sys_mutex.h>
#include <PS3Player/LV2/Kernel/sys_process.h>
#include <PS3Player/LV2/Kernel/sys_prx.h>
#include <PS3Player/LV2/Kernel/sys_ss.h>
#include <PS3Player/LV2/Kernel/sys_timer.h>
#include <PS3Player/LV2/Kernel/sys_tty.h>

#include <array>
#include <cstdint>
#include <type_traits>
#include <utility>

typedef void(*systemCallFunc)(PPUThread& ppu);

template<typename T>
T readSyscallArg(PPUThread& thread, size_t index) {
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
bool validSyscallArg(PPUThread& thread, size_t index) {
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
uint64_t syscallReturn(T value) {
    if constexpr (std::is_signed_v<T> && sizeof(T) < sizeof(uint64_t))
        return static_cast<uint64_t>(static_cast<int64_t>(value));

    return static_cast<uint64_t>(value);
}

template<typename Ret, typename... Args, size_t... I>
void invokeSyscallImpl(
    PPUThread& thread,
    Ret(*function)(PPUThread&, Args...),
    std::index_sequence<I...>) {
    if (!(validSyscallArg<Args>(thread, I) && ...)) {
        thread.reg.gpr[3] = syscallReturn(static_cast<int32_t>(CELL_EFAULT));
        return;
    }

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

    arr[1] = &syscallBinding<sys_process_getpid>;
    
    arr[22] = &syscallBinding<sys_process_exit2>;
    
    arr[25] = &syscallBinding<sys_process_get_sdk_version>;
    
    arr[30] = &syscallBinding<_sys_process_get_paramsfo>;
    
    arr[95] = &syscallBinding<_sys_lwmutex_create>;
    arr[96] = &syscallBinding<_sys_lwmutex_destroy>;
    arr[97] = &syscallBinding<_sys_lwmutex_lock>;
    arr[98] = &syscallBinding<_sys_lwmutex_unlock>;
    arr[99] = &syscallBinding<_sys_lwmutex_trylock>;
    arr[100] = &syscallBinding<sys_mutex_create>;
    arr[101] = &syscallBinding<sys_mutex_destroy>;
    arr[102] = &syscallBinding<sys_mutex_lock>;
    arr[103] = &syscallBinding<sys_mutex_trylock>;
    arr[104] = &syscallBinding<sys_mutex_unlock>;
    arr[105] = &syscallBinding<sys_cond_create>;
    arr[106] = &syscallBinding<sys_cond_destroy>;
    arr[107] = &syscallBinding<sys_cond_wait>;
    arr[108] = &syscallBinding<sys_cond_signal>;
    arr[109] = &syscallBinding<sys_cond_signal_all>;
    
    arr[128] = &syscallBinding<sys_event_queue_create>;
    
    arr[141] = &syscallBinding<sys_timer_usleep>;
    arr[142] = &syscallBinding<sys_timer_sleep>;
    
    arr[147] = &syscallBinding<sys_time_get_timebase_frequency>;

    arr[330] = &syscallBinding<sys_mmapper_allocate_address>;
    
    arr[332] = &syscallBinding<sys_mmapper_allocate_shared_memory>;
    
    arr[334] = &syscallBinding<sys_mmapper_map_shared_memory>;
    arr[335] = &syscallBinding<sys_mmapper_unmap_shared_memory>;
    
    arr[337] = &syscallBinding<sys_mmapper_search_and_map>;
    
    arr[348] = &syscallBinding<sys_memory_allocate>;
    arr[349] = &syscallBinding<sys_memory_free>;
    
    arr[352] = &syscallBinding<sys_memory_get_user_memory_size>;

    arr[403] = &syscallBinding<sys_tty_write>;
    
    arr[462] = &syscallBinding<sys_prx_stub_462>;
    
    arr[465] = &syscallBinding<sys_prx_load_module_list>;
    
    arr[480] = &syscallBinding<sys_prx_load_module>;
    arr[481] = &syscallBinding<sys_prx_start_module>;
    
    arr[484] = &syscallBinding<sys_prx_register_module>;
    
    arr[486] = &syscallBinding<sys_prx_register_library>;
    
    arr[871] = &syscallBinding<sys_ss_access_control_engine>;
    
    arr[988] = &syscallBinding<sys_dbg_ppu_exception_handler>;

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

    const uint32_t ret{ static_cast<uint32_t>(ppu.reg.gpr[3]) };
    if ((ret & 0xFFFF0000) == 0x80010000)
        printf("syscall %llu failed: %08X (CIA %08X)\n", scNum, ret, ppu.cia);

    return true;
}
