#include <PS3Player/LV2/Module/PrxManager.h>
#include <PS3Player/Emu/Module/Elf.h>
#include <PS3Player/Emu/Module/Nid.h>
#include <PS3Player/Emu/PPU/PPU.h>
#include <PS3Player/Emu/Process.h>

#include <libPs3Core/Include/IO/StreamReader.h>

#include <algorithm>
#include <cstring>
#include <limits>
#include <unordered_set>

namespace {
constexpr uint32_t kExportEntrySize{ 0x1C };
constexpr uint32_t kImportEntrySize{ 0x2C };


constexpr uint32_t kNidModuleStart{ 0xBC9A0086 };
constexpr uint32_t kNidModuleStop{ 0xAB779874 };

constexpr uint32_t
encodeHleCall(uint32_t index) {
	return (PRXManager::kHleOpcode << 26) | (index & PRXManager::kHleIndexMask);
}

bool
validRange(
	const GuestMem& mem,
	uint32_t address,
	uint32_t size) {
	if (!size)
		return true;

	if (static_cast<uint64_t>(address) + size > (1ull << 32))
		return false;

	return mem.IsCommitted(address, size);
}

bool
readExportEntry(
	const GuestMem& mem,
	uint32_t address,
	PrxExportEntry& entry) {
	if (!validRange(mem, address, sizeof(entry)))
		return false;

	entry.size = mem.Read8(address + 0x00);
	entry.auxAttribute = mem.Read8(address + 0x01);
	entry.version = mem.Read16(address + 0x02);
	entry.attributes = mem.Read16(address + 0x04);
	entry.numFunctions = mem.Read16(address + 0x06);
	entry.numVariables = mem.Read16(address + 0x08);
	entry.numTlsVariables = mem.Read16(address + 0x0A);
	entry.hashInfo = mem.Read8(address + 0x0C);
	entry.hashInfoTls = mem.Read8(address + 0x0D);
	entry.reserved = mem.Read8(address + 0x0E);
	entry.numNidAltSets = mem.Read8(address + 0x0F);
	entry.name = mem.Read32(address + 0x10);
	entry.nidTable = mem.Read32(address + 0x14);
	entry.entryTable = mem.Read32(address + 0x18);

	return true;
}

bool
readImportEntry(
	const GuestMem& mem,
	uint32_t address,
	PrxImportEntry& entry) {
	if (!validRange(mem, address, sizeof(entry)))
		return false;

	entry.size = mem.Read8(address + 0x00);
	entry.version = mem.Read16(address + 0x02);
	entry.attributes = mem.Read16(address + 0x04);
	entry.numFunctions = mem.Read16(address + 0x06);
	entry.numVariables = mem.Read16(address + 0x08);
	entry.numTlsVariables = mem.Read16(address + 0x0A);

	for (uint32_t i = 0; i < 4; ++i)
		entry.reserved[i] = mem.Read8(address + 0x0C + i);

	entry.name = mem.Read32(address + 0x10);
	entry.functionNidTable = mem.Read32(address + 0x14);
	entry.functionEntryTable = mem.Read32(address + 0x18);
	entry.variableNidTable = mem.Read32(address + 0x1C);
	entry.variableEntryTable = mem.Read32(address + 0x20);
	entry.tlsNidTable = mem.Read32(address + 0x24);
	entry.tlsEntryTable = mem.Read32(address + 0x28);

	return true;
}

bool
validArray(
	const GuestMem& mem,
	uint32_t address,
	uint32_t count) {
	if (!count)
		return true;

	if (!address)
		return false;

	const uint64_t size{
		static_cast<uint64_t>(count) * sizeof(uint32_t)
	};

	return size <= UINT32_MAX &&
		validRange(mem, address, static_cast<uint32_t>(size));
}

uint32_t
translateModuleAddress(
	const ModuleInfo& module,
	uint32_t address) {
	const uint64_t originalBegin{ module.elf.imageMin };
	const uint64_t originalEnd{
		originalBegin + module.elf.imageSize
	};

	// Already relocated.
	if (address >= module.elf.base &&
		address - module.elf.base < module.elf.imageSize)
		return address;

	if (address < originalBegin || address >= originalEnd)
		return address;

	const uint64_t translated{
		static_cast<uint64_t>(module.elf.base) +
		(address - originalBegin)
	};

	if (translated > UINT32_MAX)
		return 0;

	return static_cast<uint32_t>(translated);
}
} // namespace

PRXManager::~PRXManager() {
	Reset();
}

bool
PRXManager::Init() {
	constexpr uint32_t size{ kMaxStubCount * kStubSize };

	return mMemory.MapRange(kStubBase, size) &&
		mStubAlloc.Initialize(mMemory, kStubBase, size);
}

LoadResult
PRXManager::LoadExecutable(
	std::span<uint8_t> image) {
	if (image.empty())
		return PrxStatus::InvalidArgument;

	StreamReader reader{ image.data(), image.size() };
	Elf64_Program program{};

	if (!ReadElfHeaders(reader, program) || program.ehdr.type != ET_EXEC)
		return PrxStatus::InvalidELF;

	SysPrxParam prxParams{};

	if (!ReadPrxParams(reader, program, prxParams))
		return PrxStatus::InvalidModuleInfo;

	auto module{ std::make_unique<ModuleInfo>() };

	module->id = allocateModuleID();
	module->name = "EBOOT.BIN";
	module->type = ModuleType::Executable;
	module->elf = mElfLoader.LoadExecutable(image);

	if (module->elf.segments.empty()) {
		mElfLoader.Unload(module->elf);
		return PrxStatus::InvalidELF;
	}

	// ElfLoader looks for the PS4 segment type, so read the PS3 one here.
	for (const Elf64_Phdr& phdr : program.phdrs) {
		SysProcessParam params{};

		if (ReadProcParams(reader, phdr, params))
			module->elf.processParams = params;
	}

	module->state = ModuleState::Loaded;
	module->base.guestAddr = module->elf.base;
	module->entry.guestAddr = module->elf.entry;
	module->exportTable.begin.guestAddr = prxParams.libEntStart;
	module->exportTable.end.guestAddr = prxParams.libEntEnd;
	module->importTable.begin.guestAddr = prxParams.libStubStart;
	module->importTable.end.guestAddr = prxParams.libStubEnd;

	const ModuleId id{ module->id };
	ModuleInfo& info{ *module };

	mModules.emplace(id, std::move(module));

	PrxStatus status{ parseExports(info) };

	if (status == PrxStatus::Success)
		status = parseImports(info);

	if (status == PrxStatus::Success)
		status = LinkAll().status;

	if (status != PrxStatus::Success) {
		UnloadModule(id);
		return status;
	}

	return { PrxStatus::Success, id };
}

