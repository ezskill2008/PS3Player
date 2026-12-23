#include <PS3Player/LV2/Memory/GuestMem.h>

using PageMap = GuestMem::PageMap;

inline bool
getPage(const PageMap& map, 
	uint64_t page) {
	return (map[page >> 6] >> (page & 63)) & 1;
}

inline void
setPage(PageMap& map, 
	uint64_t page, 
	bool used) {
	const uint64_t mask{ 1ull << (page & 63) };
	if (used) map[page >> 6] |= mask;
	else      map[page >> 6] &= ~mask;
}

// Offset of the first page in [first, first + count) whose bit != value.
// Returns count if the whole range matches.
inline uint64_t
findMismatch(const PageMap& map, 
	uint64_t first, 
	uint64_t count, 
	bool value) {
	for (uint64_t i{ 0 }; i < count; ++i) {
		if (getPage(map, first + i) != value) return i;
	}

	return count;
}

bool
GuestMem::Initialize() {
	mBase = (uint8_t*)VirtualAlloc(
		nullptr,
		kSize,
		MEM_RESERVE,
		PAGE_NOACCESS);

	memset(mPageBitMap.data(), 0x00, kWordCount * sizeof(uint64_t));
	memset(mPageCommitMap.data(), 0x00, kWordCount * sizeof(uint64_t));

	mPageBitMap[0] = 0x1;

	return mBase;
}

void
GuestMem::Release() {
	if (mBase) {
		VirtualFree(mBase, 0, MEM_RELEASE);
		mBase = nullptr;
	}
}

uint32_t
GuestMem::Allocate(
	uint32_t size, 
	uint32_t alignment) {
	const uint32_t addr{ ReservePages(size, alignment) };
	if (!addr) return 0;
	
	if (!CommitPages(addr, size)) {
		ReleasePages(addr, size);
		return 0;
	}

	return addr;
}

uint32_t
GuestMem::AllocateAt(
	uint32_t addr,
	uint32_t size) {
	if(!ReservePagesAt(addr, size)) return 0;

	if (!CommitPages(addr, size)) {
		ReleasePages(addr, size);
		return 0;
	}

	return addr;
}

void
GuestMem::Free(
	uint32_t addr, 
	uint32_t size) {
	if (!IsCommitted(addr, size)) return;

	DecommitPages(addr, size);
	ReleasePages(addr, size);
}

uint32_t
GuestMem::ReservePages(
	uint32_t size,
	uint32_t alignment) {
	if (!(size && alignment)) return 0;
	if (alignment < kPageSize || alignment % kPageSize != 0) return 0;

	const uint64_t numPages{ (uint64_t{ size } + kPageSize - 1) / kPageSize };
	const uint64_t alignPages{ alignment / kPageSize };
	if (numPages > kPageCount) return 0;

	std::lock_guard lock{ mMutex };

	// The base is address 0, so a start page is aligned iff start % alignPages == 0.
	for (uint64_t start{ 0 }; start + numPages <= kPageCount; ) {
		const uint64_t conflict{ findMismatch(mPageBitMap, start, numPages, false) };

		if (conflict == numPages) {
			for (uint64_t i{ 0 }; i < numPages; ++i) setPage(mPageBitMap, start + i, true);
			return static_cast<uint32_t>(start * kPageSize);
		}

		// Resume at the first aligned start past the page that blocked us.
		const uint64_t next{ start + conflict + 1 };
		start = (next + alignPages - 1) / alignPages * alignPages;
	}

	return 0;
}

bool
GuestMem::ReservePagesAt(
	uint32_t addr, 
	uint32_t size) {
	if (!(addr && size)) return false;

	const uint64_t first{ addr / kPageSize };
	const uint64_t count{ (uint64_t{ size } + kPageSize - 1) / kPageSize };
	if (count > kPageCount) return false;

	std::lock_guard lock{ mMutex };

	for (uint32_t i{ 0 }; i < count; ++i) {
		if (getPage(mPageBitMap, first + i)) return false;

		setPage(mPageBitMap, first + i, true);
	}

	return true;
}

bool
GuestMem::ReleasePages(
	uint32_t addr, 
	uint32_t size) {
	if (addr % kPageSize || !size) return false;

	const uint64_t first{ addr / kPageSize };
	const uint64_t count{ (uint64_t{ size } + kPageSize - 1) / kPageSize };
	if (first + count > kPageCount) return false;

	std::lock_guard lock{ mMutex };
	for (uint64_t i{ 0 }; i < count; ++i) setPage(mPageBitMap, static_cast<uint32_t>(first + i), false);

	return true;
}

