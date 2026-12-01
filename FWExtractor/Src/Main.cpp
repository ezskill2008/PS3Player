#include <Src/Common.h>
#include <Src/TarLoader.h>

#include <libPs3Decrypt/Include/DecryptSELF.h>
#include <libPs3Core/Include/Crypt/KeyLoader.h>

#include <bcrypt.h>
#include <cstdint>
#include <cstring>

#pragma comment(lib, "libPs3Core.lib")
#pragma comment(lib, "bcrypt.lib")

struct PupPackage {
	std::ifstream					pupFile{};
	size_t							pupSize{};
	ScePupHeader					hdr{};
	std::vector<ScePupSegmentEntry>	entries{};
};

ScePupSegmentEntry
findSegmentById(
	const PupPackage& pup,
	uint64_t id) {
	for (const auto& e : pup.entries) {
		if (e.id == id)
			return e;
	}

	return {};
}

bool
loadPackageFile(
	const char* file,
	PupPackage& pup) {
	if (!(file && std::filesystem::exists(file)))
		return false;

	pup.pupSize = std::filesystem::file_size(file);
	pup.pupFile.open(file, std::ios::in | std::ios::binary);

	return pup.pupFile.is_open();
}

bool
parsePup(
	PupPackage& pup) {
	if (!pup.pupFile.is_open())
		return false;

	constexpr const char* kMagic{ "SCEUF\0\0\0" };
	pup.pupFile.read(reinterpret_cast<char*>(&pup.hdr), sizeof(ScePupHeader));

	for (uint32_t i{ 0 }; i < 0x7; ++i)
		if (pup.hdr.magic[i] != kMagic[i])
			return false;

	pup.hdr.packageVersion = LcBSwap64(pup.hdr.packageVersion);
	pup.hdr.imageVersion = LcBSwap64(pup.hdr.imageVersion);
	pup.hdr.segmentNum = LcBSwap64(pup.hdr.segmentNum);
	pup.hdr.fileOffset = LcBSwap64(pup.hdr.fileOffset);
	pup.hdr.fileSize = LcBSwap64(pup.hdr.fileSize);

	const uint32_t segNum{ static_cast<uint32_t>(pup.hdr.segmentNum) };

	pup.entries.resize(segNum);

	for (uint32_t i{ 0 };i < segNum;++i) {
		ScePupSegmentEntry& entry{ pup.entries[i] };

		pup.pupFile.read(reinterpret_cast<char*>(&entry), sizeof(ScePupSegmentEntry));

		entry.id = LcBSwap64(entry.id);
		entry.offset = LcBSwap64(entry.offset);
		entry.size = LcBSwap64(entry.size);
		entry.signAlgorithm = LcBSwap32(entry.signAlgorithm);
		entry.padding = LcBSwap32(entry.padding);
	}

	return true;
}

bool
readSceHeader(
	const uint8_t* const pkg,
	size_t pkgSize,
	SceHeader& hdr) {
	if (!pkg || pkgSize < sizeof(SceHeader))
		return false;

	memcpy(&hdr, pkg, sizeof(SceHeader));
	hdr.magic = LcBSwap32(hdr.magic);
	hdr.version = LcBSwap32(hdr.version);
	hdr.keyRevision = LcBSwap16(hdr.keyRevision);
	hdr.headerType = LcBSwap16(hdr.headerType);
	hdr.metadataOffset = LcBSwap32(hdr.metadataOffset);
	hdr.headerLen = LcBSwap64(hdr.headerLen);
	hdr.dataLen = LcBSwap64(hdr.dataLen);

	if (hdr.magic != 0x53434500)//"SCE "
		return false;

	if (hdr.headerType != 3) return false; // PKG
	const uint64_t infoOff = sizeof(SceHeader) + hdr.metadataOffset;
	if (infoOff + 0x40 > pkgSize) return false;

	return true;
}

bool
aes256CbcDecrypt(
	const uint8_t* key,   // 32 bytes
	const uint8_t* iv,    // 16 bytes
	uint8_t* data,
	size_t size) {
	if (!key || !iv || !data || size == 0 || (size % 16) != 0 || size > 0xFFFFFFFFull)
		return false;

	BCRYPT_ALG_HANDLE hAlg = nullptr;
	BCRYPT_KEY_HANDLE hKey = nullptr;
	bool ok = false;

	if (!BCRYPT_SUCCESS(BCryptOpenAlgorithmProvider(&hAlg, BCRYPT_AES_ALGORITHM, nullptr, 0)))
		return false;

	if (BCRYPT_SUCCESS(BCryptSetProperty(
		hAlg,
		BCRYPT_CHAINING_MODE,
		reinterpret_cast<PUCHAR>(const_cast<wchar_t*>(BCRYPT_CHAIN_MODE_CBC)),
		sizeof(BCRYPT_CHAIN_MODE_CBC),
		0)) &&
		BCRYPT_SUCCESS(BCryptGenerateSymmetricKey(
			hAlg,
			&hKey,
			nullptr,
			0,
			const_cast<PUCHAR>(key),
			32,
			0))) {

		uint8_t ivCopy[16];
		memcpy(ivCopy, iv, 16);

		ULONG written = 0;
		const NTSTATUS st = BCryptDecrypt(
			hKey,
			data, static_cast<ULONG>(size),
			nullptr,
			ivCopy, sizeof(ivCopy),
			data, static_cast<ULONG>(size),
			&written,
			0);

		ok = BCRYPT_SUCCESS(st) && written == size;
	}

	if (hKey) BCryptDestroyKey(hKey);
	BCryptCloseAlgorithmProvider(hAlg, 0);
	return ok;
}

bool
installPackage(
	const uint8_t* const pkg,
	size_t size,
	const TarEntry& entry,
	const char* baseDir) {
	if (!(pkg && size && baseDir))
		return false;

	SceHeader hdr{};
	if (!readSceHeader(pkg, size, hdr)) {
		return false;
	}



	return true;
}

bool
installFirmWare(
	PupPackage& pup,
	const char* targetDir) {
	if (!(pup.pupFile.is_open() && targetDir))
		return false;

	if (!std::filesystem::exists(targetDir)) {
		if (!std::filesystem::create_directories(targetDir))
			return false;
	}

	const ScePupSegmentEntry e{ findSegmentById(pup, static_cast<uint64_t>(SegmentId::UpdateFiles)) };
	if (e.id != static_cast<uint64_t>(SegmentId::UpdateFiles)) return false;

	std::vector<uint8_t> buffer{};
	buffer.resize(static_cast<size_t>(e.size));

	pup.pupFile.seekg(e.offset);
	pup.pupFile.read(reinterpret_cast<char*>(buffer.data()), buffer.size());

	std::vector<TarEntry> entries{};

	if (!ParseTarFile(buffer, entries)) {
		return false;
	}

	LogTarEntries(entries);

	if (!installPackage(buffer.data() + entries[0].offset + 512,//Skip header as well
		entries[0].header.size,
		entries[0],
		targetDir)) {
		return false;
	}

	return true;
}

int main(int argc, char** argv) {
	KeyStorage keys{};
	if (!LpsLoadKeyStorage("D:\\keys.txt", keys)) {

	}

	PupPackage pup{};

	if (!loadPackageFile("D:\\PS3UPDAT.PUP", pup)) {
		printf("Failed to load PS3UPDAT.PUP!\n");
		return -1;
	}

	if (!parsePup(pup)) {
		printf("Failed to parse pup!\n");
		return -1;
	}

	if (!installFirmWare(pup, "D:\\CEX4.93\\")) {
		printf("Failed to install pup!\n");
		return -1;
	}
}