PrxStatus
PRXManager::BindMissingImports() {
	for (auto& [id, library] : mImports) {
		for (ImportFunction& function : library->functions) {
			if (!function.resolved &&
				!bindStub(library->name, function, nullptr))
				return PrxStatus::MemoryAllocationFailed;
		}
	}

	return PrxStatus::Success;
}

bool
PRXManager::CallHle(
	uint32_t index,
	PPUThread& thread) const {
	if (index >= mHLEStubs.size())
		return false;

	const HLEStub& stub{ mHLEStubs[index] };
	//printf("%s()\n", GetNidName(stub.nid).c_str());

	if (!stub.function) {
		printf("Unimplemented import: %s 0x%08X %s\n", stub.library.c_str(), stub.nid, GetNidName(stub.nid).c_str());

		printf("Params:\n");
		printf("p0: %016llX  p1: %016llX  p2: %016llX  p3: %016llX\n", thread.reg.gpr[3], thread.reg.gpr[4], thread.reg.gpr[5], thread.reg.gpr[6]);
		printf("p4: %016llX  p5: %016llX  p6: %016llX  p7: %016llX\n", thread.reg.gpr[7], thread.reg.gpr[8], thread.reg.gpr[9], thread.reg.gpr[10]);
		printf("\n");

		return false;
	}

	stub.function(thread);

	return true;
}

LoadResult
PRXManager::LoadModule(
	std::span<uint8_t> image,
	const LoadOptions& options) {
	LoadResult result{};

	if (image.empty()) {
		result.status = PrxStatus::InvalidArgument;
		return result;
	}

	auto module{ std::make_unique<ModuleInfo>() };

	module->id = allocateModuleID();
	module->type = ModuleType::PRX;

	PrxStatus status{ loadELF(*module, image) };

	if (status != PrxStatus::Success) {
		result.status = status;
		return result;
	}

	status = applyRelocations(*module, image);

	if (status == PrxStatus::Success)
		status = parseModuleInfo(*module);

	if (status == PrxStatus::Success)
		status = parseExports(*module);

	if (status == PrxStatus::Success)
		status = parseImports(*module);

	if (status != PrxStatus::Success) {
		removeModuleImports(module->id);
		removeModuleLibraries(module->id);
		mElfLoader.Unload(module->elf);

		result.status = status;
		return result;
	}

	const ModuleId id{ module->id };

	mModules.emplace(id, std::move(module));

	if (options.link) {
		status = LinkModule(id, {
			.allowUnresolved = options.allowUnresolved,
			.force = false
			});

		if (status != PrxStatus::Success) {
			UnloadModule(id);
			result.status = status;
			return result;
		}
	}

	// Patch imports of earlier modules (EBOOT.BIN) that this one exports.
	if (options.link) {
		status = LinkAll().status;

		if (status != PrxStatus::Success) {
			result.status = status;
			return result;
		}
	}

	if (options.start) {
		// StartModule intentionally remains unimplemented.
	}

	result.status = PrxStatus::Success;
	result.id = id;

	return result;
}

PrxStatus
PRXManager::UnloadModule(
	ModuleId id) {
	auto it{ mModules.find(id) };

	if (it == mModules.end())
		return PrxStatus::InvalidModule;

	ModuleInfo& module{ *it->second };

	if (module.state == ModuleState::Started)
		return PrxStatus::ModuleInUse;

	// A provider cannot be unloaded while another module has resolved
	// imports against its exports.
	for (const auto& [importId, library] : mImports) {
		for (const ImportFunction& function : library->functions) {
			if (function.resolved &&
				function.type == FunctionType::Guest &&
				function.library != kInvalidLibrary) {
				const auto exportIt{ mExports.find(function.library) };

				if (exportIt != mExports.end() &&
					exportIt->second->owner == id) {
					return PrxStatus::ModuleInUse;
				}
			}
		}
	}

	UnlinkModule(id);

	const PrxStatus importsStatus{ removeModuleImports(id) };

	if (importsStatus != PrxStatus::Success)
		return importsStatus;

	const PrxStatus exportsStatus{ removeModuleLibraries(id) };

	if (exportsStatus != PrxStatus::Success)
		return exportsStatus;

	mElfLoader.Unload(module.elf);
	mModules.erase(it);

	return PrxStatus::Success;
}

PrxStatus
PRXManager::StartModule(
	PPUThread& thread,
	ModuleId id,
	uint64_t args,
	addr_t argp) {
	ModuleInfo* module{ GetModule(id) };

	if (!module || module->type != ModuleType::PRX)
		return PrxStatus::InvalidModule;

	if (module->state == ModuleState::Started)
		return PrxStatus::AlreadyStarted;

	if (module->state == ModuleState::Loaded)	// not linked yet
		return PrxStatus::UnresolvedImport;

	if (module->start.guestAddr) {
		printf("Starting module %s\n", module->name.c_str());

		uint64_t result{ 0 };

		if (!thread.process->CallGuest(thread, module->start.guestAddr,
			args, argp.guestAddr, result))
			return PrxStatus::InternalError;

		const int32_t code{ static_cast<int32_t>(result) };

		if (code == 1) {	// SYS_PRX_NO_RESIDENT: ran, but doesn't stay active
			module->state = ModuleState::Stopped;
			return PrxStatus::Success;
		}

		if (code != 0) {
			printf("module_start of %s returned 0x%08X\n",
				module->name.c_str(), static_cast<uint32_t>(code));
			return PrxStatus::InternalError;
		}
	}

	module->state = ModuleState::Started;
	return PrxStatus::Success;
}

