#pragma once
#include <PS3Player/LV2/Module/ElfLoader.h>
#include <PS3Player/LV2/Module/StubAllocator.h>

#include <span>
#include <unordered_map>

typedef struct PPUThread PPUThread;
typedef void(*PPUWrapFunc)(PPUThread&);

using ModuleId = uint32_t;
using LibraryId = uint32_t;
using Nid = uint32_t;

constexpr ModuleId kInvalidModule{ 0 };
constexpr LibraryId kInvalidLibrary{ 0 };

enum class PrxStatus : uint32_t {
	Success,
	InvalidArgument,
	InvalidModule,
	InvalidLibrary,
	InvalidFunction,
	ModuleAlreadyLoaded,
	ModuleNotLoaded,
	ModuleNotStarted,
	LibraryAlreadyRegistered,
	LibraryNotRegistered,
	LibraryNotFound,
	FunctionNotFound,
	UnresolvedImport,
	InvalidELF,
	InvalidPRX,
	InvalidModuleInfo,
	MemoryAllocationFailed,
	RelocationFailed,
	DependencyExists,
	ModuleInUse,
	AlreadyStarted,
	AlreadyStopped,
	InternalError
};

enum class ModuleType : uint8_t {
	Executable,
	PRX,
	HLE
};

enum class ModuleState : uint8_t {
	Unloaded,
	Loaded,
	Linked,
	Started,
	Stopped
};

enum class LibraryType : uint8_t {
	Guest,
	HLE
};

struct TableRange {
	addr_t begin{};
	addr_t end{};

	uint32_t Size() const {
		return end.guestAddr - begin.guestAddr;
	}

	bool Empty() const {
		return begin.guestAddr == end.guestAddr;
	}
};

struct ModuleInfo {
	ModuleId				id{ kInvalidModule };
	std::string				name;
	ModuleType				type{ ModuleType::PRX };
	ModuleState				state{ ModuleState::Unloaded };
	addr_t					base{};
	addr_t					entry{};
	addr_t					start{};
	addr_t					stop{};
	addr_t					toc{};
	uint32_t				attributes{};
	uint16_t				version{};
	TableRange				exportTable{};
	TableRange				importTable{};
	std::vector<LibraryId>	exports;
	std::vector<LibraryId>	imports;
	LoadedELF				elf{};
};

struct LibraryInfo {
	LibraryId	id{ kInvalidLibrary };
	std::string name;
	LibraryType type{ LibraryType::Guest };
	ModuleId	owner{ kInvalidModule };
	uint32_t	attributes{};
	uint16_t	version{};
	uint32_t	functionCount{};
	uint32_t	variableCount{};
	bool		registered{ false };
};

enum class FunctionType : uint8_t {
	Guest,
	HLE
};

struct ExportFunction {
	Nid				id{};
	FunctionType	type{ FunctionType::Guest };
	union {
		addr_t		address;
		PPUWrapFunc	hle;
	};
};

struct ImportFunction {
	Nid				id{};
	addr_t			stub{};
	addr_t			entry{};
	bool			resolved{ false };
	LibraryId		library{ kInvalidLibrary };
	uint32_t		opd{ 0 };	// HLE / missing stub, 0 if none was made
	FunctionType	type{ FunctionType::Guest };
	union {
		addr_t		address;
		PPUWrapFunc	hle;
	};
};

struct LibraryExport {
	LibraryId		id{ kInvalidLibrary };
	std::string		name;
	ModuleId		owner{ kInvalidModule };
	uint32_t		attributes{};
	uint16_t		version{};

	std::vector<ExportFunction> functions;
};

struct LibraryImport {
	LibraryId		id{ kInvalidLibrary };
	std::string		name;
	ModuleId		owner{ kInvalidModule };
	uint32_t		attributes{};
	uint16_t		version{};

	std::vector<ImportFunction> functions;

	bool			resolved{ false };
};

