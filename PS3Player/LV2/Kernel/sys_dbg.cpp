#include <PS3Player/LV2/Kernel/sys_dbg.h>
#include <PS3Player/Emu/PPU/PPU.h>

int
sys_dbg_ppu_exception_handler(
	PPUThread& ppu) {
	return CELL_OK;
}
