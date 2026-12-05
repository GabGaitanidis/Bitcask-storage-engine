#ifndef KEYDIR_H
#define KEYDIR_H

#include <stdint.h>
#include <stddef.h>

typedef struct KeyDirNode {
    uint32_t file_id;
    uint32_t *tstamp;
    uint32_t *ksz;
    uint32_t *value_sz;
    uint64_t *value_offset;
    uint32_t hash;
    uint8_t *key;
    struct KeyDirNode *next;
} KeyDirNode;

typedef struct {
    KeyDirNode **buckets;
    size_t capacity;
    size_t length;
} KeyDir;

KeyDir *create_table(void);
void destroy(KeyDir *table);
void put(KeyDir *table, KeyDirNode *node);
KeyDirNode *get(KeyDir *table, const uint8_t *key, uint32_t ksz);
int remove_key(KeyDir *table, const uint8_t *key, uint32_t ksz);
char *get_keys(KeyDir *table);


#endif