PrxStatus
PRXManager::StopModule(
	PPUThread& thread,
	ModuleId id,
	uint64_t args,
	addr_t argp) {
	ModuleInfo* module{ GetModule(id) };

	if (!module || module->type != ModuleType::PRX)
		return PrxStatus::InvalidModule;

	if (module->state == ModuleState::Stopped)
		return PrxStatus::AlreadyStopped;

	if (module->state != ModuleState::Started)
		return PrxStatus::ModuleNotStarted;

	if (module->stop.guestAddr) {
		uint64_t result{ 0 };

		if (!thread.process->CallGuest(thread, module->stop.guestAddr,
			args, argp.guestAddr, result))
			return PrxStatus::InternalError;

		if (static_cast<int32_t>(result) != 0)	// module refused to stop
			return PrxStatus::InternalError;
	}

	module->state = ModuleState::Stopped;
	return PrxStatus::Success;
}

PrxStatus
PRXManager::StartAll(
	PPUThread& thread) {
	// IDs are handed out in order, so sorting them gives load order.
	std::vector<ModuleId> ids{};

	for (const auto& [id, module] : mModules) {
		if (module->type == ModuleType::PRX &&
			module->state == ModuleState::Linked)
			ids.push_back(id);
	}

	std::sort(ids.begin(), ids.end());

	for (const ModuleId id : ids) {
		const PrxStatus status{ StartModule(thread, id) };

		if (status != PrxStatus::Success)
			return status;
	}

	return PrxStatus::Success;
}

const ModuleInfo*
PRXManager::GetModule(ModuleId id) const {
	auto it{ mModules.find(id) };

	return it == mModules.end()
		? nullptr
		: it->second.get();
}

ModuleInfo*
PRXManager::GetModule(ModuleId id) {
	auto it{ mModules.find(id) };

	return it == mModules.end()
		? nullptr
		: it->second.get();
}

std::optional<ModuleId>
PRXManager::FindModule(
	const std::string& name) const {
	for (const auto& [id, module] : mModules) {
		if (module->name == name)
			return id;
	}

	return std::nullopt;
}

PrxStatus
PRXManager::RegisterLibrary(
	ModuleId owner,
	LibraryExport library) {
	auto moduleIt{ mModules.find(owner) };

	if (moduleIt == mModules.end())
		return PrxStatus::InvalidModule;

	if (library.name.empty())
		return PrxStatus::InvalidArgument;

	if (mExportLookup.contains(library.name))
		return PrxStatus::LibraryAlreadyRegistered;

	library.id = allocateLibraryID();
	library.owner = owner;

	for (const ExportFunction& function : library.functions) {
		if (function.type == FunctionType::Guest &&
			!function.address.guestAddr) {
			return PrxStatus::InvalidFunction;
		}
	}

	const LibraryId id{ library.id };

	mExportLookup.emplace(library.name, id);
	mExports.emplace(
		id,
		std::make_unique<LibraryExport>(std::move(library)));

	moduleIt->second->exports.push_back(id);

	return PrxStatus::Success;
}

PrxStatus
PRXManager::UnregisterLibrary(
	LibraryId id) {
	auto it{ mExports.find(id) };

	if (it == mExports.end())
		return PrxStatus::LibraryNotRegistered;

	for (const auto& [importId, library] : mImports) {
		if (library->resolved) {
			for (const ImportFunction& function : library->functions) {
				if (function.library == id && function.resolved)
					return PrxStatus::ModuleInUse;
			}
		}
	}

	for (auto* lookup : { &mExportLookup, &mHleLookup }) {
		const auto named{ lookup->find(it->second->name) };

		if (named != lookup->end() && named->second == id)
			lookup->erase(named);
	}

	if (auto owner = mModules.find(it->second->owner);
		owner != mModules.end()) {
		auto& exports{ owner->second->exports };

		exports.erase(
			std::remove(exports.begin(), exports.end(), id),
			exports.end());
	}

	mExports.erase(it);

	return PrxStatus::Success;
}

PrxStatus
PRXManager::UnregisterLibrary(
	ModuleId owner,
	const std::string& name) {
	const LibraryExport* library{ FindExportLibrary(name) };

	if (!library)
		return PrxStatus::LibraryNotRegistered;

	if (library->owner != owner)
		return PrxStatus::InvalidModule;

	return UnregisterLibrary(library->id);
}

PrxStatus
PRXManager::ImportLibrary(
	ModuleId owner,
	LibraryImport library) {
	auto moduleIt{ mModules.find(owner) };

	if (moduleIt == mModules.end())
		return PrxStatus::InvalidModule;

	if (library.name.empty())
		return PrxStatus::InvalidArgument;

	library.id = allocateLibraryID();
	library.owner = owner;
	library.resolved = false;

	for (ImportFunction& function : library.functions) {
		function.library = library.id;
	}

	const LibraryId id{ library.id };

	mImports.emplace(
		id,
		std::make_unique<LibraryImport>(std::move(library)));

	moduleIt->second->imports.push_back(id);

	return PrxStatus::Success;
}

PrxStatus
PRXManager::UnimportLibrary(
	LibraryId id) {
	auto it{ mImports.find(id) };

	if (it == mImports.end())
		return PrxStatus::LibraryNotRegistered;

	for (const ImportFunction& function : it->second->functions) {
		if (function.resolved)
			return PrxStatus::ModuleInUse;
	}

	if (auto owner = mModules.find(it->second->owner);
		owner != mModules.end()) {
		auto& imports{ owner->second->imports };

		imports.erase(
			std::remove(imports.begin(), imports.end(), id),
			imports.end());
	}

	mImports.erase(it);

	return PrxStatus::Success;
}

