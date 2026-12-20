#include <PS3Player/LV2/Kernel/sys_process.h>
#include <PS3Player/LV2/Kernel/sys_memory.h>

constexpr static uint32_t	kTlsSize{ 0x40000 };
addr_t						gTlsMemory{};
uint32_t					gTlsOffset{};

void
sys_process_exit2(
	PPUThread& thread,
	int error_code) {
	thread.exitReq = 1;
	thread.exitCode = error_code;
}

int
_sys_process_get_paramsfo(
	PPUThread& thread,
	ptr_t<uint8_t> buffer) {
	GuestMem& mem{ *thread.guestMem };
	if (!mem.IsCommitted(buffer.guestAddr, 0x40)) return CELL_EACCES;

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

	memcpy(mem.Base() + buffer.guestAddr, testBuffer, 0x40);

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