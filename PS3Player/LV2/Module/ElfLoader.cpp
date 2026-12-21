#include <PS3Player/LV2/Module/ElfLoader.h>

#include <algorithm>
#include <cstring>
#include <limits>

namespace {
constexpr uint32_t kDefaultAlignment{ GuestMem::kMemoryAlign64K };

bool
isPowerOfTwo(uint32_t value) {
    return value && !(value & (value - 1));
}

bool
isRangeValid(
    uint64_t offset,
    uint64_t size,
    uint64_t totalSize) {
    return offset <= totalSize &&
        size <= totalSize - offset;
}
} // namespace

// -----------------------------------------------------------------------------
// Public interface
// -----------------------------------------------------------------------------

LoadedELF
ElfLoader::LoadExecutable(
    std::span<uint8_t> image) {
    return load(image, Placement::Fixed);
}

LoadedELF
ElfLoader::LoadModule(
    std::span<uint8_t> image) {
    return load(image, Placement::Allocate);
}

// -----------------------------------------------------------------------------
// Main loader
// -----------------------------------------------------------------------------

LoadedELF
ElfLoader::load(
    std::span<uint8_t> image,
    Placement placement) {
    LoadedELF loaded{};

    if (image.empty()) return loaded;
    
    StreamReader reader{ image.data(), image.size() };
    Elf64_Program program{};

    if (!ReadElfHeaders(reader, program)) return loaded;
    if (program.ehdr.machine != EM_PPC64) return loaded;
    if (program.phdrs.empty()) return loaded;

    // -------------------------------------------------------------------------
    // Calculate image bounds
    // -------------------------------------------------------------------------

    uint64_t imageMin{ UINT64_MAX };
    uint64_t imageMax{ 0 };
    uint64_t imageAlignment{ kDefaultAlignment };

    for (const Elf64_Phdr& phdr : program.phdrs) {
        if (phdr.type != PT_LOAD)
            continue;

        if (phdr.memsz < phdr.filesz) return {};

        if (!isRangeValid(
            phdr.offset,
            phdr.filesz,
            image.size())) return {};

        if (phdr.memsz == 0)
            continue;

        if (phdr.vaddr > UINT32_MAX ||
            phdr.memsz > UINT32_MAX ||
            phdr.vaddr + phdr.memsz > (1ull << 32)) return {};

        if (phdr.align > UINT32_MAX) return {};

        const uint64_t alignment{ std::max<uint64_t>(phdr.align, 1) };

        if (!isPowerOfTwo(static_cast<uint32_t>(alignment)))
            return {};

        // ELF requires congruent offsets and virtual addresses.
        if (alignment > 1 &&
            (phdr.vaddr % alignment) !=
            (phdr.offset % alignment))
            return {};

        imageMin = std::min(imageMin, phdr.vaddr);

        imageMax = std::max(
            imageMax,
            phdr.vaddr + phdr.memsz);

        imageAlignment = std::max(
            imageAlignment,
            alignment);
    }

    if (imageMin == UINT64_MAX || imageMax <= imageMin) return {};

    // Align the beginning down so that every segment retains
    // its original alignment relationship after relocation.
    imageMin = LcAlignDown(imageMin, imageAlignment);

    const uint64_t imageSize{ imageMax - imageMin };

    if (imageMin > UINT32_MAX ||
        imageSize > UINT32_MAX ||
        imageAlignment > UINT32_MAX) return {};

    loaded.imageMin = static_cast<uint32_t>(imageMin);
    loaded.imageSize = static_cast<uint32_t>(imageSize);

    // -------------------------------------------------------------------------
    // Allocate image
    // -------------------------------------------------------------------------

    if (placement == Placement::Fixed) {
        loaded.base = loaded.imageMin;

        loaded.allocationBase = loaded.base;
        loaded.allocationSize = loaded.imageSize;

        loaded.fixed = true;

        if (mMemory.AllocateAt(
            loaded.allocationBase,
            loaded.allocationSize) != loaded.allocationBase) return {};
    }
    else {
        loaded.base = mMemory.Allocate(
            loaded.imageSize,
            static_cast<uint32_t>(imageAlignment));

        if (!loaded.base) return {};

        loaded.allocationBase = loaded.base;
        loaded.allocationSize = loaded.imageSize;
        loaded.fixed = false;
    }

    // -------------------------------------------------------------------------
    // Load PT_LOAD segments
    // -------------------------------------------------------------------------

    if (!loadSegments(image, program, loaded)) {
        Unload(loaded);
        return {};
    }

    // -------------------------------------------------------------------------
    // Extract PT_TLS and process parameters
    // -------------------------------------------------------------------------

    for (const Elf64_Phdr& phdr : program.phdrs) {
        switch (phdr.type) {
        case PT_TLS:
            if (loaded.tls || !loadTLS(image, phdr, loaded)) {
                Unload(loaded);
                return {};
            }
            break;

        case PT_SCE_PROCESS_PARAM:
            if (loaded.processParams ||
                !loadProcessParams(reader, phdr, loaded)) {
                Unload(loaded);
                return {};
            }
            break;

        default:
            break;
        }
    }

    // -------------------------------------------------------------------------
    // Entry point
    // -------------------------------------------------------------------------

    loaded.entry = translateAddress(
        loaded,
        program.ehdr.entry);

    return loaded;
}

