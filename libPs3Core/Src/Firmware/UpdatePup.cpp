#include <libPs3Core/Include/Firmware/UpdatePUP.h>
#include <libPs3Core/Include/IO/File.h>
#include <libPs3Core/Include/IO/StreamReader.h>
#include <libPs3Core/Include/Crypt/DecryptSelf.h>
#include <libPs3Core/Include/Crypt/KeyLoader.h>
#include <libPs3Core/Src/Firmware/TarLoader.h>

#include <fstream>
#include <filesystem>
#include <unordered_map>
#include <array>
#include <iostream>

const char* kPupMagic{ "SCEUF\0\0\0" };
const char* kSceMagic{ "SCE\0" };

enum class SegmentId {
	Version = 0x100,
	License = 0x101,
	PromoFlags = 0x102,
	UpdateFlags = 0x103,
	PatchBuild = 0x104,
	Ps3Swu = 0x200,
	Vsh = 0x201,
	Dots = 0x202,
	PatchData = 0x203,
	UpdateFiles = 0x300,
	SpkgHdr = 0x501,
	Ps3Swu2 = 0x601,
};

typedef struct ScePupHeader { // size is 0x30-bytes
	uint8_t			magic[7];
	uint8_t			formatFlag;
	uint64_t		packageVersion;
	uint64_t		imageVersion;
	uint64_t		segmentNum;
	uint64_t		fileOffset;
	uint64_t		fileSize;
} ScePupHeader;

typedef struct ScePupSegmentEntry { // size is 0x20-bytes
	uint64_t		id;
	uint64_t		offset;
	uint64_t		size;
	uint32_t		signAlgorithm;
	uint32_t		padding;
} ScePupSegmentEntry;

struct CfHeader {
	uint32_t		magic{};
	uint32_t		version{};
	uint16_t		keyRevision{};
	uint16_t		category{};
	uint32_t		extendedHeaderSize{};
	uint64_t		fileOffset{};
	uint64_t		fileSize{};
};

struct CfCertificationHeader {
	uint64_t		signOffset{};
	uint32_t		signAlgorithm{};
	uint32_t		certEntryNum{};
	uint32_t		attrEntryNum{};
	uint32_t		optionalHeaderSize{};
	uint64_t		pad{};
};

struct CfSegmentCertificationHeader {
	uint64_t		segmentOffset{};
	uint64_t		segmentSize{};
	uint32_t		segmentType{};
	uint32_t		segmentId{};
	uint32_t		signAlgorithm{};
	uint32_t		signIndex{};
	uint32_t		encryptionAlgorithm{};
	uint32_t		keyIndex{};
	uint32_t		ivIndex{};
	uint32_t		compressionAlgorithm{};
};

struct CfAttribute {
	uint8_t					data[0x10]{};
};

struct CfOptionalHeader {
	uint32_t				type{};
	uint32_t				size{};
	uint64_t				next{};
	std::vector<uint8_t>	data{};
};

struct CfCertification {
	CfCertificationHeader						header{};
	std::vector<CfSegmentCertificationHeader>	segments{};
	std::vector<CfAttribute>					attributes{};
	std::vector<CfOptionalHeader>				optionalHeaders{};
};

struct CertifiedFile {
	CfHeader		header{};
	KeyValue		encryptionRoot{};
	CfCertification	certification{};
};

struct UpdatePackageHeader {
	uint32_t version;
	uint32_t softType;
	uint64_t revision;
	uint64_t patchId;
	uint64_t contentDataSize;
	uint64_t contentCompressedSize;
	uint32_t attribute;
	uint32_t region;
	uint64_t imageOffset;
	uint64_t reserved;
};

struct UpdatePackageContentsHeader {
	uint64_t version;
	uint64_t headerSize;
	uint64_t chunkOffset;
	uint64_t chunkSize;
	uint64_t currentChunk;
	uint64_t totalChunks;
	uint64_t reserved[2];
};

struct UpdatePackage {
	UpdatePackageHeader			hdr{};
	UpdatePackageContentsHeader	contentsHdr{};
	std::unique_ptr<uint8_t[]>	memory{};
};


