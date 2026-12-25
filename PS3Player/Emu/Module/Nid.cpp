#include <PS3Player/Emu/Module/Nid.h>

#include <libPs3Core/Include/IO/File.h>

#include <unordered_map>
#include <memory>

FileHandle									gNidsTxt{};
std::unordered_map<uint32_t, std::string>	gNidMap{};

#include <charconv>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

std::unordered_map<uint32_t, std::string>
parseNids(const std::vector<uint8_t>& data) {
	std::unordered_map<uint32_t, std::string> names{};
	std::istringstream input{ std::string{ data.begin(), data.end() } };
	std::string line{};

	while (std::getline(input, line)) {
		std::istringstream fields{ line };
		std::string nidText{};
		std::string name{};
		if (!(fields >> nidText >> name)) continue;	// blank or incomplete line

		const size_t skip{ nidText.starts_with("0x") || nidText.starts_with("0X") ? 2u : 0u };
		const char* end{ nidText.data() + nidText.size() };

		uint32_t nid{ 0 };
		const auto [ptr, ec] { std::from_chars(nidText.data() + skip, end, nid, 16) };
		if (ec != std::errc{} || ptr != end) continue;	// not a valid NID

		names.try_emplace(nid, std::move(name));
	}

	return names;
}

void
parseNidsTxt() {
	gNidMap.insert({
	{ 0xBC9A0086, "module_start" },
	{ 0xAB779874, "module_stop" },
	{ 0x3AB9A95E, "module_exit" },
	{ 0x0D10FD3F, "module_prologue" },
	{ 0x330F7005, "module_epilogue" } });

	uint64_t fileSize{ LpsGetFileSize("C:\\Code\\PS3Player\\nids.txt") };
	std::vector<uint8_t> data{};
	data.resize(fileSize);

	if (!LpsReadFileAt(gNidsTxt.Get(), 0, data.data(), fileSize)) return;

	gNidMap = parseNids(data);
}

std::string
GetNidName(uint32_t nid) {
	if (!gNidsTxt.Get()) {
		if (!gNidsTxt.Open("C:\\Code\\PS3Player\\nids.txt"))
			printf("Failed to open nids.txt!\n");

		parseNidsTxt();
	}

	const auto& pair{ gNidMap.find(nid) };

	if (pair != gNidMap.end()) return pair->second;

	return "<unknown>";
}
