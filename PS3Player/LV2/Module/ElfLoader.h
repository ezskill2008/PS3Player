#pragma once
#include <PS3Player/Emu/Module/Elf.h>
#include <PS3Player/LV2/Memory/GuestMem.h>

#include <vector>
#include <span>
#include <optional>

struct LoadedSegment {
    uint32_t                address{};
    uint64_t                paddr{};
    uint64_t                offset{};
    uint32_t                size{};
    uint32_t                fileSize{};
    uint32_t                alignment{};
    uint32_t                flags{};
    uint32_t                type{};
};

struct LoadedTLS {
    uint32_t                address{};
    uint32_t                fileSize{};
    uint32_t                memorySize{};
    uint32_t                alignment{};
    std::vector<uint8_t>    templateData{};
};

struct LoadedELF {
    uint32_t                base{};
    uint32_t                entry{};
    uint32_t                imageMin{};
    uint32_t                imageSize{};
    uint32_t                allocationBase{};
    uint32_t                allocationSize{};
    bool                    fixed{};
    std::vector<LoadedSegment>      segments{};
    std::optional<LoadedTLS>        tls{};
    std::optional<SysProcessParam>  processParams{};
    uint32_t                        processParamsAddress{};
};

class ElfLoader {
public:
    explicit ElfLoader(GuestMem& memory)
        : mMemory(memory) {
    }

    ~ElfLoader() = default;

    ElfLoader(const ElfLoader&) = delete;
    ElfLoader& operator=(const ElfLoader&) = delete;

    LoadedELF LoadExecutable(std::span<uint8_t> image);
    LoadedELF LoadModule(std::span<uint8_t> image);

    void Unload(LoadedELF& image);

private:
    enum class Placement {
        Fixed,
        Allocate
    };

    LoadedELF load(
        std::span<uint8_t> image,
        Placement placement);

    bool loadSegments(
        std::span<uint8_t> image,
        const Elf64_Program& program,
        LoadedELF& loaded);

    bool loadTLS(
        std::span<uint8_t> image,
        const Elf64_Phdr& phdr,
        LoadedELF& loaded);

    bool loadProcessParams(
        StreamReader& reader,
        const Elf64_Phdr& phdr,
        LoadedELF& loaded);

    uint32_t translateAddress(
        const LoadedELF& loaded,
        uint64_t address) const;

    GuestMem& mMemory;
};
