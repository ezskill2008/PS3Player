#pragma once
#include <libPs3Core/Include/LibCore.h>

class StreamReader {
public:
	StreamReader(uint8_t* start,
		uint64_t length)
		: mBase(start), mPtr(start), mLength(length) {
	}

	uint8_t Read8() {
		if (mPtr + sizeof(uint8_t) > mBase + mLength)
			return 0;

		uint8_t value{ *mPtr };
		mPtr += sizeof(uint8_t);
		return value;
	}

	uint16_t Read16Le() {
		if (mPtr + sizeof(uint16_t) > mBase + mLength)
			return 0;

		uint16_t value{ LcRead16(mPtr) };
		mPtr += sizeof(uint16_t);
		return value;
	}

	uint32_t Read32Le() {
		if (mPtr + sizeof(uint32_t) > mBase + mLength)
			return 0;

		uint32_t value{ LcRead32(mPtr) };
		mPtr += sizeof(uint32_t);
		return value;
	}

	uint64_t Read64Le() {
		if (mPtr + sizeof(uint64_t) > mBase + mLength)
			return 0;

		uint64_t value{ LcRead64(mPtr) };
		mPtr += sizeof(uint64_t);
		return value;
	}

	uint16_t Read16Be() {
		if (mPtr + sizeof(uint16_t) > mBase + mLength)
			return 0;

		uint16_t value{ LcRead16BE(mPtr) };
		mPtr += sizeof(uint16_t);
		return value;
	}

	uint32_t Read32Be() {
		if (mPtr + sizeof(uint32_t) > mBase + mLength)
			return 0;

		uint32_t value{ LcRead32BE(mPtr) };
		mPtr += sizeof(uint32_t);
		return value;
	}

	uint64_t Read64Be() {
		if (mPtr + sizeof(uint64_t) > mBase + mLength)
			return 0;

		uint64_t value{ LcRead64BE(mPtr) };
		mPtr += sizeof(uint64_t);
		return value;
	}

	void ReadBytes(uint8_t* out, uint64_t length) {
		if (mPtr + length > mBase + mLength)
			return;

		memcpy(out, mPtr, length);
		mPtr += length;
	}

	void Skip(uint64_t bytes) {
		if (mPtr + bytes > mBase + mLength)
			return;

		mPtr += bytes;
	}

	void SetPosition(uint64_t offset) {
		if (offset > mLength)
			return;

		mPtr = mBase + offset;
	}

	uint64_t GetPosition() {
		return mPtr - mBase;
	}

	bool ValidateBytes(const uint8_t* const checkBytes, uint64_t count) {
		if (mPtr + count > mBase + mLength)
			return false;

		for (uint64_t i{ 0 };i < count;++i) {
			if (mPtr[i] != checkBytes[i])
				return false;
		}

		mPtr += count;

		return true;
	}

	uint8_t* GetPtr() {
		return mPtr;
	}

private:
	uint8_t* const	mBase{};
	uint8_t*		mPtr{};
	uint64_t		mLength{};
};