struct FirmwareFileMetadata {
	std::string					path;
	uint32_t					mode;
	uint32_t					uid;
	uint32_t					gid;
	uint64_t					size;
	uint64_t					modificationTime;

	enum class Type {
		Regular,
		Directory,
		SymbolicLink,
		HardLink
	} type;
};

ScePupSegmentEntry
getSegmentById(SegmentId id,
	const std::vector<ScePupSegmentEntry>& segments) {
	for (const auto& s : segments) {
		if (s.id == static_cast<uint64_t>(id)) return s;
	}

	return {};
}

FirmwareVersion
parseVersionString(std::string version) {
	FirmwareVersion value{};
	value.major = atoi(version.c_str());
	std::string minor{ version.substr(version.find_first_of('.') + 1) };
	value.minor = atoi(minor.c_str());

	return value;
}

FirmwareVersion
loadVersionTxt(
	ScePupSegmentEntry segment,
	uint8_t* pupMemory) {
	if (!(pupMemory && segment.id == static_cast<uint64_t>(SegmentId::Version))) return {};

	uint8_t* versionMemory{ pupMemory + segment.offset };
	uint64_t versionSize{ segment.size };

	return parseVersionString(std::string(reinterpret_cast<char*>(versionMemory), versionSize));
}

std::string
getOriginalPkgName(const std::string& name) {
	constexpr std::string_view suffix{ ".spkg_hdr.1" };

	if (name.ends_with(suffix))
		return name.substr(0, name.size() - suffix.size());

	return {};
}

bool
isDirectory(const TarHeader& hdr) {
	// Standard TAR directory.
	if (hdr.typeflag == '5')
		return true;

	// Common V7 TAR convention.
	if (hdr.name[strlen(hdr.name) - 1] == '/')
		return true;

	return false;
}

std::string
getTarName(const TarHeader& hdr) {
	size_t len{ strnlen(hdr.name, sizeof(hdr.name)) };
	std::string name{ hdr.name, len };

	return name;
}

bool
readCfHeader(
	uint8_t* memory,
	uint64_t expectedSize,
	CfHeader& outHdr) {
	if (!(memory && expectedSize >= sizeof(CfHeader))) return false;

	StreamReader reader{ memory, expectedSize };
	if (!reader.ValidateBytes(reinterpret_cast<const uint8_t*>(&kSceMagic[0]), 4)) {
		printf("Certified file magic not valid!\n");
		return false;
	}

	reader.SetPosition(0);
	reader.ReadBytes(reinterpret_cast<uint8_t*>(&outHdr.magic), 4);
	outHdr.version = reader.Read32Be();
	outHdr.keyRevision = reader.Read16Be();
	outHdr.category = reader.Read16Be();
	outHdr.extendedHeaderSize = reader.Read32Be();
	outHdr.fileOffset = reader.Read64Be();
	outHdr.fileSize = reader.Read64Be();

	if (outHdr.version != 2) {//2 is PS3
		printf("Certified file not for PS3!\n");
		return false;
	}

	return true;
}

