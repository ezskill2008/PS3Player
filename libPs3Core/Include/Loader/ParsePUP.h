#pragma once
#include <libPs3Core/Include/CoreTypes.h>

typedef struct PupFile_T* PupFile;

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

//TODO: USE!
typedef struct ScePupDigestEntry { // size is 0x20-bytes
	uint64_t		segmentIndex;
	uint8_t			digest[0x14];
	uint32_t		padding;
} ScePupDigestEntry;

typedef struct PUPHeaderDigest {
	uint8_t			digest[0x14]; // HMAC-SHA1
} PUPHeaderDigest;

struct SceHeader {				   // 0x20 bytes
	uint32_t		magic;         // "SCE\0" = 0x53434500
	uint32_t		version;       // 2
	uint16_t		keyRevision;   // selects which key set decrypts the metadata
	uint16_t		headerType;    // 1 = SELF, 2 = RVK, 3 = PKG, 4 = SPP
	uint32_t		metadataOffset;// relative to the end of this 0x20 header
	uint64_t		headerLen;
	uint64_t		dataLen;
};

LPS_API bool LpsPupLoadFile(
	const char* file,
	PupFile& pup);

LPS_API void LpsPupReleaseFile(
	PupFile& pup);

LPS_API bool LpsPupGetSegment(
	PupFile pup,
	SegmentId id,
	ScePupSegmentEntry& entry,
	uint8_t*& segmentMemory);