PrxStatus
PRXManager::RegisterHLELibrary(
	const HLELibrary& hle) {
	if (hle.name.empty())
		return PrxStatus::InvalidArgument;

	if (mHleLookup.contains(hle.name)) {
		return PrxStatus::LibraryAlreadyRegistered;
	}

	LibraryExport library{};

	library.id = allocateLibraryID();
	library.name = hle.name;
	library.owner = kInvalidModule;
	library.attributes = hle.attributes;
	library.version = hle.version;

	library.functions.reserve(hle.functions.size());

	for (const HLEExport& hleFunction : hle.functions) {
		if (!hleFunction.function)
			return PrxStatus::InvalidFunction;

		ExportFunction function{};
		function.id = hleFunction.id;
		function.type = FunctionType::HLE;
		function.hle = hleFunction.function;

		library.functions.push_back(function);
	}

	const LibraryId id{ library.id };

	mHleLookup.emplace(library.name, id);
	mExports.emplace(
		id,
		std::make_unique<LibraryExport>(std::move(library)));

	return PrxStatus::Success;
}

PrxStatus
PRXManager::UnregisterHLELibrary(
	const std::string& name) {
	auto it{ mHleLookup.find(name) };

	if (it == mHleLookup.end())
		return PrxStatus::LibraryNotRegistered;

	return UnregisterLibrary(it->second);
}

ModuleId
PRXManager::LoadHleModule(
	const std::string& name) {
	if (const auto existing{ FindModule(name) }) return *existing;

	auto module{ std::make_unique<ModuleInfo>() };
	module->id = allocateModuleID();
	module->name = name;
	module->type = ModuleType::HLE;
	module->state = ModuleState::Linked;

	const ModuleId id{ module->id };
	mModules.emplace(id, std::move(module));

	return id;
}

PrxStatus
PRXManager::LinkModule(
	ModuleId id,
	const LinkOptions& options) {
	auto moduleIt{ mModules.find(id) };

	if (moduleIt == mModules.end())
		return PrxStatus::InvalidModule;

	ModuleInfo& module{ *moduleIt->second };

	for (const LibraryId libraryId : module.imports) {
		auto it{ mImports.find(libraryId) };

		if (it == mImports.end())
			return PrxStatus::InvalidLibrary;

		LibraryImport& library{ *it->second };

		for (ImportFunction& function : library.functions) {
			if (function.resolved && !options.force)
				continue;

			const PrxStatus status{
				resolveImport(library, function)
			};

			if (status != PrxStatus::Success) {
				if (!options.allowUnresolved)
					return status;

				continue;
			}
		}

		library.resolved = std::all_of(
			library.functions.begin(),
			library.functions.end(),
			[](const ImportFunction& function) {
				return function.resolved;
			});
	}

	module.state = ModuleState::Linked;

	return PrxStatus::Success;
}

PrxStatus
PRXManager::LinkLibrary(
	LibraryId id,
	const LinkOptions& options) {
	auto it{ mImports.find(id) };

	if (it == mImports.end())
		return PrxStatus::InvalidLibrary;

	LibraryImport& library{ *it->second };

	for (ImportFunction& function : library.functions) {
		if (function.resolved && !options.force)
			continue;

		const PrxStatus status{
			resolveImport(library, function)
		};

		if (status != PrxStatus::Success &&
			!options.allowUnresolved) {
			return status;
		}
	}

	library.resolved = std::all_of(
		library.functions.begin(),
		library.functions.end(),
		[](const ImportFunction& function) {
			return function.resolved;
		});

	return PrxStatus::Success;
}

LinkResult
PRXManager::LinkAll(
	const LinkOptions& options) {
	LinkResult result{};

	for (auto& [id, library] : mImports) {
		const PrxStatus status{ LinkLibrary(id, options) };

		if (status != PrxStatus::Success) {
			result.status = status;
			return result;
		}

		for (const ImportFunction& function : library->functions) {
			if (function.resolved)
				++result.resolved;
			else
				++result.unresolved;
		}
	}

	if (result.unresolved && !options.allowUnresolved)
		result.status = PrxStatus::UnresolvedImport;

	return result;
}

PrxStatus
PRXManager::UnlinkModule(
	ModuleId id) {
	auto moduleIt{ mModules.find(id) };

	if (moduleIt == mModules.end())
		return PrxStatus::InvalidModule;

	ModuleInfo& module{ *moduleIt->second };

	for (const LibraryId libraryId : module.imports) {
		auto it{ mImports.find(libraryId) };

		if (it == mImports.end())
			continue;

		LibraryImport& library{ *it->second };

		for (ImportFunction& function : library.functions) {
			if ((function.resolved || function.opd) &&
				function.entry.guestAddr &&
				mMemory.IsCommitted(function.entry.guestAddr, 4)) {

				mMemory.Write32(
					function.entry.guestAddr,
					function.stub.guestAddr);
			}

			function.resolved = false;
			function.library = libraryId;
		}

		library.resolved = false;
	}

	module.state = ModuleState::Loaded;

	return PrxStatus::Success;
}

const ExportFunction*
PRXManager::FindExport(
	LibraryId library,
	Nid nid) const {
	auto it{ mExports.find(library) };

	if (it == mExports.end())
		return nullptr;

	const auto& functions{ it->second->functions };

	auto functionIt{
		std::find_if(
			functions.begin(),
			functions.end(),
			[nid](const ExportFunction& function) {
				return function.id == nid;
			})
	};

	return functionIt == functions.end()
		? nullptr
		: &*functionIt;
}

const LibraryExport*
PRXManager::FindExportLibrary(
	const std::string& name) const {
	auto hleIt{ mHleLookup.find(name) };

	if (hleIt != mHleLookup.end()) {
		auto it{ mExports.find(hleIt->second) };

		if (it != mExports.end())
			return it->second.get();
	}

	auto it{ mExportLookup.find(name) };

	if (it == mExportLookup.end())
		return nullptr;

	auto exportIt{ mExports.find(it->second) };

	return exportIt == mExports.end()
		? nullptr
		: exportIt->second.get();
}

const LibraryImport*
PRXManager::FindImportLibrary(
	ModuleId owner,
	const std::string& name) const {
	for (const auto& [id, library] : mImports) {
		if (library->owner == owner && library->name == name)
			return library.get();
	}

	return nullptr;
}

