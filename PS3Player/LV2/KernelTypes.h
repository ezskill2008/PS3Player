#pragma once
#include <libPs3Core/Include/CoreTypes.h>

#include <memory>
#include <unordered_map>

template<typename T>
class KernelObjectStorage {
public:
	constexpr static uint32_t kInvalidId{ 0 };

	KernelObjectStorage() = default;

	uint32_t Add(std::shared_ptr<T> obj) {
		const uint32_t id{ mNextId++ };
		mObjects[id] = obj;
		return id;
	}

	int Remove(uint32_t id) {
		return mObjects.erase(id) ? CELL_OK : CELL_ESRCH;
	}

	std::shared_ptr<T> Get(uint32_t id) const {
		const auto& pair{ mObjects.find(id) };
		if (pair == mObjects.end()) return {};
		return pair->second;
	}

private:
	std::unordered_map<uint32_t, std::shared_ptr<T>>	mObjects{};
	uint32_t											mNextId{ 1 };
};
