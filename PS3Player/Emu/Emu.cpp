#include <PS3Player/Emu/Emu.h>
#include <PS3Player/Emu/Process.h>
#include <PS3Player/DissAsm/DissAsm.h>
#include <PS3Player/Vfs/VfsHost.h>
#include <PS3Player/Vfs/VfsIso.h>

#include <filesystem>

bool
Emulator::Init(const EmuConfig& cfg) {
	mConfig = cfg;
	mFirmwareVersion = LpsFirmwareGetInstalledVersion(mConfig.fwDirectory.c_str());

	if (!(mFirmwareVersion.major || mFirmwareVersion.minor)) {
		printf("No installed firmware detected!\n");
		return false;
	}

	if (!LpsLoadKeyStorage(mConfig.keyFilePath.c_str(), mKeyStorage)) {
		printf("Key storage file not found/valid!\n");
		return false;
	}

	std::filesystem::path fwDir{ mConfig.fwDirectory };
	//mVfs.Mount("/dev_hdd0", std::make_unique<HostFs>(fwDir / L"hdd0", true));
	if (!mVfs.Mount("/dev_flash", std::make_unique<HostFs>(fwDir / L"dev_flash", false))) {
		printf("Failed to mount host vfs!\n");
		return false;
	}

	return true;
}

bool
Emulator::BootIso(
	const char* isoPath,
	const char* isoKeyPath) {
	if (mLoadedDisk) LpsReleaseDisk(mLoadedDisk);

	if (!(isoPath && isoKeyPath)) {
		printf("Invalid params passed to BootIso()!\n");
		return false;
	}

	CryptKey isoKey{};
	if (!LpsReadKey(isoKeyPath, isoKey)) {
		printf("Failed to read iso key!\n");
		return false;
	}

	if (!LpsLoadDisk(isoPath, mLoadedDisk)) {
		printf("Failed to load iso disk!\n");
		return false;
	}

	if (!(LpsSetDiskKey(mLoadedDisk, isoKey)
		&& LpsMountFileSys(mLoadedDisk))) {
		return false;
	}

	if (!(mVfs.Mount("/dev_bdvd", std::make_unique<IsoFs>(mLoadedDisk))
		&& mVfs.Mount("/app_home", std::make_unique<IsoFs>(mLoadedDisk, "/PS3_GAME/USRDIR")))) {
		printf("Failed to mount iso vfs!\n");
		return false;
	}

	Process& proc{ SpawnProcess() };

	if (!proc.LoadExecutable("/app_home/EBOOT.BIN")) { 
		printf("Failed to load EBOOT.BIN!\n");
		return false;
	}

	proc.LoadModule("/dev_flash/sys/external/liblv2.prx");

	if (!proc.StartModules()) {
		printf("Failed to start modules!\n");
		return false;
	}

	return true;
}

void
Emulator::Run() {
	//DumpRange(mProcess->mPPU, 0x000101C0, 0x00010250 + 512);

	printf("EMU: Starting process!\n\n");


	while (!GetAsyncKeyState(VK_ESCAPE)) {
		if (!PPUCycle(mProcess->mPPU)) {
			break;
		}
	}

	PPUDump(mProcess->mPPU);

	printf("\nEMU: Process exited with code %u\n", mProcess->mPPU.exitCode);
}

void
Emulator::Stop() {
	DestroyProcess();

	if (mLoadedDisk) LpsReleaseDisk(mLoadedDisk);
	LpsUnloadKeyStorage(mKeyStorage);
}

Process&
Emulator::SpawnProcess() {
	DestroyProcess();
	mProcess = std::make_unique<Process>(*this);
	if (!mProcess->Init()) {
		printf("Failed to initialize process!\n");
	}

	return *mProcess.get();
}

void
Emulator::DestroyProcess() {
	mProcess.reset();
}