const LibraryInfo*
PRXManager::GetLibrary(
	LibraryId id) const {
	// Your current header does not store LibraryInfo objects.
	// This cannot return a stable LibraryInfo pointer without storage.
	static thread_local LibraryInfo info{};

	auto exportIt{ mExports.find(id) };

	if (exportIt != mExports.end()) {
		const LibraryExport& library{ *exportIt->second };

		info.id = library.id;
		info.name = library.name;
		info.owner = library.owner;
		info.attributes = library.attributes;
		info.version = library.version;
		info.functionCount = static_cast<uint32_t>(
			library.functions.size());
		info.variableCount = 0;
		info.registered = true;

		info.type = library.owner == kInvalidModule
			? LibraryType::HLE
			: LibraryType::Guest;

		return &info;
	}

	auto importIt{ mImports.find(id) };

	if (importIt == mImports.end())
		return nullptr;

	const LibraryImport& library{ *importIt->second };

	info.id = library.id;
	info.name = library.name;
	info.owner = library.owner;
	info.attributes = library.attributes;
	info.version = library.version;
	info.functionCount = static_cast<uint32_t>(
		library.functions.size());
	info.variableCount = 0;
	info.registered = true;
	info.type = LibraryType::Guest;

	return &info;
}

size_t
PRXManager::GetModuleCount() const {
	return mModules.size();
}

size_t
PRXManager::GetLibraryCount() const {
	return mExports.size() + mImports.size();
}

void
PRXManager::Reset() {
	// Unlink first, while all guest allocations are still valid.
	for (auto& [id, module] : mModules)
		UnlinkModule(id);

	mImports.clear();
	mExports.clear();

	mExportLookup.clear();
	mHleLookup.clear();

	for (auto& [id, module] : mModules)
		mElfLoader.Unload(module->elf);

	mModules.clear();
	mHLEStubs.clear();

	// Reuse the stub area. Does nothing useful before Init().
	mStubAlloc.Initialize(mMemory, kStubBase, kMaxStubCount * kStubSize);

	mNextModuleID = 1;
	mNextLibraryID = 1;
}

PrxStatus
PRXManager::loadELF(
	ModuleInfo& module,
	std::span<uint8_t> image) {
	if (image.empty())
		return PrxStatus::InvalidArgument;

	module.elf = mElfLoader.LoadModule(image);

	if (module.elf.segments.empty() ||
		!module.elf.allocationSize ||
		!module.elf.imageSize) {
		mElfLoader.Unload(module.elf);
		return PrxStatus::InvalidELF;
	}

	module.base.guestAddr = module.elf.base;
	module.entry.guestAddr = module.elf.entry;

	module.type = ModuleType::PRX;
	module.state = ModuleState::Loaded;

	return PrxStatus::Success;
}

PrxStatus
PRXManager::parseModuleInfo(
	ModuleInfo& module) {
	if (module.elf.segments.empty())
		return PrxStatus::InvalidModuleInfo;

	const LoadedSegment& first{ module.elf.segments.front() };

	// paddr identifies the module-info location in the ELF file.
	if (first.paddr < first.offset)
		return PrxStatus::InvalidModuleInfo;

	const uint64_t delta{ first.paddr - first.offset };

	const uint64_t infoAddress{
		static_cast<uint64_t>(first.address) + delta
	};

	if (infoAddress > UINT32_MAX)
		return PrxStatus::InvalidModuleInfo;

	PrxModuleInfo info{};

	if (!ReadPrxModuleInfo(
		static_cast<uint32_t>(infoAddress),
		mMemory,
		info)) {
		return PrxStatus::InvalidModuleInfo;
	}

	module.attributes = info.attributes;

	module.version = static_cast<uint16_t>(
		(static_cast<uint16_t>(info.version[0]) << 8) |
		static_cast<uint16_t>(info.version[1]));

	module.name.assign(info.name, strnlen(info.name, sizeof(info.name)));
	module.toc.guestAddr = translateModuleAddress(module, info.toc);

	if (module.name.empty())
		return PrxStatus::InvalidModuleInfo;

	const uint32_t exportsBegin{
		translateModuleAddress(module, info.exportsStart)
	};

	const uint32_t exportsEnd{
		translateModuleAddress(module, info.exportsEnd)
	};

	const uint32_t importsBegin{
		translateModuleAddress(module, info.importsStart)
	};

	const uint32_t importsEnd{
		translateModuleAddress(module, info.importsEnd)
	};

	if (!exportsBegin && info.exportsStart)
		return PrxStatus::InvalidModuleInfo;

	if (!importsBegin && info.importsStart)
		return PrxStatus::InvalidModuleInfo;

	if (exportsEnd < exportsBegin || importsEnd < importsBegin)
		return PrxStatus::InvalidModuleInfo;

	module.exportTable.begin.guestAddr = exportsBegin;
	module.exportTable.end.guestAddr = exportsEnd;

	module.importTable.begin.guestAddr = importsBegin;
	module.importTable.end.guestAddr = importsEnd;

	if (!validRange(mMemory, exportsBegin, exportsEnd - exportsBegin) ||
		!validRange(mMemory, importsBegin, importsEnd - importsBegin)) {
		return PrxStatus::InvalidModuleInfo;
	}

	return PrxStatus::Success;
}

