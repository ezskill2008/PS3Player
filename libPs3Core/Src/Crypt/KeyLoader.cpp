#include <libPs3Core/Include/Crypt/KeyLoader.h>
#include <libPs3Core/Include/LibCore.h>
#include <libPs3Core/Include/IO/File.h>

#include <unordered_map>
#include <memory>
#include <sstream>

struct KeyId {
	KeyCategory		category;
	uint32_t		type;
	uint16_t		revision;

	bool operator==(const KeyId& o) const {
		return category == o.category
			&& type == o.type
			&& revision == o.revision;
	}
};

struct KeyIdHash {
	size_t operator()(const KeyId& key) const noexcept {
		size_t h{ static_cast<size_t>(key.category) };
		h = h * 0x9E3779B97F4A7C15ull + key.type;
		h = h * 0x9E3779B97F4A7C15ull + key.revision;
		return h;
	}
};

struct KeyStorage_T {
	using _MapType = std::unordered_map<KeyId, KeyValue, KeyIdHash>;
	_MapType	keyMap{};
};

bool
parseCategory(const std::string& s, KeyCategory& out) {
	std::string u{ s };
	for (char& c : u) c = static_cast<char>(toupper(static_cast<unsigned char>(c)));

	if (u == "SELF")  out = KeyCategory::Self;
	else if (u == "PKG")   out = KeyCategory::Pkg;
	else if (u == "RVK")   out = KeyCategory::Rvk;
	else if (u == "SPP")   out = KeyCategory::Spp;
	else if (u == "OTHER") out = KeyCategory::Other;
	else return false;
	return true;
}

bool
parseUInt(const std::string& s, uint32_t& out) {
	if (s == "-") { out = 0; return true; }   // "unused" marker
	char* end{};
	const unsigned long v{ strtoul(s.c_str(), &end, 0) };
	if (end == s.c_str() || *end != '\0') return false;
	out = static_cast<uint32_t>(v);
	return true;
}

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
		std::string cat, type, rev, erk, riv;
		if (!(ls >> cat)) continue;                       // blank/comment line
		if (!(ls >> type >> rev >> erk >> riv)) return false;

		KeyId id{};
		uint32_t t{}, r{};
		if (!parseCategory(cat, id.category)) return false;
		if (!parseUInt(type, t) || !parseUInt(rev, r))    return false;
		if (r > 0xFFFF) return false;
		id.type = t;
		id.revision = static_cast<uint16_t>(r);

		KeyValue value{};
		if (!LcParseHex(erk.c_str(), value.erk, 32) ||
			!LcParseHex(riv.c_str(), value.riv, 16))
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
	KeyCategory category,
	uint32_t type,
	uint16_t revision,
	KeyValue& key) {
	if (!storage)
		return false;

	const KeyId id{ category, type, revision };
	const auto& item{ storage->keyMap.find(id) };
	if (item == storage->keyMap.end())
		return false;

	key = item->second;

	return true;
}
