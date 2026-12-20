#include <PS3Player/Emu/Process.h>
#include <PS3Player/LV2/Kernel/sys_process.h>
#include <libPs3Core/Include/Crypt/DecryptSelf.h>
#include <PS3Player/DissAsm/DissAsm.h>

Process::~Process() {
	_sys_release_tls_memory(mPPU);
	mMemory.Release();
}

bool
Process::Init() {
	bool result{ mMemory.Initialize() && mModules.Init() };
	if (!result) return false;

	mPPU.guestMem = &mMemory;

	int r{ _sys_init_tls_memory(mPPU) };
	if (r != CELL_OK) return false;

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
	if (!ReadElfHeaders(reader, prg)) return false;

	std::vector<uint32_t> mappedSegs{};
	uint32_t segEnd{};
	if (!loadSegments(reader, prg, 0, mappedSegs, segEnd)) return false;

	if (!(mappedSegs.size() && segEnd > 0)) return false;
	if (prg.ehdr.type != ET_EXEC) return false;

	// declare readOpd in Elf.h
	if (!ReadOpd(mMemory, static_cast<uint32_t>(prg.ehdr.entry), prg.opd)) return false;

	SysPrxParam prxParams{};
	if (!ReadPrxParams(reader, prg, prxParams)) return false;

	Module module{};
	module.name = "EBOOT.BIN";
	module.base = 0;
	module.toc = prg.opd.toc;

	const LibTables tables{ prxParams.libEntStart, prxParams.libEntEnd,
		prxParams.libStubStart, prxParams.libStubEnd };

	if (!mModules.Add(std::move(module), tables)) return false;
	if (!mModules.BindRemaining()) return false;

	const uint32_t stackSize{ (mProcParams.primaryStackSize + 0xFFFF) & ~0xFFFFu };

	if (!mMemory.MapRange(kStackBase, mProcParams.primaryStackSize)) return false;

	// layout: [argv0 ptr][0][envp terminator 0][0 aux terminator][string]
	const char path[]{ "/dev_bdvd/PS3_GAME/USRDIR/EBOOT.BIN" };

	if (!mMemory.MapRange(kArgBase, 0x100)) return false;

	const uint32_t strAddr{ kArgBase + 0x20 };
	memcpy(mMemory.Base() + strAddr, path, sizeof(path));

	mMemory.Write32(kArgBase + 0x00, strAddr);		// argv[0]
	mMemory.Write32(kArgBase + 0x04, 0);			// argv terminator
	mMemory.Write32(kArgBase + 0x08, 0);			// envp terminator
	mMemory.Write32(kArgBase + 0x0C, 0);			// aux vector terminator

	mPPU.threadPriority = mProcParams.primaryPrio;
	mPPU.reg.pc = prg.opd.entryPc;
	mPPU.reg.gpr[1] = (kStackBase + mProcParams.primaryStackSize - 0x200) & ~0xFull;
	mPPU.reg.gpr[2] = prg.opd.toc;
	mPPU.reg.gpr[3] = 1;						// argc
	mPPU.reg.gpr[4] = kArgBase;					// argv
	mPPU.reg.gpr[5] = kArgBase + 0x08;			// envp
	mPPU.guestMem = &mMemory;

	//DumpToFile(mPPU, prg, "prgDump.txt");

	int r{ _sys_load_tls(mPPU,
		mTlsTemplate.guestAddr,
		mTlsTemplate.memorySize,
		mTlsTemplate.fileSize,
		mTlsTemplate.alignment) };
	if (r != CELL_OK) return false;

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

	for (const Elf64_Phdr& p : prg.phdrs)
		if (p.type == PT_SCE_PPURELA)
			if (!applyPrxRelocs(reader, p, mappedSegs)) return false;

	const Elf64_Phdr& text{ prg.phdrs[0] };
	const uint32_t infoAddr{ mappedSegs[0] + static_cast<uint32_t>(text.paddr - text.offset) };

	PrxModuleInfo prxInfo{};
	if (!ReadPrxModuleInfo(infoAddr, mMemory, prxInfo)) return false;

	Module m{};
	m.name = std::string{ prxInfo.name, MODULE_NAME_MAX_LEN };
	m.base = mappedSegs[0];
	m.toc = prxInfo.toc;

	const LibTables tables{ prxInfo.exportsStart, prxInfo.exportsEnd,
		prxInfo.importsStart, prxInfo.importsEnd };

	if (!mModules.Add(std::move(m), tables)) return false;

	return mModules.BindRemaining();
}

bool
Process::CallGuest(
	uint32_t opdAddr,
	uint64_t arg0,
	uint64_t arg1,
	uint64_t& result) {
	Elf64_Opd opd{};
	if (!ReadOpd(mMemory, opdAddr, opd)) return false;

	const PPURegisters saved{ mPPU.reg };

	mPPU.reg.pc = opd.entryPc;
	mPPU.reg.gpr[2] = opd.toc;
	mPPU.reg.gpr[3] = arg0;
	mPPU.reg.gpr[4] = arg1;
	mPPU.reg.lr = kHostReturnAddr;

	bool ok{ true };
	while (mPPU.reg.pc != kHostReturnAddr) {
		if (!PPUCycle(mPPU)) {
			ok = false;
			break;
		}
	}

	result = mPPU.reg.gpr[3];
	mPPU.reg = saved;

	return ok;
}

