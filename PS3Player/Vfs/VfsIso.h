#pragma once
#include <PS3Player/Vfs/Vfs.h>
#include <libPs3Core/Include/Crypt/DecryptISO.h>

class IsoVfsFile final : public IFile {
public:
	IsoVfsFile(IsoFile file, uint64_t size) noexcept
		: mFile{ file }, mSize{ size } {
	}
	~IsoVfsFile() override;

	int64_t Read(void* dst, uint64_t size) override;
	int64_t Write(const void*, uint64_t) override { return -1; }
	int64_t Seek(int64_t offset, int whence) override;
	bool    Stat(VfsStat& out) override;

private:
	IsoFile  mFile{};
	uint64_t mSize{ 0 };
	uint64_t mPos{ 0 };
};

// Does NOT own the disk: /dev_bdvd and /app_home can share one IsoDisk.
// 'root' is a subdirectory inside the ISO, e.g. "/PS3_GAME/USRDIR" (empty = whole disc).
class IsoFs final : public IFileSystem {
public:
	explicit IsoFs(IsoDisk disk, std::string root = {})
		: mDisk{ disk }, mRoot{ std::move(root) } {
	}

	CellErr Open(
		const char* guestPath,
		uint32_t openFlags,
		std::unique_ptr<IFile>& outFile) override;

	bool Stat(const std::string& path, VfsStat& out) override;
	bool ReadDir(const std::string& path, std::vector<std::string>& out) override;
	CellErr Mkdir(const char*, uint32_t) override { return CELL_EROFS; }
	CellErr Rmdir(const char*) override { return CELL_EROFS; }
	CellErr Unlink(const char*) override { return CELL_EROFS; }
	CellErr Rename(const char*, const char*) override { return CELL_EROFS; }

	bool IsWritable() const override { return false; }

private:
	std::string ToIsoPath(const std::string& rel) const;

	IsoDisk     mDisk{};
	std::string mRoot;
};