bool
loadCertifiedFile(
	uint8_t* tarMemory,
	KeyValue cbcKey,
	const TarEntry& tarEntry,
	CertifiedFile& outFile) {
	if (!tarMemory) return false;

	const uint64_t fileSize{ tarEntry.header.size };
	StreamReader reader{ tarMemory + tarEntry.dataOffset, fileSize };

	//Header
	CertifiedFile cf{};
	if (!readCfHeader(reader.GetPtr(), fileSize, cf.header)) {
		printf("Failed to read cf header!\n");
		return false;
	}
	if (cf.header.category != 3) {//3 is SPKG
		printf("Cf category is not SPKG!\n");
		return false;
	}

	reader.Skip(sizeof(CfHeader));

	//Encryption root header
	AesCbc cbc{};
	if (!LpsAesCbcCreate(cbcKey, cbc, 256)) {
		printf("Failed to create cf cbc keys!\n");
		return false;
	}

	if (!LpsAesCbcDecrypt(cbc, cbcKey.riv, reader.GetPtr(), reader.GetPtr(), 0x40)) {
		LpsAesCbcRelease(cbc);
		printf("Failed to decrypt cf encryption root header!\n");
		return false;
	}

	LpsAesCbcRelease(cbc);

	//Test if all padding bytes are zero. If not, probably error somewhere!
	uint8_t zeroBlock[16]{};

	reader.ReadBytes(cf.encryptionRoot.erk, 16);
	if (!reader.ValidateBytes(zeroBlock, 16)) {
		printf("Cf encryption root contains nonzero padding!\n");
		return false;
	}

	reader.ReadBytes(cf.encryptionRoot.riv, 16);
	if (!reader.ValidateBytes(zeroBlock, 16)) {
		printf("Cf encryption root contains nonzero padding!\n");
		return false;
	}

	AesCtr ctr{};
	if (!LpsAesCtrCreate(cf.encryptionRoot, ctr)) {
		printf("Failed to create cf ctr keys!\n");
		return false;
	}

	const uint64_t remainingFileSize{ fileSize - reader.GetPosition() };

	if (!LpsAesCtrDecrypt(ctr, reader.GetPtr(), reader.GetPtr(), remainingFileSize)) {
		LpsAesCtrRelease(ctr);
		printf("Failed to decrypt cf!\n");
		return false;
	}

	LpsAesCtrRelease(ctr);

	CfCertificationHeader& certHeader{ cf.certification.header };
	certHeader.signOffset = reader.Read64Be();
	certHeader.signAlgorithm = reader.Read32Be();
	certHeader.certEntryNum = reader.Read32Be();
	certHeader.attrEntryNum = reader.Read32Be();
	certHeader.optionalHeaderSize = reader.Read32Be();
	certHeader.pad = reader.Read64Be();

	if (certHeader.signAlgorithm != 1 &&
		certHeader.signAlgorithm != 2 &&
		certHeader.signAlgorithm != 3 &&
		certHeader.signAlgorithm != 5 &&
		certHeader.signAlgorithm != 6) {
		printf("Unrecognized cf algorithm!\n");
		return false;
	}

	if (certHeader.certEntryNum > 1024 ||
		certHeader.attrEntryNum > 4096) {
		printf("Unrealistic cf entry count\n");
		return false;
	}

	if (certHeader.signOffset > tarEntry.header.size) {
		printf("Cf sign offset beyond file size!\n");
		return false;
	}

	cf.certification.segments.resize(certHeader.certEntryNum);
	for (uint64_t i{ 0 }; i < certHeader.certEntryNum; ++i) {
		CfSegmentCertificationHeader& seg{ cf.certification.segments[i] };
		seg.segmentOffset = reader.Read64Be();
		seg.segmentSize = reader.Read64Be();
		seg.segmentType = reader.Read32Be();
		seg.segmentId = reader.Read32Be();
		seg.signAlgorithm = reader.Read32Be();
		seg.signIndex = reader.Read32Be();
		seg.encryptionAlgorithm = reader.Read32Be();
		seg.keyIndex = reader.Read32Be();
		seg.ivIndex = reader.Read32Be();
		seg.compressionAlgorithm = reader.Read32Be();
	}

	cf.certification.attributes.resize(certHeader.attrEntryNum);
	for (uint64_t i{ 0 }; i < certHeader.attrEntryNum; ++i) {
		CfAttribute& attr{ cf.certification.attributes[i] };
		reader.ReadBytes(&attr.data[0], 0x10);
	}

	const uint64_t optHdrSize{ cf.certification.header.optionalHeaderSize };
	const uint64_t optHdrStart{ reader.GetPosition() };

	if (optHdrSize) {
		bool next{ true };

		while (next && reader.GetPosition() < (optHdrStart + optHdrSize)) {
			CfOptionalHeader optHdr{};
			optHdr.type = reader.Read32Be();
			optHdr.size = reader.Read32Be();
			optHdr.next = reader.Read64Be();

			if (optHdr.type == 1) {
				optHdr.data.resize(0x20);
				reader.ReadBytes(optHdr.data.data(), 0x20);
			}
			if (optHdr.type == 2) {
				optHdr.data.resize(0x100);
				reader.ReadBytes(optHdr.data.data(), 0x100);
			}
			if (optHdr.type == 3) {
				optHdr.data.resize(0x20);
				reader.ReadBytes(optHdr.data.data(), 0x20);
			}
		}
	}

	outFile = cf;

	return true;
}

