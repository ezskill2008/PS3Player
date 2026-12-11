#pragma once
#include <libPs3Core/Include/CoreTypes.h>

/*
DecryptAes.h
A minimalist AES-CTR decryptor with optional zlib inflate.
AES is done through bcrypt (CNG), compression through zlib.
Memory only: no file or key loading in here, the caller supplies
the key material as a KeyValue.

BCrypt has no native CTR mode, so the implementation opens the
algorithm in ECB mode, encrypts the counter blocks to produce the
keystream and XORs it over the data. CTR decryption is the same
operation as encryption.

The counter is a 128-bit big-endian value (riv), incremented once per
16-byte block. Random access is supported by adding (offset / 16)
to riv and skipping (offset % 16) keystream bytes.

Future additions:
 - AES-NI / multi-block keystream batching
*/

#define AES_ERK_SIZE	32
#define AES_RIV_SIZE	16
#define AES_BLOCK_SIZE	16

struct KeyValue {
	uint8_t		erk[AES_ERK_SIZE]{};
	uint8_t		riv[AES_RIV_SIZE]{};
};

/* ---- AES-CTR ---- */

typedef struct AesCtr_T* AesCtr;

/* Creates a context: opens the bcrypt algorithm and imports the key.
   keyBits is 128 (first 16 bytes of erk) or 256 (all of erk).
   riv is the initial counter. The stream position starts at offset 0. */
LPS_API bool LpsAesCtrCreate(
	const KeyValue& kv,
	AesCtr& ctx,
	uint32_t keyBits = 128);

LPS_API void LpsAesCtrRelease(
	AesCtr& ctx);

/* Sets the stream position (in bytes) used by LpsAesCtrDecrypt. */
LPS_API bool LpsAesCtrSeek(
	AesCtr ctx,
	uint64_t offset);

/* Returns the current stream position. */
LPS_API uint64_t LpsAesCtrTell(
	AesCtr ctx);

/* Streaming decrypt: continues at the current position and advances it.
   in and out may be the same pointer (in-place). Size can be any value,
   it does not have to be a multiple of the block size. */
LPS_API bool LpsAesCtrDecrypt(
	AesCtr ctx,
	const void* in,
	void* out,
	size_t size);

/* Random access decrypt: decrypts data located at 'offset' in the stream.
   Does not touch the current stream position. Thread safe. */
LPS_API bool LpsAesCtrDecryptAt(
	AesCtr ctx,
	uint64_t offset,
	const void* in,
	void* out,
	size_t size);

/* ---- zlib ---- */

/* Plain zlib inflate of a memory buffer.
   outSize receives the number of bytes written. */
LPS_API bool LpsInflate(
	const void* in,
	size_t inSize,
	void* out,
	size_t outCapacity,
	size_t& outSize);

/* Decrypt then inflate in one call (data was compressed, then encrypted).
   Decrypts at 'offset' in the stream, using a temporary buffer internally. */
LPS_API bool LpsAesCtrDecryptInflate(
	AesCtr ctx,
	uint64_t offset,
	const void* in,
	size_t inSize,
	void* out,
	size_t outCapacity,
	size_t& outSize);

/* ---- AES-CBC ---- */

typedef struct AesCbc_T* AesCbc;

/* Imports the key. keyBits is 128 (first 16 bytes of erk) or 256 (all of erk).
   kv.riv is stored as the default IV. */
LPS_API bool LpsAesCbcCreate(
	const KeyValue& kv,
	AesCbc& ctx,
	uint32_t keyBits = 256);

LPS_API void LpsAesCbcRelease(
	AesCbc& ctx);

/* Decrypts 'size' bytes, which must be a multiple of 16. in and out may be
   the same pointer (in-place). iv is 16 bytes, or nullptr to use kv.riv.
   Neither the stored IV nor the passed IV is modified: each call starts
   a fresh chain. */
LPS_API bool LpsAesCbcDecrypt(
	AesCbc ctx,
	const uint8_t* iv,
	const void* in,
	void* out,
	size_t size);

/* ---- AES-128 CBC-CFB (PS3) ---- */

typedef struct AesCbcCfb_T* AesCbcCfb;

/* Imports the key (first 16 bytes of erk). kv.riv is stored as the default IV. */
LPS_API bool LpsAesCbcCfbCreate(
	const KeyValue& kv,
	AesCbcCfb& ctx);

LPS_API void LpsAesCbcCfbRelease(
	AesCbcCfb& ctx);

/* CFB-128 decrypt. iv is 16 bytes, or nullptr to use kv.riv. in and out may be
   the same pointer (in-place). Size can be any value, a trailing partial block
   is handled. The stored IV is not modified: each call starts a fresh chain.
   Thread safe. */
LPS_API bool LpsAesCbcCfbDecrypt(
	AesCbcCfb ctx,
	const uint8_t* iv,
	const void* in,
	void* out,
	size_t size);
