#include <PS3Player/Prx/libsysutil.h>
#include <PS3Player/Emu/Process.h>

#include <deque>
#include <mutex>

struct callbackData {
	uint32_t func{ 0 };		// guest OPD address
	uint32_t userData{ 0 };
};

struct sysutilEvent {
	uint64_t status{ 0 };
	uint64_t param{ 0 };
};

callbackData				gCallbackSlots[4]{};
std::deque<sysutilEvent>	gEvents{};
std::mutex					gEventLock{};

void
pushSysutilEvent(uint64_t status, uint64_t param) {
	std::lock_guard lock{ gEventLock };
	gEvents.push_back({ status, param });
}

int
cellSysutilCheckCallback(PPUThread& thread) {
	std::deque<sysutilEvent> events{};
	{
		std::lock_guard lock{ gEventLock };
		events.swap(gEvents);
	}

	for (const sysutilEvent& event : events) {
		for (const callbackData& cb : gCallbackSlots) {
			if (!cb.func) continue;

			thread.reg.gpr[5] = cb.userData;	// third argument
			uint64_t result{ 0 };
			if (!thread.process->CallGuest(thread, cb.func, event.status, event.param, result))
				return CELL_OK;		// the thread stopped inside the callback
		}
	}

	return CELL_OK;
}

int
cellSysutilRegisterCallback(
	PPUThread& thread,
	int32_t slot,
	void* callback,
	void* userData) {
	printf("cellSysutilRegisterCallback(slot: %i, callback:%08X, userData:%08X)\n",
		slot, thread.guestMem->ToGuest(callback), thread.guestMem->ToGuest(userData));

	if (slot < 0 || slot > 3) return CELL_EINVAL;

	gCallbackSlots[slot] = callbackData{
		thread.guestMem->ToGuest(callback),
		thread.guestMem->ToGuest(userData)
	};

	return CELL_OK;
}

int
cellSysutilRegisterCallbackDispatcher(
	PPUThread& thread, 
	uint32_t eventCode, 
	void* callback) {
	return stubReturningOk("cellSysutilRegisterCallbackDispatcher");
}

int
cellSysutilGetSystemParamInt(
	PPUThread& thread,
	int32_t id,
	be<int32_t>* value) {

	printf("cellSysutilGetSystemParamInt(id: %i)\n", id);

	switch (id) {
	case SYSUTIL_SYSTEMPARAM_ID_LANG: {
		*value = SYSUTIL_LANG_ENGLISH_US;
	} break;
	default: return CELL_EINVAL;
	}

	return CELL_OK;
}

int
cellSysutilPacketBegin(
	PPUThread& thread) {
	return stubReturningOk("cellSysutilPacketBegin");
}

int
cellSysutilPacketWrite(
	PPUThread& thread) {
	return stubReturningOk("cellSysutilPacketWrite");
}

int
cellSysutilPacketEnd(
	PPUThread& thread) {
	return stubReturningOk("cellSysutilPacketEnd");
}

int
cellSysutilPacketRead(
	PPUThread& thread) {
	return stubReturningOk("cellSysutilPacketRead");
}

int
cellSysutilEnableBgmPlayback(
	PPUThread& thread) {
	return stubReturningOk("cellSysutilEnableBgmPlayback");
}

int
_ZN4cxml8DocumentC1Ev(
	PPUThread& thread) {
	return stubReturningOk("_ZN4cxml8DocumentC1Ev");
}

int
_ZN4cxml8Document14SetHeaderMagicEPKc(
	PPUThread& thread) {
	return stubReturningOk("_ZN4cxml8Document14SetHeaderMagicEPKc");
}

int
_ZN4cxml8Document13CreateElementEPKciPNS_7ElementE(
	PPUThread& thread) {
	return stubReturningOk("_ZN4cxml8Document13CreateElementEPKciPNS_7ElementE");
}

int
_ZN4cxml8Document5WriteEPFiPKvjPvES3_(
	PPUThread& thread) {
	return stubReturningOk("_ZN4cxml8Document5WriteEPFiPKvjPvES3_");
}

int
_ZN4cxml8DocumentD1Ev(
	PPUThread& thread) {
	return stubReturningOk("_ZN4cxml8DocumentD1Ev");
}

int
_ZN4cxml8Document16CreateFromBufferEPKvjb(
	PPUThread& thread) {
	return stubReturningOk("_ZN4cxml8Document16CreateFromBufferEPKvjb");
}

int
_ZN4cxml8Document18GetDocumentElementEv(
	PPUThread& thread) {
	return stubReturningOk("_ZN4cxml8Document18GetDocumentElementEv");
}

int
_ZN8cxmlutil6GetIntERKN4cxml7ElementEPKcPi(
	PPUThread& thread) {
	return stubReturningOk("_ZN8cxmlutil6GetIntERKN4cxml7ElementEPKcPi");
}

int
_ZN8cxmlutil7GetFileERKN4cxml7ElementEPKcPNS0_4FileE(
	PPUThread& thread) {
	return stubReturningOk("_ZN8cxmlutil7GetFileERKN4cxml7ElementEPKcPNS0_4FileE");
}

int
_ZN8cxmlutil9GetStringERKN4cxml7ElementEPKcPS5_Pj(
	PPUThread& thread) {
	return stubReturningOk("_ZN8cxmlutil9GetStringERKN4cxml7ElementEPKcPS5_Pj");
}

int
_ZN16sysutil_cxmlutil11FixedMemory5BeginEi(
	PPUThread& thread) {
	return stubReturningOk("_ZN16sysutil_cxmlutil11FixedMemory5BeginEi");
}

int
_ZN16sysutil_cxmlutil11FixedMemory3EndEi(
	PPUThread& thread) {
	return stubReturningOk("_ZN16sysutil_cxmlutil11FixedMemory3EndEi");
}

int
_ZN16sysutil_cxmlutil12PacketWriterC1EiiRN4cxml8DocumentE(
	PPUThread& thread) {
	return stubReturningOk("_ZN16sysutil_cxmlutil12PacketWriterC1EiiRN4cxml8DocumentE");
}
