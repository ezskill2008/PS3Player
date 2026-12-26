#include <PS3Player/Emu/HLE/RegisterHLE.h>

#include <PS3Player/Prx/libsysutil/Include/SysUtil.h>

int
cellSysutilCheckCallback(PPUThread& ppu) {
	printf("TEST HIT!\n");

	return CELL_OK;
}

const HLELibrary sysutil{ "cellSysutil", 0, 0, {
	{ 0x189A74DA, functionBinding<cellSysutilCheckCallback> },
	{ 0x9D98AFA0, functionBinding<cellSysutilRegisterCallback> },
	{ 0x886D0747 , functionBinding<cellSysutilRegisterCallbackDispatcher> },
	{ 0x40E895D3, functionBinding<cellSysutilGetSystemParamInt> },
	{ 0xE186F9AC, functionBinding<cellSysutilPacketBegin> },
	{ 0xA2720DF2, functionBinding<cellSysutilPacketWrite> },
	{ 0x0B8D63AE, functionBinding<cellSysutilPacketEnd> },
	{ 0x2D96313F, functionBinding<cellSysutilPacketRead> },
	{ 0x220894E3, functionBinding<cellSysutilEnableBgmPlayback> },
	{ 0xCFAD36DE, functionBinding<_ZN4cxml8DocumentC1Ev> },
	{ 0x2CD62587, functionBinding<_ZN4cxml8Document14SetHeaderMagicEPKc> },
	{ 0x6BA1D72F, functionBinding<_ZN4cxml8Document13CreateElementEPKciPNS_7ElementE> },
	{ 0x75AA7373, functionBinding<_ZN4cxml8Document5WriteEPFiPKvjPvES3_> },
	{ 0x5EC145E2, functionBinding<_ZN4cxml8DocumentD1Ev> },
	{ 0x6EEE1B61, functionBinding<_ZN4cxml8Document16CreateFromBufferEPKvjb> },
	{ 0x8AD11D24, functionBinding<_ZN4cxml8Document18GetDocumentElementEv> },
	{ 0x134034CE, functionBinding<_ZN8cxmlutil6GetIntERKN4cxml7ElementEPKcPi> },
	{ 0x505FA917, functionBinding<_ZN8cxmlutil7GetFileERKN4cxml7ElementEPKcPNS0_4FileE> },
	{ 0x0633EDC2, functionBinding<_ZN8cxmlutil9GetStringERKN4cxml7ElementEPKcPS5_Pj> },
	{ 0xB47470E1, functionBinding<_ZN16sysutil_cxmlutil11FixedMemory5BeginEi> },
	{ 0x40719C8C, functionBinding<_ZN16sysutil_cxmlutil11FixedMemory3EndEi> },
	{ 0x20957CD4, functionBinding<_ZN16sysutil_cxmlutil12PacketWriterC1EiiRN4cxml8DocumentE> },
} };

bool
RegisterHLELibs(
	PRXManager& manager) {

	if (manager.RegisterHLELibrary(sysutil) != PrxStatus::Success) return false;

	return true;
}
