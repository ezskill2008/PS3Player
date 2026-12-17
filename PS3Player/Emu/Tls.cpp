//#include <PS3Player/Emu/Tls.h>
//#include <PS3Player/Emu/Process.h>
//
//bool
//AllocateTLS(
//    Process& process,
//    PPUThread& thread) {
//    const auto& tls = process.mTlsTemplate;
//
//    if (!tls.memorySize) return true;
//
//    // Replace with your guest virtual memory allocator.
//    auto allocation{process.mMemory.Allocate(
//        tls.memorySize,
//        std::max(tls.alignment, 16u))};
//
//    if (!allocation)
//        return false;
//
//    const uint32_t base = *allocation;
//
//    process.mMemory.Zero(base, systemArea);
//
//    process.mMemory.Copy(
//        base + systemArea,
//        tls.guestAddr,
//        tls.fileSize);
//
//    process.mMemory.Zero(
//        base + systemArea + tls.fileSize,
//        tls.memorySize - tls.fileSize);
//
//    thread.mTls.allocation = base;
//
//    thread.mTls.threadPointer = base + 0x7000;
//
//    thread.reg.gpr[13] = thread.mTls.threadPointer;
//
//    return true;
//}