bool
Process::StartModules() {
	for (const Module& m : mModules.Modules()) {
		if (!m.startOpd) continue;

		uint64_t result{ 0 };
		if (!CallGuest(m.startOpd, 0, 0, result)) {
			printf("module_start of %s failed!\n", m.name.c_str());
			return false;
		}
	}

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
			const uint64_t addr{ base ? segEnd : p.vaddr };
			const uint64_t end{ LcAlignUp<uint64_t>(addr + p.memsz, GuestMem::kPageSize) };

			if (p.filesz > p.memsz || end >= GuestMem::kSize)
				return false;

			if (!mMemory.MapRange(static_cast<uint32_t>(addr), static_cast<uint32_t>(p.memsz)))
				return false;

			reader.SetPosition(p.offset);
			reader.ReadBytes(mMemory.Base() + addr, p.filesz);

			segs.push_back(static_cast<uint32_t>(addr));	// the real address, not the page-aligned one
			if (end > segEnd) segEnd = static_cast<uint32_t>(end);
		} break;
		case PT_TLS: {
			if (p.filesz > p.memsz) return false;

			const uint64_t addr{ base ? base + p.vaddr : p.vaddr };
			if (addr + p.filesz > GuestMem::kSize) return false;

			mTlsTemplate.guestAddr.guestAddr = static_cast<uint32_t>(addr);
			mTlsTemplate.fileSize = static_cast<uint32_t>(p.filesz);
			mTlsTemplate.memorySize = static_cast<uint32_t>(p.memsz);
			mTlsTemplate.alignment = static_cast<uint32_t>(std::max<uint64_t>(p.align, 1));
		} break;
		case PT_SCE_LICINFO_1: {
			if (!ReadProcParams(reader, p, mProcParams)) return false;
		} break;
		default: break;
		}
	}

	return !segs.empty();
}


bool
Process::applyPrxRelocs(
	StreamReader& reader,
	const Elf64_Phdr& phdr,
	const std::vector<uint32_t>& segs) {
	reader.SetPosition(phdr.offset);

	for (uint64_t i{ 0 }; i < phdr.filesz / 24; ++i) {
		const uint64_t offset{ reader.Read64Be() };
		reader.Read16Be(); // unused
		const uint8_t valueSeg{ reader.Read8() };
		const uint8_t addrSeg{ reader.Read8() };
		const uint32_t type{ reader.Read32Be() };
		const uint64_t addend{ reader.Read64Be() };

		if (addrSeg >= segs.size()) return false;
		if (valueSeg != 0xFF && valueSeg >= segs.size()) return false;

		const uint64_t at{
			static_cast<uint64_t>(segs[addrSeg]) + offset
		};

		const uint64_t base{
			valueSeg == 0xFF ? 0ull : segs[valueSeg]
		};

		const uint64_t v{ base + addend };

		const uint64_t oldValue{
			type == 4 || type == 5 || type == 6 || type == 57
				? mMemory.Read16(static_cast<uint32_t>(at))
				: type == 38 || type == 44
					? mMemory.Read64(static_cast<uint32_t>(at))
					: mMemory.Read32(static_cast<uint32_t>(at))
		};

		switch (type) {
		case 1:
			mMemory.Write32(static_cast<uint32_t>(at), static_cast<uint32_t>(v));
			break;

		case 4:
			mMemory.Write16(static_cast<uint32_t>(at), static_cast<uint16_t>(v));
			break;

		case 5:
			mMemory.Write16(static_cast<uint32_t>(at), static_cast<uint16_t>(v >> 16));
			break;

		case 6:
			mMemory.Write16(static_cast<uint32_t>(at), static_cast<uint16_t>((v + 0x8000) >> 16));
			break;

		case 10:
			mMemory.Write32(static_cast<uint32_t>(at),
				(mMemory.Read32(static_cast<uint32_t>(at)) & 0xFC000003) |
				(static_cast<uint32_t>(v - at) & 0x03FFFFFC));
			break;

		case 11:
			mMemory.Write32(static_cast<uint32_t>(at),
				(mMemory.Read32(static_cast<uint32_t>(at)) & 0xFFFF0003) |
				(static_cast<uint32_t>(v - at) & 0x0000FFFC));
			break;

		case 38:
			mMemory.Write64(static_cast<uint32_t>(at), v);
			break;

		case 44:
			mMemory.Write64(static_cast<uint32_t>(at), v - at);
			break;

		case 57:
			mMemory.Write16(static_cast<uint32_t>(at),
				static_cast<uint16_t>(
					(mMemory.Read16(static_cast<uint32_t>(at)) & 3) | (v & 0xFFFC)));
			break;

		default:
			printf("Unknown relocation type %u\n", type);
			return false;
		}

		const uint64_t newValue{
			type == 4 || type == 5 || type == 6 || type == 57
				? mMemory.Read16(static_cast<uint32_t>(at))
				: type == 38 || type == 44
					? mMemory.Read64(static_cast<uint32_t>(at))
					: mMemory.Read32(static_cast<uint32_t>(at))
		};

		//printf(
		//	"Reloc: P=%08llX type=%u valueSeg=%u addrSeg=%u "
		//	"A=%016llX old=%016llX new=%016llX\n",
		//	static_cast<unsigned long long>(at),
		//	type,
		//	valueSeg,
		//	addrSeg,
		//	static_cast<unsigned long long>(addend),
		//	static_cast<unsigned long long>(oldValue),
		//	static_cast<unsigned long long>(newValue));
	}

	return true;
}
