#pragma once
#include <libPs3Core/Include/Crypt/DecryptISO.h>
#include <libPs3Core/Include/Crypt/KeyLoader.h>
#include <libPs3Core/Include/Firmware/UpdatePup.h>

#include <PS3Player/LV2/Kernel/SysTypes.h>
#include <PS3Player/Vfs/Vfs.h>

#include <memory>
#include <string>

class Process;

struct EmuConfig {
	std::string			keyFilePath;
	std::string			fwDirectory;
};

class Emulator {
public:
	bool Init(
		const EmuConfig& cfg);
	
	bool BootIso(
		const char* isoPath,
		const char* isoKeyPath);
	
	void Run();
	void Stop();

	Process& SpawnProcess();
	void DestroyProcess();

	std::unique_ptr<Process>	mProcess{};
	EmuConfig					mConfig{};
	KeyStorage					mKeyStorage{};
	FirmwareVersion				mFirmwareVersion{};
	IsoDisk						mLoadedDisk{};
	Kernel						mKernel{};
	Vfs							mVfs{};
};