PrxStatus
PRXManager::parseExports(
	ModuleInfo& module) {
	const uint32_t begin{ module.exportTable.begin.guestAddr };
	const uint32_t end{ module.exportTable.end.guestAddr };

	if (end < begin)
		return PrxStatus::InvalidModuleInfo;

	uint32_t cursor{ begin };

	while (cursor < end) {
		PrxExportEntry entry{};

		if (!readExportEntry(mMemory, cursor, entry))
			return PrxStatus::InvalidModuleInfo;

		const uint32_t entrySize{
			entry.size ? entry.size : kExportEntrySize
		};

		if (entrySize < kExportEntrySize ||
			entrySize > end - cursor) {
			return PrxStatus::InvalidModuleInfo;
		}

		cursor += entrySize;

		// Non-library entries include special module-management exports.
		if (!entry.name) {
			const uint32_t nids{ translateModuleAddress(module, entry.nidTable) };
			const uint32_t values{ translateModuleAddress(module, entry.entryTable) };
			const uint32_t total{
				static_cast<uint32_t>(entry.numFunctions) + entry.numVariables };

			if (!validArray(mMemory, nids, total) ||
				!validArray(mMemory, values, total))
				return PrxStatus::InvalidModuleInfo;

			for (uint32_t i{ 0 }; i < entry.numFunctions; ++i) {
				const uint32_t nid{ mMemory.Read32(nids + i * 4) };
				const uint32_t opd{
					translateModuleAddress(module, mMemory.Read32(values + i * 4)) };

				if (nid == kNidModuleStart) module.start.guestAddr = opd;
				else if (nid == kNidModuleStop) module.stop.guestAddr = opd;
			}

			continue;
		}

		const uint32_t nameAddress{
			translateModuleAddress(module, entry.name)
		};

		const uint32_t nidAddress{
			translateModuleAddress(module, entry.nidTable)
		};

		const uint32_t functionAddress{
			translateModuleAddress(module, entry.entryTable)
		};

		std::string name{ mMemory.ReadString(nameAddress) };

		if (name.empty())
			return PrxStatus::InvalidModuleInfo;

		const uint32_t count{
			static_cast<uint32_t>(entry.numFunctions) +
			entry.numVariables
		};

		if (!validArray(mMemory, nidAddress, count) ||
			!validArray(mMemory, functionAddress, count)) {
			return PrxStatus::InvalidModuleInfo;
		}

		LibraryExport library{};

		library.id = allocateLibraryID();
		library.name = std::move(name);
		library.owner = module.id;
		library.attributes = entry.attributes;
		library.version = entry.version;

		library.functions.reserve(entry.numFunctions);

		for (uint32_t i = 0; i < entry.numFunctions; ++i) {
			const uint32_t nid{
				mMemory.Read32(nidAddress + i * 4)
			};

			const uint32_t address{
				translateModuleAddress(
					module,
					mMemory.Read32(functionAddress + i * 4))
			};

			if (!address)
				return PrxStatus::InvalidModuleInfo;

			ExportFunction function{};
			function.id = nid;
			function.type = FunctionType::Guest;
			function.address.guestAddr = address;

			library.functions.push_back(function);
		}

		const LibraryId id{ library.id };

		if (mExportLookup.contains(library.name))
			return PrxStatus::LibraryAlreadyRegistered;

		mExportLookup.emplace(library.name, id);
		mExports.emplace(
			id,
			std::make_unique<LibraryExport>(std::move(library)));

		module.exports.push_back(id);
	}

	return PrxStatus::Success;
}

PrxStatus
PRXManager::parseImports(
	ModuleInfo& module) {
	const uint32_t begin{ module.importTable.begin.guestAddr };
	const uint32_t end{ module.importTable.end.guestAddr };

	if (end < begin)
		return PrxStatus::InvalidModuleInfo;

	uint32_t cursor{ begin };

	while (cursor < end) {
		PrxImportEntry entry{};

		if (!readImportEntry(mMemory, cursor, entry))
			return PrxStatus::InvalidModuleInfo;

		const uint32_t entrySize{
			entry.size ? entry.size : kImportEntrySize
		};

		if (entrySize < kImportEntrySize ||
			entrySize > end - cursor) {
			return PrxStatus::InvalidModuleInfo;
		}

		cursor += entrySize;

		const uint32_t nameAddress{
			translateModuleAddress(module, entry.name)
		};

		const uint32_t nidAddress{
			translateModuleAddress(module, entry.functionNidTable)
		};

		const uint32_t entryAddress{
			translateModuleAddress(module, entry.functionEntryTable)
		};

		std::string name{ mMemory.ReadString(nameAddress) };
		
		if (name.empty())
			return PrxStatus::InvalidModuleInfo;

		if (!validArray(mMemory, nidAddress, entry.numFunctions) ||
			!validArray(mMemory, entryAddress, entry.numFunctions)) {
			return PrxStatus::InvalidModuleInfo;
		}

		LibraryImport library{};

		library.id = allocateLibraryID();
		library.name = std::move(name);
		library.owner = module.id;
		library.attributes = entry.attributes;
		library.version = entry.version;
		library.resolved = false;

		library.functions.reserve(entry.numFunctions);

		for (uint32_t i = 0; i < entry.numFunctions; ++i) {
			const uint32_t nid{
				mMemory.Read32(nidAddress + i * 4)
			};

			const uint32_t stubAddress{
				translateModuleAddress(
					module,
					mMemory.Read32(entryAddress + i * 4))
			};


			ImportFunction function{};

			function.id = nid;
			function.stub.guestAddr = stubAddress;
			function.entry.guestAddr = entryAddress + i * 4;
			function.resolved = false;
			function.library = library.id;

			library.functions.push_back(function);
		}

		const LibraryId id{ library.id };

		mImports.emplace(
			id,
			std::make_unique<LibraryImport>(std::move(library)));

		module.imports.push_back(id);
	}

	return PrxStatus::Success;
}

