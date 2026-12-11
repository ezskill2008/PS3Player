#include <libPs3Core/Include/Crypt/AesCtr.h>

#include <Windows.h>
#include <bcrypt.h>
#include <zlib.h>

#include <algorithm>
#include <climits>
#include <cstring>
#include <new>
#include <vector>

#pragma comment(lib, "bcrypt.lib")

constexpr size_t KS_BATCH_BLOCKS{ 256 };

struct AesCtr_T {
	BCRYPT_ALG_HANDLE		alg{ nullptr };
	BCRYPT_KEY_HANDLE		key{ nullptr };
	std::vector<uint8_t>	keyObject;
	uint8_t					iv[AES_RIV_SIZE]{};
	uint64_t				pos{ 0 };
};

struct AesCbc_T {
	BCRYPT_ALG_HANDLE		alg{ nullptr };
	BCRYPT_KEY_HANDLE		key{ nullptr };
	std::vector<uint8_t>	keyObject;
	uint8_t					iv[AES_RIV_SIZE]{};
};

struct AesCbcCfb_T {
	BCRYPT_ALG_HANDLE		alg{ nullptr };
	BCRYPT_KEY_HANDLE		key{ nullptr };
	std::vector<uint8_t>	keyObject;
	uint8_t					iv[AES_RIV_SIZE]{};
};

namespace {
/* out = iv + add, 128-bit big endian */
void
addCounter(const uint8_t* iv, uint64_t add, uint8_t* out) {
	uint32_t carry{ 0 };
	for (int i{ AES_RIV_SIZE - 1 }; i >= 0; --i) {
		uint32_t sum{ static_cast<uint32_t>(iv[i]) + static_cast<uint32_t>(add & 0xFF) + carry };
		out[i] = static_cast<uint8_t>(sum & 0xFF);
		carry = sum >> 8;
		add >>= 8;
	}
}

void
incCounter(uint8_t* c) {
	for (int i{ AES_RIV_SIZE - 1 }; i >= 0; --i) {
		if (++c[i] != 0)
			break;
	}
}

bool
cryptAt(AesCtr_T* ctx, uint64_t offset, 
	const uint8_t* in, 
	uint8_t* out, size_t size) {
	if (size == 0)
		return true;

	uint8_t counters[KS_BATCH_BLOCKS * AES_BLOCK_SIZE];
	uint8_t keystream[KS_BATCH_BLOCKS * AES_BLOCK_SIZE];

	uint64_t block{ offset / AES_BLOCK_SIZE };
	size_t skip{ static_cast<size_t>(offset % AES_BLOCK_SIZE) };

	uint8_t counter[AES_RIV_SIZE];
	addCounter(ctx->iv, block, counter);

	while (size > 0) {
		size_t n{ std::min(size, KS_BATCH_BLOCKS * AES_BLOCK_SIZE - skip) };
		size_t blocks{ (skip + n + AES_BLOCK_SIZE - 1) / AES_BLOCK_SIZE };

		for (size_t i{ 0 }; i < blocks; ++i) {
			std::memcpy(counters + i * AES_BLOCK_SIZE, counter, AES_BLOCK_SIZE);
			incCounter(counter);
		}

		ULONG written{ 0 };
		NTSTATUS st{ BCryptEncrypt(
			ctx->key,
			counters, static_cast<ULONG>(blocks * AES_BLOCK_SIZE),
			nullptr, nullptr, 0,
			keystream, static_cast<ULONG>(blocks * AES_BLOCK_SIZE),
			&written, 0) };
		if (!BCRYPT_SUCCESS(st) || written != blocks * AES_BLOCK_SIZE)
			return false;

		const uint8_t* ks{ keystream + skip };
		size_t i{ 0 };
		for (; i + 8 <= n; i += 8) {
			uint64_t a{ 0 }, b{ 0 };
			std::memcpy(&a, in + i, 8);
			std::memcpy(&b, ks + i, 8);
			a ^= b;
			std::memcpy(out + i, &a, 8);
		}
		for (; i < n; ++i)
			out[i] = in[i] ^ ks[i];

		in += n;
		out += n;
		size -= n;
		skip = 0;
	}
	return true;
}
} // namespace

/* ---- context ---- */

