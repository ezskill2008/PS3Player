#include <PS3Player/Emu/Module/ModuleList.h>
#include <PS3Player/Core/GuestMem.h>

#include <utility>

namespace {
constexpr uint32_t kExportEntrySize{ 0x1C };
constexpr uint32_t kImportEntrySize{ 0x2C };
constexpr uint32_t kNidModuleStart{ 0xBC9A0086 };
constexpr uint32_t kNidModuleStop{ 0xAB779874 };
}

constexpr uint32_t
encodeHleCall(uint32_t index) {
	return (ModuleList::kHleOpcode << 26) | (index & ModuleList::kHleIndexMask);
}

bool
ModuleList::Init() {
	if (!(mMem.MapRange(kStubBase, kMaxStubCount * kStubSize)
		&& mStubAlloc.Initialize(mMem, kStubBase, kMaxStubCount * kStubSize))) {
		printf("Failed to initialize stub allocator!\n");
		return false;
	}

	return true;
}

void
ModuleList::RegisterHle(
	std::string_view library, 
	uint32_t nid, 
	HleFunc func) {
	mHle[std::string{ library }][nid] = func;
}

bool
ModuleList::Add(
	Module module,
	const LibTables& tables) {
	if (!readExports(module, tables.entStart, tables.entEnd)) return false;
	if (!readImports(tables.stubStart, tables.stubEnd)) return false;

	mModules.push_back(std::move(module));
	resolvePending();	// new imports, and older ones waiting on this module
	return true;
}

bool
ModuleList::BindRemaining() {
	if (mPending.empty()) return true;

	if (mStubs.size() + mPending.size() > kMaxStubCount)
		return false;

	mStubs.reserve(mStubs.size() + mPending.size());

	for (const Import& imp : mPending) {
		const uint32_t opd{ mStubAlloc.Allocate(kStubSize, 4) };

		if (!opd)
			return false;

		const uint32_t entry{ opd + 8 };
		const uint32_t index{ static_cast<uint32_t>(mStubs.size()) };

		// OPD
		mMem.Write32(opd + 0, opd + 8);
		mMem.Write32(opd + 4, 0);

		// HLE_CALL index
		mMem.Write32(opd + 8, encodeHleCall(index));

		// blr
		mMem.Write32(opd + 12, 0x4E800020);

		HleFunc func{ nullptr };

		const auto lib{ mHle.find(imp.library) };

		if (lib != mHle.end()) {
			const auto hle{ lib->second.find(imp.nid) };

			if (hle != lib->second.end())
				func = hle->second;
		}

		mStubs.push_back({
			imp.library,
			imp.nid,
			func
			});

		mMem.Write32(imp.slot, opd);
	}

	mPending.clear();
	return true;
}

bool
ModuleList::CallHle(
	uint32_t index,
	PPUThread& ppu) const {
	if (index >= mStubs.size())
		return false;

	const HleStub& stub{ mStubs[index] };

	// An unimplemented import has no host function.
	if (!stub.func)
		return false;

	return stub.func(ppu);
}

const Module*
ModuleList::Find(
	std::string_view name) const {
	for (const Module& module : mModules) {
		if (module.name == name)
			return &module;
	}

	return nullptr;
}

// libent entry:
//  +0x00 u8  size      +0x06 u16 numFunc   +0x10 u32 name
//  +0x14 u32 nids[]    +0x18 u32 addrs[] (OPD addresses)
bool
ModuleList::readExports(
	Module& module,
	uint32_t start,
	uint32_t end) {
	for (uint32_t addr{ start }; addr < end;) {
		if (!mMem.IsCommitted(addr, kExportEntrySize)) return false;

		const uint32_t size{ mMem.Read8(addr) };
		if (size < kExportEntrySize) return false;	// also stops an endless loop

		const uint32_t numFunc{ mMem.Read16(addr + 0x06) };
		const uint32_t namePtr{ mMem.Read32(addr + 0x10) };
		const uint32_t nids{ mMem.Read32(addr + 0x14) };
		const uint32_t addrs{ mMem.Read32(addr + 0x18) };

		if (numFunc && !(mMem.IsCommitted(nids, numFunc * 4)
			&& mMem.IsCommitted(addrs, numFunc * 4))) return false;

		// name == 0 is the special entry holding module_start / module_stop
		const std::string library{ namePtr ? readString(namePtr) : std::string{} };

		for (uint32_t i{ 0 }; i < numFunc; ++i) {
			const uint32_t nid{ mMem.Read32(nids + i * 4) };
			const uint32_t opd{ mMem.Read32(addrs + i * 4) };

			if (namePtr) {
				mExports[library][nid] = opd;
			}
			else if (nid == kNidModuleStart) {
				module.startOpd = opd;
			}
			else if (nid == kNidModuleStop) {
				module.stopOpd = opd;
			}
		}

		addr += size;
	}

	return true;
}

// libstub entry:
//  +0x00 u8  size      +0x06 u16 numFunc   +0x10 u32 name
//  +0x14 u32 nids[]    +0x18 u32 slots[] (we write an OPD address into each)
bool
ModuleList::readImports(
	uint32_t start,
	uint32_t end) {
	for (uint32_t addr{ start }; addr < end;) {
		if (!mMem.IsCommitted(addr, kImportEntrySize)) return false;

		const uint32_t size{ mMem.Read8(addr) };
		if (size < kImportEntrySize) return false;

		const uint32_t numFunc{ mMem.Read16(addr + 0x06) };
		const uint32_t namePtr{ mMem.Read32(addr + 0x10) };
		const uint32_t nids{ mMem.Read32(addr + 0x14) };
		const uint32_t slots{ mMem.Read32(addr + 0x18) };

		if (numFunc && !(mMem.IsCommitted(nids, numFunc * 4)
			&& mMem.IsCommitted(slots, numFunc * 4))) return false;

		const std::string library{ readString(namePtr) };
		if (library.empty()) return false;

		for (uint32_t i{ 0 }; i < numFunc; ++i) {
			mPending.push_back({ library, mMem.Read32(nids + i * 4), slots + i * 4 });
		}

		addr += size;
	}

	return true;
}

void
ModuleList::resolvePending() {
	std::erase_if(mPending, [this](const Import& imp) {
		// HLE wins: keep it pending so BindRemaining() gives it a stub
		const auto hle{ mHle.find(imp.library) };
		if (hle != mHle.end() && hle->second.contains(imp.nid)) return false;

		const uint32_t opd{ FindExport(imp.library, imp.nid) };
		if (!opd) return false;

		mMem.Write32(imp.slot, opd);
		return true;
		});
}

uint32_t
ModuleList::FindExport(
	std::string_view library,
	uint32_t nid) const {
	const auto lib{ mExports.find(std::string{ library }) };
	if (lib == mExports.end()) return 0;

	const auto func{ lib->second.find(nid) };
	return func == lib->second.end() ? 0 : func->second;
}

std::string
ModuleList::readString(
	uint32_t addr) const {
	std::string out{};

	while (out.size() < 256 && mMem.IsCommitted(addr, 1)) {
		const char c{ static_cast<char>(mMem.Read8(addr++)) };
		if (!c) break;
		out += c;
	}

	return out;
}
