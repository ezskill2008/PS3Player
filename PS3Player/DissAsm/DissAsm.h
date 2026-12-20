#pragma once
#include <PS3Player/Emu/PPU/PPUInstructions.h>

#include <stdio.h>

#define LC_INSTRUCTION_LENGTH 64

struct PPUThread;
struct Elf64_Program;

void PrintInstruction(
	const PPUThread& ppu);

void DumpRange(
	const PPUThread& ppu,
	addr_t start,
	addr_t end);

void DumpToFile(
	const PPUThread& ppu,
	const Elf64_Program& program,
	const char* outFile);

void PPUDump(
	const PPUThread& ppu);

class PPUInstructionLogger {
public:
    PPUInstructionLogger() = default;
    ~PPUInstructionLogger();

    PPUInstructionLogger(const PPUInstructionLogger&) = delete;
    PPUInstructionLogger& operator=(const PPUInstructionLogger&) = delete;

    bool open(const char* path);
    void close();

    void log(
        uint32_t cia,
        uint32_t inst,
        PPUThread& ppu
    );

    bool isOpen() const { return mFile != nullptr; }

private:
    FILE* mFile{};
};