bool
LpsAesCtrCreate(
	const KeyValue& kv, 
	AesCtr& ctx, 
	uint32_t keyBits) {
	ctx = nullptr;

	if (keyBits != 128 && keyBits != 256)
		return false;

	AesCtr_T* c{ new (std::nothrow) AesCtr_T{} };
	if (!c)
		return false;

	std::memcpy(c->iv, kv.riv, AES_RIV_SIZE);

	bool ok{ false };
	do {
		if (!BCRYPT_SUCCESS(BCryptOpenAlgorithmProvider(&c->alg, BCRYPT_AES_ALGORITHM, nullptr, 0)))
			break;

		if (!BCRYPT_SUCCESS(BCryptSetProperty(
			c->alg, BCRYPT_CHAINING_MODE,
			reinterpret_cast<PUCHAR>(const_cast<wchar_t*>(BCRYPT_CHAIN_MODE_ECB)),
			sizeof(BCRYPT_CHAIN_MODE_ECB), 0)))
			break;

		DWORD objLen{ 0 };
		DWORD got{ 0 };
		if (!BCRYPT_SUCCESS(BCryptGetProperty(
			c->alg, BCRYPT_OBJECT_LENGTH,
			reinterpret_cast<PUCHAR>(&objLen), sizeof(objLen), &got, 0)))
			break;

		c->keyObject.resize(objLen);
		if (!BCRYPT_SUCCESS(BCryptGenerateSymmetricKey(
			c->alg, &c->key,
			c->keyObject.data(), objLen,
			const_cast<PUCHAR>(kv.erk), keyBits / 8, 0)))
			break;

		ok = true;
	} while (false);

	if (!ok) {
		if (c->key) BCryptDestroyKey(c->key);
		if (c->alg) BCryptCloseAlgorithmProvider(c->alg, 0);
		delete c;
		return false;
	}

	ctx = c;
	return true;
}

void
LpsAesCtrRelease(
	AesCtr& ctx) {
	if (!ctx)
		return;
	if (ctx->key) BCryptDestroyKey(ctx->key);
	if (ctx->alg) BCryptCloseAlgorithmProvider(ctx->alg, 0);
	SecureZeroMemory(ctx->keyObject.data(), ctx->keyObject.size());
	delete ctx;
	ctx = nullptr;
}

bool 
LpsAesCtrSeek(
	AesCtr ctx, 
	uint64_t offset) {
	if (!ctx)
		return false;
	ctx->pos = offset;
	return true;
}

uint64_t
LpsAesCtrTell(
	AesCtr ctx) {
	return ctx ? ctx->pos : 0;
}

/* ---- decrypt ---- */

bool
LpsAesCtrDecrypt(
	AesCtr ctx, 
	const void* in, 
	void* out, 
	size_t size) {
	if (!ctx || (size && (!in || !out)))
		return false;
	if (!cryptAt(ctx, ctx->pos,
		static_cast<const uint8_t*>(in), static_cast<uint8_t*>(out), size))
		return false;
	ctx->pos += size;
	return true;
}

bool 
LpsAesCtrDecryptAt(
	AesCtr ctx, 
	uint64_t offset, 
	const void* in, 
	void* out, 
	size_t size) {
	if (!ctx || (size && (!in || !out)))
		return false;
	return cryptAt(ctx, offset,
		static_cast<const uint8_t*>(in), static_cast<uint8_t*>(out), size);
}

/* ---- zlib ---- */

bool
LpsInflate(
	const void* in, 
	size_t inSize, 
	void* out, 
	size_t outCapacity, 
	size_t& outSize) {
	outSize = 0;
	if (!in || !out)
		return false;

	z_stream zs{};
	if (inflateInit(&zs) != Z_OK)
		return false;

	zs.next_in = static_cast<Bytef*>(const_cast<void*>(in));
	zs.avail_in = static_cast<uInt>(std::min<size_t>(inSize, UINT_MAX));
	zs.next_out = static_cast<Bytef*>(out);
	zs.avail_out = static_cast<uInt>(std::min<size_t>(outCapacity, UINT_MAX));

	int rc{ inflate(&zs, Z_FINISH) };
	outSize = static_cast<size_t>(zs.total_out);
	inflateEnd(&zs);
	return rc == Z_STREAM_END;
}

bool
LpsAesCtrDecryptInflate(
	AesCtr ctx, 
	uint64_t offset,
	const void* in, 
	size_t inSize,
	void* out, 
	size_t outCapacity, 
	size_t& outSize) {
	outSize = 0;
	if (!ctx || !in || !out)
		return false;

	constexpr size_t CHUNK{ 64 * 1024 };
	std::vector<uint8_t> tmp(CHUNK);

	z_stream zs{};
	if (inflateInit(&zs) != Z_OK)
		return false;

	zs.next_out = static_cast<Bytef*>(out);
	zs.avail_out = static_cast<uInt>(std::min<size_t>(outCapacity, UINT_MAX));

	const uint8_t* src{ static_cast<const uint8_t*>(in) };
	size_t done{ 0 };
	int rc{ Z_OK };

	while (rc != Z_STREAM_END) {
		if (zs.avail_in == 0) {
			if (done == inSize)
				break;	// truncated stream
			size_t n{ std::min(CHUNK, inSize - done) };
			if (!cryptAt(ctx, offset + done, src + done, tmp.data(), n))
				break;
			done += n;
			zs.next_in = tmp.data();
			zs.avail_in = static_cast<uInt>(n);
		}
		rc = inflate(&zs, Z_NO_FLUSH);
		if (rc != Z_OK && rc != Z_STREAM_END)
			break;	// error, or output buffer full (Z_BUF_ERROR)
	}

	outSize = static_cast<size_t>(zs.total_out);
	inflateEnd(&zs);
	return rc == Z_STREAM_END;
}

