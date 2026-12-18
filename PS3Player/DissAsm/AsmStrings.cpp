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

	"HLE_CALL",
};

constexpr static const char* gSysCallStrs[]{
	"NULL"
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
	"unk16"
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

		//TODO: Add remaining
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
