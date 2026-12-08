#include <libPs3Core/Include/IO/File.h>

#include <Windows.h>
#include <fstream>
#include <filesystem>

typedef struct File_T {
	HANDLE			handle;
} File_T;

bool
LpsOpenFileForRead(
	const char* path,
	File& file) {
	if (!path)
		return false;

	File_T* temp{ new NOTHROW File_T() };
	if (!temp) {
		return false;
	}

	temp->handle = CreateFileA(path,
		GENERIC_READ,
		FILE_SHARE_READ,
		nullptr,
		OPEN_EXISTING,
		FILE_ATTRIBUTE_NORMAL | FILE_ATTRIBUTE_READONLY | FILE_FLAG_RANDOM_ACCESS,
		nullptr);
	if (!temp->handle) {
		delete temp;
		return false;
	}

	file = temp;

	return true;
}

bool
LpsReadFileAt(
	File file,
	uint64_t offset,
	uint8_t* dst,
	uint64_t size) {
	if (!(file && dst && size))
		return false;

	uint8_t* p = static_cast<uint8_t*>(dst);
	while (size > 0) {
		const DWORD chunk{ size > 0x40000000u ? 0x40000000u : static_cast<DWORD>(size) };
		OVERLAPPED ov{};
		ov.Offset = static_cast<DWORD>(offset & 0xFFFFFFFFu);
		ov.OffsetHigh = static_cast<DWORD>(offset >> 32);

		DWORD got{ 0 };
		if (!ReadFile(file->handle, p, chunk, &got, &ov) || got == 0)
			return false;

		p += got;
		offset += got;
		size -= got;
	}

	return true;
}

bool
LpsOpenFileForWrite(
	const char* path,
	File& file) {
	if (!path)
		return false;

	File_T* temp{ new NOTHROW File_T() };
	if (!temp) {
		return false;
	}

	temp->handle = CreateFileA(path,
		GENERIC_WRITE,
		FILE_SHARE_WRITE,
		nullptr,
		CREATE_NEW,
		FILE_ATTRIBUTE_NORMAL | FILE_FLAG_RANDOM_ACCESS,
		nullptr);

	if (!temp->handle) {
		delete temp;
		return false;
	}

	file = temp;

	return true;
}

bool
LpsWriteFile(
	File file,
	uint8_t* src,
	uint64_t size) {
	if (!file) return false;

	const uint8_t* p{ static_cast<const uint8_t*>(src) };
	
	while (size > 0) {
		DWORD chunk{ static_cast<DWORD>(std::min<size_t>(size, 0x40000000)) };
		DWORD written{ 0 };

		if (!WriteFile(file->handle, p, chunk, &written, nullptr) || written == 0)
			return false;

		p += written;
		size -= written;
	}

	return true;
}

void
LpsCloseFile(
	File& file) {
	if (!file) return;
	
	CloseHandle(file->handle);
	
	delete file;
	file = nullptr;
}

void*
LpsGetNativeFIle(
	File file) {
	if (!file)
		return nullptr;

	return file->handle;
}

bool
LpsIsFileOpen(
	File file) {
	if (!file)
		return false;

	return file->handle != 0 && file->handle != INVALID_HANDLE_VALUE;
}

uint64_t
LpsGetFileSize(
	const char* path) {
	return std::filesystem::file_size(path);
}
