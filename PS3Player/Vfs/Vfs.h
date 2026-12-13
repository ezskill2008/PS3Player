#pragma once
#include <libPs3Core/Include/CoreTypes.h>

#include <vector>
#include <string>
#include <memory>

constexpr static uint32_t CELL_FS_O_RDONLY{ 000000 };
constexpr static uint32_t CELL_FS_O_WRONLY{ 000001 };
constexpr static uint32_t CELL_FS_O_RDWR{ 000002 };
constexpr static uint32_t CELL_FS_O_ACCMODE{ 000003 };
constexpr static uint32_t CELL_FS_O_CREAT{ 000100 };
constexpr static uint32_t CELL_FS_O_EXCL{ 000200 };
constexpr static uint32_t CELL_FS_O_TRUNC{ 001000 };
constexpr static uint32_t CELL_FS_O_APPEND{ 002000 };
constexpr static uint32_t CELL_FS_O_MSELF{ 010000 };

constexpr static uint32_t CELL_FS_S_IFDIR{ 0040000 };
constexpr static uint32_t CELL_FS_S_IFREG{ 0100000 };

struct VfsStat { uint64_t size{ 0 }; uint32_t mode{ 0 }; bool isDir{ false }; };

class IFile {
public:
	virtual ~IFile() = default;
	virtual int64_t Read(void* dst, uint64_t size) = 0;
	virtual int64_t Write(const void* src, uint64_t size) = 0;
	virtual int64_t Seek(int64_t offset, int whence) = 0;
	virtual bool    Stat(VfsStat& out) = 0;
};

class IFileSystem {
public:
	virtual ~IFileSystem() = default;

	virtual CellErr Open(
		const char* guestPath,
		uint32_t openFlags,
		std::unique_ptr<IFile>& outFile) = 0;

	virtual bool Stat(
		const std::string& path, 
		VfsStat& out) = 0;
	
	virtual bool ReadDir(
		const std::string& path, 
		std::vector<std::string>& out) = 0;
	
	virtual CellErr Mkdir(
		const char* path, uint32_t mode) = 0;

	virtual CellErr Rmdir(
		const char* path) = 0;

	virtual CellErr Unlink(
		const char* path) = 0;

	virtual CellErr Rename(
		const char* from, 
		const char* to) = 0;

	virtual bool IsWritable() const = 0;
};

class Vfs {
public:
	bool Mount(std::string prefix, std::unique_ptr<IFileSystem> fs);

	CellErr Open(
		const char* guestPath,
		uint32_t openFlags,
		std::unique_ptr<IFile>& outFile);

	CellErr Stat(
		const char* guestPath, VfsStat& out);
	
	CellErr ReadDir(
		const char* guestPath, std::vector<std::string>& out);
	
	CellErr Mkdir(
		const char* guestPath, uint32_t mode);
	
	CellErr Rmdir(
		const char* guestPath);
	
	CellErr Unlink(
		const char* guestPath);
	
	CellErr Rename(
		const char* from, 
		const char* to);

private:
	IFileSystem* Resolve(const std::string& guestPath, std::string& relPath);

	struct Mnt { std::string prefix; std::unique_ptr<IFileSystem> fs; };
	std::vector<Mnt> mMounts;   // longest prefix wins
};