struct HLEExport {
	Nid				id{};
	PPUWrapFunc		function{};
};

struct HLEStub {
	std::string		library;
	Nid				nid{};
	PPUWrapFunc		function{};
};

struct HLELibrary {
	std::string		name;
	uint32_t		attributes{};
	uint16_t		version{};
	std::vector<HLEExport> functions;
};

#pragma pack(push, 1)

struct PrxRelocation {
	uint64_t		offset;
	uint16_t		unknown;
	uint8_t			indexValue;
	uint8_t			indexAddress;
	uint32_t		type;
	uint64_t		pointer;
};

#pragma pack(pop)

static_assert(sizeof(PrxRelocation) == 0x18);

struct LoadOptions {
	bool			link{ true };
	bool			start{ false };
	bool			allowUnresolved{ true };
};

struct LoadResult {
	PrxStatus		status{ PrxStatus::Success };
	ModuleId		id{ kInvalidModule };

	LoadResult() = default;
	LoadResult(PrxStatus stat) : status(stat) {}
	LoadResult(PrxStatus stat, ModuleId mId) : id(mId) {}

	explicit operator bool() const {
		return status == PrxStatus::Success;
	}
};

struct LinkOptions {
	bool			allowUnresolved{ true };
	bool			force{ false };
};

struct LinkResult {
	PrxStatus		status{ PrxStatus::Success };
	uint32_t		resolved{ 0 };
	uint32_t		unresolved{ 0 };

	explicit operator bool() const {
		return status == PrxStatus::Success;
	}
};

class PRXManager {
public:
	constexpr static uint32_t kHleOpcode{ 1 };
	constexpr static uint32_t kHleOpcodeMask{ 0xFC000000 };
	constexpr static uint32_t kHleIndexMask{ 0x03FFFFFF };
	constexpr static uint32_t kStubBase{ 0x20000000 };
	constexpr static uint32_t kStubSize{ 0x10 };
	constexpr static uint32_t kMaxStubCount{ 0x10000 };

	explicit PRXManager(GuestMem& memory) : mMemory(memory) {
		if (!Init()) {
			printf("Failed to initialize PRXManager()!\n");
		}
	}

	~PRXManager();

	PRXManager(const PRXManager&) = delete;
	PRXManager& operator=(const PRXManager&) = delete;

	// -------------------------------------------------------------------------
	// Module
	// -------------------------------------------------------------------------

	// Maps the stub area. Call once, after GuestMem::Initialize().
	bool Init();

	// ET_EXEC (EBOOT.BIN): maps at its fixed address, reads its libent/libstub
	// tables and links whatever can already be resolved. Modules loaded later
	// patch the remaining imports.
	LoadResult LoadExecutable(std::span<uint8_t> image);

	// Call after all boot modules are loaded. Imports nothing provides get a
	// stub that reports library + NID when called.
	PrxStatus BindMissingImports();

	// Called for the HLE_CALL opcode. False if the function is not implemented.
	bool CallHle(
		uint32_t index,
		PPUThread& thread) const;

	LoadResult LoadModule(
		std::span<uint8_t> image,
		const LoadOptions& options = {});

	PrxStatus UnloadModule(ModuleId id);

	PrxStatus StartModule(
		PPUThread& thread,
		ModuleId id,
		uint64_t args = 0,
		addr_t argp = 0);

	PrxStatus StopModule(
		PPUThread& thread,
		ModuleId id,
		uint64_t args = 0,
		addr_t argp = 0);

	// Starts every PRX that isn't running yet, in load order.
	PrxStatus StartAll(PPUThread& thread);

	const ModuleInfo* GetModule(ModuleId id) const;

	ModuleInfo* GetModule(ModuleId id);

	std::optional<ModuleId> FindModule(
		const std::string& name) const;

	// -------------------------------------------------------------------------
	// Libraries - guest exports
	// -------------------------------------------------------------------------

