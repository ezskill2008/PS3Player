#pragma once
#include <libPs3Core/Include/LibCore.h>

namespace cxml {
class Element {
public:
};

class Document {
public:
	Document() {
	}

	~Document() {
	}

	bool SetHeaderMagic(
		char const* magic) {
		return false;
	}

	bool CreateElement(
		char const* name,
		int32_t id,
		Element* outElemt) {
		return false;
	}

	bool Write(
		int (*writeFunc)(void const*, uint32_t, void*),
		void* userData) {
		return false;
	}

	bool CreateFromBuffer(
		void const* pBuffer,
		uint32_t nSize,
		bool) {
		return false;
	}

	Element* GetDocumentElement() {
		return nullptr;
	}

private:
};
}
