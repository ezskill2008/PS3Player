#pragma once
#include <PS3Player/Vfs/Vfs.h>

class HostVfsFile final : public IFile {
public:
	HostVfsFile(void* handle, bool append) noexcept
		: mHandle{ handle }, mAppend{ append } {
	}
	~HostVfsFile() override;

	int64_t Read(void* dst, uint64_t size) override;
	int64_t Write(const void* src, uint64_t size) override;
	int64_t Seek(int64_t offset, int whence) override;
	bool    Stat(VfsStat& out) override;

private:
	void* mHandle{};      // Win32 HANDLE
	bool  mAppend{ false };
};

class HostFs final : public IFileSystem {
public:
	HostFs(const std::wstring& root, bool writable);

	CellErr Open(
		const char* guestPath,
		uint32_t openFlags,
		std::unique_ptr<IFile>& outFile) override;

	bool Stat(const std::string& path, VfsStat& out) override;
	bool ReadDir(const std::string& path, std::vector<std::string>& out) override;
	CellErr Mkdir(const char* path, uint32_t mode) override;
	CellErr Rmdir(const char* path) override;
	CellErr Unlink(const char* path) override;
	CellErr Rename(const char* from, const char* to) override;

	bool IsWritable() const override { return mWritable; }

private:
	bool ToHostPath(const std::string& rel, std::wstring& out) const;

	std::wstring mRoot;
	bool         mWritable{ false };
};
