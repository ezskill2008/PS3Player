#pragma once
#include <libPs3Core/Include/LibCore.h>

#include <vector>
#include <array>
#include <mutex>

enum class PageState : uint8_t {
	Free,		// unused
	Reserved,	// owned, no memory behind it
	Private,	// normal memory
	Area,		// mmapper address range, nothing mapped
	Shared		// section view mapped here
};

struct GuestMemoryRange {
	addr_t		address{};
	uint64_t	size{};
	uint64_t	alignment{};
	uint64_t	flags{};
};

class GuestMem {
public:
	constexpr static uint64_t	kSize{ 1ull << 32 };
	constexpr static uint32_t	kMemoryAlign64K{ 0x10000 };
	constexpr static uint32_t	kMemoryAlign1M{ 0x100000 };
	constexpr static uint32_t	kPageSize{ kMemoryAlign64K };
	constexpr static uint32_t	kPageCount{ static_cast<uint32_t>(kSize / kPageSize) };	// 65536
	constexpr static uint32_t	kWordBits{ 64 };
	constexpr static uint32_t	kWordCount{ kPageCount / kWordBits };					// 1024

	using PageMap = std::array<uint64_t, kWordCount>;

	~GuestMem() {
		Release();
	}

	bool Initialize();

	void Release();

	uint32_t Allocate(
		uint32_t size,
		uint32_t alignment);

	uint32_t AllocateAt(
		uint32_t addr,
		uint32_t size);

	void Free(
		uint32_t addr,
		uint32_t size);

	uint32_t ReservePages(
		uint32_t size,
		uint32_t alignment);

	bool ReservePagesAt(
		uint32_t addr,
		uint32_t size);

	bool ReleasePages(
		uint32_t addr,
		uint32_t size);

	bool CommitPages(
		uint32_t addr,
		uint32_t size);

	bool DecommitPages(
		uint32_t addr,
		uint32_t size);

	bool MapRange(
		uint32_t addr, 
		uint32_t size);

	uint32_t ReserveArea(
		uint32_t size, 
		uint32_t alignment);

	bool ReserveAreaAt(
		uint32_t addr, 
		uint32_t size);

	bool FreeArea(
		uint32_t addr, 
		uint32_t size);
	
	bool MapShared(
		uint32_t addr, 
		HANDLE section, 
		uint32_t size);
	
	bool UnmapShared(
		uint32_t addr, 
		uint32_t size);

	bool IsCommitted(
		uint32_t addr,
		uint32_t size) const;

	bool IsCommitted(
		void* addr,
		uint32_t size) const;

	inline uint8_t* Base() const { return mBase; }

	uint8_t  Read8(uint32_t addr) const { return Load<uint8_t>(addr); }
	uint16_t Read16(uint32_t addr) const { return Load<uint16_t>(addr); }
	uint32_t Read32(uint32_t addr) const { return Load<uint32_t>(addr); }
	uint64_t Read64(uint32_t addr) const { return Load<uint64_t>(addr); }

	std::string ReadString(uint32_t addr) const;

	void Write8(uint32_t addr, uint8_t v) { Store<uint8_t>(addr, v); }
	void Write16(uint32_t addr, uint16_t v) { Store<uint16_t>(addr, v); }
	void Write32(uint32_t addr, uint32_t v) { Store<uint32_t>(addr, v); }
	void Write64(uint32_t addr, uint64_t v) { Store<uint64_t>(addr, v); }

	template<typename T>
	T Load(uint32_t addr) const {
#if _DEBUG
		if (!IsCommitted(addr, sizeof(T))) {
			printf("Invalid guest read! 0x%08X (%zu bytes)\n", addr, sizeof(T));
			return 0;
		}
#endif
		T value{ 0 };
		std::memcpy(&value, mBase + addr, sizeof(T));
		return swap(value);
	}

	template<typename T>
	void Store(uint32_t addr, T v) {
#if _DEBUG
		if (!IsCommitted(addr, sizeof(T))) {
			printf("Invalid guest write! 0x%08X (%zu bytes)\n", addr, sizeof(T));
			return;
		}
#endif
		v = swap(v);
		std::memcpy(mBase + addr, &v, sizeof(T));
	}


	inline uint32_t ToGuest(const void* ptr) const {
		if (!ptr) return 0;
		return static_cast<uint32_t>(
			static_cast<const uint8_t*>(ptr) - mBase);
	}

private:
	template<typename T>
	static T swap(T v) {
		if constexpr (sizeof(T) == 1) return v;
		else if constexpr (sizeof(T) == 2) return static_cast<T>(LcBSwap16(static_cast<uint16_t>(v)));
		else if constexpr (sizeof(T) == 4) return static_cast<T>(LcBSwap32(static_cast<uint32_t>(v)));
		else                               return static_cast<T>(LcBSwap64(static_cast<uint64_t>(v)));
	}

	uint8_t* host(uint32_t page) const { return mBase + uint64_t{ page } * kPageSize; }
	
	bool allAre(
		uint32_t first, 
		uint32_t count, 
		PageState s) const;
	
	void setAll(
		uint32_t first, 
		uint32_t count, 
		PageState s);
	
	uint32_t findFree(
		uint32_t from, 
		uint32_t count, 
		uint32_t alignPages) const;
	
	bool commitPage(
		uint32_t page);
	
	void restorePlaceholder(
		uint32_t page);

	uint8_t*										mBase{ nullptr };
	std::array<std::atomic<PageState>, kPageCount>	mPages{};
	mutable std::mutex								mMutex{};	// mutable so IsCommitted() can be const
};
