#pragma once

#define NOMINMAX
#include <stdint.h>
#include <Windows.h>
#include <immintrin.h>
#include <stdio.h>

#include <type_traits>

// libPs3Core.dll
// The core interface on which every submodule may depend
// Functions in this dll should be prefixed with Lc
// Functions in other submodules should be prefixed with Lps

#if LPS3_BUILDING_DLL
#define LPS_API __declspec(dllexport)
#else
#define LPS_API __declspec(dllimport)
#endif

#define NOTHROW (std::nothrow)

#define TODO(message)       // TODO: message
#define PARTIAL(message)    // PARTIAL: message
#define STUB(message)       // STUB: message
#define FIXME(message)      // FIXME: message
#define UNTESTED(message)   // UNTESTED: message

struct SPEState {
    __m128		ugp[32]{};
    uint64_t	pc{};
};

template<typename T>
struct ptr_t {
    uint32_t guestAddr{};

    using ptrType = T;
    static constexpr size_t ptrSize = sizeof(T);

    constexpr ptr_t() = default;

    constexpr ptr_t(int32_t addr)
        : guestAddr(static_cast<uint32_t>(addr)) {
    }

    constexpr ptr_t(uint32_t addr)
        : guestAddr(addr) {
    }

    constexpr ptr_t(uint64_t addr)
        : guestAddr(static_cast<uint32_t>(addr)) {
    }

    constexpr ptr_t operator+(uint32_t offset) const {
        return ptr_t{ guestAddr + offset };
    }

    constexpr ptr_t operator-(uint32_t offset) const {
        return ptr_t{ guestAddr - offset };
    }

    constexpr ptr_t& operator+=(uint32_t offset) {
        guestAddr += offset;
        return *this;
    }

    constexpr ptr_t& operator-=(uint32_t offset) {
        guestAddr -= offset;
        return *this;
    }

    constexpr int64_t operator-(ptr_t other) const {
        return static_cast<int64_t>(guestAddr) - other.guestAddr;
    }

    constexpr ptr_t& operator++() {
        ++guestAddr;
        return *this;
    }

    constexpr ptr_t operator++(int) {
        ptr_t old = *this;
        ++(*this);
        return old;
    }

    constexpr ptr_t& operator--() {
        --guestAddr;
        return *this;
    }

    constexpr ptr_t operator--(int) {
        ptr_t old = *this;
        --(*this);
        return old;
    }

    constexpr bool operator==(ptr_t other) const {
        return guestAddr == other.guestAddr;
    }

    constexpr bool operator!=(ptr_t other) const {
        return guestAddr != other.guestAddr;
    }

    constexpr bool operator<(ptr_t other) const {
        return guestAddr < other.guestAddr;
    }

    constexpr bool operator>(ptr_t other) const {
        return guestAddr > other.guestAddr;
    }

    constexpr bool operator<=(ptr_t other) const {
        return guestAddr <= other.guestAddr;
    }

    constexpr bool operator>=(ptr_t other) const {
        return guestAddr >= other.guestAddr;
    }

    constexpr bool operator==(uint32_t addr) const {
        return guestAddr == addr;
    }

    constexpr bool operator!=(uint32_t addr) const {
        return guestAddr != addr;
    }

    constexpr bool operator<(uint32_t addr) const {
        return guestAddr < addr;
    }

    constexpr bool operator>(uint32_t addr) const {
        return guestAddr > addr;
    }

    constexpr bool operator<=(uint32_t addr) const {
        return guestAddr <= addr;
    }

    constexpr bool operator>=(uint32_t addr) const {
        return guestAddr >= addr;
    }

    explicit constexpr operator uint32_t() const {
        return guestAddr;
    }
};

template<>
struct ptr_t<void> {
    uint32_t guestAddr{};

    using ptrType = void;
    static constexpr size_t ptrSize = 0;

    constexpr ptr_t() = default;
    constexpr ptr_t(int32_t addr) : guestAddr(static_cast<uint32_t>(addr)) {}
    constexpr ptr_t(uint32_t addr) : guestAddr(addr) {}
    constexpr ptr_t(uint64_t addr) : guestAddr(static_cast<uint32_t>(addr)) {}

    constexpr ptr_t operator+(uint32_t offset) const {
        return ptr_t{ guestAddr + offset };
    }

    constexpr ptr_t operator-(uint32_t offset) const {
        return ptr_t{ guestAddr - offset };
    }

    constexpr ptr_t& operator+=(uint32_t offset) {
        guestAddr += offset;
        return *this;
    }

    constexpr ptr_t& operator-=(uint32_t offset) {
        guestAddr -= offset;
        return *this;
    }

    constexpr bool operator==(ptr_t other) const {
        return guestAddr == other.guestAddr;
    }

    constexpr bool operator!=(ptr_t other) const {
        return guestAddr != other.guestAddr;
    }

    constexpr bool operator==(uint32_t addr) const {
        return guestAddr == addr;
    }

    constexpr bool operator!=(uint32_t addr) const {
        return guestAddr != addr;
    }

    explicit constexpr operator uint32_t() const {
        return guestAddr;
    }
};

using addr_t = ptr_t<void>;