PrxStatus
PRXManager::applyRelocations(
	ModuleInfo& module,
	std::span<uint8_t> image) {

	if (image.empty() || module.elf.segments.empty())
		return PrxStatus::InvalidELF;

	StreamReader reader{ image.data(), image.size() };
	Elf64_Program program{};

	if (!ReadElfHeaders(reader, program))
		return PrxStatus::InvalidELF;

	// loaded.segments contains PT_LOAD segments in program-header order,
	// excluding non-PT_LOAD entries.
	for (const Elf64_Phdr& phdr : program.phdrs) {
		if (phdr.type != PT_SCE_PPURELA)
			continue;

		constexpr uint32_t relocationSize{ 0x18 };

		if (phdr.filesz % relocationSize != 0 ||
			phdr.filesz > UINT32_MAX ||
			phdr.offset > image.size() ||
			phdr.filesz > image.size() - phdr.offset) {
			return PrxStatus::InvalidELF;
		}

		const uint32_t count{
			static_cast<uint32_t>(phdr.filesz / relocationSize)
		};

		for (uint32_t i = 0; i < count; ++i) {
			const uint32_t fileOffset{
				static_cast<uint32_t>(phdr.offset + i * relocationSize)
			};

			PrxRelocation relocation{};

			// All fields in the relocation record are big-endian.
			// Read through StreamReader's ELF decoding if available;
			// otherwise use the raw image bytes and explicit BE decoding.
			relocation.offset = LcBSwap64(
				*reinterpret_cast<const uint64_t*>(
					image.data() + fileOffset));

			relocation.unknown = LcBSwap16(
				*reinterpret_cast<const uint16_t*>(
					image.data() + fileOffset + 8));

			relocation.indexValue = image[fileOffset + 10];
			relocation.indexAddress = image[fileOffset + 11];

			relocation.type = LcBSwap32(
				*reinterpret_cast<const uint32_t*>(
					image.data() + fileOffset + 12));

			relocation.pointer = LcBSwap64(
				*reinterpret_cast<const uint64_t*>(
					image.data() + fileOffset + 16));

			if (relocation.indexAddress >= module.elf.segments.size())
				return PrxStatus::RelocationFailed;

			const LoadedSegment& targetSegment{
				module.elf.segments[relocation.indexAddress]
			};

			if (relocation.offset >= targetSegment.size)
				return PrxStatus::RelocationFailed;

			const uint64_t patchAddress64{
				static_cast<uint64_t>(targetSegment.address) +
				relocation.offset
			};

			if (patchAddress64 > UINT32_MAX)
				return PrxStatus::RelocationFailed;

			const uint32_t patchAddress{
				static_cast<uint32_t>(patchAddress64)
			};

			uint64_t dataBase{};

			if (relocation.indexValue != 0xFF) {
				if (relocation.indexValue >= module.elf.segments.size())
					return PrxStatus::RelocationFailed;

				dataBase = module.elf.segments[
					relocation.indexValue
				].address;
			}

			const uint64_t value{
				dataBase + relocation.pointer
			};

			if (value < dataBase)
				return PrxStatus::RelocationFailed;

			const uint64_t remaining{
				static_cast<uint64_t>(targetSegment.size) -
				relocation.offset
			};

			switch (relocation.type) {
			case 0: // R_PPC64_NONE
				break;

			case 1: // R_PPC64_ADDR32
				if (remaining < 4 ||
					!mMemory.IsCommitted(patchAddress, 4))
					return PrxStatus::RelocationFailed;

				mMemory.Write32(
					patchAddress,
					static_cast<uint32_t>(value));
				break;

			case 4: // R_PPC64_ADDR16_LO
				if (remaining < 2 ||
					!mMemory.IsCommitted(patchAddress, 2))
					return PrxStatus::RelocationFailed;

				mMemory.Write16(
					patchAddress,
					static_cast<uint16_t>(value));
				break;

			case 5: // R_PPC64_ADDR16_HI
				if (remaining < 2 ||
					!mMemory.IsCommitted(patchAddress, 2))
					return PrxStatus::RelocationFailed;

				mMemory.Write16(
					patchAddress,
					static_cast<uint16_t>(value >> 16));
				break;

			case 6: // R_PPC64_ADDR16_HA
				if (remaining < 2 ||
					!mMemory.IsCommitted(patchAddress, 2))
					return PrxStatus::RelocationFailed;

				mMemory.Write16(
					patchAddress,
					static_cast<uint16_t>(
						(value >> 16) + ((value & 0x8000) != 0)));
				break;

			case 10: { // R_PPC64_REL24
				if (remaining < 4 ||
					!mMemory.IsCommitted(patchAddress, 4))
					return PrxStatus::RelocationFailed;

				const int64_t displacement{
					static_cast<int64_t>(value) - patchAddress
				};

				if ((displacement & 3) != 0 ||
					displacement < -0x02000000 ||
					displacement > 0x01FFFFFC) {
					return PrxStatus::RelocationFailed;
				}

				const uint32_t instruction{
					mMemory.Read32(patchAddress)
				};

				const uint32_t patched{
					(instruction & 0xFC000003) |
					(static_cast<uint32_t>(displacement) & 0x03FFFFFC)
				};

				mMemory.Write32(patchAddress, patched);
				break;
			}

			case 11: { // R_PPC64_REL14
				if (remaining < 4 ||
					!mMemory.IsCommitted(patchAddress, 4))
					return PrxStatus::RelocationFailed;

				const int64_t displacement{
					static_cast<int64_t>(value) - patchAddress
				};

				if ((displacement & 3) != 0 ||
					displacement < -0x8000 ||
					displacement > 0x7FFC) {
					return PrxStatus::RelocationFailed;
				}

				const uint32_t instruction{
					mMemory.Read32(patchAddress)
				};

				const uint32_t patched{
					(instruction & ~0x0000FFFCu) |
					(static_cast<uint32_t>(displacement) & 0x0000FFFCu)
				};

				mMemory.Write32(patchAddress, patched);
				break;
			}

			case 38: // R_PPC64_ADDR64
				if (remaining < 8 ||
					!mMemory.IsCommitted(patchAddress, 8))
					return PrxStatus::RelocationFailed;

				mMemory.Write64(patchAddress, value);
				break;

			case 44: { // R_PPC64_REL64
				if (remaining < 8 ||
					!mMemory.IsCommitted(patchAddress, 8))
					return PrxStatus::RelocationFailed;

				mMemory.Write64(
					patchAddress,
					value - patchAddress);
				break;
			}

			case 57: {
				// R_PPC64_ADDR16_LO_DS
				if (remaining < 2 ||
					!mMemory.IsCommitted(patchAddress, 2))
					return PrxStatus::RelocationFailed;

				if (value & 3)
					return PrxStatus::RelocationFailed;

				const uint16_t old{ mMemory.Read16(patchAddress) };
				mMemory.Write16(patchAddress,
					static_cast<uint16_t>((old & 3) | (value & 0xFFFC)));
			} break;
			case 47: // R_PPC64_TOC16
			case 48: // R_PPC64_TOC16_LO
			case 49: // R_PPC64_TOC16_HI
			case 50: // R_PPC64_TOC16_HA
			case 63: // R_PPC64_TOC16_DS
			case 64: { // R_PPC64_TOC16_LO_DS
				if (!module.toc.guestAddr)
					return PrxStatus::RelocationFailed;

				const int64_t displacement =
					static_cast<int64_t>(value) -
					static_cast<int64_t>(module.toc.guestAddr);

				uint16_t immediate{};

				switch (relocation.type) {
				case 47: // TOC16
					if (displacement < -0x8000 || displacement > 0x7FFF)
						return PrxStatus::RelocationFailed;

					immediate = static_cast<uint16_t>(displacement);
					break;

				case 48: // TOC16_LO
					immediate = static_cast<uint16_t>(displacement);
					break;

				case 49: // TOC16_HI
					immediate = static_cast<uint16_t>(
						static_cast<uint64_t>(displacement) >> 16);
					break;

				case 50: // TOC16_HA
					immediate = static_cast<uint16_t>(
						(static_cast<uint64_t>(displacement) + 0x8000) >> 16);
					break;

				case 63: // TOC16_DS
					if ((displacement & 3) != 0 ||
						displacement < -0x8000 || displacement > 0x7FFF)
						return PrxStatus::RelocationFailed;

					immediate = static_cast<uint16_t>(displacement) & 0xFFFC;
					break;

				case 64: // TOC16_LO_DS
					if ((displacement & 3) != 0)
						return PrxStatus::RelocationFailed;

					immediate = static_cast<uint16_t>(displacement) & 0xFFFC;
					break;
				}

				if (relocation.type == 63 || relocation.type == 64) {
					const uint16_t instruction = mMemory.Read16(patchAddress);
					mMemory.Write16(
						patchAddress,
						(instruction & 0x0003) | immediate);
				}
				else {
					mMemory.Write16(patchAddress, immediate);
				}

				break;
			}

			case 51: // R_PPC64_TOC
				if (!module.toc.guestAddr)
					return PrxStatus::RelocationFailed;

				mMemory.Write64(patchAddress, module.toc.guestAddr);
				break;
			default:
				return PrxStatus::RelocationFailed;
			}
		}
	}

	return PrxStatus::Success;
}