bool
GuestMem::CommitPages(
	uint32_t addr, 
	uint32_t size) {
	if (addr % kPageSize || !size) return false;

	const uint64_t first{ addr / kPageSize };
	const uint64_t count{ (uint64_t{ size } + kPageSize - 1) / kPageSize };
	if (first + count > kPageCount) return false;

	std::lock_guard lock{ mMutex };

	for (uint64_t i{ 0 }; i < count; ++i) {
		if (!getPage(mPageBitMap, static_cast<uint32_t>(first + i))) return false;//This should never happen!
		if (getPage(mPageCommitMap, static_cast<uint32_t>(first + i))) return false;//This should never happen!
	}

	if (!VirtualAlloc(mBase + addr, 
		static_cast<uint32_t>(count) * kPageSize, 
		MEM_COMMIT, 
		PAGE_READWRITE)) {
		printf("Map: VirtualAlloc failed (error %lu)\n", GetLastError());
		return false;
	}

	for (uint64_t i{ 0 }; i < count; ++i) setPage(mPageCommitMap, static_cast<uint32_t>(first + i), true);

	return true;
}

bool
GuestMem::DecommitPages(
	uint32_t addr, 
	uint32_t size) {
	if (addr % kPageSize || !size) return false;

	const uint64_t first{ addr / kPageSize };
	const uint64_t count{ (uint64_t{ size } + kPageSize - 1) / kPageSize };
	if (first + count > kPageCount) return false;

	std::lock_guard lock{ mMutex };

	for (uint64_t i{ 0 }; i < count; ++i) {
		if (!getPage(mPageBitMap, static_cast<uint32_t>(first + i))) return false;//This should never happen!
		if (!getPage(mPageCommitMap, static_cast<uint32_t>(first + i))) return false;//This should never happen!
	}

	if (!VirtualFree(mBase + addr, static_cast<size_t>(count) * kPageSize, MEM_DECOMMIT)) {
		printf("Decommit: VirtualFree failed (error %lu)\n", GetLastError());
		return false;
	}

	for (uint64_t i{ 0 }; i < count; ++i) setPage(mPageCommitMap, static_cast<uint32_t>(first + i), false);

	return true;
}

bool
GuestMem::MapRange(
	uint32_t addr,
	uint32_t size) {
	if (!size) return true;

	const uint64_t first{ addr / kPageSize };
	const uint64_t last{ (uint64_t{ addr } + size - 1) / kPageSize };
	if (last >= kPageCount) return false;

	std::lock_guard lock{ mMutex };

	// A page must be free, or already committed (shared with an earlier segment).
	// Reserved-but-uncommitted means another owner holds it (page 0, sys_memory, ...).
	for (uint64_t page{ first }; page <= last; ++page) {
		if (getPage(mPageBitMap, page) && !getPage(mPageCommitMap, page)) return false;
	}

	// Commit each run of uncommitted pages with one VirtualAlloc call.
	for (uint64_t page{ first }; page <= last; ) {
		if (getPage(mPageCommitMap, page)) { ++page; continue; }

		uint64_t runEnd{ page };
		while (runEnd < last && !getPage(mPageCommitMap, runEnd + 1)) ++runEnd;
		const uint64_t runCount{ runEnd - page + 1 };

		if (!VirtualAlloc(mBase + page * kPageSize,
			static_cast<size_t>(runCount) * kPageSize,
			MEM_COMMIT,
			PAGE_READWRITE)) {
			printf("MapRange: VirtualAlloc failed (error %lu)\n", GetLastError());
			return false;
		}

		for (uint64_t i{ 0 }; i < runCount; ++i) {
			setPage(mPageBitMap, page + i, true);
			setPage(mPageCommitMap, page + i, true);
		}

		page = runEnd + 1;
	}

	return true;
}

bool
GuestMem::IsCommitted(
	uint32_t addr,
	uint32_t size) const {
	if (!size) return true;

	const uint64_t first{ addr / kPageSize };
	const uint64_t last{ (uint64_t{ addr } + size - 1) / kPageSize };
	if (last >= kPageCount) return false;

	const uint64_t count{ last - first + 1 };

	std::lock_guard lock{ mMutex };
	return findMismatch(mPageCommitMap, first, count, true) == count;
}

bool
GuestMem::IsCommitted(void* addr, uint32_t size) const {
	return IsCommitted(ToGuest(addr), size);
}

std::string
GuestMem::ReadString(uint32_t addr) const {
	std::string out{};

	while (out.size() < 256 && IsCommitted(addr, 1)) {
		const char c{ static_cast<char>(Read8(addr++)) };
		if (!c) break;
		out += c;
	}

	return out;
}
