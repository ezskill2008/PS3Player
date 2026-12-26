#include <PS3Player/Emu/Process.h>
#include <PS3Player/Emu/HLE/RegisterHLE.h>
#include <PS3Player/DissAsm/DissAsm.h>
#include <PS3Player/LV2/Kernel/sys_process.h>

#include <libPs3Core/Include/Crypt/DecryptSelf.h>

#include <filesystem>

Process::~Process() {
	_sys_release_tls_memory(mPPU);
	mPrx.Reset();	// writes guest memory, so before Release()
	mMemory.Release();
}

bool
Process::Init() {
	bool result{ mMemory.Initialize() };
	if (!result) return false;

	mPPU.process = this;
	mPPU.guestMem = &mMemory;

	if (!mPrx.Init()) return false;

	return RegisterHLELibs(mPrx);
}

bool
Process::LoadExecutable(
	const char* guestPath) {
	if (!guestPath) return false;

	std::vector<uint8_t> elf{};
	if (!loadElfProgram(guestPath, elf)) return false;

	const LoadResult loaded{ mPrx.LoadExecutable(elf) };
	if (!loaded) {
		printf("LoadExecutable failed, PrxStatus %u\n", static_cast<uint32_t>(loaded.status));
		return false;
	}

	const LoadedELF& exe{ mPrx.GetModule(loaded.id)->elf };

	Elf64_Opd opd{};
	if (!ReadOpd(mMemory, exe.entry, opd)) return false;

	if (exe.processParams) mProcParams = *exe.processParams;
	if (!mProcParams.primaryStackSize) mProcParams.primaryStackSize = 0x100000;

	if (exe.tls) {
		mTlsTemplate.guestAddr.guestAddr = exe.tls->address;
		mTlsTemplate.fileSize = exe.tls->fileSize;
		mTlsTemplate.memorySize = exe.tls->memorySize;
		mTlsTemplate.alignment = exe.tls->alignment;
	}

	if (_sys_init_tls_memory(mPPU) != CELL_OK) return false;

	if (!mMemory.MapRange(kStackBase, mProcParams.primaryStackSize)) return false;

	// layout: [argv0 ptr][0][envp terminator 0][0 aux terminator][string]
	const char path[]{ "/dev_bdvd/PS3_GAME/USRDIR/EBOOT.BIN" };

	if (!mMemory.MapRange(kArgBase, 0x100)) return false;

	const uint32_t strAddr{ kArgBase + 0x20 };
	memcpy(mMemory.Base() + strAddr, path, sizeof(path));

	mMemory.Write64(kArgBase + 0x00, strAddr);	// argv[0]
	mMemory.Write64(kArgBase + 0x08, 0);		// argv terminator
	mMemory.Write64(kArgBase + 0x10, 0);		// envp terminator
	mEntryOpd = exe.entry;

	mPPU.threadPriority = mProcParams.primaryPrio;
	mPPU.reg.pc = opd.entryPc;
	mPPU.reg.gpr[1] = (kStackBase + mProcParams.primaryStackSize - 0x200) & ~0xFull;
	mPPU.reg.gpr[2] = opd.toc;
	mPPU.reg.gpr[3] = 1;						// argc
	mPPU.reg.gpr[4] = kArgBase;					// argv
	mPPU.reg.gpr[5] = kArgBase + 0x10;			// envp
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

LoadResult
Process::LoadModule(
	const char* guestPath) {
	if (!guestPath) return { PrxStatus::InvalidArgument };

	std::vector<uint8_t> elf{};
	if (!loadElfProgram(guestPath, elf)) return { PrxStatus::InvalidELF };

	return mPrx.LoadModule(elf);
}

bool
Process::CallGuest(
	PPUThread& thread,
	uint32_t opdAddr,
	uint64_t arg0,
	uint64_t arg1,
	uint64_t& result) {
	Elf64_Opd opd{};
	if (!ReadOpd(mMemory, opdAddr, opd)) return false;

	const PPURegisters saved{ thread.reg };

	// New frame below the caller's, so its red zone isn't overwritten.
	const uint64_t sp{ (saved.gpr[1] - 0x200) & ~0xFull };
	mMemory.Write64(static_cast<uint32_t>(sp), saved.gpr[1]);	// back chain

	thread.reg.pc = opd.entryPc;
	thread.reg.gpr[1] = sp;
	thread.reg.gpr[2] = opd.toc;
	thread.reg.gpr[3] = arg0;
	thread.reg.gpr[4] = arg1;
	thread.reg.lr = kHostReturnAddr;

	bool ok{ true };
	while (thread.reg.pc != kHostReturnAddr) {
		if (!PPUCycle(thread)) {
			ok = false;
			break;
		}
	}

	result = thread.reg.gpr[3];

	// Keep the registers on failure, so PPUDump shows where it stopped.
	if (ok) {
		const uint64_t timeBase{ thread.reg.timeBase };
		thread.reg = saved;
		thread.reg.timeBase = timeBase;	// time must not go backwards
	}

	return ok;
}

bool
Process::StartModules() {
	if (mPrx.BindMissingImports() != PrxStatus::Success) return false;

	const auto id{ mPrx.FindModule("liblv2") };
	if (!id) return false;

	ModuleInfo* lv2{ mPrx.GetModule(*id) };

	Elf64_Opd opd{};
	if (!ReadOpd(mMemory, lv2->start.guestAddr, opd)) return false;

	// r1, r3 (argc), r4 (argv) and r5 (envp) are already set by LoadExecutable
	mPPU.reg.pc = opd.entryPc;
	mPPU.reg.gpr[2] = opd.toc;
	mPPU.threadId = 0x01000000;                            // any nonzero id
	mPPU.reg.gpr[7] = mPPU.threadId;
	mPPU.reg.gpr[8] = mTlsTemplate.guestAddr.guestAddr;
	mPPU.reg.gpr[9] = mTlsTemplate.fileSize;
	mPPU.reg.gpr[10] = mTlsTemplate.memorySize;
	mPPU.reg.gpr[11] = mEntryOpd;
	mPPU.reg.gpr[12] = mProcParams.mallocPageSize ? mProcParams.mallocPageSize : 0x100000;

	lv2->state = ModuleState::Started;
	return true;
}

bool
Process::loadElfProgram(
	const char* guestPath,
	std::vector<uint8_t>& elf) {
	if (!guestPath) return false;

	std::filesystem::path extPath{ guestPath };
	if (extPath.extension() == ".sprx") {
		extPath.replace_extension(".prx");
	}

	std::unique_ptr<IFile> file;
	if (mEmu.mVfs.Open(extPath.string().c_str(), CELL_FS_O_RDONLY, file) != CELL_OK) return false;

	VfsStat ebootStat{};
	if (!file->Stat(ebootStat)) return false;
	if (ebootStat.isDir) return false;

	std::vector<uint8_t> data{};
	data.resize(ebootStat.size);
	int64_t got{ file->Read(data.data(), ebootStat.size) };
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
