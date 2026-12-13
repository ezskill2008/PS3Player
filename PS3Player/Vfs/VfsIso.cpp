#include <PS3Player/Vfs/VfsIso.h>

#include <algorithm>
#include <cstring>

IsoVfsFile::~IsoVfsFile() {
	if (mFile)
		LpsCloseFile(mFile);
}

int64_t
IsoVfsFile::Read(void* dst, uint64_t size) {
	if (mPos >= mSize)
		return 0;

	const uint64_t n{ std::min(size, mSize - mPos) };
	if (n == 0)
		return 0;

	const size_t got{ LpsReadFile(mFile, mPos, dst, static_cast<size_t>(n)) };
	mPos += got;
	return static_cast<int64_t>(got);
}

int64_t
IsoVfsFile::Seek(int64_t offset, int whence) {
	int64_t base{ 0 };

	switch (whence) {
	case 0: base = 0;                          break;   // SEEK_SET
	case 1: base = static_cast<int64_t>(mPos);  break;   // SEEK_CUR
	case 2: base = static_cast<int64_t>(mSize); break;   // SEEK_END
	default: return -1;
	}

	const int64_t target{ base + offset };
	if (target < 0)
		return -1;

	mPos = static_cast<uint64_t>(target);
	return target;
}

bool
IsoVfsFile::Stat(VfsStat& out) {
	out.size = mSize;
	out.isDir = false;
	out.mode = CELL_FS_S_IFREG | 0444;
	return true;
}

std::string
IsoFs::ToIsoPath(const std::string& rel) const {
	// rel is always normalized and starts with '/' (see Vfs::Resolve)
	if (rel == "/")
		return mRoot.empty() ? "/" : mRoot;
	return mRoot + rel;
}

CellErr
IsoFs::Open(
	const char* guestPath,
	uint32_t openFlags,
	std::unique_ptr<IFile>& outFile) {
	outFile.reset();
	if (!guestPath)
		return CELL_EINVAL;

	// The disc is read-only
	if ((openFlags & CELL_FS_O_ACCMODE) != CELL_FS_O_RDONLY ||
		(openFlags & (CELL_FS_O_CREAT | CELL_FS_O_TRUNC | CELL_FS_O_APPEND)) != 0)
		return CELL_EROFS;

	const std::string path{ ToIsoPath(guestPath) };

	IsoFileInfo info{};
	if (!LpsStat(mDisk, path.c_str(), info))
		return CELL_ENOENT;

	if (info.isDirectory)
		return CELL_EISDIR;

	IsoFile file{};
	if (!LpsOpenFile(mDisk, path.c_str(), file))
		return CELL_EIO;

	outFile = std::make_unique<IsoVfsFile>(file, LpsFileSize(file));
	return CELL_OK;
}

bool
IsoFs::Stat(const std::string& path, VfsStat& out) {
	const std::string full{ ToIsoPath(path) };

	IsoFileInfo info{};
	if (!LpsStat(mDisk, full.c_str(), info))
		return false;

	out.size = info.size;
	out.isDir = info.isDirectory;
	out.mode = info.isDirectory ? (CELL_FS_S_IFDIR | 0555) : (CELL_FS_S_IFREG | 0444);
	return true;
}

bool
IsoFs::ReadDir(const std::string& path, std::vector<std::string>& out) {
	out.clear();
	const std::string full{ ToIsoPath(path) };

	return LpsListDir(mDisk, full.c_str(),
		[](const char* name, const IsoFileInfo*, void* user) -> bool {
			if (std::strcmp(name, ".") != 0 && std::strcmp(name, "..") != 0)
				static_cast<std::vector<std::string>*>(user)->emplace_back(name);
			return true;   // keep iterating
		},
		&out);
}
