#include <PS3Player/LV2/Kernel/sys_ss.h>

int
sys_ss_access_control_engine(
    PPUThread& thread,
    uint64_t packetId,
    uint64_t arg1,
    uint64_t arg2) {

    switch (packetId) {
    case 1:
    {
        const auto pid = static_cast<uint32_t>(arg1);

        // Find process by PID.
        // Retrieve its PAID.
        // Write the 64-bit result to guest memory.

        return CELL_OK;
    }

    case 2:
    {
        // Retrieve the calling process's PAID.
        // Write the 64-bit result to guest memory.

        return CELL_OK;
    }

    case 3:
        return CELL_ENOSYS;

    default:
        return CELL_EINVAL;
    }
}
