#include <PS3Player/DissAsm/AsmStrings.h>


constexpr static const char* gMnemonicStrs[]{
	"none",

	// ---- Primary opcodes (OPCD only, in opcode order) ----
	"tdi",		// 2
	"twi",		// 3
	"mulli",	// 7
	"subfic",	// 8
	"cmpli",	// 10
	"cmpi",		// 11
	"addic",	// 12
	"addicd",	// 13 (addic.)
	"addi",		// 14
	"addis",	// 15
	"bc",		// 16 (bc/bca/bcl/bcla)
	"sc",		// 17
	"b",		// 18 (b/ba/bl/bla)
	"rlwimi",	// 20
	"rlwinm",	// 21
	"rlwnm",	// 23
	"ori",		// 24
	"oris",		// 25
	"xori",		// 26
	"xoris",	// 27
	"andi",		// 28 (andi.)
	"andis",	// 29 (andis.)
	"lwz",		// 32
	"lwzu",		// 33
	"lbz",		// 34
	"lbzu",		// 35
	"stw",		// 36
	"stwu",		// 37
	"stb",		// 38
	"stbu",		// 39
	"lhz",		// 40
	"lhzu",		// 41
	"lha",		// 42
	"lhau",		// 43
	"sth",		// 44
	"sthu",		// 45
	"lmw",		// 46
	"stmw",		// 47
	"lfs",		// 48
	"lfsu",		// 49
	"lfd",		// 50
	"lfdu",		// 51
	"stfs",		// 52
	"stfsu",	// 53
	"stfd",		// 54
	"stfdu",	// 55
	"ld",		// 58, XO 0
	"ldu",		// 58, XO 1
	"lwa",		// 58, XO 2
	"std",		// 62, XO 0
	"stdu",		// 62, XO 1

	// ---- Opcode 19: CR ops / branch to register (XL-form) ----
	"mcrf",
	"bclr",		// bclr/bclrl
	"crnor",
	"crandc",
	"crxor",
	"crnand",
	"crand",
	"creqv",
	"crorc",
	"cror",
	"bcctr",	// bcctr/bcctrl

	// ---- Opcode 30: 64-bit rotates (MD/MDS-form) ----
	"rldicl",
	"rldicr",
	"rldic",
	"rldimi",
	"rldcl",
	"rldcr",

	// ---- Opcode 31: compare / trap ----
	"cmp",
	"cmpl",
	"tw",
	"td",

	// ---- Opcode 31: integer loads ----
	"lbzx",
	"lbzux",
	"lhzx",
	"lhzux",
	"lhax",
	"lhaux",
	"lwzx",
	"lwzux",
	"lwax",
	"lwaux",
	"ldx",
	"ldux",

	// ---- Opcode 31: integer stores ----
	"stbx",
	"stbux",
	"sthx",
	"sthux",
	"stwx",
	"stwux",
	"stdx",
	"stdux",

	// ---- Opcode 31: byte-reversed loads/stores ----
	"lhbrx",
	"lwbrx",
	"sthbrx",
	"stwbrx",

	// ---- Opcode 31: move assist (string) ----
	"lswi",
	"lswx",
	"stswi",
	"stswx",

	// ---- Opcode 31: arithmetic (XO-form, OE/Rc merged) ----
	"add",
	"addc",
	"adde",
	"addme",
	"addze",
	"subf",
	"subfc",
	"subfe",
	"subfme",
	"subfze",
	"neg",
	"mullw",
	"mulld",
	"mulhw",
	"mulhwu",
	"mulhd",
	"mulhdu",
	"divw",
	"divwu",
	"divd",
	"divdu",

	// ---- Opcode 31: logical ----
	"and",
	"andc",
	"or",
	"orc",
	"xor",
	"nand",
	"nor",
	"eqv",
	"extsb",
	"extsh",
	"extsw",
	"cntlzw",
	"cntlzd",

	// ---- Opcode 31: shifts ----
	"slw",
	"srw",
	"sraw",
	"srawi",
	"sld",
	"srd",
	"srad",
	"sradi",

	// ---- Opcode 31: move to/from system registers ----
	"mfspr",
	"mtspr",
	"mfcr",
	"mtcrf",
	"mfocrf",		// optional (ch. 5)
	"mtocrf",		// optional (ch. 5)
	"mcrxr",		// phased out (ch. 6)

	// ---- Opcode 31: floating-point loads/stores (indexed) ----
	"lfsx",
	"lfsux",
	"lfdx",
	"lfdux",
	"stfsx",
	"stfsux",
	"stfdx",
	"stfdux",
	"stfiwx",

	// ---- Opcode 59: single-precision FP ----
	"fdivs",
	"fsubs",
	"fadds",
	"fsqrts",		// optional
	"fres",			// optional
	"fmuls",
	"fmsubs",
	"fmadds",
	"fnmsubs",
	"fnmadds",

	// ---- Opcode 63: double-precision FP ----
	"fcmpu",
	"fcmpo",
	"frsp",
	"fctiw",
	"fctiwz",
	"fctid",
	"fctidz",
	"fcfid",
	"fdiv",
	"fsub",
	"fadd",
	"fsqrt",		// optional
	"fsel",			// optional
	"fmul",
	"frsqrte",		// optional
	"fmsub",
	"fmadd",
	"fnmsub",
	"fnmadd",
	"fmr",
	"fneg",
	"fabs",
	"fnabs",

	// ---- Opcode 63: FPSCR ----
	"mffs",
	"mcrfs",
	"mtfsfi",
	"mtfsf",
	"mtfsb0",
	"mtfsb1",

	// ---- Opcode 31: memory sync ----
	"sync",
	"isync",

	// ---- Opcode 31: atomic update (load and reserve / store conditional) ----
	"lwarx",
	"ldarx",
	"stwcx",		// stwcx. (Rc always 1)
	"stdcx",		// stdcx. (Rc always 1)

	// ---- Opcode 31: cache management ----
	"dcbf",
	"dcbst",
	"dcbt",
	"dcbtst",
	"dcbz",
	"icbi",

	// ---- Opcode 31: external control ----
	"eciwx",
	"ecowx",

	// ---- Opcode 31: time base (XFX-form) ----
	"mftb",

	// ---- Opcode 31: I/O synchronization ----
	"eieio",

	// ---- Opcode 63: optional floating-point ----
	"fre",
	"frsqrtes",

	// ---- Cell / ISA 2.02 additions ----
	"ldbrx",
	"stdbrx",
	"popcntb",

	"HLE_CALL",

	// ---- VMX ----
#define VMX_OP(id, str, ...) str,
#include <PS3Player/Emu/PPU/PPUVmx.inl>
#undef VMX_OP
};

