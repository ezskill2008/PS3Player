#include <PS3Player/Emu/Module/Elf.h>
#include <PS3Player/LV2/Memory/GuestMem.h>

static const uint8_t kElfMagic[4]{ 0x7F, 'E', 'L', 'F' };

bool
ReadElfEhdr(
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
ReadElfPhdr(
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
ReadElfPhdrs(
	StreamReader& reader,
	const Elf64_Ehdr& ehdr,
	std::vector<Elf64_Phdr>& hdrs) {
	hdrs.resize(ehdr.phnum);

	for (uint16_t i{ 0 }; i < ehdr.phnum; ++i)
		if (!ReadElfPhdr(reader, ehdr, i, hdrs[i])) return false;

	return true;
}

bool
ReadElfHeaders(
	StreamReader& reader,
	Elf64_Program& prg) {
	if (!ReadElfEhdr(reader, prg.ehdr)) return false;
	if (!ReadElfPhdrs(reader, prg.ehdr, prg.phdrs)) return false;

	return true;
}

bool
ReadOpd(const GuestMem& mem, uint32_t addr, Elf64_Opd& opd) {
	if (!mem.IsCommitted(addr, sizeof(Elf64_Opd))) return false;

	opd.entryPc = mem.Read32(addr);
	opd.toc = mem.Read32(addr + 4);

	return true;
}

bool
ReadProcParams(StreamReader& reader,
	const Elf64_Phdr& phdr,
	SysProcessParam& params) {
	if (!(reader.GetPtr() && phdr.type == PT_SCE_LICINFO_1)) return false;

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

	return params.magic == PROCPARAMS_MAGIC;
}

bool
ReadPrxParams(StreamReader& reader,
	const Elf64_Program& prg,
	SysPrxParam& params) {
	Elf64_Phdr phdr{};
	for (const auto& p : prg.phdrs)
		if (p.type == PT_SCE_LICINFO_2)
			phdr = p;

	if (!(reader.GetPtr() && phdr.type == PT_SCE_LICINFO_2)) return false;

	reader.SetPosition(phdr.offset);

	params.size = reader.Read32Be();
	params.magic = reader.Read32Be();
	params.version = reader.Read32Be();
	params.pad0 = reader.Read32Be();
	params.libEntStart = reader.Read32Be();
	params.libEntEnd = reader.Read32Be();
	params.libStubStart = reader.Read32Be();
	params.libStubEnd = reader.Read32Be();
	params.ver = reader.Read16Be();

	return params.magic == PRXPARAMS_MAGIC;
}

bool
ReadPrxModuleInfo(
	uint32_t infoAddr,
	const GuestMem& guestMem,
	PrxModuleInfo& info) {
	constexpr uint32_t kModuleInfoSize{ 0x34 };

	if (!guestMem.IsCommitted(infoAddr, kModuleInfoSize)) return false;
	info.attributes = guestMem.Read16(infoAddr + 0x00);
	memcpy(info.version, guestMem.Base() + infoAddr + 0x02, 2);
	memcpy(info.name, guestMem.Base() + infoAddr + 0x04, MODULE_NAME_MAX_LEN);
	info.toc = guestMem.Read32(infoAddr + 0x20);
	info.exportsStart = guestMem.Read32(infoAddr + 0x24);
	info.exportsEnd = guestMem.Read32(infoAddr + 0x28);
	info.importsStart = guestMem.Read32(infoAddr + 0x2C);
	info.importsEnd = guestMem.Read32(infoAddr + 0x30);

	return true;
}
