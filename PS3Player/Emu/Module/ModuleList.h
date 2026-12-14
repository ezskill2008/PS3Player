#pragma once
#include <libPs3Core/Include/CoreTypes.h>

#include <vector>
#include <string>

class Process;

struct ExportEntry {
    uint32_t nid{ 0 };
    uint32_t opd{ 0 };    // guest address of the function's {code address, TOC} pair
};

struct ImportEntry {
    uint32_t nid{ 0 };
    uint32_t slot{ 0 };   // guest address of a 4-byte pointer the loader must fill in
};

struct Module {
    std::string                 name;
    uint32_t                    base{ 0 };
    uint32_t                    entry{ 0 };       // OPD of start function
    std::vector<ExportEntry>    exports;          // NID -> guest function address
    std::vector<ImportEntry>    imports;          // NID + stub address to patch
};

class ModuleManager {
public:
	explicit ModuleManager(Process& proc) : mProc(proc) {}

	bool AddModule(Module& m);

private:
	Process&    mProc;
};