bool
loadSpkgHdr(
	ScePupSegmentEntry segment,
	KeyStorage keyStorage,
	uint8_t* pupMemory,
	std::unordered_map<std::string, CertifiedFile>& overlayData) {
	if (!(pupMemory && segment.id == static_cast<uint64_t>(SegmentId::SpkgHdr))) {
		printf("Invalid params to loadSpkgHdr()!\n");
		return false;
	}

	uint8_t* tarMemory{ pupMemory + segment.offset };
	uint64_t tarSize{ segment.size };

	std::vector<TarEntry> entries{};
	if (!parseTarFile(tarMemory, tarSize, entries)) {
		printf("Failed to parse spkg_hdr.tar!\n");
		return false;
	}

	KeyValue cbcKeys{};
	if (!LpsGetKeyFromStorage(keyStorage, KeyCategory::Pkg, 1, 0, cbcKeys)) {
		printf("Failed to get pkg keys!\n");
		return false;
	}

	for (const TarEntry& entry : entries) {
		CertifiedFile cf{};
		if (!loadCertifiedFile(tarMemory, cbcKeys, entry, cf)) {
			printf("Failed to parse spkg cf!\n");
			return false;
		}

		overlayData[getOriginalPkgName(entry.header.name)] = cf;
	}

	return true;
}

