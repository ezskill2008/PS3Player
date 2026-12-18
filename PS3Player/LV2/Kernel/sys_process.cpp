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
	if (!mem.IsMapped(buffer.guestAddr, 0x40)) return CELL_EACCES;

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

	memcpy(mem.base + buffer.guestAddr, testBuffer, 0x40);

	return CELL_OK;
}

int
_sys_init_tls_memory(
	PPUThread& thread) {
	GuestMem& mem{ *thread.guestMem };
	if (!mem.base) return CELL_EINVAL;

	mem.Map(0, sizeof(uint64_t), false);

	int res{ sys_memory_allocate(
		thread,
		kTlsSize,
		SYS_MEMORY_PAGE_SIZE_64K,
		0) };

	const uint32_t addr{ mem.Read32(0) };

	mem.UnMap(0, sizeof(uint32_t));

	if (res != CELL_OK) return res;

	gTlsMemory.guestAddr = addr;
	gTlsOffset = 0;

	return CELL_OK;
}

int
_sys_release_tls_memory(
	PPUThread& thread) {
	if (!thread.guestMem) return CELL_EINVAL;
	if (!gTlsMemory.guestAddr) return CELL_OK;

	return sys_memory_free(thread, gTlsMemory);
}

int
_sys_load_tls(
	PPUThread& thread,
	addr_t tls,
	uint32_t memSize,
	uint32_t fileSize,
	uint32_t alignment) {
	if (!thread.guestMem) return CELL_EINVAL;
	if (!(tls.guestAddr && memSize && fileSize && alignment)) return CELL_EINVAL;

	const addr_t tlsAddr{ gTlsMemory.guestAddr + gTlsOffset };
	uint8_t* memBase{ thread.guestMem->base };
	uint8_t* tlsBase{ memBase + tlsAddr.guestAddr + 0x30 };

	memset(tlsBase, 0x00, memSize);
	memcpy(tlsBase, memBase + tls.guestAddr, fileSize);

	thread.reg.gpr[13] = tlsAddr.guestAddr + 0x7030;

	gTlsOffset += memSize;

	return CELL_OK;
}
