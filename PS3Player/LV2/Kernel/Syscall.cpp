#include <PS3Player/LV2/Kernel/Syscall.h>
#include <PS3Player/Emu/FuncWrapper.h>

#include <PS3Player/LV2/Kernel/sys_cond.h>
#include <PS3Player/LV2/Kernel/sys_dbg.h>
#include <PS3Player/LV2/Kernel/sys_event.h>
#include <PS3Player/LV2/Kernel/sys_memory.h>
#include <PS3Player/LV2/Kernel/sys_mutex.h>
#include <PS3Player/LV2/Kernel/sys_ppu.h>
#include <PS3Player/LV2/Kernel/sys_process.h>
#include <PS3Player/LV2/Kernel/sys_prx.h>
#include <PS3Player/LV2/Kernel/sys_semaphore.h>
#include <PS3Player/LV2/Kernel/sys_spu.h>
#include <PS3Player/LV2/Kernel/sys_ss.h>
#include <PS3Player/LV2/Kernel/sys_timer.h>
#include <PS3Player/LV2/Kernel/sys_tty.h>

#include <array>
#include <cstdint>
#include <type_traits>
#include <utility>

constexpr std::array<PPUWrapFunc, 1024> getFunctionTable() {
    std::array<PPUWrapFunc, 1024> arr{};

    arr[1] = &functionBinding<sys_process_getpid>;
    
    arr[14] = &functionBinding<sys_process_is_spu_lock_line_reservation_address>;
    
    arr[22] = &functionBinding<sys_process_exit2>;
    
    arr[25] = &functionBinding<sys_process_get_sdk_version>;
    
    arr[30] = &functionBinding<_sys_process_get_paramsfo>;
    
    arr[52] = &functionBinding<sys_ppu_thread_create>;
    arr[53] = &functionBinding<sys_ppu_thread_start>;
    
    arr[82] = &functionBinding<sys_event_flag_create>;
    arr[83] = &functionBinding<sys_event_flag_destroy>;
    
    arr[85] = &functionBinding<sys_event_flag_wait>;
    arr[86] = &functionBinding<sys_event_flag_trywait>;
    
    arr[90] = &functionBinding<sys_semaphore_create>;
    arr[91] = &functionBinding<sys_semaphore_destroy>;
    arr[92] = &functionBinding<sys_semaphore_wait>;
    arr[93] = &functionBinding<sys_semaphore_trywait>;
    arr[94] = &functionBinding<sys_semaphore_post>;
    arr[95] = &functionBinding<_sys_lwmutex_create>;
    arr[96] = &functionBinding<_sys_lwmutex_destroy>;
    arr[97] = &functionBinding<_sys_lwmutex_lock>;
    arr[98] = &functionBinding<_sys_lwmutex_unlock>;
    arr[99] = &functionBinding<_sys_lwmutex_trylock>;
    arr[100] = &functionBinding<sys_mutex_create>;
    arr[101] = &functionBinding<sys_mutex_destroy>;
    arr[102] = &functionBinding<sys_mutex_lock>;
    arr[103] = &functionBinding<sys_mutex_trylock>;
    arr[104] = &functionBinding<sys_mutex_unlock>;
    arr[105] = &functionBinding<sys_cond_create>;
    arr[106] = &functionBinding<sys_cond_destroy>;
    arr[107] = &functionBinding<sys_cond_wait>;
    arr[108] = &functionBinding<sys_cond_signal>;
    arr[109] = &functionBinding<sys_cond_signal_all>;
    arr[110] = &functionBinding<sys_cond_signal_to>;
    arr[111] = &functionBinding<_sys_lwcond_create>;
    arr[112] = &functionBinding<_sys_lwcond_destroy>;
    arr[113] = &functionBinding<_sys_lwcond_queue_wait>;
    arr[114] = &functionBinding<sys_semaphore_get_value>;
    arr[115] = &functionBinding<_sys_lwcond_signal>;
    arr[116] = &functionBinding<_sys_lwcond_signal_all>;
    
    arr[128] = &functionBinding<sys_event_queue_create>;
    
    arr[130] = &functionBinding<sys_event_queue_receive>;
    
    arr[134] = &functionBinding<sys_event_port_create>;
    
    arr[136] = &functionBinding<sys_event_port_connect_local>;
    
    arr[138] = &functionBinding<sys_event_port_send>;
    
    arr[140] = &functionBinding<sys_event_port_connect_ipc>;
    arr[141] = &functionBinding<sys_timer_usleep>;
    arr[142] = &functionBinding<sys_timer_sleep>;
    
    arr[145] = &functionBinding<sys_time_get_current_time>;
    
    arr[147] = &functionBinding<sys_time_get_timebase_frequency>;
    
    arr[170] = &functionBinding<sys_spu_thread_group_create>;
    
    arr[172] = &functionBinding<sys_spu_thread_initialize>;
    
    arr[185] = &functionBinding<sys_spu_thread_group_connect_event>;
    
    arr[251] = &functionBinding<sys_spu_thread_group_connect_event_all_threads>;

    arr[330] = &functionBinding<sys_mmapper_allocate_address>;
    arr[331] = &functionBinding<sys_mmapper_free_address>;
    arr[332] = &functionBinding<sys_mmapper_allocate_shared_memory>;
    
    arr[334] = &functionBinding<sys_mmapper_map_shared_memory>;
    arr[335] = &functionBinding<sys_mmapper_unmap_shared_memory>;
    
    arr[337] = &functionBinding<sys_mmapper_search_and_map>;
    
    arr[341] = &functionBinding<sys_memory_container_create>;
    arr[342] = &functionBinding<sys_memory_container_destroy>;
    arr[343] = &functionBinding<sys_memory_container_get_size>;
    
    arr[348] = &functionBinding<sys_memory_allocate>;
    arr[349] = &functionBinding<sys_memory_free>;
    arr[350] = &functionBinding<sys_memory_allocate_from_container>;
    
    arr[352] = &functionBinding<sys_memory_get_user_memory_size>;
    
    arr[362] = &functionBinding<sys_mmapper_allocate_memory_from_container>;

    arr[403] = &functionBinding<sys_tty_write>;
    
    arr[462] = &functionBinding<sys_prx_stub_462>;
    
    arr[465] = &functionBinding<sys_prx_load_module_list>;
    
    arr[480] = &functionBinding<sys_prx_load_module>;
    arr[481] = &functionBinding<sys_prx_start_module>;
    
    arr[484] = &functionBinding<sys_prx_register_module>;
    
    arr[486] = &functionBinding<sys_prx_register_library>;
    
    arr[494] = &functionBinding<sys_prx_get_module_list>;
    
    arr[496] = &functionBinding<sys_prx_get_module_id_by_name>;

    arr[871] = &functionBinding<sys_ss_access_control_engine>;
    
    arr[988] = &functionBinding<sys_dbg_ppu_exception_handler>;

    return arr;
}

constexpr auto gSystemFuncs{ getFunctionTable() };

bool
Syscall(PPUThread& ppu) {
    const uint64_t scNum{ ppu.reg.gpr[11] };
    if (scNum >= 1024) return false;

    PPUWrapFunc scFunc{ gSystemFuncs[scNum] };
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
