#include <PS3Player/LV2/Kernel/sys_tty.h>

int
sys_tty_write(
	PPUThread& thread,
	uint32_t ch,
	const ptr_t<void> buf,
	uint32_t len,
	ptr_t<uint32_t> pwritelen) {
	if (!thread.guestMem->IsMapped(buf.guestAddr, len)) return CELL_EACCES;
	if (!thread.guestMem->IsMapped(pwritelen.guestAddr, pwritelen.ptrSize)) return CELL_EACCES;

	DWORD written{};
	WriteConsoleA(
		GetStdHandle(STD_OUTPUT_HANDLE),
		thread.guestMem->base + buf.guestAddr,
		len,
		&written,
		nullptr);

	thread.guestMem->Write32(pwritelen.guestAddr, static_cast<uint32_t>(written));

	return CELL_OK;
}
