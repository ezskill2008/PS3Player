#pragma once
#include <PS3Player/LV2/Kernel/SysTypes.h>

PARTIAL("Only returns prefixed values for now")
int sys_ss_access_control_engine(
    PPUThread& thread,
    uint64_t packetId,
    uint64_t arg1,
    uint64_t arg2);
