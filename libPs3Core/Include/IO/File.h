#pragma once
#include <libPs3Core/Include/CoreTypes.h>

typedef struct File_T* File;

LPS_API bool LpsOpenFileForRead(
	const char* path,
	File& file);

LPS_API bool LpsReadFileAt(
	File file,
	uint64_t offset,
	uint8_t* dst,
	uint64_t size);

LPS_API bool LpsOpenFileForWrite(
	const char* path,
	File& file);

LPS_API bool LpsWriteFile(
	File file,
	uint8_t* src,
	uint64_t size);

LPS_API void LpsCloseFile(
	File& file);

LPS_API void* LpsGetNativeFIle(
	File file);

LPS_API bool LpsIsFileOpen(
	File file);

LPS_API uint64_t LpsGetFileSize(
	const char* path);

//ONLY FOR READ
class FileHandle {
public:
    FileHandle() noexcept = default;

    ~FileHandle() {
        Close();
    }

    FileHandle(const FileHandle&) = delete;
    FileHandle& operator=(const FileHandle&) = delete;

    bool Open(const char* path) noexcept {
        Close();
        return LpsOpenFileForRead(path, mFile);
    }

    void Close() noexcept {
        if (mFile) {
            LpsCloseFile(mFile);
            mFile = nullptr;
        }
    }

    File Get() const noexcept {
        return mFile;
    }

    explicit operator bool() const noexcept {
        return mFile != nullptr;
    }

private:
    File    mFile{};
};