constexpr static const char* gSysCallStrs[]{
	"NULL",
	"sys_process_getpid",
	"sys_process_wait_for_child",
	"sys_process_exit",
	"sys_process_get_status",
	"sys_process_detach_child",
	"sys_process_create_program_segment",
	"sys_process_destroy_program_segment",
	"sys_process_authenticate_program_segment",
	"sys_process_load_program_segment",
	"sys_process_unload_program_segment",
	"sys_process_find_program_segment",
	"sys_process_get_number_of_object",
	"sys_process_get_id",
	"sys_process_is_spu_lock_line_reservation_address",
	"sys_process_create",
	"unk16",
	"sys_process_create_primary_ppu_thread",
	"sys_process_getppid",
	"sys_process_kill",
	"sys_process_create_primary_ppu_thread_tls",
	"_sys_process_spawn",
	"sys_process_exit2",
	"sys_process_wait_for_child2",
	"unk24",
	"sys_process_get_sdk_version",
	"_sys_process_exit",
	"sys_process_spawns_a_self2",
	"_sys_process_get_number_of_object",
	"sys_process_get_id",
	"_sys_process_get_paramsfo",
	"sys_process_get_ppu_guid",
	"n32",
	"n33",
	"n34",
	"n35",
	"n36",
	"n37",
	"n38",
	"n39",
	"n40",
	"sys_ppu_thread_exit",
	"sys_ppu_thread_get_id",
	"sys_ppu_thread_yield",
	"sys_ppu_thread_join",
	"sys_ppu_thread_detach",
	"sys_ppu_thread_get_join_state",
	"sys_ppu_thread_set_priority",
	"sys_ppu_thread_get_priority",
	"sys_ppu_thread_get_stack_information",
	"sys_ppu_thread_stop",
	"sys_ppu_thread_restart",
	"sys_ppu_thread_create",
	"sys_ppu_thread_start",
	"unk54",
	"unk55",
	"sys_ppu_thread_rename",
	"sys_ppu_thread_recover_page_fault",
	"sys_ppu_thread_get_page_fault_context",
	"n59",
	"sys_trace_create",
	"sys_trace_start",
	"sys_trace_stop",
	"sys_trace_update_top_index",
	"sys_trace_destroy",
	"sys_trace_drain",
	"sys_trace_attach_process",
	"sys_trace_allocate_buffer",
	"sys_trace_free_buffer",
	"sys_trace_create2",
	"sys_timer_create",
	"sys_timer_destroy",
	"sys_timer_get_information",
	"sys_timer_start",
	"sys_timer_stop",
	"sys_timer_connect_event_queue",
	"sys_timer_disconnect_event_queue",
	"sys_trace_create2_in_cbepm",
	"sys_trace_",
	"n79",
	"sys_interrupt_tag_create",
	"sys_interrupt_tag_destroy",
	"sys_event_flag_create",
	"sys_event_flag_destroy",
	"sys_interrupt_thread_establish",
	"sys_event_flag_wait",
	"sys_event_flag_trywait",
	"sys_event_flag_set",
	"sys_interrupt_thread_eoi",
	"sys_interrupt_thread_disestablish",
	"sys_semaphore_create",
	"sys_semaphore_destroy",
	"sys_semaphore_wait",
	"sys_semaphore_trywait",
	"sys_semaphore_post",
	"_sys_lwmutex_create",
	"_sys_lwmutex_destroy",
	"_sys_lwmutex_lock",
	"_sys_lwmutex_unlock",
	"_sys_lwmutex_trylock",
	"sys_mutex_create",
	"sys_mutex_destroy",
	"sys_mutex_lock",
	"sys_mutex_trylock",
	"sys_mutex_unlock",
	"sys_cond_create",
	"sys_cond_destroy",
	"sys_cond_wait",
	"sys_cond_signal",
	"sys_cond_signal_all",
	"sys_cond_signal_to",
	"_sys_lwcond_create",
	"_sys_lwcond_destroy",
	"_sys_lwcond_queue_wait",
	"sys_semaphore_get_value",				// 114
	"_sys_lwcond_signal",					// 115
	"_sys_lwcond_signal_all",				// 116
	"_sys_lwmutex_unlock2",					// 117
	"sys_event_flag_clear",					// 118
	"sys_time_get_rtc",						// 119
	"sys_rwlock_create",					// 120
	"sys_rwlock_destroy",					// 121
	"sys_rwlock_rlock",						// 122
	"sys_rwlock_tryrlock",					// 123
	"sys_rwlock_runlock",					// 124
	"sys_rwlock_wlock",						// 125
	"sys_rwlock_trywlock",					// 126
	"sys_rwlock_wunlock",					// 127
	"sys_event_queue_create",				// 128
	"sys_event_queue_destroy",				// 129
	"sys_event_queue_receive",				// 130
	"sys_event_queue_tryreceive",			// 131
	"sys_event_flag_cancel",				// 132
	"sys_event_queue_drain",				// 133
	"sys_event_port_create",				// 134
	"sys_event_port_destroy",				// 135
	"sys_event_port_connect_local",			// 136
	"sys_event_port_disconnect",			// 137
	"sys_event_port_send",					// 138
	"sys_event_flag_get",					// 139
	"sys_event_port_connect_ipc",			// 140
	"sys_timer_usleep",						// 141
	"sys_timer_sleep",						// 142
	"sys_time_set_timezone",				// 143
	"sys_time_get_timezone",				// 144
	"sys_time_get_current_time",			// 145
	"sys_time_set_current_time",			// 146
	"sys_time_get_timebase_frequency",		// 147
	"_sys_rwlock_trywlock",					// 148
	"sys_time_get_system_time",				// 149
	"sys_raw_spu_create_interrupt_tag",		// 150
	"sys_raw_spu_set_int_mask",				// 151
	"sys_raw_spu_get_int_mask",				// 152
	"sys_raw_spu_set_int_stat",				// 153
	"sys_raw_spu_get_int_stat",				// 154
	"_sys_spu_image_get_information",		// 155
	"sys_spu_image_open",					// 156
	"_sys_spu_image_import",				// 157
	"_sys_spu_image_close",					// 158
	"_sys_spu_image_get_segments",			// 159
	"sys_raw_spu_create",					// 160
	"sys_raw_spu_destroy",					// 161
	"unk162",
	"sys_raw_spu_read_puint_mb",			// 163
	"unk164",
	"sys_spu_thread_get_exit_status",		// 165
	"sys_spu_thread_set_argument",			// 166
	"sys_spu_thread_group_start_on_exit",	// 167
	"unk168",
	"sys_spu_initialize",					// 169
	"sys_spu_thread_group_create",			// 170
	"sys_spu_thread_group_destroy",			// 171
	"sys_spu_thread_initialize",			// 172
	"sys_spu_thread_group_start",			// 173
	"sys_spu_thread_group_suspend",			// 174
	"sys_spu_thread_group_resume",			// 175
	"sys_spu_thread_group_yield",			// 176
	"sys_spu_thread_group_terminate",		// 177
	"sys_spu_thread_group_join",			// 178
	"sys_spu_thread_group_set_priority",	// 179
	"sys_spu_thread_group_get_priority",	// 180
	"sys_spu_thread_write_ls",				// 181
	"sys_spu_thread_read_ls",				// 182
	"unk183",
	"sys_spu_thread_write_snr",				// 184
	"sys_spu_thread_group_connect_event",	// 185
	"sys_spu_thread_group_disconnect_event", // 186
	"sys_spu_thread_set_spu_cfg",			// 187
	"sys_spu_thread_get_spu_cfg",			// 188
	"unk189",
	"sys_spu_thread_write_spu_mb",			// 190
	"sys_spu_thread_connect_event",			// 191
	"sys_spu_thread_disconnect_event",		// 192
	"sys_spu_thread_bind_queue",			// 193
	"sys_spu_thread_unbind_queue",			// 194
	"unk195",
	"sys_raw_spu_set_spu_cfg",				// 196
	"sys_raw_spu_get_spu_cfg",				// 197
	"sys_spu_thread_recover_page_fault",	// 198
	"sys_raw_spu_recover_page_fault",		// 199
	"console_putc",                         // 200
	"console_getc",                         // 201
	"event_create_port",                    // 202
	"event_send_locally",                   // 203
	"unk204",
	"unk205",
	"unk206",
	"unk207",
	"unk208",
	"sys_pseudo_fs_read",                   // 209
	"sys_pseudo_fs_write",                  // 210
	"sys_pseudo_fs_append",                 // 211
	"start_debug",                          // 212
	"console_write",                        // 213
	"sys_pseudo_fs_get_file_size",          // 214
	"sys_dbg_mat_set_condition",            // 215
	"sys_dbg_mat_get_condition",            // 216
	"logical_console_getc",                 // 217
	"logical_console_putc",                 // 218
	"logical_console_flush",                // 219
	"unk220",
	"unk221",
	"unk222",
	"unk223",
	"unk224",
	"unk225",
	"get_logical_partition_id",             // 226
	"unk227",
	"unk228",
	"unk229",
	"unk230",
	"unk231",
	"unk232",
	"unk233",
	"unk234",
	"unk235",
	"unk236",
	"unk237",
	"unk238",
	"unk239",
	"unk240",
	"unk241",
	"unk242",
	"unk243",
	"unk244",
	"unk245",
	"unk246",
	"unk247",
	"unk248",
	"unk249",
	"unk250",
	"unk251",
	"unk252",
	"unk253",
	"unk254",
	"unk255",
	"unk256",
	"unk257",
	"unk258",
	"unk259",
	"unk260",
	"unk261",
	"unk262",
	"unk263",
	"unk264",
	"unk265",
	"unk266",
	"unk267",
	"unk268",
	"unk269",
	"unk270",
	"unk271",
	"unk272",
	"unk273",
	"unk274",
	"unk275",
	"unk276",
	"unk277",
	"unk278",
	"unk279",
	"unk280",
	"unk281",
	"unk282",
	"unk283",
	"unk284",
	"unk285",
	"unk286",
	"unk287",
	"unk288",
	"unk289",
	"unk290",
	"unk291",
	"unk292",
	"unk293",
	"unk294",
	"unk295",
	"unk296",
	"unk297",
	"unk298",
	"unk299",
	"sys_vm_memory_map",                    // 300
	"sys_vm_unmap",                         // 301
	"sys_vm_append_memory",                 // 302
	"sys_vm_return_memory",                 // 303
	"sys_vm_lock",                          // 304
	"sys_vm_unlock",                        // 305
	"sys_vm_touch",                         // 306
	"sys_vm_flush",                         // 307
	"sys_vm_invalidate",                    // 308
	"sys_vm_store",                         // 309
	"sys_vm_sync",                          // 310
	"sys_vm_test",                          // 311
	"sys_vm_get_statistics",                // 312
	"unk313",
	"unk314",
	"unk315",
	"unk316",
	"unk317",
	"unk318",
	"unk319",
	"unk320",
	"unk321",
	"unk322",
	"unk323",
	"unk324",
	"unk325",
	"sys_mmapper_allocate_fixed_address",   // 326
	"sys_mmapper_enable_page_fault_notification", // 327
	"sys_mmapper_allocate_shared_memory_from_container_ext", // 328
	"sys_mmapper_free_shared_memory",       // 329
	"sys_mmapper_allocate_address",         // 330
	"sys_mmapper_free_address",             // 331
	"sys_mmapper_allocate_shared_memory",   // 332
	"sys_mmapper_set_shared_memory_flag",   // 333
	"sys_mmapper_map_shared_memory",        // 334
	"sys_mmapper_unmap_shared_memory",      // 335
	"sys_mmapper_change_address_access_right", // 336
	"unk337",
	"unk338",
	"unk339",
	"unk340",
	"_sys_memory_container_create",         // 341
	"sys_memory_container_destroy",         // 342
	"sys_memory_container_get_size",        // 343
	"sys_memory_budget_set",                // 344
	"sys_memory_container_destroy_ext",     // 345
	"unk346",
	"sys_mmapper_map_mmio_area",            // 347
	"sys_memory_allocate",                  // 348
	"sys_memory_free",                      // 349
	"sys_memory_allocate_from_container",   // 350
	"sys_memory_get_page_attribute",        // 351
	"sys_memory_get_user_memory_size",      // 352
};

std::string
GetMnemonicStr(
	uint32_t index) {
	return gMnemonicStrs[index];
}

std::string
GetSyscallStr(
	uint32_t index) {
	return std::string(std::to_string(index)) + " " + (index < _countof(gSysCallStrs) ? gSysCallStrs[index] : "Unmapped syscall str!");
}
