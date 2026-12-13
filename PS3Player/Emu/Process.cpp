#include <PS3Player/Emu/Process.h>
#include <libPs3Core/Include/Crypt/DecryptSelf.h>

bool
Process::LoadExecutable(
    const char* guestPath) {
    if (!LoadModule(guestPath)) return false;
    if(!LoadProcessParams(mMemory, mElf, mProcParams)) return false;

    const uint32_t stackSize{ (mProcParams.primaryStackSize + 0xFFFF) & ~0xFFFFu };

    if (!mMemory.Map(kStackBase, stackSize, false))
        return -1;


    mPPU.reg.pc = mElf.opd.entryPc;
    mPPU.reg.gpr[1] = Process::kStackBase + stackSize - 0x200;
    mPPU.reg.gpr[2] = mElf.opd.toc;
    mPPU.guestMem = &mMemory;

    return true;
}

bool
Process::LoadModule(
    const char* guestPath) {
    if (!guestPath) return false;

    std::unique_ptr<IFile> ebootBin;
    if (mEmu.mVfs.Open(guestPath, CELL_FS_O_RDONLY, ebootBin) != CELL_OK) return false;

    VfsStat ebootStat{};
    if (!ebootBin->Stat(ebootStat)) return false;
    if (ebootStat.isDir) return false;

    std::vector<uint8_t> data{};
    data.resize(ebootStat.size);
    int64_t got{ ebootBin->Read(data.data(), ebootStat.size) };
    if (got != ebootStat.size) return false;

    size_t elfSize{ 0 };
    LpsSelfToElf(mEmu.mKeyStorage, data.data(), data.size(), nullptr, 0, elfSize);

    std::vector<uint8_t> elf(elfSize);
    if (!LpsSelfToElf(mEmu.mKeyStorage, data.data(), data.size(), elf.data(), elf.size(), elfSize)) return false;
    
    if (!LoadElfProgram(elf, mMemory, mElf)) return false;

    return true;
}
