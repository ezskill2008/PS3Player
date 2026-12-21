#pragma once

#define NOMINMAX
#include <stdint.h>
#include <Windows.h>
#include <immintrin.h>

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

using CellErr = uint32_t;

constexpr CellErr CELL_OK			{ 0 };
constexpr CellErr CELL_EAGAIN		{ 0x80010001 }; // The resource is temporarily unavailable
constexpr CellErr CELL_EINVAL		{ 0x80010002 }; // An invalid argument value is specified
constexpr CellErr CELL_ENOSYS		{ 0x80010003 }; // The feature is not yet implemented
constexpr CellErr CELL_ENOMEM		{ 0x80010004 }; // Memory allocation failure
constexpr CellErr CELL_ESRCH		{ 0x80010005 }; // The resource with the specified identifier does not exist
constexpr CellErr CELL_ENOENT		{ 0x80010006 }; // The file does not exist
constexpr CellErr CELL_ENOEXEC		{ 0x80010007 }; // The file is in unrecognized format
constexpr CellErr CELL_EDEADLK		{ 0x80010008 }; // Resource deadlock is avoided
constexpr CellErr CELL_EPERM		{ 0x80010009 }; // The operation is not permitted
constexpr CellErr CELL_EBUSY		{ 0x8001000A }; // The device or resource is busy
constexpr CellErr CELL_ETIMEDOUT	{ 0x8001000B }; // The operation is timed out
constexpr CellErr CELL_EABORT		{ 0x8001000C }; // The operation is aborted
constexpr CellErr CELL_EFAULT		{ 0x8001000D }; // Invalid memory access
constexpr CellErr CELL_ENOCHILD		{ 0x8001000E }; // Process has no child(s)
constexpr CellErr CELL_ESTAT		{ 0x8001000F }; // State of the target thread is invalid
constexpr CellErr CELL_EALIGN		{ 0x80010010 }; // Alignment is invalid.
constexpr CellErr CELL_EKRESOURCE	{ 0x80010011 }; // Shortage of the kernel resources
constexpr CellErr CELL_EISDIR		{ 0x80010012 }; // The file is a directory
constexpr CellErr CELL_ECANCELED	{ 0x80010013 }; // Operation canceled
constexpr CellErr CELL_EEXIST		{ 0x80010014 }; // Entry already exists
constexpr CellErr CELL_EISCONN		{ 0x80010015 }; // Port is already connected
constexpr CellErr CELL_ENOTCONN		{ 0x80010016 }; // Port is not connected
constexpr CellErr CELL_EAUTHFAIL	{ 0x80010017 }; // Program authentication fail
constexpr CellErr CELL_ENOTMSELF	{ 0x80010018 }; // The file is not a MSELF
constexpr CellErr CELL_ESYSVER		{ 0x80010019 }; // System version error
constexpr CellErr CELL_EAUTHFATAL	{ 0x8001001A }; // Fatal system error
constexpr CellErr CELL_EDOM			{ 0x8001001B }; // Math domain violation
constexpr CellErr CELL_ERANGE		{ 0x8001001C }; // Math range violation
constexpr CellErr CELL_EILSEQ		{ 0x8001001D }; // Illegal multi-byte sequence in input
constexpr CellErr CELL_EFPOS		{ 0x8001001E }; // File position error
constexpr CellErr CELL_EINTR		{ 0x8001001F }; // Syscall was interrupted
constexpr CellErr CELL_EFBIG		{ 0x80010020 }; // File too large
constexpr CellErr CELL_EMLINK		{ 0x80010021 }; // Too many links
constexpr CellErr CELL_ENFILE		{ 0x80010022 }; // File table overflow
constexpr CellErr CELL_ENOSPC		{ 0x80010023 }; // No space left on device
constexpr CellErr CELL_ENOTTY		{ 0x80010024 }; // Not a TTY
constexpr CellErr CELL_EPIPE		{ 0x80010025 }; // Broken pipe
constexpr CellErr CELL_EROFS		{ 0x80010026 }; // Read-only filesystem (write fail)
constexpr CellErr CELL_ESPIPE		{ 0x80010027 }; // Illegal seek (e.g. seek on pipe)
constexpr CellErr CELL_E2BIG		{ 0x80010028 }; // Arg list too long
constexpr CellErr CELL_EACCES		{ 0x80010029 }; // Access violation
constexpr CellErr CELL_EBADF		{ 0x8001002A }; // Invalid file descriptor
constexpr CellErr CELL_EIO			{ 0x8001002B }; // Filesystem mounting failed (actually IO error...EIO)
constexpr CellErr CELL_EMFILE		{ 0x8001002C }; // Too many files open
constexpr CellErr CELL_ENODEV		{ 0x8001002D }; // No device
constexpr CellErr CELL_ENOTDIR		{ 0x8001002E }; // Not a directory
constexpr CellErr CELL_ENXIO		{ 0x8001002F }; // No such device or IO
constexpr CellErr CELL_EXDEV		{ 0x80010030 }; // Cross-device link error
constexpr CellErr CELL_EBADMSG		{ 0x80010031 }; // Bad Message
constexpr CellErr CELL_EINPROGRESS	{ 0x80010032 }; // In progress
constexpr CellErr CELL_EMSGSIZE		{ 0x80010033 }; // Message size error
constexpr CellErr CELL_ENAMETOOLONG	{ 0x80010034 }; // Name too long
constexpr CellErr CELL_ENOLCK		{ 0x80010035 }; // No lock
constexpr CellErr CELL_ENOTEMPTY	{ 0x80010036 }; // Not empty
constexpr CellErr CELL_ENOTSUP		{ 0x80010037 }; // Not supported
constexpr CellErr CELL_EFSSPECIFIC	{ 0x80010038 }; // File-system specific error
constexpr CellErr CELL_EOVERFLOW	{ 0x80010039 }; // Overflow occured
constexpr CellErr CELL_ENOTMOUNTED	{ 0x8001003A }; // Filesystem not mounted
constexpr CellErr CELL_ENOTSDATA	{ 0x8001003B }; // Not SData
constexpr CellErr CELL_ESDKVER		{ 0x8001003C }; // Incorrect version in sys_load_param
constexpr CellErr CELL_ENOLICDISC	{ 0x8001003D }; // Pointer is null. Similar than 0x8001003E but with some PARAM.SFO parameter (TITLE_ID?) embedded.
constexpr CellErr CELL_ENOLICENT	{ 0x8001003E }; // Pointer is null