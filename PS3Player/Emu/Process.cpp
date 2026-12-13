#include <PS3Player/Emu/Process.h>
#include <libPs3Core/Include/Crypt/DecryptSelf.h>

static const uint8_t kElfMagic[4]{ 0x7F, 'E', 'L', 'F' };

bool
readElfEhdr(
	StreamReader& reader,
	Elf64_Ehdr& hdr) {
	if (!reader.GetPtr()) return false;

	reader.SetPosition(0);

	if (!reader.ValidateBytes(kElfMagic, 4)) return false;

	reader.SetPosition(0);
	reader.ReadBytes(hdr.ident, 16);

	hdr.type = reader.Read16Be();
	hdr.machine = reader.Read16Be();
	hdr.version = reader.Read32Be();
	hdr.entry = reader.Read64Be();
	hdr.phoff = reader.Read64Be();
	hdr.shoff = reader.Read64Be();
	hdr.flags = reader.Read32Be();
	hdr.ehsize = reader.Read16Be();
	hdr.phentsize = reader.Read16Be();
	hdr.phnum = reader.Read16Be();
	hdr.shentsize = reader.Read16Be();
	hdr.shnum = reader.Read16Be();
	hdr.shstrndx = reader.Read16Be();

	if (hdr.machine != EM_PPC64) return false;
	if (!hdr.version) return false;

	return true;
}

bool
readElfPhdr(
	StreamReader& reader,
	const Elf64_Ehdr& ehdr,
	uint16_t index,
	Elf64_Phdr& hdr) {
	if (!reader.GetPtr()) return false;
	if (index >= ehdr.phnum) return false;

	uint64_t off{ ehdr.phoff + (uint64_t)index * ehdr.phentsize };
	reader.SetPosition(off);

	hdr.type = reader.Read32Be();
	hdr.flags = reader.Read32Be();
	hdr.offset = reader.Read64Be();
	hdr.vaddr = reader.Read64Be();
	hdr.paddr = reader.Read64Be();
	hdr.filesz = reader.Read64Be();
	hdr.memsz = reader.Read64Be();
	hdr.align = reader.Read64Be();

	return true;
}

bool
readOpd(const GuestMem& mem, uint32_t addr, Elf64_Opd& opd) {
	if (!mem.IsMapped(addr, sizeof(Elf64_Opd))) return false;

	opd.entryPc = mem.Read32(addr);
	opd.toc = mem.Read32(addr + 4);

	return true;
}

bool
readProcParams(StreamReader& reader,
	const GuestMem& guestMem,
	const Elf64_Phdr& phdr,
	SysProcessParam& params) {
	if (!(reader.GetPtr() && phdr.type == PT_SCE_LICINFO_1)) return false;
	if (!guestMem.IsMapped(static_cast<uint32_t>(phdr.vaddr), 0x20)) return false;
	
	reader.SetPosition(phdr.offset);

	params.size = reader.Read32Be();
	params.magic = reader.Read32Be();
	params.version = reader.Read32Be();
	params.sdkVersion = reader.Read32Be();
	params.primaryPrio = static_cast<int32_t>(reader.Read32Be());
	params.primaryStackSize = reader.Read32Be();
	params.mallocPageSize = reader.Read32Be();
	params.ppcSeg = reader.Read32Be();
	params.crashDumpParamAddr = reader.Read32Be();

	return true;
}

bool
Process::LoadExecutable(
	const char* guestPath) {
	if (!guestPath) return false;

	std::vector<uint8_t> elf{};
	if (!loadElfProgram(guestPath, elf)) return false;

	StreamReader reader{ elf.data(), elf.size() };
	Elf64_Program prg{};
	if (!readElfEhdr(reader, prg.ehdr)) return false;
	if (!loadSegments(reader, elf.size(), prg)) return false;

	// declare readOpd in Elf.h
	if (!readOpd(mMemory, static_cast<uint32_t>(prg.ehdr.entry), prg.opd)) return false;

	// next: resolve imports, then create the main thread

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
	if (!readElfEhdr(reader, prg.ehdr)) return false;
	if (!loadSegments(reader, elf.size(), prg)) return false;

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
	uint64_t fileSize,
	Elf64_Program& prg) {
	prg.phdrs.resize(prg.ehdr.phnum);

	for (uint16_t i{ 0 }; i < prg.ehdr.phnum; ++i) {
		Elf64_Phdr& p{ prg.phdrs[i] };
		if (!readElfPhdr(reader, prg.ehdr, i, p)) return false;
		if (p.memsz == 0) continue;

		switch (p.type) {
		case PT_LOAD: {
			if (p.filesz > p.memsz
				|| p.vaddr > GuestMem::kSize || p.memsz > GuestMem::kSize - p.vaddr
				|| p.offset > fileSize || p.filesz > fileSize - p.offset)
				return false;

			if (!mMemory.Map(static_cast<uint32_t>(p.vaddr), p.memsz, (p.flags & PF_EXEC) != 0))
				return false;

			reader.SetPosition(p.offset);
			reader.ReadBytes(mMemory.base + p.vaddr, p.filesz);
		} break;
		case PT_SCE_LICINFO_1: {
			if (!readProcParams(reader, mMemory, p, mProcParams)) return false;
		} break;
		default: continue;
		}
	}

	return true;
}