	PrxStatus RegisterLibrary(
		ModuleId owner,
		LibraryExport library);

	PrxStatus UnregisterLibrary(LibraryId id);

	PrxStatus UnregisterLibrary(
		ModuleId owner,
		const std::string& name);

	// -------------------------------------------------------------------------
	// Libraries - guest imports
	// -------------------------------------------------------------------------

	PrxStatus ImportLibrary(
		ModuleId owner,
		LibraryImport library);

	PrxStatus UnimportLibrary(LibraryId id);

	PrxStatus UnimportLibrary(
		ModuleId owner,
		const std::string& name);

	// -------------------------------------------------------------------------
	// HLE libraries
	// -------------------------------------------------------------------------

	PrxStatus RegisterHLELibrary(
		const HLELibrary& library);

	PrxStatus UnregisterHLELibrary(
		const std::string& name);

	ModuleId LoadHleModule(const std::string& name);

	// -------------------------------------------------------------------------
	// Linking
	// -------------------------------------------------------------------------

	PrxStatus LinkModule(
		ModuleId id,
		const LinkOptions& options = {});

	PrxStatus LinkLibrary(
		LibraryId id,
		const LinkOptions& options = {});

	LinkResult LinkAll(
		const LinkOptions& options = {});

	PrxStatus UnlinkModule(ModuleId id);

	// -------------------------------------------------------------------------
	// Function lookup
	// -------------------------------------------------------------------------

	const ExportFunction* FindExport(
		LibraryId library,
		Nid function) const;

	const LibraryExport* FindExportLibrary(
		const std::string& name) const;

	const LibraryImport* FindImportLibrary(
		ModuleId owner,
		const std::string& name) const;

	// -------------------------------------------------------------------------
	// Information
	// -------------------------------------------------------------------------

	const LibraryInfo* GetLibrary(LibraryId id) const;

	size_t GetModuleCount() const;
	size_t GetLibraryCount() const;

	void Reset();

private:
	// -------------------------------------------------------------------------
	// Internal loading
	// -------------------------------------------------------------------------

	PrxStatus loadELF(
		ModuleInfo& module,
		std::span<uint8_t> image);

	PrxStatus parseModuleInfo(
		ModuleInfo& module);

	PrxStatus parseExports(
		ModuleInfo& module);

	PrxStatus parseImports(
		ModuleInfo& module);

	PrxStatus applyRelocations(
		ModuleInfo& module,
		std::span<uint8_t> image);
	// -------------------------------------------------------------------------
	// Internal linking
	// -------------------------------------------------------------------------

	PrxStatus resolveImport(
		LibraryImport& library,
		ImportFunction& function);

	bool bindStub(
		const std::string& library,
		ImportFunction& function,
		PPUWrapFunc hle);

	PrxStatus patchImportStub(
		const ImportFunction& import,
		const ExportFunction& export_function);

	// -------------------------------------------------------------------------
	// Internal registration
	// -------------------------------------------------------------------------

	LibraryId allocateLibraryID();

	ModuleId allocateModuleID();

	PrxStatus removeModuleLibraries(ModuleId owner);

	PrxStatus removeModuleImports(ModuleId owner);

private:
	GuestMem&														mMemory;
	ElfLoader														mElfLoader{ mMemory };
	std::unordered_map<ModuleId, std::unique_ptr<ModuleInfo>>		mModules;
	std::unordered_map<LibraryId, std::unique_ptr<LibraryExport>>	mExports;
	std::unordered_map<LibraryId, std::unique_ptr<LibraryImport>>	mImports;
	std::unordered_map<std::string, LibraryId>						mExportLookup;
	std::unordered_map<std::string, LibraryId>						mHleLookup;
	std::vector<HLEStub>											mHLEStubs{};
	StubAllocator													mStubAlloc{};
	ModuleId                                                        mNextModuleID{ 1 };
	LibraryId														mNextLibraryID{ 1 };
};