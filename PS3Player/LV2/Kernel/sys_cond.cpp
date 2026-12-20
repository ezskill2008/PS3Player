#include <PS3Player/LV2/Kernel/sys_cond.h>

struct conditionVariable {
	std::condition_variable	cv{};
	uint32_t				mtxId{};
	char					name[8]{};
};

std::unordered_map<uint32_t, std::shared_ptr<conditionVariable>>	gConds{};
std::mutex															gMtx{};
uint32_t															gNextId{ 1 };

int
sys_cond_create(
	PPUThread& thread,
	ptr_t<sys_cond_t> cond_id,
	sys_mutex_t mutex_id,
	ptr_t<sys_cond_attribute_t> attr) {
	if (!(cond_id.guestAddr && attr.guestAddr)) return CELL_EINVAL;
	if (mutex_id == 0) return CELL_EINVAL;

	GuestMem& mem{ *thread.guestMem };
	if (!mem.IsCommitted(attr.guestAddr, attr.ptrSize)) return CELL_EACCES;
	if (!mem.IsCommitted(cond_id.guestAddr, cond_id.ptrSize)) return CELL_EACCES;

	auto cond{ std::make_shared<conditionVariable>() };
	cond->mtxId = mutex_id;

	std::lock_guard lock{ gMtx };

	const uint32_t id{ gNextId };
	gConds[gNextId] = cond;

	mem.Write32(cond_id.guestAddr, id);

	return CELL_OK;
}
