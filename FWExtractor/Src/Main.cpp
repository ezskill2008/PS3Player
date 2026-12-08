#include <Src/Common.h>

#include <libPs3Core/Include/Crypt/KeyLoader.h>
#include <libPs3Core/Include/Crypt/DecryptSelf.h>
#include <libPs3Core/Include/Loader/ParsePUP.h>
#include <libPs3Core/Include/Loader/ParseTar.h>

#include <cstdint>
#include <cstring>

#pragma comment(lib, "libPs3Core.lib")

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

/*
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

	KeyStorage keyStorage{};
	if(!LpsLoadKeyStorage("D:\\keys.txt", keyStorage))
		return false;

	for (auto& e : entries) {
		const uint8_t* pkgOffset{ buffer.data() + e.offset + 512 };
		const uint64_t pkgSize{ e.header.size };

		SceHeader hdr{};
		if (!readSceHeader(pkgOffset, pkgSize, hdr)) {
			return false;
		}

		if (hdr.headerType != 3) return false; // PKG
		const uint64_t infoOff{ sizeof(SceHeader) + hdr.metadataOffset };
		if (infoOff + 0x40 > pkgSize) return false;

		KeyValue ctrKeys{};

		if (hdr.keyRevision != 0x8000) {
			KeyValue keys{};
			LpsGetKeyFromStorage(keyStorage, KeyCategory::Pkg, 0, hdr.keyRevision, keys);

			AesCbc cbc{};
			uint8_t info[0x40];

			if(!LpsAesCbcCreate(keys, cbc, 256))
				return false;

			LpsAesCbcDecrypt(cbc, keys.riv, pkgOffset + infoOff, &info[0], 0x40);
			LpsAesCbcRelease(cbc);

			memcpy(ctrKeys.erk, info + 0x00, 16);  // 0x10..0x1F is padding
			memcpy(ctrKeys.riv, info + 0x20, 16);  // 0x30..0x3F is padding
		}


		AesCtr ctr{};
		LpsAesCtrCreate(ctrKeys, ctr);
		


		LpsAesCtrRelease(ctr);
	}

	LpsUnloadKeyStorage(keyStorage);

	return true;
}
*/

std::string
getVersionString(PupFile f) {
	ScePupSegmentEntry seg{};
	uint8_t* segMem{};
	if (!LpsPupGetSegment(f, SegmentId::Version, seg, segMem)) return {};

	return { (char*)segMem, seg.size };
}

int main(int argc, char** argv) {
#if _DEBUG
	_CrtSetDbgFlag(_CRTDBG_ALLOC_MEM_DF | _CRTDBG_LEAK_CHECK_DF);
#endif

	PupFile f{};
	if (!LpsPupLoadFile("D:\\PS3UPDAT.PUP", f)) return -1;

	std::string version{ getVersionString(f) };
	printf("Firmware version: %s\n", version.c_str());

	ScePupSegmentEntry updateSeg{};
	uint8_t* updateMem{};
	if (!LpsPupGetSegment(f, SegmentId::UpdateFiles, updateSeg, updateMem)) return -1;
	
	TarFile updateFiles{};
	if(!LpsTarLoadFromMemory(updateMem, updateSeg.size, updateFiles)) return -1;

	LpsTarRelease(updateFiles);
	LpsPupReleaseFile(f);
	
	return 0;
}