/* ---- AES-CBC ---- */

bool
LpsAesCbcCreate(
	const KeyValue& kv, 
	AesCbc& ctx, 
	uint32_t keyBits) {
	ctx = nullptr;

	if (keyBits != 128 && keyBits != 256)
		return false;

	AesCbc_T* c{ new (std::nothrow) AesCbc_T{} };
	if (!c)
		return false;

	std::memcpy(c->iv, kv.riv, AES_RIV_SIZE);

	bool ok{ false };
	do {
		if (!BCRYPT_SUCCESS(BCryptOpenAlgorithmProvider(&c->alg, BCRYPT_AES_ALGORITHM, nullptr, 0)))
			break;

		if (!BCRYPT_SUCCESS(BCryptSetProperty(
			c->alg, BCRYPT_CHAINING_MODE,
			reinterpret_cast<PUCHAR>(const_cast<wchar_t*>(BCRYPT_CHAIN_MODE_CBC)),
			sizeof(BCRYPT_CHAIN_MODE_CBC), 0)))
			break;

		DWORD objLen{ 0 };
		DWORD got{ 0 };
		if (!BCRYPT_SUCCESS(BCryptGetProperty(
			c->alg, BCRYPT_OBJECT_LENGTH,
			reinterpret_cast<PUCHAR>(&objLen), sizeof(objLen), &got, 0)))
			break;

		c->keyObject.resize(objLen);
		if (!BCRYPT_SUCCESS(BCryptGenerateSymmetricKey(
			c->alg, &c->key,
			c->keyObject.data(), objLen,
			const_cast<PUCHAR>(kv.erk), keyBits / 8, 0)))
			break;

		ok = true;
	} while (false);

	if (!ok) {
		if (c->key) BCryptDestroyKey(c->key);
		if (c->alg) BCryptCloseAlgorithmProvider(c->alg, 0);
		delete c;
		return false;
	}

	ctx = c;
	return true;
}

void
LpsAesCbcRelease(
	AesCbc& ctx) {
	if (!ctx)
		return;
	if (ctx->key) BCryptDestroyKey(ctx->key);
	if (ctx->alg) BCryptCloseAlgorithmProvider(ctx->alg, 0);
	SecureZeroMemory(ctx->keyObject.data(), ctx->keyObject.size());
	delete ctx;
	ctx = nullptr;
}

bool
LpsAesCbcDecrypt(
	AesCbc ctx, 
	const uint8_t* iv, 
	const void* in, 
	void* out, 
	size_t size) {
	if (!ctx || !in || !out)
		return false;
	if (size == 0)
		return true;
	if ((size % AES_BLOCK_SIZE) != 0)
		return false;

	// BCrypt updates the IV buffer while chaining, so work on a copy.
	uint8_t chain[AES_RIV_SIZE];
	std::memcpy(chain, iv ? iv : ctx->iv, AES_RIV_SIZE);

	const uint8_t* src{ static_cast<const uint8_t*>(in) };
	uint8_t* dst{ static_cast<uint8_t*>(out) };

	// BCrypt takes ULONG sizes, so split huge buffers. The last ciphertext
	// block of each piece becomes the IV of the next one. Save it before
	// decrypting, as in-place decrypt overwrites it.
	constexpr size_t MAX_PIECE{ 0x40000000 };	// multiple of 16

	while (size > 0) {
		size_t n{ std::min(size, MAX_PIECE) };

		uint8_t nextIv[AES_RIV_SIZE];
		std::memcpy(nextIv, src + n - AES_BLOCK_SIZE, AES_BLOCK_SIZE);

		ULONG written{ 0 };
		NTSTATUS st{ BCryptDecrypt(
			ctx->key,
			const_cast<PUCHAR>(src), static_cast<ULONG>(n),
			nullptr,
			chain, AES_RIV_SIZE,
			dst, static_cast<ULONG>(n),
			&written, 0) };
		if (!BCRYPT_SUCCESS(st) || written != n)
			return false;

		std::memcpy(chain, nextIv, AES_RIV_SIZE);
		src += n;
		dst += n;
		size -= n;
	}

	return true;
}

/* ---- AES-128 CBC-CFB ---- */

