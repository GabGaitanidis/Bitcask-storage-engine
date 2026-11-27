#include "crc.h"

uint32_t compute_crc32(const uint32_t *tstamp, const uint32_t *ksz, const uint32_t *value_sz, const uint8_t *key, const uint8_t *value) {     
    uint32_t crc = 0xFFFFFFFF;
    
    // tstamp iteration
    for (int i = 0; i < 4; i++) {
        const uint8_t *byte = (const uint8_t *)(tstamp) + i;
        crc ^= *byte;
        for (int j = 0; j < 8; j++) {
            uint32_t lsb = crc & 1;
            crc >>= 1;
            if (lsb) {
                crc ^= 0xEDB88320;
            }
        }
    }

    // ksz iteration
    for (int i = 0; i < 4; i++) {
        const uint8_t *byte = (const uint8_t *)(ksz) + i;
        crc ^= *byte;
        for (int j = 0; j < 8; j++) {
            uint32_t lsb = crc & 1;
            crc >>= 1;
            if (lsb) {
                crc ^= 0xEDB88320;
            }
        }
    }

    // value_sz iteration
    for (uint32_t i = 0; i < 4; i++) {
        const uint8_t *byte = (const uint8_t *)(value_sz) + i;
        crc ^= *byte;
        for (int j = 0; j < 8; j++) {
            uint32_t lsb = crc & 1;
            crc >>= 1;
            if (lsb) {
                crc ^= 0xEDB88320;
            }
        }
    }

    // key iteration
    for (uint32_t i = 0; i < *ksz; i++) {
        const uint8_t *byte = (const uint8_t *)(key) + i;
        crc ^= *byte;
        for (int j = 0; j < 8; j++) {
            uint32_t lsb = crc & 1;
            crc >>= 1;
            if (lsb) {
                crc ^= 0xEDB88320;
            }
        }
    }

    // value iteration
    for (int i = 0; i < *value_sz; i++) {
        const uint8_t *byte = (const uint8_t *)(value) + i;
        crc ^= *byte;
        for (int j = 0; j < 8; j++) {
            uint32_t lsb = crc & 1;
            crc >>= 1;
            if (lsb) {
                crc ^= 0xEDB88320;
            }
        }
    }

    return ~crc;
}