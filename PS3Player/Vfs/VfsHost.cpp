#include <PS3Player/Vfs/VfsHost.h>
#include <Windows.h>
#include <algorithm>
#include <filesystem>

static bool
Utf8ToWide(const std::string& s, std::wstring& out) {
	out.clear();
	if (s.empty())
		return true;

	const int n{ MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
		s.data(), static_cast<int>(s.size()), nullptr, 0) };
	if (n <= 0)
		return false;

	out.resize(n);
	return MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
		s.data(), static_cast<int>(s.size()), out.data(), n) == n;
}

static bool
WideToUtf8(const std::wstring& s, std::string& out) {
	out.clear();
	if (s.empty())
		return true;

	const int n{ WideCharToMultiByte(CP_UTF8, 0,
		s.data(), static_cast<int>(s.size()), nullptr, 0, nullptr, nullptr) };
	if (n <= 0)
		return false;

	out.resize(n);
	return WideCharToMultiByte(CP_UTF8, 0,
		s.data(), static_cast<int>(s.size()), out.data(), n, nullptr, nullptr) == n;
}

static CellErr
MapWin32Error(DWORD err) {
	switch (err) {
	case ERROR_FILE_NOT_FOUND:
	case ERROR_PATH_NOT_FOUND:      return CELL_ENOENT;
	case ERROR_ACCESS_DENIED:       return CELL_EACCES;
	case ERROR_FILE_EXISTS:
	case ERROR_ALREADY_EXISTS:      return CELL_EEXIST;
	case ERROR_DIR_NOT_EMPTY:       return CELL_ENOTEMPTY;
	case ERROR_DIRECTORY:           return CELL_ENOTDIR;
	case ERROR_NOT_SAME_DEVICE:     return CELL_EXDEV;
	case ERROR_SHARING_VIOLATION:
	case ERROR_LOCK_VIOLATION:      return CELL_EBUSY;
	default:                        return CELL_EIO;
	}
}

// ---------------------------------------------------------------- HostVfsFile
HostVfsFile::~HostVfsFile() {
	if (mHandle)
		CloseHandle(static_cast<HANDLE>(mHandle));
}

int64_t
HostVfsFile::Read(void* dst, uint64_t size) {
	auto* p{ static_cast<uint8_t*>(dst) };
	uint64_t total{ 0 };

	while (total < size) {
		const DWORD chunk{ static_cast<DWORD>(std::min<uint64_t>(size - total, 1u << 30)) };
		DWORD got{ 0 };

		if (!ReadFile(static_cast<HANDLE>(mHandle), p + total, chunk, &got, nullptr))
			return total > 0 ? static_cast<int64_t>(total) : -1;

		if (got == 0)
			break;   // EOF

		total += got;
	}

	return static_cast<int64_t>(total);
}

int64_t
HostVfsFile::Write(const void* src, uint64_t size) {
	HANDLE h{ static_cast<HANDLE>(mHandle) };

	if (mAppend) {
		LARGE_INTEGER zero{};
		if (!SetFilePointerEx(h, zero, nullptr, FILE_END))
			return -1;
	}

	const auto* p{ static_cast<const uint8_t*>(src) };
	uint64_t total{ 0 };

	while (total < size) {
		const DWORD chunk{ static_cast<DWORD>(std::min<uint64_t>(size - total, 1u << 30)) };
		DWORD wrote{ 0 };

		if (!WriteFile(h, p + total, chunk, &wrote, nullptr))
			return total > 0 ? static_cast<int64_t>(total) : -1;

		total += wrote;
	}

	return static_cast<int64_t>(total);
}

int64_t
HostVfsFile::Seek(int64_t offset, int whence) {
	// CELL_FS_SEEK_SET/CUR/END (0/1/2) match FILE_BEGIN/CURRENT/END
	if (whence < 0 || whence > 2)
		return -1;

	LARGE_INTEGER off{};
	off.QuadPart = offset;

	LARGE_INTEGER pos{};
	if (!SetFilePointerEx(static_cast<HANDLE>(mHandle), off, &pos, static_cast<DWORD>(whence)))
		return -1;

	return pos.QuadPart;
}

