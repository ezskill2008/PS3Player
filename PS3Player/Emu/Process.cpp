#include <PS3Player/Emu/Process.h>
#include <libPs3Core/Include/Crypt/DecryptSelf.h>

#define MODULE_NAME_MAX_LEN 27

typedef struct SceModuleInfo {
	uint16_t	modAttr;
	uint8_t		modVer[2];
	char		modName[MODULE_NAME_MAX_LEN];
	uint8_t		infoVer;
	uint32_t	gpValue;
	uint32_t	libentTop;
	uint32_t	libentBtm;
	uint32_t	libstubTop;
	uint32_t	libstubBtm;
} SceModuleInfo;

bool
Process::LoadExecutable(
	const char* guestPath) {
	if (!guestPath) return false;

	std::vector<uint8_t> elf{};
	if (!loadElfProgram(guestPath, elf)) return false;

	StreamReader reader{ elf.data(), elf.size() };
	Elf64_Program prg{};
	if (!ReadElfHeaders(reader, prg)) return false;

	std::vector<uint32_t> mappedSegs{};
	uint32_t segEnd{};
	if (!loadSegments(reader, prg, 0, mappedSegs, segEnd)) return false;

	if(!(mappedSegs.size() && segEnd > 0)) return false;
	if (prg.ehdr.type != ET_EXEC) return false;

	// declare readOpd in Elf.h
	if (!ReadOpd(mMemory, static_cast<uint32_t>(prg.ehdr.entry), prg.opd)) return false;

	// next: resolve imports, then create the main thread
	SysPrxParam prxParams{};
	if (!ReadPrxParams(reader, mMemory, prg, prxParams)) return false;

	const uint32_t stackSize{ (mProcParams.primaryStackSize + 0xFFFF) & ~0xFFFFu };

	if (!mMemory.Map(kStackBase, mProcParams.primaryStackSize, false))
		return false;

	mPPU.reg.pc = prg.opd.entryPc;
	mPPU.reg.gpr[1] = (kStackBase + mProcParams.primaryStackSize - 0x200) & ~0xFull;
	mPPU.reg.gpr[2] = prg.opd.toc;
	mPPU.guestMem = &mMemory;

	return true;
}

bool
Process::LoadModule(
	const char* guestPath) {
	if (!guestPath) return false;

	std::vector<uint8_t> elf{};
	if (!loadElfProgram(guestPath, elf)) return false;

	StreamReader reader{ elf.data(), elf.size() };
	Elf64_Program prg{};
	if (!ReadElfHeaders(reader, prg)) return false;

	std::vector<uint32_t> mappedSegs{};
	uint32_t segEnd{};
	if (!loadSegments(reader, prg, mNextPrxAddr, mappedSegs, segEnd)) return false;
	mNextPrxAddr = segEnd;

	for (const Elf64_Phdr& p : prg.phdrs) {
		if (p.type == PT_SCE_PPURELA) {
			
		}
	}

	reader.SetPosition(mappedSegs.front());

	SceModuleInfo modInfo{};
	modInfo.modAttr = reader.Read16Be();
	reader.ReadBytes(modInfo.modVer, 2);
	reader.ReadBytes(reinterpret_cast<uint8_t*>(modInfo.modName), MODULE_NAME_MAX_LEN);
	modInfo.infoVer = reader.Read8();
	modInfo.gpValue = reader.Read32Be();
	modInfo.libentTop = reader.Read32Be();
	modInfo.libentBtm = reader.Read32Be();
	modInfo.libstubTop = reader.Read32Be();
	modInfo.libstubBtm = reader.Read32Be();

	return true;
}

bool
Process::loadElfProgram(
	const char* guestPath,
	std::vector<uint8_t>& elf) {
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

	ElfEncryption encryption{ LpsGetElfEncryption(data.data(), data.size()) };
	if (encryption == ElfEncryption::Invalid) return false;

	if (encryption == ElfEncryption::Encrypted) {
		size_t elfSize{ 0 };
		LpsSelfToElf(mEmu.mKeyStorage, data.data(), data.size(), nullptr, 0, elfSize);

		elf.resize(elfSize);
		if (!LpsSelfToElf(mEmu.mKeyStorage, data.data(), data.size(), elf.data(), elf.size(), elfSize)) return false;
	}
	else {
		elf = data;
	}

	return true;
}

bool
Process::loadSegments(
	StreamReader& reader, 
	Elf64_Program& prg, 
	uint32_t base, 
	std::vector<uint32_t>& segs, 
	uint32_t& segEnd) {
	if (!reader.GetPtr()) return false;
	segs.clear();
	segEnd = base;

	for (const Elf64_Phdr& p : prg.phdrs) {
		if (p.memsz == 0) continue;

		switch (p.type) {
		case PT_LOAD: {
			if (p.type != PT_LOAD || p.memsz == 0) continue;

			const uint64_t addr{ base ? segEnd : p.vaddr };
			const uint64_t end{ (addr + p.memsz + 0xFFFF) & ~0xFFFFull };

			if (p.filesz > p.memsz || end >= GuestMem::kSize)
				return false;

			if (!mMemory.Map(static_cast<uint32_t>(addr), p.memsz, (p.flags & PF_EXEC) != 0))
				return false;

			reader.SetPosition(p.offset);
			reader.ReadBytes(mMemory.base + addr, p.filesz);

			segs.push_back(static_cast<uint32_t>(addr));
			if (end > segEnd) segEnd = static_cast<uint32_t>(end);
		} break;
		case PT_TLS: {
			mTlsTemplate = { static_cast<uint32_t>(p.vaddr),
				static_cast<uint32_t>(p.filesz),
				static_cast<uint32_t>(p.memsz) };
		} break;
		case PT_SCE_LICINFO_1: {
			if (!ReadProcParams(reader, mMemory, p, mProcParams)) return false;
		} break;
		default: break;
		}
	}

	return !segs.empty();
}
