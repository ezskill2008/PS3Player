#pragma once
#include <PS3Player/Emu/Module/StubAllocator.h>
#include <PS3Player/Emu/PPU/PPU.h>

#include <deque>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

struct GuestMem;

typedef bool(*HleFunc)(PPUThread& ppu);

// Guest address ranges of a module's export (libent) and import (libstub) tables.
// EXEC: from SysPrxParam. PRX: from PrxModuleInfo.
struct LibTables {
	uint32_t	entStart{ 0 };
	uint32_t	entEnd{ 0 };
	uint32_t	stubStart{ 0 };
	uint32_t	stubEnd{ 0 };
};

struct Module {
	std::string		name{};
	uint32_t		base{ 0 };		// load address (0 for the EXEC)
	uint32_t		toc{ 0 };
	uint32_t		startOpd{ 0 };	// module_start, 0 if none
	uint32_t		stopOpd{ 0 };	// module_stop, 0 if none
};

class ModuleList {
public:
	constexpr static uint32_t kStubBase{ 0x20000000 };
	constexpr static uint32_t kStubSize{ 0x10 };
	constexpr static uint32_t kMaxStubCount{ 0x80000 };
	constexpr static uint32_t kHleOpcode{ 1 };
	constexpr static uint32_t kHleOpcodeMask{ 0xFC000000 };
	constexpr static uint32_t kHleIndexMask{ 0x03FFFFFF };

	explicit ModuleList(GuestMem& mem) noexcept : mMem{ mem } {}

	bool Init();

	ModuleList(const ModuleList&) = delete;
	ModuleList& operator=(const ModuleList&) = delete;

	// Register all HLE functions before the first Add(). HLE overrides LLE:
	// resolvePending() leaves such imports pending, even if a PRX exports
	// them, so that BindRemaining() points them at the HLE stub.
	void RegisterHle(
		std::string_view library,
		uint32_t nid,
		HleFunc func);

	// The module must already be mapped and relocated. Reads its tables,
	// publishes its exports and patches every import that can now be resolved.
	bool Add(
		Module module,
		const LibTables& tables);

	// Call once all boot modules are added. Every import still pending gets a
	// guest stub: HLE if registered, otherwise one that reports library + NID.
	// The stub area must already be mapped.
	bool BindRemaining();

	// Called by the PPUThread's sc handler. False if the function is not implemented.
	bool CallHle(
		uint32_t index,
		PPUThread& ppu) const;

	// Returns the OPD address, or 0 if nothing exports it.
	uint32_t FindExport(
		std::string_view library,
		uint32_t nid) const;

	const Module* Find(
		std::string_view name) const;

	const std::deque<Module>& Modules() const noexcept { return mModules; }

private:
	struct Import {
		std::string		library{};
		uint32_t		nid{ 0 };
		uint32_t		slot{ 0 };	// guest address that receives the OPD address
	};

	struct HleStub {
		std::string		library{};
		uint32_t		nid{ 0 };
		HleFunc			func{ nullptr };
	};

	// library name -> (NID -> value)
	template<typename T>
	using NidTable = std::unordered_map<std::string, std::unordered_map<uint32_t, T>>;

	bool readExports(
		Module& module,
		uint32_t start,
		uint32_t end);

	bool readImports(
		uint32_t start,
		uint32_t end);

	void resolvePending();

	std::string readString(
		uint32_t addr) const;

	GuestMem&				mMem;
	std::deque<Module>		mModules{};		// deque: pointers stay valid on Add()
	NidTable<uint32_t>		mExports{};		// value = OPD address
	NidTable<HleFunc>		mHle{};
	std::vector<Import>		mPending{};		// imports not yet patched
	std::vector<HleStub>	mStubs{};		// indexed by the number passed to CallHle()
	StubAllocator			mStubAlloc{};
};
