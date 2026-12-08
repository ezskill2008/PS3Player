#include <libPs3Core/Include/Loader/ParsePUP.h>
#include <libPs3Core/Include/IO/File.h>
#include <libPs3Core/Include/IO/StreamReader.h>

#include <memory>
#include <vector>

typedef struct PupFile_T {
	std::unique_ptr<uint8_t[]>		buffer{};
	uint64_t						bufferSize{};
	ScePupHeader					hdr{};
	std::vector<ScePupSegmentEntry>	entries{};
} PupFile_T;

bool
LpsPupLoadFile(
	const char* file,
	PupFile& pup) {
	if (!(file && LpsGetFileSize(file) > 0)) return false;
	
	FileHandle f{};
	if (!f.Open(file)) return false;

	uint64_t fileSize{ LpsGetFileSize(file) };
	std::unique_ptr<uint8_t[]> buffer{ std::make_unique<uint8_t[]>(fileSize) };
	if (!buffer.get()) return false;

	if (!LpsReadFileAt(f.Get(), 0, buffer.get(), fileSize)) return false;

	f.Close();

	PupFile_T* temp{ new NOTHROW PupFile_T() };
	if (!temp) return false;

	const char* kMagic{ "SCEUF\0\0\0" };
	
	StreamReader reader{ buffer.get(), fileSize };
	if (!reader.ValidateBytes(reinterpret_cast<const uint8_t*>(&kMagic[0]), 7))
		return false;

	ScePupHeader& hdr{ temp->hdr };

	reader.SetPosition(0);
	reader.ReadBytes(reinterpret_cast<uint8_t*>(&hdr.magic[0]), 7);
	hdr.formatFlag = reader.Read8();
	hdr.packageVersion = reader.Read64Be();
	hdr.imageVersion = reader.Read64Be();
	hdr.segmentNum = reader.Read64Be();
	hdr.fileOffset = reader.Read64Be();
	hdr.fileSize = reader.Read64Be();

	const uint32_t segNum{ static_cast<uint32_t>(temp->hdr.segmentNum) };
	temp->entries.resize(segNum);

	for (uint32_t i{ 0 }; i < segNum;++i) {
		ScePupSegmentEntry& entry{ temp->entries[i] };

		entry.id = reader.Read64Be();
		entry.offset = reader.Read64Be();
		entry.size = reader.Read64Be();
		entry.signAlgorithm = reader.Read32Be();
		entry.padding = reader.Read32Be();
	}

	buffer.swap(temp->buffer);
	temp->bufferSize = fileSize;

	pup = temp;

	return true;
}

void
LpsPupReleaseFile(
	PupFile& pup) {
	if (!pup) return;
	delete pup;
}

bool
LpsPupGetSegment(
	PupFile pup,
	SegmentId id,
	ScePupSegmentEntry& entry,
	uint8_t*& segmentMemory) {
	if (!pup || segmentMemory) return false;

	for (const auto& e : pup->entries) {
		if (e.id == static_cast<uint64_t>(id)) {
			entry = e;
		}
	}

	if (!entry.offset) return false;

	segmentMemory = pup->buffer.get() + entry.offset;

	return true;
}
