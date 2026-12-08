#include <libPs3Core/Include/Loader/ParseTar.h>

#include <memory>
#include <vector>

#define TMAGIC   "ustar "
#define TMAGLEN  6
#define TVERSION "00"
#define TVERSLEN 2

enum class TarTypeFlag {
	REGTYPE = '0',          // regular file
	AREGTYPE = '\0',        // regular file
	LNKTYPE = '1',          // link
	SYMTYPE = '2',          // symbolic link
	CHRTYPE = '3',          // character special
	BLKTYPE = '4',          // block special
	DIRTYPE = '5',          // directory
	FIFOTYPE = '6',         // FIFO special
	CONTTYPE = '7',         // contiguous; treated as a regular file
	XHDTYPE = 'x',          // Extended header referring to the next file in the archive
	XGLTYPE = 'g'           // Global extended header
};

enum class TarMode {
	TSUID = 04000,			// set UID on execution
	TSGID = 02000,			// set GID on execution
	TSVTX = 01000,			// reserved
	// file permissions
	TUREAD = 00400,			// read by owner
	TUWRITE = 00200,        // write by owner
	TUEXEC = 00100,			// execute/search by owner
	TGREAD = 00040,			// read by group
	TGWRITE = 00020,        // write by group
	TGEXEC = 00010,			// execute/search by group
	TOREAD = 00004,			// read by other
	TOWRITE = 00002,        // write by other
	TOEXEC = 00001			// execute/search by other
};

typedef struct PosixHeader {					 // byte offsets
	char				name[100];               //   0
	char				mode[8];                 // 100
	char				uid[8];                  // 108
	char				gid[8];                  // 116
	char				size[12];                // 124
	char				mtime[12];               // 136
	char				chksum[8];               // 148
	char				typeflag;                // 156
	char				linkname[100];           // 157
	char				magic[6];                // 257
	char				version[2];              // 263
	char				uname[32];               // 265
	char				gname[32];               // 297
	char				devmajor[8];             // 329
	char				devminor[8];             // 337
	char				prefix[155];             // 345
	uint8_t				_pad[12];
} PosixHeader;

typedef struct TarHeader {
	char				name[100];
	uint32_t			mode;
	uint32_t			uid;
	uint32_t			gid;
	uint64_t			size;
	uint64_t			mtime;
	uint32_t			chksum;
	char				typeflag;
	char				linkname[100];
	char				magic[6];
	uint8_t				version;
	char				uname[32];
	char				gname[32];
	uint64_t			devmajor;
	uint64_t			devminor;
	char				prefix[155];
} TarHeader;

typedef struct TarEntry {
	TarHeader			header{};
	uint64_t			offset{};
} TarEntry;

typedef struct TarFile_T {
	uint8_t*				base{};
	uint64_t				size{};
	std::vector<TarEntry>	entries{};
} TarFile_T;

uint64_t
parseOctal(const char* str, size_t length) {
	size_t i{ 0 };

	while (i < length && str[i] == ' ')
		++i;

	if (i == length || str[i] < '0' || str[i] > '7')
		return ~static_cast<uint64_t>(0);

	uint64_t result{ 0 };

	for (; i < length; ++i) {
		const char c{ str[i] };

		if (c == '\0' || c == ' ')
			break;

		if (c < '0' || c > '7')
			return ~static_cast<uint64_t>(0);

		result = (result << 3) | static_cast<uint64_t>(c - '0');
	}

	return result;
}

bool
parseTarHeader(
	const uint8_t* const tar,
	TarHeader& hdr) {
	if (!tar)
		return false;

	PosixHeader rawHdr{};

	memcpy(&rawHdr, tar, sizeof(PosixHeader));

	if (memcmp(rawHdr.magic, TMAGIC, TMAGLEN) != 0)
		return false;

	memcpy(hdr.name, rawHdr.name, 100);
	hdr.mode = static_cast<uint32_t>(parseOctal(rawHdr.mode, 8));
	hdr.uid = static_cast<uint32_t>(parseOctal(rawHdr.uid, 8));
	hdr.gid = static_cast<uint32_t>(parseOctal(rawHdr.gid, 8));
	hdr.size = parseOctal(rawHdr.size, 12);
	hdr.mtime = parseOctal(rawHdr.mtime, 12);
	hdr.chksum = static_cast<uint32_t>(parseOctal(rawHdr.chksum, 8));
	memcpy(hdr.linkname, rawHdr.linkname, 100);
	memcpy(hdr.magic, rawHdr.magic, 6);
	hdr.version = static_cast<uint8_t>(parseOctal(rawHdr.version, 1));
	memcpy(hdr.uname, rawHdr.uname, 32);
	memcpy(hdr.gname, rawHdr.gname, 32);
	hdr.devmajor = parseOctal(rawHdr.devmajor, 32);
	hdr.devminor = parseOctal(rawHdr.devminor, 32);
	memcpy(hdr.prefix, rawHdr.prefix, 155);

	return true;
}

bool
LpsTarLoadFromMemory(
	uint8_t* const memory,
	uint64_t maxSize,
	TarFile& tar) {
	if (!(memory && maxSize)) return false;

	TarFile_T* temp{ new NOTHROW TarFile_T() };
	if (!temp) return false;

	temp->base = memory;
	temp->size = maxSize;

	uint64_t offset{ 0 };

	while (offset + 512 <= maxSize) {
		const uint8_t* const block{ memory + offset };
		bool isZero{ true };

		for (size_t i{ 0 }; i < 512; ++i) {
			if (block[i] != 0) {
				isZero = false;
				break;
			}
		}
		if (isZero)
			break;

		TarEntry entry{};

		if (!parseTarHeader(block, entry.header))
			return false;

		const uint64_t size{ entry.header.size };
		const uint64_t remaining{ maxSize - offset - 512 };

		if (size == ~static_cast<uint64_t>(0) || size > remaining) {
			delete temp;
			return false;
		}

		entry.offset = offset;
		temp->entries.push_back(entry);

		offset += 512 + ((size + 511) & ~static_cast<uint64_t>(511));
	}

	tar = temp;

	return true;
}

void
LpsTarRelease(
	TarFile& tar) {
	if (!tar) return;

	delete tar;
}
