#include <libPs3Core/Include/Crypt/DecryptSelf.h>
#include <libPs3Core/Include/Crypt/AesCtr.h>
#include <libPs3Core/Include/Crypt/KeyLoader.h>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>

#include <cstdint>
#include <cstring>
#include <vector>

namespace {

constexpr size_t	SCE_HEADER_SIZE{ 0x20 };
constexpr size_t	SELF_HEADER_SIZE{ 0x50 };
constexpr size_t	APP_INFO_SIZE{ 0x20 };
constexpr size_t	META_INFO_SIZE{ 0x40 };
constexpr size_t	META_HEADER_SIZE{ 0x20 };
constexpr size_t	META_SECTION_SIZE{ 0x30 };
constexpr size_t	KEY_SLOT_SIZE{ 16 };

constexpr size_t	ELF_EHDR_SIZE{ 0x40 };
constexpr size_t	ELF_PHDR_SIZE{ 0x38 };
constexpr size_t	ELF_SHDR_SIZE{ 0x40 };

constexpr uint32_t	SCE_MAGIC{ 0x53434500 };	// "SCE\0"
constexpr uint16_t	SCE_TYPE_SELF{ 1 };
constexpr uint32_t	SELF_TYPE_NPDRM{ 8 };

constexpr uint32_t	SECTION_TYPE_PHDR{ 2 };
constexpr uint32_t	SECTION_ENCRYPTED{ 3 };
constexpr uint32_t	SECTION_COMPRESSED{ 2 };

/* ---- helpers ---- */

bool inRange(uint64_t off, uint64_t len, uint64_t total) {
	return off <= total && len <= total - off;
}

bool addU64(uint64_t a, uint64_t b, uint64_t& out) {
	if (a > UINT64_MAX - b)
		return false;
	out = a + b;
	return true;
}

bool isZero(const uint8_t* p, size_t n) {
	for (size_t i{ 0 }; i < n; ++i) {
		if (p[i] != 0)
			return false;
	}
	return true;
}

struct Wipe {
	void* p;
	size_t	n;
	~Wipe() { SecureZeroMemory(p, n); }
};

struct CtrGuard {
	AesCtr ctx{ nullptr };
	~CtrGuard() { LpsAesCtrRelease(ctx); }
};

struct CbcGuard {
	AesCbc ctx{ nullptr };
	~CbcGuard() { LpsAesCbcRelease(ctx); }
};

struct Work {
	const uint8_t* src;
	size_t			size;
	uint64_t		dstOff;
	uint64_t		dstSize;
	uint32_t		keyIdx;
	uint32_t		ivIdx;
	bool			encrypted;
	bool			compressed;
};

} // namespace

