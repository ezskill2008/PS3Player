#include <libPs3Core/Include/Crypt/KeyLoader.h>
#include <libPs3Core/Include/LibCore.h>
#include <libPs3Core/Include/IO/File.h>

#include <unordered_map>
#include <memory>
#include <sstream>

struct KeyId {
	uint32_t		type;
	uint16_t		revision;

	bool operator==(const KeyId& o) const {
		return type == o.type
			&& revision == o.revision;
	}
};

struct KeyIdHash {
	size_t operator()(const KeyId& key) const noexcept {
		return std::hash<uint32_t>{}(key.type)
			^ (std::hash<uint16_t>{}(key.revision) << 1);
	}
};

struct KeyStorage_T {
	using _MapType = std::unordered_map<KeyId, KeyValue, KeyIdHash>;
	_MapType	keyMap{};
};

bool
LpsLoadKeyStorage(
    const char* path,
    KeyStorage& storage) {
    if (!path)
        return false;

    FileHandle f{};
    if (!f.Open(path))
        return false;

    const size_t fileSize{ LpsGetFileSize(path) };
    if (fileSize == 0)
        return false;

    std::string data(fileSize, '\0');

    if (!LpsReadFileAt(
        f.Get(),
        0,
        reinterpret_cast<uint8_t*>(data.data()),
        fileSize)) {
        return false;
    }

    std::istringstream iss{ std::move(data) };
	std::string line{};
	KeyStorage_T::_MapType map{};

	while (std::getline(iss, line)) {
		const size_t hash{ line.find('#') };
		if (hash != std::string::npos) line.resize(hash);

		std::istringstream ls{ line };
		std::string type, rev, erk, riv;
		if (!(ls >> type)) continue;
		if (!(ls >> rev >> erk >> riv)) return false;

		KeyId id{};
		id.type = uint32_t(strtoul(type.c_str(), nullptr, 0));
		id.revision = uint16_t(strtoul(rev.c_str(), nullptr, 0));

		KeyValue value{};
		if (!LcParseHex(erk.c_str(), value.erk, 32) || !LcParseHex(riv.c_str(), value.riv, 16))
			return false;

		map[id] = value;
	}

	KeyStorage_T* temp{ new NOTHROW KeyStorage_T() };
	if (!temp) return false;

	temp->keyMap = std::move(map);
	storage = temp;

    return true;
}

void
LpsUnloadKeyStorage(
	KeyStorage& storage) {
	if (storage) {
		delete storage;
		storage = nullptr;
	}
}

bool
LpsGetKeyFromStorage(
	KeyStorage storage,
	uint32_t type,
	uint16_t revision,
	KeyValue& key) {
	if (!storage)
		return false;

	const KeyId id{ type, revision };
	const auto& item{ storage->keyMap.find(id) };
	if (item == storage->keyMap.end())
		return false;

	key = item->second;

	return true;
}