bool
loadDevFlash(
	uint8_t* memory,
	TarEntry tarEntry,
	const CertifiedFile& overlay,
	UpdatePackage& pkg) {
	if (!memory) return false;

	printf("Reading %s\n", tarEntry.header.name);

	for (const CfSegmentCertificationHeader& segHdr : overlay.certification.segments) {
		StreamReader reader{ memory + segHdr.segmentOffset, segHdr.segmentSize };

		if (segHdr.segmentType == 1) {
			pkg.hdr.version = reader.Read32Be();
			pkg.hdr.softType = reader.Read32Be();
			pkg.hdr.revision = reader.Read64Be();
			pkg.hdr.patchId = reader.Read64Be();
			pkg.hdr.contentDataSize = reader.Read64Be();
			pkg.hdr.contentCompressedSize = reader.Read64Be();
			pkg.hdr.attribute = reader.Read32Be();
			pkg.hdr.region = reader.Read32Be();
			pkg.hdr.imageOffset = reader.Read64Be();
			pkg.hdr.reserved = reader.Read64Be();

			if (pkg.hdr.version != 3) {
				printf("Invalid dev flash version!\n");
				return false;
			}
		}
		else if (segHdr.segmentType == 2) {
			pkg.contentsHdr.version = reader.Read64Be();
			pkg.contentsHdr.headerSize = reader.Read64Be();
			pkg.contentsHdr.chunkOffset = reader.Read64Be();
			pkg.contentsHdr.chunkSize = reader.Read64Be();
			pkg.contentsHdr.currentChunk = reader.Read64Be();
			pkg.contentsHdr.totalChunks = reader.Read64Be();
			pkg.contentsHdr.reserved[0] = reader.Read64Be();
			pkg.contentsHdr.reserved[1] = reader.Read64Be();

			if (pkg.contentsHdr.version != 3
				|| pkg.contentsHdr.headerSize != 0x40
				|| pkg.contentsHdr.currentChunk > pkg.contentsHdr.totalChunks
				|| pkg.contentsHdr.totalChunks != 1
				|| pkg.contentsHdr.chunkSize != pkg.hdr.contentDataSize) {
				printf("Invalid dev flash content header!\n");
				return false;
			}
		}
		else if (segHdr.segmentType == 3) {
			const bool compressed{ segHdr.compressionAlgorithm == 2 };

			KeyValue decryptKeys{};
			memcpy(&decryptKeys.erk, overlay.certification.attributes[segHdr.keyIndex].data, 0x10);
			memcpy(&decryptKeys.riv, overlay.certification.attributes[segHdr.ivIndex].data, 0x10);

			if (segHdr.encryptionAlgorithm == 2) {//CBC
				AesCbcCfb cfb{};
				if (!LpsAesCbcCfbCreate(decryptKeys, cfb)) {
					printf("Failed to create dev flash cbccfb keys!\n");
					return false;
				}

				if (!LpsAesCbcCfbDecrypt(cfb, decryptKeys.riv,
					reader.GetPtr(), reader.GetPtr(),
					pkg.hdr.contentCompressedSize)) {
					LpsAesCbcCfbRelease(cfb);
					printf("Failed to decrypt dev flash cbccfb!\n");
					return false;
				}

				LpsAesCbcCfbRelease(cfb);
			}
			else if (segHdr.encryptionAlgorithm == 3) {//CTR
				AesCtr ctr{};
				if (!LpsAesCtrCreate(decryptKeys, ctr)) {
					printf("Failed to create dev flash ctr keys!\n");
					return false;
				}

				if (!LpsAesCtrDecrypt(ctr,
					reader.GetPtr(), reader.GetPtr(),
					pkg.hdr.contentCompressedSize)) {
					LpsAesCtrRelease(ctr);
					printf("Failed to decrypt dev flash ctr!\n");
					return false;
				}

				LpsAesCtrRelease(ctr);
			}
			else {
				printf("Invalid dev flash decrypt algorithm!\n");
				return false; 
			}

			if (compressed) {
				pkg.memory = std::make_unique<uint8_t[]>(pkg.hdr.contentDataSize);
				size_t outSize{};

				if (!LpsInflate(reader.GetPtr(),
					pkg.hdr.contentCompressedSize,
					pkg.memory.get(),
					pkg.hdr.contentDataSize,
					outSize)) {
					printf("Failed to inflate dev flash file!\n");
					return false;
				}
				if (outSize != pkg.hdr.contentDataSize) {
					printf("Unexpected dev flash size!\n");
					return false;
				}
			}
			else {
				if (pkg.hdr.contentCompressedSize != pkg.hdr.contentDataSize) {
					printf("Unexpected dev flash size!\n");
					return false;
				}

				pkg.memory = std::make_unique<uint8_t[]>(pkg.hdr.contentDataSize);

				memcpy(
					pkg.memory.get(),
					reader.GetPtr(),
					pkg.hdr.contentCompressedSize
				);
			}
		}
		else { 
			printf("Invalid segment type!\n");
			return false; 
		}
	}

	return true;
}

