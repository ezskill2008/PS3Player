#include <PS3Player/LV2/Memory/GuestMem.h>

#pragma comment(lib, "onecore.lib")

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

inline uint32_t
pageCount(uint32_t size) {
	return static_cast<uint32_t>((uint64_t{ size } + GuestMem::kPageSize - 1) / GuestMem::kPageSize);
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
	mBase = static_cast<uint8_t*>(VirtualAlloc2(nullptr, nullptr, kSize,
		MEM_RESERVE | MEM_RESERVE_PLACEHOLDER, PAGE_NOACCESS, nullptr, 0));
	if (!mBase) return false;

	// Split into 64K placeholders. The last one is left over automatically.
	for (uint32_t i{ 0 }; i < kPageCount - 1; ++i) {
		if (!VirtualFree(host(i), kPageSize, MEM_RELEASE | MEM_PRESERVE_PLACEHOLDER))
			return false;
	}

	setAll(0, kPageCount, PageState::Free);
	mPages[0] = PageState::Reserved;	// null page
	return true;
}

void
GuestMem::Release() {
	if (!mBase) return;

	for (uint32_t i{ 0 }; i < kPageCount; ++i) {
		if (mPages[i] == PageState::Shared) UnmapViewOfFile(host(i));
		else VirtualFree(host(i), 0, MEM_RELEASE);
	}
	mBase = nullptr;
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
GuestMem::ReservePages(uint32_t size, uint32_t alignment) {
	if (!size || !alignment || alignment % kPageSize) return 0;

	std::lock_guard lock{ mMutex };

	const uint32_t count{ pageCount(size) };
	const uint32_t first{ findFree(0, count, alignment / kPageSize) };
	if (!first) return 0;

	setAll(first, count, PageState::Reserved);
	return first * kPageSize;
}

bool
GuestMem::ReservePagesAt(uint32_t addr, uint32_t size) {
	if (!addr || addr % kPageSize || !size) return false;

	std::lock_guard lock{ mMutex };

	const uint32_t first{ addr / kPageSize };
	const uint32_t count{ pageCount(size) };
	if (!allAre(first, count, PageState::Free)) return false;

	setAll(first, count, PageState::Reserved);
	return true;
}

bool
GuestMem::ReleasePages(uint32_t addr, uint32_t size) {
	if (addr % kPageSize || !size) return false;

	std::lock_guard lock{ mMutex };

	const uint32_t first{ addr / kPageSize };
	const uint32_t count{ pageCount(size) };
	if (!allAre(first, count, PageState::Reserved)) return false;

	setAll(first, count, PageState::Free);
	return true;
}

bool
GuestMem::CommitPages(uint32_t addr, uint32_t size) {
	if (addr % kPageSize || !size) return false;

	std::lock_guard lock{ mMutex };

	const uint32_t first{ addr / kPageSize };
	const uint32_t count{ pageCount(size) };
	if (!allAre(first, count, PageState::Reserved)) return false;

	for (uint32_t i{ 0 }; i < count; ++i) {
		if (!commitPage(first + i)) {
			while (i--) {
				restorePlaceholder(first + i);
				mPages[first + i] = PageState::Reserved;
			}
			return false;
		}
		mPages[first + i] = PageState::Private;
	}
	return true;
}

bool
GuestMem::DecommitPages(uint32_t addr, uint32_t size) {
	if (addr % kPageSize || !size) return false;

	std::lock_guard lock{ mMutex };

	const uint32_t first{ addr / kPageSize };
	const uint32_t count{ pageCount(size) };
	if (!allAre(first, count, PageState::Private)) return false;

	for (uint32_t i{ 0 }; i < count; ++i) {
		mPages[first + i] = PageState::Reserved;
		restorePlaceholder(first + i);
	}
	return true;
}

bool
GuestMem::MapRange(uint32_t addr, uint32_t size) {
	if (!size) return true;

	const uint32_t first{ addr / kPageSize };
	const uint64_t last{ (uint64_t{ addr } + size - 1) / kPageSize };
	if (last >= kPageCount) return false;

	std::lock_guard lock{ mMutex };

	// Check everything first, so a failure changes nothing.
	for (uint32_t p{ first }; p <= last; ++p)
		if (mPages[p] != PageState::Free && mPages[p] != PageState::Private) return false;

	for (uint32_t p{ first }; p <= last; ++p) {
		if (mPages[p] == PageState::Private) continue;	// shared with an earlier segment
		if (!commitPage(p)) return false;
		mPages[p] = PageState::Private;
	}
	return true;
}

uint32_t
GuestMem::ReserveArea(uint32_t size, uint32_t alignment) {
	if (!size || !alignment || alignment % kPageSize) return 0;

	std::lock_guard lock{ mMutex };

	const uint32_t count{ pageCount(size) };
	const uint32_t alignPages{ alignment / kPageSize };
	const uint32_t from{ LcAlignUp<uint32_t>(0x30000000 / kPageSize, alignPages) };
	const uint32_t first{ findFree(from, count, alignPages) };
	if (!first) return 0;

	setAll(first, count, PageState::Area);
	return first * kPageSize;
}

bool
GuestMem::ReserveAreaAt(uint32_t addr, uint32_t size) {
	if (!addr || addr % kPageSize || !size)
		return false;

	std::lock_guard lock{ mMutex };

	const uint32_t first{ addr / kPageSize };
	const uint32_t count{ pageCount(size) };

	if (!allAre(first, count, PageState::Free))
		return false;

	setAll(first, count, PageState::Area);

	return true;
}

bool
GuestMem::FreeArea(uint32_t addr, uint32_t size) {
	std::lock_guard lock{ mMutex };

	const uint32_t first{ addr / kPageSize };
	const uint32_t count{ pageCount(size) };
	if (!allAre(first, count, PageState::Area)) return false;	// still mapped

	setAll(first, count, PageState::Free);
	return true;
}

bool
GuestMem::MapShared(uint32_t addr, HANDLE section, uint32_t size) {
	if (addr % kPageSize || !size) return false;

	std::lock_guard lock{ mMutex };

	const uint32_t first{ addr / kPageSize };
	const uint32_t count{ pageCount(size) };
	if (!allAre(first, count, PageState::Area)) return false;

	for (uint32_t i{ 0 }; i < count; ++i) {
		if (!MapViewOfFile3(section, nullptr, host(first + i),
			uint64_t{ i } * kPageSize, kPageSize,
			MEM_REPLACE_PLACEHOLDER, PAGE_READWRITE, nullptr, 0)) {
			// roll back
			while (i--) {
				UnmapViewOfFile2(GetCurrentProcess(), host(first + i), MEM_PRESERVE_PLACEHOLDER);
				mPages[first + i] = PageState::Area;
			}
			return false;
		}
		mPages[first + i] = PageState::Shared;
	}
	return true;
}

bool
GuestMem::UnmapShared(uint32_t addr, uint32_t size) {
	std::lock_guard lock{ mMutex };

	const uint32_t first{ addr / kPageSize };
	const uint32_t count{ pageCount(size) };
	if (!allAre(first, count, PageState::Shared)) return false;

	for (uint32_t i{ 0 }; i < count; ++i) {
		mPages[first + i] = PageState::Area;
		UnmapViewOfFile2(GetCurrentProcess(), host(first + i), MEM_PRESERVE_PLACEHOLDER);
	}
	return true;
}

bool
GuestMem::IsCommitted(uint32_t addr, uint32_t size) const {
	if (!size) return true;

	const uint64_t last{ (uint64_t{ addr } + size - 1) / kPageSize };
	if (last >= kPageCount) return false;

	for (uint64_t p{ addr / kPageSize }; p <= last; ++p) {
		const PageState s{ mPages[p] };
		if (s != PageState::Private && s != PageState::Shared) return false;
	}
	return true;
}

bool
GuestMem::IsCommitted(void* addr, uint32_t size) const {
	return IsCommitted(ToGuest(addr), size);
}

bool
GuestMem::IsSpuReservationAddress(
	uint32_t address, 
	uint64_t flags) const {
	return IsCommitted(address, 128) && (address & 0x7F) == 0;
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

bool
GuestMem::allAre(uint32_t first, uint32_t count, PageState s) const {
	if (uint64_t{ first } + count > kPageCount) return false;

	for (uint32_t i{ 0 }; i < count; ++i)
		if (mPages[first + i] != s) return false;
	return true;
}

void
GuestMem::setAll(uint32_t first, uint32_t count, PageState s) {
	for (uint32_t i{ 0 }; i < count; ++i) mPages[first + i] = s;
}

uint32_t
GuestMem::findFree(uint32_t from, uint32_t count, uint32_t alignPages) const {
	for (uint32_t start{ from }; uint64_t{ start } + count <= kPageCount; start += alignPages)
		if (allAre(start, count, PageState::Free)) return start;
	return 0;
}

bool
GuestMem::commitPage(uint32_t page) {
	return VirtualAlloc2(nullptr, host(page), kPageSize,
		MEM_RESERVE | MEM_COMMIT | MEM_REPLACE_PLACEHOLDER,
		PAGE_READWRITE, nullptr, 0) != nullptr;
}

void
GuestMem::restorePlaceholder(uint32_t page) {
	VirtualFree(host(page), kPageSize, MEM_RELEASE | MEM_PRESERVE_PLACEHOLDER);
}
