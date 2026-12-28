#include <PS3Player/DissAsm/DissAsm.h>
#include <PS3Player/DissAsm/PrxDump.h>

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

int main(int argc, char* argv[]) {
#if _DEBUG
	_CrtSetDbgFlag(_CRTDBG_ALLOC_MEM_DF | _CRTDBG_LEAK_CHECK_DF);
#endif
	EmuConfig cfg{};
	cfg.keyFilePath = "D:\\keys.txt";
	cfg.fwDirectory = "D:\\CEX";

	//PS3Player.exe --nids D:\CEX\dev_flash\sys\external\liblv2.prx

	// PS3Player.exe --nids <file.prx> [names.txt]
	if (argc >= 3 && std::string{ argv[1] } == "--nids") {
		return DumpPrxNids(argv[2], cfg.keyFilePath.c_str()) ? 0 : 1;
	}
	
	//DumpPrxNids("D:\\CEX\\dev_flash\\sys\\external\\libsysutil.prx", cfg.keyFilePath.c_str());
	//DumpPrxNids("D:\\CEX\\dev_flash\\sys\\external\\libsysmodule.prx", cfg.keyFilePath.c_str());
	//DumpPrxNids("D:\\CEX\\dev_flash\\sys\\external\\libsre.prx", cfg.keyFilePath.c_str());
	//DumpPrxNids("D:\\CEX\\dev_flash\\sys\\external\\libgcm_sys.prx", cfg.keyFilePath.c_str());

	//return 0;

	Emulator emu{};
	if (!emu.Init(cfg)) {
		return -1;
		emu.Stop();
	}

	if (emu.BootIso(
		"D:\\Games\\Minecraft - PlayStation 3 Edition (Europe).iso",
		"D:\\Games\\Minecraft - PlayStation 3 Edition (Europe).key")) {
		emu.Run();
	}
	else printf("Failed to boot ISO!\n");

	emu.Stop();

	return 0;
}
