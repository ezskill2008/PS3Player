#include <PS3Player/DissAsm/PrxDump.h>
#include <PS3Player/Emu/Module/Nid.h>

#include <libPs3Core/Include/Crypt/DecryptSelf.h>
#include <libPs3Core/Include/Crypt/KeyLoader.h>

#include <Windows.h>
#include <bcrypt.h>

#include <cctype>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <unordered_map>
#include <vector>

#pragma comment(lib, "bcrypt.lib")

namespace {
constexpr uint16_t kElfTypePrx{ 0xFFA4 };
constexpr uint32_t kPtLoad{ 1 };
constexpr uint32_t kPtPrxRela{ 0x700000A4 };
constexpr uint32_t kRelocAddr32{ 1 };

struct Segment {
	uint32_t				vaddr{ 0 };
	uint32_t				offset{ 0 };
	uint32_t				paddr{ 0 };
	std::vector<uint8_t>	data{};
};

bool
readFile(const char* path, std::vector<uint8_t>& out) {
	std::ifstream file{ path, std::ios::binary };
	if (!file) return false;

	out.assign(std::istreambuf_iterator<char>{ file }, std::istreambuf_iterator<char>{});
	return !out.empty();
}

bool
inRange(uint64_t offset, uint64_t size, uint64_t total) {
	return offset <= total && size <= total - offset;
}

// ---- PRX image ------------------------------------------------------------------------
class PrxImage {
public:
	bool Load(const std::vector<uint8_t>& elf) {
		if (elf.size() < 0x40 || std::memcmp(elf.data(), "\x7F" "ELF", 4) != 0) return false;
		if (LcBe16(elf.data() + 0x10) != kElfTypePrx) return false;

		const uint64_t phoff{ LcBe64(elf.data() + 0x20) };
		const uint16_t phentsize{ LcBe16(elf.data() + 0x36) };
		const uint16_t phnum{ LcBe16(elf.data() + 0x38) };

		if (phentsize < 0x38 ||
			!inRange(phoff, uint64_t{ phentsize } * phnum, elf.size())) return false;

		for (uint16_t i{ 0 }; i < phnum; ++i) {
			const uint8_t* p{ elf.data() + phoff + uint64_t{ i } * phentsize };
			if (LcBe32(p) != kPtLoad) continue;

			const uint64_t offset{ LcBe64(p + 0x08) };
			const uint64_t filesz{ LcBe64(p + 0x20) };
			const uint64_t memsz{ LcBe64(p + 0x28) };

			if (!memsz) continue;	// same segment numbering as the relocations use
			if (filesz > memsz || memsz > 0x10000000 ||
				!inRange(offset, filesz, elf.size())) return false;

			Segment seg{};
			seg.vaddr = static_cast<uint32_t>(LcBe64(p + 0x10));
			seg.paddr = static_cast<uint32_t>(LcBe64(p + 0x18));
			seg.offset = static_cast<uint32_t>(offset);
			seg.data.assign(static_cast<size_t>(memsz), 0);
			std::memcpy(seg.data.data(), elf.data() + offset, static_cast<size_t>(filesz));

			mSegments.push_back(std::move(seg));
		}

		if (mSegments.empty()) return false;

		for (uint16_t i{ 0 }; i < phnum; ++i) {
			const uint8_t* p{ elf.data() + phoff + uint64_t{ i } * phentsize };
			if (LcBe32(p) != kPtPrxRela) continue;

			const uint64_t offset{ LcBe64(p + 0x08) };
			const uint64_t filesz{ LcBe64(p + 0x20) };
			if (!inRange(offset, filesz, elf.size())) return false;

			relocate(elf.data() + offset, filesz / 0x18);
		}

		return true;
	}

	// Address of the module info block; p_paddr of the first segment is its file offset.
	uint32_t ModuleInfoAddress() const {
		const Segment& first{ mSegments.front() };
		return first.vaddr + (first.paddr - first.offset);
	}

	const uint8_t* Ptr(uint32_t addr, uint64_t size) const {
		for (const Segment& s : mSegments) {
			if (addr >= s.vaddr && inRange(addr - s.vaddr, size, s.data.size()))
				return s.data.data() + (addr - s.vaddr);
		}

		return nullptr;
	}

	std::string String(uint32_t addr) const {
		std::string out{};

		while (out.size() < 256) {
			const uint8_t* c{ Ptr(addr++, 1) };
			if (!c || !*c) break;
			out += static_cast<char>(*c);
		}

		return out;
	}

private:
	// Only the 32-bit pointer relocations matter here: the library tables are made of them.
	void relocate(const uint8_t* entry, uint64_t count) {
		for (uint64_t i{ 0 }; i < count; ++i, entry += 0x18) {
			if (LcBe32(entry + 0x0C) != kRelocAddr32) continue;

			const uint64_t offset{ LcBe64(entry) };
			const uint8_t valueSeg{ entry[0x0A] };
			const uint8_t addrSeg{ entry[0x0B] };

			if (addrSeg >= mSegments.size()) continue;
			if (valueSeg != 0xFF && valueSeg >= mSegments.size()) continue;

			std::vector<uint8_t>& target{ mSegments[addrSeg].data };
			if (!inRange(offset, 4, target.size())) continue;

			const uint32_t base{ valueSeg == 0xFF ? 0u : mSegments[valueSeg].vaddr };
			const uint32_t value{ base + static_cast<uint32_t>(LcBe64(entry + 0x10)) };
			const uint32_t big{ LcBSwap32(value) };

			std::memcpy(target.data() + offset, &big, sizeof(big));
		}
	}

