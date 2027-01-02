#include <PS3Player/LV2/Kernel/sys_tty.h>
#include <PS3Player/Emu/PPU/PPU.h>

int
sys_tty_write(
	PPUThread& thread,
	uint32_t ch,
	char* buf,
	uint32_t len,
	be<uint32_t>* pwritelen) {
	if (!thread.guestMem->IsCommitted(buf, len)) return CELL_EACCES;
	if (!thread.guestMem->IsCommitted(pwritelen, sizeof(uint32_t))) return CELL_EACCES;

	DWORD written{};
	WriteFile(
		GetStdHandle(STD_OUTPUT_HANDLE),
		buf,
		len,
		&written,
		nullptr);

	*pwritelen = static_cast<uint32_t>(written);

	return CELL_OK;
}
