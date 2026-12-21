#pragma once
#include <PS3Player/LV2/Kernel/Syscall.h>

#include <mutex>
#include <thread>
#include <unordered_map>
#include <chrono>
#include <unordered_set>

#define LV2_ENABLE_ARG_LOGGING 1

typedef addr_t sys_addr_t;

typedef uint64_t second_t;
typedef uint64_t usecond_t;