//to ensure proper releasing of resources in a file,
//one can use this class giving it a release callback.
class releaseHandler {
public:
    using releaseFunc = void(*)();

    constexpr explicit releaseHandler(releaseFunc func) : mFunc{ func } {}

    ~releaseHandler() {
        if (mFunc) mFunc();
    }

private:
    releaseFunc	mFunc{};
};

#define CELL_OK			    0

inline int stubReturningOk(const char* name) {
    printf("Stub: %s\n", name);
    return CELL_OK;
}

#define CELL_EAGAIN		    0x80010001 // The resource is temporarily unavailable
#define CELL_EINVAL		    0x80010002 // An invalid argument value is specified
#define CELL_ENOSYS		    0x80010003 // The feature is not yet implemented
#define CELL_ENOMEM		    0x80010004 // Memory allocation failure
#define CELL_ESRCH		    0x80010005 // The resource with the specified identifier does not exist
#define CELL_ENOENT		    0x80010006 // The file does not exist
#define CELL_ENOEXEC	    0x80010007 // The file is in unrecognized format
#define CELL_EDEADLK	    0x80010008 // Resource deadlock is avoided
#define CELL_EPERM		    0x80010009 // The operation is not permitted
#define CELL_EBUSY		    0x8001000A // The device or resource is busy
#define CELL_ETIMEDOUT	    0x8001000B // The operation is timed out
#define CELL_EABORT		    0x8001000C // The operation is aborted
#define CELL_EFAULT		    0x8001000D // Invalid memory access
#define CELL_ENOCHILD	    0x8001000E // Process has no child(s)
#define CELL_ESTAT		    0x8001000F // State of the target thread is invalid
#define CELL_EALIGN		    0x80010010 // Alignment is invalid.
#define CELL_EKRESOURCE	    0x80010011 // Shortage of the kernel resources
#define CELL_EISDIR		    0x80010012 // The file is a directory
#define CELL_ECANCELED	    0x80010013 // Operation canceled
#define CELL_EEXIST		    0x80010014 // Entry already exists
#define CELL_EISCONN		0x80010015 // Port is already connected
#define CELL_ENOTCONN		0x80010016 // Port is not connected
#define CELL_EAUTHFAIL	    0x80010017 // Program authentication fail
#define CELL_ENOTMSELF	    0x80010018 // The file is not a MSELF
#define CELL_ESYSVER		0x80010019 // System version error
#define CELL_EAUTHFATAL	    0x8001001A // Fatal system error
#define CELL_EDOM			0x8001001B // Math domain violation
#define CELL_ERANGE		    0x8001001C // Math range violation
#define CELL_EILSEQ		    0x8001001D // Illegal multi-byte sequence in input
#define CELL_EFPOS		    0x8001001E // File position error
#define CELL_EINTR		    0x8001001F // Syscall was interrupted
#define CELL_EFBIG		    0x80010020 // File too large
#define CELL_EMLINK		    0x80010021 // Too many links
#define CELL_ENFILE		    0x80010022 // File table overflow
#define CELL_ENOSPC		    0x80010023 // No space left on device
#define CELL_ENOTTY		    0x80010024 // Not a TTY
#define CELL_EPIPE		    0x80010025 // Broken pipe
#define CELL_EROFS		    0x80010026 // Read-only filesystem (write fail)
#define CELL_ESPIPE		    0x80010027 // Illegal seek (e.g. seek on pipe)
#define CELL_E2BIG		    0x80010028 // Arg list too long
#define CELL_EACCES		    0x80010029 // Access violation
#define CELL_EBADF		    0x8001002A // Invalid file descriptor
#define CELL_EIO			0x8001002B // Filesystem mounting failed (actually IO error...EIO)
#define CELL_EMFILE		    0x8001002C // Too many files open
#define CELL_ENODEV		    0x8001002D // No device
#define CELL_ENOTDIR		0x8001002E // Not a directory
#define CELL_ENXIO		    0x8001002F // No such device or IO
#define CELL_EXDEV		    0x80010030 // Cross-device link error
#define CELL_EBADMSG		0x80010031 // Bad Message
#define CELL_EINPROGRESS	0x80010032 // In progress
#define CELL_EMSGSIZE		0x80010033 // Message size error
#define CELL_ENAMETOOLONG	0x80010034 // Name too long
#define CELL_ENOLCK		    0x80010035 // No lock
#define CELL_ENOTEMPTY	    0x80010036 // Not empty
#define CELL_ENOTSUP		0x80010037 // Not supported
#define CELL_EFSSPECIFIC	0x80010038 // File-system specific error
#define CELL_EOVERFLOW	    0x80010039 // Overflow occured
#define CELL_ENOTMOUNTED	0x8001003A // Filesystem not mounted
#define CELL_ENOTSDATA	    0x8001003B // Not SData
#define CELL_ESDKVER		0x8001003C // Incorrect version in sys_load_param
#define CELL_ENOLICDISC	    0x8001003D // Pointer is null. Similar than 0x8001003E but with some PARAM.SFO parameter (TITLE_ID?) embedded.
#define CELL_ENOLICENT	    0x8001003E // Pointer is null

#define CELL_PRX_ERROR_UNKNOWN_MODULE   0x8001112E
