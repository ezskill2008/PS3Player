#include <libPs3Core/Include/Firmware/UpdatePup.h>

#include <cstdint>
#include <cstring>
#include <unordered_map>

#pragma comment(lib, "libPs3Core.lib")

int main(int argc, char** argv) {
#if _DEBUG
	_CrtSetDbgFlag(_CRTDBG_ALLOC_MEM_DF | _CRTDBG_LEAK_CHECK_DF);
#endif
	if(!LpsFirmwareUpdate("D:\\PS3UPDAT.PUP", "D:\\keys.txt", "D:\\CEX"))
		return -1;

	return 0;
}
