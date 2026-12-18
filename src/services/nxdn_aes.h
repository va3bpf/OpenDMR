#ifndef NXDN_AES_H
#define NXDN_AES_H

#include <stdbool.h>
#include <stdint.h>

#define NXDN_AES128_KEY_BYTES 16
#define NXDN_AES256_KEY_BYTES 32
#define NXDN_AES_BLOCK_BYTES 16

typedef struct {
    uint8_t round_key[240];
    uint8_t feedback[NXDN_AES_BLOCK_BYTES];
    uint8_t block[NXDN_AES_BLOCK_BYTES];
    uint8_t bit;
    uint8_t rounds;
} nxdn_aes_ofb_t;

void nxdn_aes_ofb_reset(nxdn_aes_ofb_t *ofb, const uint8_t key[NXDN_AES256_KEY_BYTES], uint8_t key_length,
                        const uint8_t iv[8]);
uint8_t nxdn_aes_ofb_next(nxdn_aes_ofb_t *ofb);
bool nxdn_aes_key_read(uint8_t key_id, uint8_t key[NXDN_AES256_KEY_BYTES], uint8_t *key_length);

#endif
