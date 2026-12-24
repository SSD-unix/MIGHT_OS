#ifndef MIGHT_SHA256_H
#define MIGHT_SHA256_H

#include <stdint.h>

#define SHA256_DIGEST_SIZE 32
#define SHA256_BLOCK_SIZE  64

typedef struct {
    uint32_t state[8];
    uint64_t bitlen;
    uint8_t  buf[SHA256_BLOCK_SIZE];
    uint32_t buflen;
} sha256_ctx_t;

void sha256_init(sha256_ctx_t *ctx);
void sha256_update(sha256_ctx_t *ctx, const void *data, uint32_t len);
void sha256_final(sha256_ctx_t *ctx, uint8_t out[SHA256_DIGEST_SIZE]);
void sha256(const void *data, uint32_t len, uint8_t out[SHA256_DIGEST_SIZE]);
void hmac_sha256(const void *key, uint32_t key_len,
                 const void *data, uint32_t data_len,
                 uint8_t out[SHA256_DIGEST_SIZE]);

#endif