	std::vector<Segment> mSegments{};
};

// ---- printing -------------------------------------------------------------------------
bool
printNids(
	const PrxImage& image,
	const char* kind,
	uint32_t table,
	uint32_t first,
	uint32_t count) {
	if (!count) return true;

	const uint8_t* nids{ image.Ptr(table + first * 4, uint64_t{ count } * 4) };
	if (!nids) {
		printf("    <invalid %s NID table at 0x%08X>\n", kind, table);
		return false;
	}

	for (uint32_t i{ 0 }; i < count; ++i) {
		const uint32_t nid{ LcBe32(nids + i * 4) };
		const std::string name{ GetNidName(nid) };

		printf("    %-4s 0x%08X  %s\n", kind, nid,
			name.c_str());
	}

	return true;
}

bool
printExports(const PrxImage& image, uint32_t cursor, uint32_t end) {
	printf("\nEXPORTS\n");
	bool ok{ true };

	while (cursor < end) {
		const uint8_t* e{ image.Ptr(cursor, 0x1C) };
		if (!e) return false;

		const uint32_t size{ e[0] ? e[0] : 0x1Cu };
		if (size < 0x1C || size > end - cursor) return false;

		const uint32_t numFunctions{ LcBe16(e + 0x06) };
		const uint32_t numVariables{ LcBe16(e + 0x08) };
		const uint32_t numTls{ LcBe16(e + 0x0A) };
		const uint32_t nameAddr{ LcBe32(e + 0x10) };
		const uint32_t nidTable{ LcBe32(e + 0x14) };

		const std::string library{ nameAddr ? image.String(nameAddr) : "<module management>" };
		printf("\n  %s  (%u functions, %u variables, %u TLS)\n",
			library.c_str(), numFunctions, numVariables, numTls);

		// One NID table: functions first, then variables, then TLS variables.
		ok &= printNids(image, "func", nidTable, 0, numFunctions);
		ok &= printNids(image, "var", nidTable, numFunctions, numVariables);
		ok &= printNids(image, "tls", nidTable, numFunctions + numVariables, numTls);

		cursor += size;
	}

	return ok;
}

bool
printImports(const PrxImage& image, uint32_t cursor, uint32_t end) {
	printf("\nIMPORTS\n");
	bool ok{ true };

	while (cursor < end) {
		const uint8_t* head{ image.Ptr(cursor, 1) };
		if (!head) return false;

		const uint32_t size{ head[0] ? head[0] : 0x2Cu };
		if (size < 0x18 || size > end - cursor) return false;

		const uint8_t* e{ image.Ptr(cursor, size) };
		if (!e) return false;

		// Short entries end before the variable and TLS tables.
		const uint32_t numFunctions{ LcBe16(e + 0x06) };
		const uint32_t numVariables{ size >= 0x20 ? LcBe16(e + 0x08) : 0u };
		const uint32_t numTls{ size >= 0x28 ? LcBe16(e + 0x0A) : 0u };
		const std::string library{ image.String(LcBe32(e + 0x10)) };

		printf("\n  %s  (%u functions, %u variables, %u TLS)\n",
			library.c_str(), numFunctions, numVariables, numTls);

		ok &= printNids(image, "func", LcBe32(e + 0x14), 0, numFunctions);
		if (numVariables) ok &= printNids(image, "var", LcBe32(e + 0x1C), 0, numVariables);
		if (numTls) ok &= printNids(image, "tls", LcBe32(e + 0x24), 0, numTls);

		cursor += size;
	}

	return ok;
}

// Replaces a SELF in 'data' with the ELF inside it. Plain ELFs are left alone.
bool
toElf(std::vector<uint8_t>& data, const char* keyFilePath) {
	const ElfEncryption encryption{ LpsGetElfEncryption(data.data(), data.size()) };
	if (encryption == ElfEncryption::Invalid) return false;
	if (encryption == ElfEncryption::None) return true;

	KeyStorage keys{};
	if (!keyFilePath || !LpsLoadKeyStorage(keyFilePath, keys)) {
		printf("Key storage file not found/valid!\n");
		return false;
	}

	size_t size{ 0 };
	LpsSelfToElf(keys, data.data(), data.size(), nullptr, 0, size);

	std::vector<uint8_t> elf(size);
	const bool ok{ size &&
		LpsSelfToElf(keys, data.data(), data.size(), elf.data(), elf.size(), size) };

	LpsUnloadKeyStorage(keys);

	if (ok) data = std::move(elf);
	return ok;
}
} // namespace

bool
DumpPrxNids(
	const char* prxPath,
	const char* keyFilePath) {
	if (!prxPath) return false;

	printf("\n");

	std::vector<uint8_t> data{};
	if (!readFile(prxPath, data)) {
		printf("Failed to read %s\n", prxPath);
		return false;
	}

	if (!toElf(data, keyFilePath)) {
		printf("Not an ELF/SELF, or decryption failed: %s\n", prxPath);
		return false;
	}

	PrxImage image{};
	if (!image.Load(data)) {
		printf("Not a valid PS3 PRX: %s\n", prxPath);
		return false;
	}

	const uint8_t* info{ image.Ptr(image.ModuleInfoAddress(), 0x34) };
	if (!info) {
		printf("Module info not found\n");
		return false;
	}

	const char* name{ reinterpret_cast<const char*>(info + 0x04) };
	printf("Module: %.*s (version %u.%u)\n",
		static_cast<int>(strnlen(name, 28)), name, info[2], info[3]);

	bool ok{ printExports(image, LcBe32(info + 0x24), LcBe32(info + 0x28)) };
	ok &= printImports(image, LcBe32(info + 0x2C), LcBe32(info + 0x30));

	if (!ok) printf("\nSome tables were invalid, the dump is incomplete.\n");
	return ok;
}
