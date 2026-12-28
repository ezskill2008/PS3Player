#include <PS3Player/LV2/Kernel/sys_process.h>
#include <PS3Player/LV2/Kernel/sys_memory.h>

#include <PS3Player/Emu/Process.h>

constexpr static uint32_t	kTlsSize{ 0x40000 };
addr_t						gTlsMemory{};
uint32_t					gTlsOffset{};

sys_pid_t
sys_process_getpid(
	PPUThread& thread) {

#if LV2_ENABLE_ARG_LOGGING
	printf("sys_process_getpid()->%u\n", thread.process->mProcId);
#endif

	return thread.process->mProcId;
}

int
sys_process_is_spu_lock_line_reservation_address(
	PPUThread& thread,
	void* addr,
	uint64_t flags) {
	if (!flags || (flags & ~3ull)) return CELL_EINVAL;

	// 0xD0000000 is the stack area, which SPUs can't reserve
	if ((thread.guestMem->ToGuest(addr) >> 28) == 0xD || !thread.guestMem->IsCommitted(addr, 1))
		return CELL_EPERM;

	return CELL_OK;
}

void
sys_process_exit2(
	PPUThread& thread,
	int error_code) {
	thread.exitReq = 1;
	thread.exitCode = error_code;
#if LV2_ENABLE_ARG_LOGGING
	printf("sys_process_exit2(%u)\n", error_code);
#endif
}

int
sys_process_get_sdk_version(
	PPUThread& thread,
	sys_pid_t pid,
	be<uint32_t>* sdk_version) {
	*sdk_version = thread.process->mProcParams.sdkVersion;

#if LV2_ENABLE_ARG_LOGGING
	printf("sys_process_get_sdk_version(%u)\n", pid);
#endif

	return CELL_OK;
}

int
_sys_process_get_paramsfo(
	PPUThread& thread,
	uint8_t* buffer) {
	GuestMem& mem{ *thread.guestMem };
	if (!mem.IsCommitted(buffer, 0x40)) return CELL_EACCES;

	uint8_t testBuffer[0x40]{
		0x01,                         // 0x00
		'B', 'L', 'E', 'S', '8', '0', '6', '0', '8',
		0x00, 0x00, 0x00, 0x00, 0x00, 0x00, // 0x0A–0x0F
		0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, // 0x10–0x17
		0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, // 0x18–0x1F
		0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, // 0x20–0x27
		0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, // 0x28–0x2F
		0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, // 0x30–0x37
		0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00  // 0x38–0x3F
	};

	memcpy(buffer, testBuffer, 0x40);

	return CELL_OK;
}

int
_sys_init_tls_memory(
	PPUThread& thread) {
	GuestMem& mem{ *thread.guestMem };
	if (!mem.Base()) return CELL_EINVAL;

	const uint32_t addr{ mem.Allocate(kTlsSize, GuestMem::kMemoryAlign64K) };
	if (addr == 0) return CELL_ENOMEM;

	gTlsMemory.guestAddr = addr;
	gTlsOffset = 0;

	return CELL_OK;
}

int
_sys_release_tls_memory(
	PPUThread& thread) {
	GuestMem& mem{ *thread.guestMem };
	if (!gTlsMemory.guestAddr) return CELL_OK;

	mem.Free(gTlsMemory.guestAddr, kTlsSize);

	return CELL_OK;
}

int
_sys_load_tls(
	PPUThread& thread,
	addr_t tls,
	uint32_t memSize,
	uint32_t fileSize,
	uint32_t alignment) {
	if (!thread.guestMem || !gTlsMemory.guestAddr) return CELL_EINVAL;
	if (fileSize > memSize) return CELL_EINVAL;

	constexpr static uint32_t kTlsHeaderSize{ 0x30 };
	constexpr static uint32_t kTlsRegisterBias{ 0x7000 };

	GuestMem& mem{ *thread.guestMem };

	const uint32_t align{ alignment ? alignment : 1 };
	const uint32_t dataOff{ LcAlignUp<uint32_t>(gTlsOffset + kTlsHeaderSize, align) };
	if (uint64_t{ dataOff } + memSize > kTlsSize) return CELL_ENOMEM;
	if (fileSize && !mem.IsCommitted(tls.guestAddr, fileSize)) return CELL_EFAULT;

	uint8_t* tlsBase{ mem.Base() + gTlsMemory.guestAddr + dataOff};

	memset(tlsBase, 0x00, memSize);
	if (fileSize) memcpy(tlsBase, mem.Base() + tls.guestAddr, fileSize);

	thread.reg.gpr[13] = gTlsMemory.guestAddr + dataOff + kTlsRegisterBias;

	gTlsOffset = dataOff + memSize;

	return CELL_OK;
}