bool
LpsAesCbcCfbCreate(
	const KeyValue& kv,
	AesCbcCfb& ctx) {
	ctx = nullptr;

	AesCbcCfb_T* c{ new (std::nothrow) AesCbcCfb_T{} };
	if (!c)
		return false;

	std::memcpy(c->iv, kv.riv, AES_RIV_SIZE);

	bool ok{ false };
	do {
		if (!BCRYPT_SUCCESS(BCryptOpenAlgorithmProvider(&c->alg, BCRYPT_AES_ALGORITHM, nullptr, 0)))
			break;

		// Raw block cipher, the chaining is done by hand below.
		if (!BCRYPT_SUCCESS(BCryptSetProperty(
			c->alg, BCRYPT_CHAINING_MODE,
			reinterpret_cast<PUCHAR>(const_cast<wchar_t*>(BCRYPT_CHAIN_MODE_ECB)),
			sizeof(BCRYPT_CHAIN_MODE_ECB), 0)))
			break;

		DWORD objLen{ 0 };
		DWORD got{ 0 };
		if (!BCRYPT_SUCCESS(BCryptGetProperty(
			c->alg, BCRYPT_OBJECT_LENGTH,
			reinterpret_cast<PUCHAR>(&objLen), sizeof(objLen), &got, 0)))
			break;

		c->keyObject.resize(objLen);
		if (!BCRYPT_SUCCESS(BCryptGenerateSymmetricKey(
			c->alg, &c->key,
			c->keyObject.data(), objLen,
			const_cast<PUCHAR>(kv.erk), 16, 0)))
			break;

		ok = true;
	} while (false);

	if (!ok) {
		if (c->key) BCryptDestroyKey(c->key);
		if (c->alg) BCryptCloseAlgorithmProvider(c->alg, 0);
		delete c;
		return false;
	}

	ctx = c;
	return true;
}

void
LpsAesCbcCfbRelease(
	AesCbcCfb& ctx) {
	if (!ctx)
		return;
	if (ctx->key) BCryptDestroyKey(ctx->key);
	if (ctx->alg) BCryptCloseAlgorithmProvider(ctx->alg, 0);
	SecureZeroMemory(ctx->keyObject.data(), ctx->keyObject.size());
	delete ctx;
	ctx = nullptr;
}

bool
LpsAesCbcCfbDecrypt(
	AesCbcCfb ctx,
	const uint8_t* iv,
	const void* in,
	void* out,
	size_t size) {
	if (!ctx || (size && (!in || !out)))
		return false;
	if (size == 0)
		return true;

	uint8_t chain[AES_RIV_SIZE];
	std::memcpy(chain, iv ? iv : ctx->iv, AES_RIV_SIZE);

	const uint8_t* src{ static_cast<const uint8_t*>(in) };
	uint8_t* dst{ static_cast<uint8_t*>(out) };

	uint8_t ksIn[KS_BATCH_BLOCKS * AES_BLOCK_SIZE];
	uint8_t ks[KS_BATCH_BLOCKS * AES_BLOCK_SIZE];

	while (size > 0) {
		size_t n{ std::min(size, KS_BATCH_BLOCKS * AES_BLOCK_SIZE) };
		size_t blocks{ (n + AES_BLOCK_SIZE - 1) / AES_BLOCK_SIZE };

		// Keystream inputs: chain, C0, C1, ... (ciphertext is known up front,
		// so all blocks can be encrypted in one call).
		std::memcpy(ksIn, chain, AES_BLOCK_SIZE);
		if (blocks > 1)
			std::memcpy(ksIn + AES_BLOCK_SIZE, src, (blocks - 1) * AES_BLOCK_SIZE);

		// Next chain value = last full ciphertext block. Save it before the
		// XOR below, as in-place decrypt overwrites it. A partial block can
		// only be the final one, so no chain is needed after it.
		if (n % AES_BLOCK_SIZE == 0)
			std::memcpy(chain, src + n - AES_BLOCK_SIZE, AES_BLOCK_SIZE);

		ULONG written{ 0 };
		NTSTATUS st{ BCryptEncrypt(
			ctx->key,
			ksIn, static_cast<ULONG>(blocks * AES_BLOCK_SIZE),
			nullptr, nullptr, 0,
			ks, static_cast<ULONG>(blocks * AES_BLOCK_SIZE),
			&written, 0) };
		if (!BCRYPT_SUCCESS(st) || written != blocks * AES_BLOCK_SIZE)
			return false;

		size_t i{ 0 };
		for (; i + 8 <= n; i += 8) {
			uint64_t a{ 0 }, b{ 0 };
			std::memcpy(&a, src + i, 8);
			std::memcpy(&b, ks + i, 8);
			a ^= b;
			std::memcpy(dst + i, &a, 8);
		}
		for (; i < n; ++i)
			dst[i] = src[i] ^ ks[i];

		src += n;
		dst += n;
		size -= n;
	}

	return true;
}