PrxStatus
PRXManager::resolveImport(
	LibraryImport& library,
	ImportFunction& imported) {
	if (!imported.entry.guestAddr ||
		!mMemory.IsCommitted(imported.entry.guestAddr, 4)) {
		return PrxStatus::InvalidFunction;
	}

	// HLE wins, per NID. Everything else comes from the guest library.
	const LibraryExport* exported{ nullptr };
	const ExportFunction* function{ nullptr };

	for (const auto* lookup : { &mHleLookup, &mExportLookup }) {
		if (lookup == &mExportLookup && mHleLookup.contains(library.name))
			continue;
		
		const auto named{ lookup->find(library.name) };

		if (named == lookup->end())
			continue;

		function = FindExport(named->second, imported.id);

		if (function) {
			exported = mExports.at(named->second).get();
			break;
		}
	}

	if (!function)
		return PrxStatus::FunctionNotFound;

	if (function->type == FunctionType::Guest) {
		const PrxStatus status{
			patchImportStub(imported, *function)
		};

		if (status != PrxStatus::Success)
			return status;

		imported.address.guestAddr = function->address.guestAddr;
	}
	else {
		if (!function->hle)
			return PrxStatus::InvalidFunction;

		if (!bindStub(library.name, imported, function->hle))
			return PrxStatus::MemoryAllocationFailed;

		imported.hle = function->hle;
	}

	imported.type = function->type;
	imported.library = exported->id;
	imported.resolved = true;

	return PrxStatus::Success;
}

bool
PRXManager::bindStub(
	const std::string& library,
	ImportFunction& function,
	PPUWrapFunc hle) {
	if (!function.opd) {
		const uint32_t opd{ mStubAlloc.Allocate(kStubSize, kStubSize) };

		if (!opd)
			return false;

		const uint32_t index{ static_cast<uint32_t>(mHLEStubs.size()) };

		mMemory.Write32(opd + 0, opd + 8);					// OPD: entry
		mMemory.Write32(opd + 4, 0);						// OPD: toc
		mMemory.Write32(opd + 8, encodeHleCall(index));
		mMemory.Write32(opd + 12, 0x4E800020);				// blr

		mHLEStubs.push_back({ library, function.id, hle });
		function.opd = opd;
	}
	else {
		mHLEStubs[(function.opd - kStubBase) / kStubSize].function = hle;
	}

	mMemory.Write32(function.entry.guestAddr, function.opd);
	return true;
}


PrxStatus
PRXManager::patchImportStub(
	const ImportFunction& imported,
	const ExportFunction& exported) {

	if (!imported.entry.guestAddr ||
		!exported.address.guestAddr) {
		return PrxStatus::InvalidFunction;
	}

	if (!mMemory.IsCommitted(imported.entry.guestAddr, 4))
		return PrxStatus::InvalidFunction;

	mMemory.Write32(
		imported.entry.guestAddr,
		exported.address.guestAddr);

	return PrxStatus::Success;
}

ModuleId
PRXManager::allocateModuleID() {
	while (mNextModuleID == kInvalidModule ||
		mModules.contains(mNextModuleID)) {
		++mNextModuleID;
	}

	return mNextModuleID++;
}

LibraryId
PRXManager::allocateLibraryID() {
	while (mNextLibraryID == kInvalidLibrary ||
		mExports.contains(mNextLibraryID) ||
		mImports.contains(mNextLibraryID)) {
		++mNextLibraryID;
	}

	return mNextLibraryID++;
}

PrxStatus
PRXManager::removeModuleLibraries(
	ModuleId owner) {
	std::vector<LibraryId> toRemove{};

	for (const auto& [id, library] : mExports) {
		if (library->owner == owner)
			toRemove.push_back(id);
	}

	for (const LibraryId id : toRemove) {
		const PrxStatus status{ UnregisterLibrary(id) };

		if (status != PrxStatus::Success)
			return status;
	}

	return PrxStatus::Success;
}

PrxStatus
PRXManager::removeModuleImports(
	ModuleId owner) {
	std::vector<LibraryId> toRemove{};

	for (const auto& [id, library] : mImports) {
		if (library->owner == owner)
			toRemove.push_back(id);
	}

	for (const LibraryId id : toRemove) {
		auto it{ mImports.find(id) };

		if (it == mImports.end())
			continue;

		for (const ImportFunction& function : it->second->functions) {
			if (function.resolved)
				return PrxStatus::ModuleInUse;
		}

		mImports.erase(it);
	}

	return PrxStatus::Success;
}
