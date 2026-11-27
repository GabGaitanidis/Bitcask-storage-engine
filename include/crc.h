#ifndef CRC_H
#define CRC_H

#include <stdint.h>

uint32_t compute_crc32(const uint32_t *tstamp, const uint32_t *ksz, const uint32_t *value_sz, const uint8_t *key, const uint8_t *value);

#endif