bool
installUpdatePackage(
	const UpdatePackage& pkg,
	const TarEntry& entry,
	const KeyStorage& keyStorage,
	std::vector<FirmwareFileMetadata>& metaList,
	const char* fwDirectory) {
	if (!(pkg.memory.get() && fwDirectory && keyStorage)) return false;

	const uint8_t* const pkgMemory{ pkg.memory.get() };

	std::vector<TarEntry> tarEntries{};
	if (!parseTarFile(pkgMemory, pkg.hdr.contentDataSize, tarEntries)) {
		printf("Failed to parse update package .tar!\n");
		return false;
	}

	std::filesystem::path basePath{ fwDirectory };

	for (uint64_t i{ 0 }; i < tarEntries.size(); ++i) {
		const TarEntry& fileEntry{ tarEntries[i] };
		const TarHeader& eHdr{ fileEntry.header };
		const bool isDir{ isDirectory(eHdr) };

		FirmwareFileMetadata metadata{};
		metadata.path = eHdr.name;
		metadata.mode = eHdr.mode;
		metadata.uid = eHdr.uid;
		metadata.gid = eHdr.gid;
		metadata.size = eHdr.size;
		metadata.modificationTime = eHdr.mtime;
		metadata.type = isDir
			? FirmwareFileMetadata::Type::Directory
			: FirmwareFileMetadata::Type::Regular;

		metaList.emplace_back(metadata);

		std::filesystem::path ePath{ basePath };
		std::string tarName{ getTarName(eHdr) };
		std::replace(tarName.begin(), tarName.end(), '/', '\\');
		ePath.append(tarName);

		std::error_code ec{};
		if (isDir) {
			std::filesystem::create_directories(ePath, ec);
		}
		else {
			std::filesystem::create_directories(ePath.parent_path(), ec);
		}

		if (ec) {
			printf("Failed to create directory: %s\n", ePath.string().c_str());
			printf("Error: %s\n", ec.message().c_str());
			printf("Error code: %d\n", ec.value());

			return false;
		}

		if (!isDir) {
			bool needsDecrypt{ false };

			if (ePath.extension() == ".sprx") {
				ePath.replace_extension(".prx");
				needsDecrypt = true;
			}
			if (ePath.extension() == ".self") {
				ePath.replace_extension(".elf");
				needsDecrypt = true;
			}

			std::ofstream ofile{
				ePath,
				std::ios::binary | std::ios::out | std::ios::trunc
			};

			if (!ofile.is_open()) {
				printf("Failed to open file: %s\n", ePath.string().c_str());
				return false;
			}

			printf("Installing %s\n", tarName.c_str());

			if (eHdr.size > 0) {
				const uint8_t* fileMemory{ pkgMemory + fileEntry.dataOffset };
				const uint64_t fileSize{ fileEntry.header.size };

				if (needsDecrypt) {
					size_t elfSize{ 0 };
					LpsSelfToElf(keyStorage, fileMemory, fileSize, nullptr, 0, elfSize);

					std::vector<uint8_t> elf(elfSize);
					if (!LpsSelfToElf(keyStorage, fileMemory, fileSize, elf.data(), elf.size(), elfSize)) {
						printf("Failed to decrypt self/sprx %s!\n", eHdr.name);
						return false;
					}

					ofile.write(
						reinterpret_cast<const char*>(elf.data()),
						elfSize
					);
				}
				else {
					ofile.write(
						reinterpret_cast<const char*>(fileMemory),
						fileSize
					);
				}
			}

			if (!ofile) {
				printf("Failed to write file: %s\n", ePath.string().c_str());
				return false;
			}

			ofile.close();
		}
	}

	return true;
}

bool
installUpdateFiles(
	ScePupSegmentEntry segment,
	uint8_t* pupMemory,
	const KeyStorage& keyStorage,
	const std::unordered_map<std::string, CertifiedFile>& overlayMap,
	const char* fwDirectory) {
	if (!(pupMemory && segment.id == static_cast<uint64_t>(SegmentId::UpdateFiles))) return false;

	uint8_t* tarMemory{ pupMemory + segment.offset };
	uint64_t tarSize{ segment.size };

	std::vector<TarEntry> entries{};
	if (!parseTarFile(tarMemory, tarSize, entries)) {
		printf("Failed to parse update_files.tar!\n");
		return false;
	}

	std::vector<FirmwareFileMetadata> metaList{};

	for (const TarEntry& entry : entries) {
		const auto& pair{ overlayMap.find(entry.header.name) };
		if (pair == overlayMap.end()) continue;
		const CertifiedFile& cf{ pair->second };

		std::string name{ entry.header.name };

		UpdatePackage devPkg{};

		if (!name.starts_with("dev_flash")) continue;

		if (!loadDevFlash(
			tarMemory + entry.dataOffset,
			entry,
			cf,
			devPkg)) {
			printf("Failed to load dev_flash!\n");
			return false;
		}

		if (!installUpdatePackage(
			devPkg,
			entry,
			keyStorage,
			metaList,
			fwDirectory)) {
			printf("Failed to install %s!\n",
				entry.header.name);
			return false;
		}
	}

	//TODO: Write metalist to file

	return true;
}

