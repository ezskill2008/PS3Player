#pragma once
#include <PS3Player/Emu/PPU/PPU.h>

#define SYSUTIL_SYSTEMPARAM_ID_LANG                             0x0111
#define SYSUTIL_SYSTEMPARAM_ID_ENTER_BUTTON_ASSIGN              0x0112
#define SYSUTIL_SYSTEMPARAM_ID_NICKNAME                         0x0113
#define SYSUTIL_SYSTEMPARAM_ID_DATE_FORMAT                      0x0114
#define SYSUTIL_SYSTEMPARAM_ID_TIME_FORMAT                      0x0115
#define SYSUTIL_SYSTEMPARAM_ID_TIMEZONE                         0x0116
#define SYSUTIL_SYSTEMPARAM_ID_SUMMERTIME                       0x0117
#define SYSUTIL_SYSTEMPARAM_ID_GAME_PARENTAL_LEVEL              0x0121
#define SYSUTIL_SYSTEMPARAM_ID_GAME_PARENTAL_LEVEL0_RESTRICT    0x0123
#define SYSUTIL_SYSTEMPARAM_ID_INTERNET_BROWSER_START_RESTRICT  0x0125
#define SYSUTIL_SYSTEMPARAM_ID_CURRENT_USERNAME                 0x0131
#define SYSUTIL_SYSTEMPARAM_ID_CURRENT_USER_HAS_NP_ACCOUNT      0x0141
#define SYSUTIL_SYSTEMPARAM_ID_CAMERA_PLFREQ                    0x0151
#define SYSUTIL_SYSTEMPARAM_ID_PAD_RUMBLE                       0x0152
#define SYSUTIL_SYSTEMPARAM_ID_KEYBOARD_TYPE                    0x0153
#define SYSUTIL_SYSTEMPARAM_ID_JAPANESE_KEYBOARD_ENTRY_METHOD   0x0154
#define SYSUTIL_SYSTEMPARAM_ID_CHINESE_KEYBOARD_ENTRY_METHOD    0x0155
#define SYSUTIL_SYSTEMPARAM_ID_PAD_AUTOOFF                      0x0156
#define SYSUTIL_SYSTEMPARAM_ID_MAGNETOMETER                     0x0157

#define SYSUTIL_SYSTEMPARAM_NICKNAME_SIZE                       128
#define SYSUTIL_SYSTEMPARAM_CURRENT_USERNAME_SIZE               64

#define SYSUTIL_LANG_JAPANESE           0   // Japanese 
#define SYSUTIL_LANG_ENGLISH_US         1   // English (United States) 
#define SYSUTIL_LANG_FRENCH             2   // French 
#define SYSUTIL_LANG_SPANISH            3   // Spanish 
#define SYSUTIL_LANG_GERMAN             4   // German 
#define SYSUTIL_LANG_ITALIAN            5   // Italian 
#define SYSUTIL_LANG_DUTCH              6   // Dutch 
#define SYSUTIL_LANG_PORTUGUESE_PT      7   // Portuguese (Portugal) 
#define SYSUTIL_LANG_RUSSIAN            8   // Russian 
#define SYSUTIL_LANG_KOREAN             9   // Korean 
#define SYSUTIL_LANG_CHINESE_T          10  // Chinese (traditional) 
#define SYSUTIL_LANG_CHINESE_S          11  // Chinese (simplified) 
#define SYSUTIL_LANG_FINNISH            12  // Finnish 
#define SYSUTIL_LANG_SWEDISH            13  // Swedish 
#define SYSUTIL_LANG_DANISH             14  // Danish 
#define SYSUTIL_LANG_NORWEGIAN          15  // Norwegian 
#define SYSUTIL_LANG_POLISH             16  // Polish 
#define SYSUTIL_LANG_PORTUGUESE_BR      17  // Portuguese (Brazil) 
#define SYSUTIL_LANG_ENGLISH_GB         18  // English (United Kingdom) 
#define SYSUTIL_LANG_TURKISH            19  // Turkish 

typedef void (*sysutilCallback)(uint64_t status, uint64_t param, void* usrdata);

int cellSysutilCheckCallback(
	PPUThread& thread);

int cellSysutilRegisterCallback(
	PPUThread& thread,
	int32_t slot,
	void* callback,
	void* userData);

int cellSysutilRegisterCallbackDispatcher(
	PPUThread& thread,
	uint32_t eventCode,
	void* callback);

int cellSysutilGetSystemParamInt(
	PPUThread& thread,
	int32_t id,
	be<int32_t>* value);

int cellSysutilPacketBegin(
	PPUThread& thread);

int cellSysutilPacketWrite(
	PPUThread& thread);

int cellSysutilPacketEnd(
	PPUThread& thread);

int cellSysutilPacketRead(
	PPUThread& thread);

int cellSysutilEnableBgmPlayback(
	PPUThread& thread);

int _ZN4cxml8DocumentC1Ev(
	PPUThread& thread);

int _ZN4cxml8Document14SetHeaderMagicEPKc(
	PPUThread& thread);

int _ZN4cxml8Document13CreateElementEPKciPNS_7ElementE(
	PPUThread& thread);

int _ZN4cxml8Document5WriteEPFiPKvjPvES3_(
	PPUThread& thread);

int _ZN4cxml8DocumentD1Ev(
	PPUThread& thread);

int _ZN4cxml8Document16CreateFromBufferEPKvjb(
	PPUThread& thread);

int _ZN4cxml8Document18GetDocumentElementEv(
	PPUThread& thread);

int _ZN8cxmlutil6GetIntERKN4cxml7ElementEPKcPi(
	PPUThread& thread);

int _ZN8cxmlutil7GetFileERKN4cxml7ElementEPKcPNS0_4FileE(
	PPUThread& thread);

int _ZN8cxmlutil9GetStringERKN4cxml7ElementEPKcPS5_Pj(
	PPUThread& thread);

int _ZN16sysutil_cxmlutil11FixedMemory5BeginEi(
	PPUThread& thread);

int _ZN16sysutil_cxmlutil11FixedMemory3EndEi(
	PPUThread& thread);

int _ZN16sysutil_cxmlutil12PacketWriterC1EiiRN4cxml8DocumentE(
	PPUThread& thread);