// -----------------------------------------------------------------------------
// PT_LOAD
// -----------------------------------------------------------------------------

bool
ElfLoader::loadSegments(
    std::span<uint8_t> image,
    const Elf64_Program& program,
    LoadedELF& loaded) {
    uint8_t* const guestBase{ mMemory.Base() };

    for (const Elf64_Phdr& phdr : program.phdrs) {
        if (phdr.type != PT_LOAD || phdr.memsz == 0)
            continue;

        const uint32_t address{ translateAddress(
            loaded,
            phdr.vaddr) };

        const uint32_t size{ static_cast<uint32_t>(phdr.memsz) };
        const uint32_t fileSize{ static_cast<uint32_t>(phdr.filesz) };

        // Verify the segment belongs to the allocation.
        if (address < loaded.base ||
            static_cast<uint64_t>(address - loaded.base) + size >
            loaded.imageSize) return false;

        // Verify the memory is actually available.
        if (!mMemory.IsCommitted(address, size)) return false;

        // Copy initialized segment data.
        if (fileSize) {
            std::memcpy(
                guestBase + address,
                image.data() + phdr.offset,
                fileSize);
        }

        // Zero-initialize BSS.
        if (size > fileSize) {
            std::memset(
                guestBase + address + fileSize,
                0,
                size - fileSize);
        }

        LoadedSegment segment{};

        segment.address = address;
        segment.paddr = phdr.paddr;
        segment.offset = phdr.offset;
        segment.size = size;
        segment.fileSize = fileSize;
        segment.alignment = static_cast<uint32_t>(std::max<uint64_t>(phdr.align, 1));
        segment.flags = phdr.flags;
        segment.type = phdr.type;

        loaded.segments.push_back(segment);
    }

    return !loaded.segments.empty();
}

// -----------------------------------------------------------------------------
// PT_TLS
// -----------------------------------------------------------------------------

bool
ElfLoader::loadTLS(
    std::span<uint8_t> image,
    const Elf64_Phdr& phdr,
    LoadedELF& loaded) {
    if (phdr.filesz > phdr.memsz) return false;

    if (!isRangeValid(
        phdr.offset,
        phdr.filesz,
        image.size())) return false;

    if (phdr.filesz > UINT32_MAX ||
        phdr.memsz > UINT32_MAX ||
        phdr.align > UINT32_MAX) return false;

    LoadedTLS tls{};

    tls.address = translateAddress(
        loaded,
        phdr.vaddr);

    tls.fileSize = static_cast<uint32_t>(phdr.filesz);
    tls.memorySize = static_cast<uint32_t>(phdr.memsz);
    tls.alignment = static_cast<uint32_t>(
        std::max<uint64_t>(phdr.align, 1));

    if (!isPowerOfTwo(tls.alignment)) return false;

    // Keep an independent copy of the TLS initialization template.
    // Individual PPU threads will get their own TLS instances.
    tls.templateData.resize(tls.memorySize, 0);

    if (tls.fileSize) {
        std::memcpy(
            tls.templateData.data(),
            image.data() + phdr.offset,
            tls.fileSize);
    }

    loaded.tls = std::move(tls);

    return true;
}

// -----------------------------------------------------------------------------
// PT_SCE_PROCESS_PARAM
// -----------------------------------------------------------------------------

bool
ElfLoader::loadProcessParams(
    StreamReader& reader,
    const Elf64_Phdr& phdr,
    LoadedELF& loaded) {
    SysProcessParam params{};

    if (!ReadProcParams(reader, phdr, params)) return false;
    if (params.magic != PROCPARAMS_MAGIC) return false;
    if (params.size < 0x20) return false;
    if (params.size > phdr.filesz) return false;

    loaded.processParams = params;

    loaded.processParamsAddress = translateAddress(
        loaded,
        phdr.vaddr);

    return true;
}

// -----------------------------------------------------------------------------
// Address translation
// -----------------------------------------------------------------------------

uint32_t
ElfLoader::translateAddress(
    const LoadedELF& loaded,
    uint64_t address) const {
    if (address < loaded.imageMin) return 0;

    const uint64_t offset{ address - loaded.imageMin };

    if (offset >= loaded.imageSize) return 0;

    return static_cast<uint32_t>(
        static_cast<uint64_t>(loaded.base) + offset);
}

// -----------------------------------------------------------------------------
// Unloading
// -----------------------------------------------------------------------------

void
ElfLoader::Unload(LoadedELF& image) {
    if (!image.allocationSize)
        return;

    mMemory.Free(
        image.allocationBase,
        image.allocationSize);

    image = {};
}