bool
LpsFirmwareUpdate(
	const char* file,
	const char* keyFile,
	const char* fwDirectory) {
	if (!(file && LpsGetFileSize(file) > 0)) return false;

	FileHandle f{};
	if (!f.Open(file)) return false;

	uint64_t fileSize{ LpsGetFileSize(file) };
	std::unique_ptr<uint8_t[]> buffer{ std::make_unique<uint8_t[]>(fileSize) };
	if (!buffer.get()) return false;

	if (!LpsReadFileAt(f.Get(), 0, buffer.get(), fileSize)) return false;

	f.Close();

	StreamReader reader{ buffer.get(), fileSize };
	if (!reader.ValidateBytes(reinterpret_cast<const uint8_t*>(&kPupMagic[0]), 7))
		return false;

	ScePupHeader hdr{};

	reader.SetPosition(0);
	reader.ReadBytes(reinterpret_cast<uint8_t*>(&hdr.magic[0]), 7);
	hdr.formatFlag = reader.Read8();
	hdr.packageVersion = reader.Read64Be();
	hdr.imageVersion = reader.Read64Be();
	hdr.segmentNum = reader.Read64Be();
	hdr.fileOffset = reader.Read64Be();
	hdr.fileSize = reader.Read64Be();

	const uint32_t segNum{ static_cast<uint32_t>(hdr.segmentNum) };
	std::vector<ScePupSegmentEntry> entries{ segNum };

	for (uint32_t i{ 0 }; i < segNum;++i) {
		ScePupSegmentEntry& entry{ entries[i] };

		entry.id = reader.Read64Be();
		entry.offset = reader.Read64Be();
		entry.size = reader.Read64Be();
		entry.signAlgorithm = reader.Read32Be();
		entry.padding = reader.Read32Be();
	}

	uint8_t* pupMemory{ buffer.get() };

	FirmwareVersion currentFwVersion{ LpsFirmwareGetInstalledVersion(fwDirectory) };
	FirmwareVersion newFwVersion{ loadVersionTxt(getSegmentById(SegmentId::Version, entries), pupMemory) };
	if (currentFwVersion.major > newFwVersion.major) return true;
	if (currentFwVersion.major == newFwVersion.major
		&& currentFwVersion.minor > newFwVersion.minor) return true;

	KeyStorage keyStorage{};
	if (!LpsLoadKeyStorage(keyFile, keyStorage)) return false;

	//name to overlay header
	std::unordered_map<std::string, CertifiedFile> overlayMap{};

	if (newFwVersion.major > 3
		|| (newFwVersion.major == 3 && newFwVersion.minor > 55)) {
		if (!loadSpkgHdr(getSegmentById(SegmentId::SpkgHdr, entries),
			keyStorage, pupMemory, overlayMap)) {
			LpsUnloadKeyStorage(keyStorage);
			return false;
		}
	}
	else {
		LpsUnloadKeyStorage(keyStorage);
		return false;//For now do not support any firmware from 3.55 or lower
	}

	if (!installUpdateFiles(getSegmentById(SegmentId::UpdateFiles, entries),
		pupMemory,
		keyStorage,
		overlayMap,
		fwDirectory)) {
		LpsUnloadKeyStorage(keyStorage);
		return false;
	}

	LpsUnloadKeyStorage(keyStorage);

	std::filesystem::path versionPath{ fwDirectory };
	versionPath /= "version.txt";
	ScePupSegmentEntry vrsSegment{ getSegmentById(SegmentId::Version, entries) };

	std::ofstream oversion{ versionPath.string().c_str(), std::ios::binary | std::ios::out };
	oversion.write((char*)pupMemory + vrsSegment.offset, vrsSegment.size);
	oversion.flush();

	return true;
}

FirmwareVersion
LpsFirmwareGetInstalledVersion(
	const char* fwDirectory) {
	if (!fwDirectory) return {};

	std::filesystem::path p{ fwDirectory };
	p.append("version.txt");
	if (!std::filesystem::exists(p)) return {};

	if (LpsGetFileSize(p.string().c_str()) != 5) return {};

	File f{};
	if (!LpsOpenFileForRead(p.string().c_str(), f)) return {};

	char version[5]{};
	LpsReadFileAt(f, 0, reinterpret_cast<uint8_t*>(&version[0]), 5);

	LpsCloseFile(f);

	return parseVersionString(version);
}