LPS_API bool LpsSelfToElf(
	KeyStorage keys,
	const void* selfIn,
	size_t selfSize,
	void* elfOut,
	size_t elfOutCapacity,
	size_t& elfSize)
{
	elfSize = 0;
	if (!keys || !selfIn)
		return false;

	const uint8_t* self{ static_cast<const uint8_t*>(selfIn) };
	uint8_t* out{ static_cast<uint8_t*>(elfOut) };

	/* ---- SCE header (0x20) ----
	   +0 magic, +4 version, +8 key revision (se_flags), +10 type,
	   +12 metadata offset, +16 header size, +24 encrypted size */
	if (selfSize < SCE_HEADER_SIZE + SELF_HEADER_SIZE)
		return false;
	if (LcBe32(self) != SCE_MAGIC)
		return false;

	const uint16_t keyRevision{ LcBe16(self + 8) };
	const uint16_t sceType{ LcBe16(self + 10) };
	const uint64_t metaOff{ LcBe32(self + 12) };
	const uint64_t hdrSize{ LcBe64(self + 16) };

	if (sceType != SCE_TYPE_SELF || hdrSize > selfSize)
		return false;

	/* ---- SELF header (0x50, at 0x20) ----
	   +0 type, +8 appinfo off, +16 elf off, +24 phdr off, +32 shdr off, ... */
	const uint8_t* sh{ self + SCE_HEADER_SIZE };
	const uint64_t appInfoOff{ LcBe64(sh + 8) };
	const uint64_t elfOff{ LcBe64(sh + 16) };
	const uint64_t phdrOff{ LcBe64(sh + 24) };
	const uint64_t shdrOff{ LcBe64(sh + 32) };

	/* ---- app info (0x20): +0 authid, +8 vendor, +12 self type, +16 version ---- */
	if (!inRange(appInfoOff, APP_INFO_SIZE, selfSize))
		return false;
	const uint32_t selfType{ LcBe32(self + appInfoOff + 12) };

	// NPDRM needs a klicensee layer in front of this, not supported here.
	if (selfType == SELF_TYPE_NPDRM)
		return false;

	/* ---- keyset ---- */
	KeyValue kv{};
	Wipe kvWipe{ &kv, sizeof(kv) };
	if (!LpsGetKeyFromStorage(keys, KeyCategory::Self, selfType, keyRevision, kv))
		return false;

	/* ---- metadata info (0x40): key[16] pad[16] iv[16] pad[16] ----
	   AES-256-CBC with erk/riv */
	const uint64_t metaInfoOff{ SCE_HEADER_SIZE + metaOff };
	if (!inRange(metaInfoOff, META_INFO_SIZE, hdrSize))
		return false;

	uint8_t mi[META_INFO_SIZE]{};
	Wipe miWipe{ mi, sizeof(mi) };
	{
		CbcGuard cbc;
		if (!LpsAesCbcCreate(kv, cbc.ctx, 256))
			return false;
		if (!LpsAesCbcDecrypt(cbc.ctx, nullptr, self + metaInfoOff, mi, META_INFO_SIZE))
			return false;
	}

	// Both pads must be zero after a correct decrypt: catches a wrong key.
	if (!isZero(mi + 16, 16) || !isZero(mi + 48, 16))
		return false;

	/* ---- metadata header, section headers, keys: AES-128-CTR with mi key/iv ---- */
	const uint64_t blockOff{ metaInfoOff + META_INFO_SIZE };
	if (blockOff > hdrSize)
		return false;
	const uint64_t blockSize{ hdrSize - blockOff };
	if (blockSize < META_HEADER_SIZE)
		return false;

	std::vector<uint8_t> meta(self + blockOff, self + blockOff + blockSize);
	Wipe metaWipe{ meta.data(), meta.size() };
	{
		KeyValue mk{};
		Wipe mkWipe{ &mk, sizeof(mk) };
		std::memcpy(mk.erk, mi, 16);
		std::memcpy(mk.riv, mi + 32, 16);

		CtrGuard ctr;
		if (!LpsAesCtrCreate(mk, ctr.ctx, 128))
			return false;
		if (!LpsAesCtrDecryptAt(ctr.ctx, 0, meta.data(), meta.data(), meta.size()))
			return false;
	}

	/* metadata header (0x20): +12 section count, +16 key count */
	const uint64_t sectionCount{ LcBe32(meta.data() + 12) };
	const uint64_t keyCount{ LcBe32(meta.data() + 16) };

	const uint64_t secBytes{ sectionCount * META_SECTION_SIZE };
	const uint64_t keyBytes{ keyCount * KEY_SLOT_SIZE };
	if (META_HEADER_SIZE + secBytes + keyBytes > blockSize)
		return false;

	const uint8_t* secs{ meta.data() + META_HEADER_SIZE };
	const uint8_t* keySlots{ secs + secBytes };

	/* ---- ELF header, program headers, section headers (stored plain in the SELF) ---- */
	if (!inRange(elfOff, ELF_EHDR_SIZE, selfSize))
		return false;

	uint8_t eh[ELF_EHDR_SIZE]{};
	std::memcpy(eh, self + elfOff, ELF_EHDR_SIZE);

	// 0x7F 'E' 'L' 'F', ELFCLASS64, big endian
	if (eh[0] != 0x7F || eh[1] != 'E' || eh[2] != 'L' || eh[3] != 'F' || eh[4] != 2 || eh[5] != 2)
		return false;

	const uint64_t ePhOff{ LcBe64(eh + 32) };
	const uint64_t eShOff{ LcBe64(eh + 40) };
	const uint16_t ePhEntSize{ LcBe16(eh + 54) };
	const uint16_t ePhNum{ LcBe16(eh + 56) };
	const uint16_t eShEntSize{ LcBe16(eh + 58) };
	const uint16_t eShNum{ LcBe16(eh + 60) };

	const uint64_t phBytes{ static_cast<uint64_t>(ePhNum) * ELF_PHDR_SIZE };
	const uint64_t shBytes{ static_cast<uint64_t>(eShNum) * ELF_SHDR_SIZE };
	const bool hasSh{ eShNum > 0 && eShOff != 0 };

	if (ePhNum > 0) {
		if (ePhEntSize != ELF_PHDR_SIZE || !inRange(phdrOff, phBytes, selfSize))
			return false;
	}
	if (hasSh) {
		if (eShEntSize != ELF_SHDR_SIZE || !inRange(shdrOff, shBytes, selfSize))
			return false;
	}

	/* ---- pass 1: validate sections, build work list, compute output size ---- */
	uint64_t need{ ELF_EHDR_SIZE };
	auto grow = [&need](uint64_t off, uint64_t len) -> bool {
		uint64_t end{ 0 };
		if (!addU64(off, len, end))
			return false;
		if (end > need)
			need = end;
		return true;
		};

	if (ePhNum > 0 && !grow(ePhOff, phBytes))
		return false;
	if (hasSh && !grow(eShOff, shBytes))
		return false;

	std::vector<Work> work;
	work.reserve(static_cast<size_t>(sectionCount));

	/* section header (0x30):
	   +0 data off, +8 data size, +16 type, +20 index, +24 hashed, +28 sha1 index,
	   +32 encrypted, +36 key index, +40 iv index, +44 compressed */
	for (uint64_t i{ 0 }; i < sectionCount; ++i) {
		const uint8_t* s{ secs + i * META_SECTION_SIZE };

		if (LcBe32(s + 16) != SECTION_TYPE_PHDR)
			continue;

		const uint64_t dataOff{ LcBe64(s) };
		const uint64_t dataSize{ LcBe64(s + 8) };
		const uint32_t index{ LcBe32(s + 20) };
		const bool encrypted{ LcBe32(s + 32) == SECTION_ENCRYPTED };
		const uint32_t keyIdx{ LcBe32(s + 36) };
		const uint32_t ivIdx{ LcBe32(s + 40) };
		const bool compressed{ LcBe32(s + 44) == SECTION_COMPRESSED };

		if (dataSize == 0)
			continue;
		if (!inRange(dataOff, dataSize, selfSize) || index >= ePhNum)
			return false;
		if (encrypted && (keyIdx >= keyCount || ivIdx >= keyCount))
			return false;

		// program header: +8 p_offset, +32 p_filesz
		const uint8_t* ph{ self + phdrOff + static_cast<uint64_t>(index) * ELF_PHDR_SIZE };
		const uint64_t pOffset{ LcBe64(ph + 8) };
		const uint64_t pFileSz{ LcBe64(ph + 32) };

		if (!compressed && dataSize > pFileSz)
			return false;
		if (!grow(pOffset, pFileSz))
			return false;

		work.push_back(Work{
			self + dataOff, static_cast<size_t>(dataSize),
			pOffset, pFileSz,
			keyIdx, ivIdx, encrypted, compressed });
	}

	if (need > SIZE_MAX)
		return false;
	if (need > elfOutCapacity || !out) {
		elfSize = static_cast<size_t>(need);
		return false;
	}

	/* ---- write headers ---- */
	std::memset(out, 0, static_cast<size_t>(need));
	std::memcpy(out, eh, ELF_EHDR_SIZE);
	if (ePhNum > 0)
		std::memcpy(out + ePhOff, self + phdrOff, static_cast<size_t>(phBytes));
	if (hasSh)
		std::memcpy(out + eShOff, self + shdrOff, static_cast<size_t>(shBytes));

	/* ---- pass 2: decrypt / inflate section data into the ELF ---- */
	for (const Work& w : work) {
		uint8_t* dst{ out + w.dstOff };

		CtrGuard ctr;
		if (w.encrypted) {
			KeyValue sk{};
			Wipe skWipe{ &sk, sizeof(sk) };
			std::memcpy(sk.erk, keySlots + static_cast<size_t>(w.keyIdx) * KEY_SLOT_SIZE, 16);
			std::memcpy(sk.riv, keySlots + static_cast<size_t>(w.ivIdx) * KEY_SLOT_SIZE, 16);
			if (!LpsAesCtrCreate(sk, ctr.ctx, 128))
				return false;
		}

		if (w.compressed) {
			size_t written{ 0 };
			const size_t cap{ static_cast<size_t>(w.dstSize) };
			const bool ok{ w.encrypted
				? LpsAesCtrDecryptInflate(ctr.ctx, 0, w.src, w.size, dst, cap, written)
				: LpsInflate(w.src, w.size, dst, cap, written) };
			if (!ok)
				return false;
		}
		else if (w.encrypted) {
			if (!LpsAesCtrDecryptAt(ctr.ctx, 0, w.src, dst, w.size))
				return false;
		}
		else {
			std::memcpy(dst, w.src, w.size);
		}
	}

	elfSize = static_cast<size_t>(need);
	return true;
}