bool
HostVfsFile::Stat(VfsStat& out) {
	LARGE_INTEGER size{};
	if (!GetFileSizeEx(static_cast<HANDLE>(mHandle), &size))
		return false;

	out.size = static_cast<uint64_t>(size.QuadPart);
	out.isDir = false;
	out.mode = CELL_FS_S_IFREG | 0666;
	return true;
}

// --------------------------------------------------------------------- HostFs

HostFs::HostFs(const std::wstring& root, bool writable)
	: mWritable{ writable } {
	std::error_code ec;

	std::filesystem::path p{ std::filesystem::absolute(root, ec) };
	if (ec)
		p = root;

	if (writable)
		std::filesystem::create_directories(p, ec);

	mRoot = p.lexically_normal().wstring();
	while (!mRoot.empty() && (mRoot.back() == L'\\' || mRoot.back() == L'/'))
		mRoot.pop_back();
}

bool
HostFs::ToHostPath(const std::string& rel, std::wstring& out) const {
	// Vfs::Resolve already stripped "." and "..", but these would still
	// let a guest path escape the root on Windows (C:\..., \\server\...)
	if (rel.find('\\') != std::string::npos || rel.find(':') != std::string::npos)
		return false;

	std::wstring wide;
	if (!Utf8ToWide(rel, wide))
		return false;

	std::replace(wide.begin(), wide.end(), L'/', L'\\');
	out = mRoot + wide;
	return true;
}

CellErr
HostFs::Open(
	const char* guestPath,
	uint32_t openFlags,
	std::unique_ptr<IFile>& outFile) {
	outFile.reset();
	if (!guestPath)
		return CELL_EINVAL;

	const uint32_t acc{ openFlags & CELL_FS_O_ACCMODE };
	const bool wantsWrite{
		acc != CELL_FS_O_RDONLY ||
		(openFlags & (CELL_FS_O_CREAT | CELL_FS_O_TRUNC | CELL_FS_O_APPEND)) != 0 };

	if (wantsWrite && !mWritable)
		return CELL_EROFS;

	std::wstring path;
	if (!ToHostPath(guestPath, path))
		return CELL_ENOENT;

	const DWORD attr{ GetFileAttributesW(path.c_str()) };
	if (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY))
		return CELL_EISDIR;

	DWORD access{ 0 };
	if (acc != CELL_FS_O_WRONLY)
		access |= GENERIC_READ;
	if (wantsWrite)
		access |= GENERIC_WRITE;

	DWORD disp{ OPEN_EXISTING };
	if (openFlags & CELL_FS_O_CREAT) {
		if (openFlags & CELL_FS_O_EXCL)
			disp = CREATE_NEW;
		else if (openFlags & CELL_FS_O_TRUNC)
			disp = CREATE_ALWAYS;
		else
			disp = OPEN_ALWAYS;
	}
	else if (openFlags & CELL_FS_O_TRUNC) {
		disp = TRUNCATE_EXISTING;
	}

	HANDLE h{ CreateFileW(path.c_str(), access,
		FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
		disp, FILE_ATTRIBUTE_NORMAL, nullptr) };

	if (h == INVALID_HANDLE_VALUE)
		return MapWin32Error(GetLastError());

	outFile = std::make_unique<HostVfsFile>(h, (openFlags & CELL_FS_O_APPEND) != 0);
	return CELL_OK;
}

