#include <PS3Player/DissAsm/DissAsm.h>

#include <PS3Player/Emu/Process.h>
#include <PS3Player/Emu/PPU/PPU.h>
#include <PS3Player/Emu/PPU/PPUInstructions.h>

#include <libPs3Core/Include/Crypt/DecryptSelf.h>
#include <libPs3Core/Include/Crypt/DecryptISO.h>

#pragma comment(lib, "libPs3Core.lib")
#pragma comment(lib, "libPs3Decrypt.lib")

#include <Windows.h>
#include <vector>
#include <string>

void
PrintIsoTree(IsoDisk disk, const std::string& dir) {
	struct Ctx { IsoDisk disk; const std::string* dir; };
	Ctx ctx{ disk, &dir };

	LpsListDir(disk, dir.c_str(), [](const char* name, const IsoFileInfo* info, void* user) {
		const Ctx& c{ *static_cast<Ctx*>(user) };
		const std::string full{ *c.dir + "/" + name };

		if (info->isDirectory) {
			printf("%s/\n", full.c_str());
			PrintIsoTree(c.disk, full);
		}
		else {
			printf("%s  (%llu bytes)\n", full.c_str(), (unsigned long long)info->size);
		}
		return true;
		}, &ctx);
}

int main() {
#if _DEBUG
	_CrtSetDbgFlag(_CRTDBG_ALLOC_MEM_DF | _CRTDBG_LEAK_CHECK_DF);
#endif
	EmuConfig cfg{};
	cfg.keyFilePath = "D:\\keys.txt";
	cfg.fwDirectory = "D:\\CEX";

	Emulator emu{};
	if(!emu.Init(cfg)) return -1;

	if (emu.BootIso(
		"D:\\Games\\Minecraft - PlayStation 3 Edition (Europe).iso",
		"D:\\Games\\Minecraft - PlayStation 3 Edition (Europe).key")) {
		emu.mProcess->LoadModule("/dev_flash/sys/external/liblv2.prx");
		emu.Run();
	}
	else printf("Failed to boot ISO!\n");

	emu.Stop();

	return 0;
}