bool
HostFs::Stat(const std::string& path, VfsStat& out) {
	std::wstring full;
	if (!ToHostPath(path, full))
		return false;

	WIN32_FILE_ATTRIBUTE_DATA d{};
	if (!GetFileAttributesExW(full.c_str(), GetFileExInfoStandard, &d))
		return false;

	out.isDir = (d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
	out.size = out.isDir ? 0 : ((static_cast<uint64_t>(d.nFileSizeHigh) << 32) | d.nFileSizeLow);
	out.mode = out.isDir ? (CELL_FS_S_IFDIR | 0777) : (CELL_FS_S_IFREG | 0666);
	return true;
}

bool
HostFs::ReadDir(const std::string& path, std::vector<std::string>& out) {
	out.clear();

	std::wstring full;
	if (!ToHostPath(path, full))
		return false;

	if (full.empty() || full.back() != L'\\')
		full += L'\\';
	full += L'*';

	WIN32_FIND_DATAW fd{};
	HANDLE h{ FindFirstFileW(full.c_str(), &fd) };
	if (h == INVALID_HANDLE_VALUE)
		return false;

	do {
		if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0)
			continue;

		std::string name;
		if (WideToUtf8(fd.cFileName, name))
			out.push_back(std::move(name));
	} while (FindNextFileW(h, &fd));

	FindClose(h);
	return true;
}

CellErr
HostFs::Mkdir(const char* path, uint32_t mode) {
	(void)mode;   // Windows has no POSIX modes
	if (!path) return CELL_EINVAL;
	if (!mWritable) return CELL_EROFS;

	std::wstring full;
	if (!ToHostPath(path, full))
		return CELL_ENOENT;

	if (!CreateDirectoryW(full.c_str(), nullptr))
		return MapWin32Error(GetLastError());

	return CELL_OK;
}

CellErr
HostFs::Rmdir(const char* path) {
	if (!path) return CELL_EINVAL;
	if (!mWritable) return CELL_EROFS;

	std::wstring full;
	if (!ToHostPath(path, full))
		return CELL_ENOENT;

	if (!RemoveDirectoryW(full.c_str()))
		return MapWin32Error(GetLastError());

	return CELL_OK;
}

CellErr
HostFs::Unlink(const char* path) {
	if (!path) return CELL_EINVAL;
	if (!mWritable) return CELL_EROFS;

	std::wstring full;
	if (!ToHostPath(path, full))
		return CELL_ENOENT;

	// DeleteFileW reports ACCESS_DENIED on a directory; POSIX says EISDIR
	const DWORD attr{ GetFileAttributesW(full.c_str()) };
	if (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY))
		return CELL_EISDIR;

	if (!DeleteFileW(full.c_str()))
		return MapWin32Error(GetLastError());

	return CELL_OK;
}

CellErr
HostFs::Rename(const char* from, const char* to) {
	if (!from || !to) return CELL_EINVAL;
	if (!mWritable) return CELL_EROFS;

	std::wstring src, dst;
	if (!ToHostPath(from, src) || !ToHostPath(to, dst))
		return CELL_ENOENT;

	const DWORD srcAttr{ GetFileAttributesW(src.c_str()) };
	if (srcAttr == INVALID_FILE_ATTRIBUTES)
		return CELL_ENOENT;

	const bool srcIsDir{ (srcAttr & FILE_ATTRIBUTE_DIRECTORY) != 0 };

	// Windows is case-insensitive, so a case-only rename ("a" -> "A") hits the same file
	const bool sameFile{ _wcsicmp(src.c_str(), dst.c_str()) == 0 };

	const DWORD dstAttr{ GetFileAttributesW(dst.c_str()) };

	if (!sameFile && dstAttr != INVALID_FILE_ATTRIBUTES) {
		const bool dstIsDir{ (dstAttr & FILE_ATTRIBUTE_DIRECTORY) != 0 };

		if (dstIsDir && !srcIsDir) return CELL_EISDIR;
		if (!dstIsDir && srcIsDir) return CELL_ENOTDIR;

		// MoveFileEx can't replace a directory; POSIX allows replacing an
		// empty one, so remove it first (fails with ENOTEMPTY if it isn't empty)
		if (dstIsDir && !RemoveDirectoryW(dst.c_str()))
			return MapWin32Error(GetLastError());
	}

	if (!MoveFileExW(src.c_str(), dst.c_str(), MOVEFILE_REPLACE_EXISTING))
		return MapWin32Error(GetLastError());

	return CELL_OK;
}
