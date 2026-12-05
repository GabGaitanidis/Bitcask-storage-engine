#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

#include "keydir.h"

KeyDir *create_table() {
    KeyDir *table = (KeyDir *)malloc(sizeof(KeyDir));
    if (table == NULL) {
        return NULL;
    }

    table->capacity = 16;
    table->length = 0;

    table->buckets = (KeyDirNode **)calloc(table->capacity, sizeof(KeyDirNode *));
    if (table->buckets == NULL) {
        free(table);
        return NULL;
    }

    return table;
}

void destroy(KeyDir *table) {
    if (table == NULL) {
        return;
    }

    for (size_t i = 0; i < table->capacity; i++) {
        KeyDirNode *node = table->buckets[i];
        // check if there are more entries in the bucket
        while (node != NULL) {
            struct KeyDirNode *next = node->next;
            free(node->tstamp);
            free(node->ksz);
            free(node->value_sz);
            free(node->key);
            free(node->value_offset);
            free(node);
            node = next;
        }
    }

    free(table->buckets);
    free(table);
}

uint32_t hashcode(const uint8_t *key, uint32_t ksz) {
    uint32_t hash = 0;
    for (uint32_t i = 0; i < ksz; i++) {
        hash = 31 * hash + key[i];
    }
    return hash;
}

// If a node has a bucket number with another node then we chain them in a linked list with the first node being the one who was inserted first
int put_on_next(KeyDirNode *bucket, KeyDirNode *node) {
    KeyDirNode *curr = bucket;
    while (curr != NULL) {
        if (*curr->ksz == *node->ksz && memcmp(curr->key, node->key, *node->ksz) == 0) {
            free(curr->tstamp);
            free(curr->ksz);
            free(curr->value_sz);
            free(curr->key);
            free(curr->value_offset);

            curr->file_id = node->file_id;
            curr->tstamp = node->tstamp;
            curr->ksz = node->ksz;
            curr->value_sz = node->value_sz;
            curr->key = node->key;
            curr->value_offset = node->value_offset;

            free(node);
            return 0;
        }
        curr = curr->next;
    }

    curr = bucket;
    while (curr->next != NULL) {
        curr = curr->next;
    }
    curr->next = node;
    return 1;
}

void resize(KeyDir *table) {
    // double pointers cause it shows to another pointers as well and we want to modify those 
    KeyDirNode **new_buckets = (KeyDirNode **)calloc(table->capacity*2, sizeof(KeyDirNode *));
    if (new_buckets == NULL) {
        return;
    }

    // every time we resize capacity mul 2
    size_t new_capacity = table->capacity * 2;
    for (int i = 0; i < table->capacity; i++) {   
       KeyDirNode *curr = table->buckets[i];
        while (curr != NULL) {
            KeyDirNode *next = curr->next;
            size_t new_index = curr->hash % new_capacity;
            curr->next = new_buckets[new_index];
            new_buckets[new_index] = curr;
            curr = next;
        }
    }
    free(table->buckets);
    table->buckets = new_buckets;
    table->capacity = new_capacity;
}

void put(KeyDir *table, KeyDirNode *node) {
    node->next = NULL;
    uint32_t hashed_key = hashcode(node->key, *node->ksz);
    node->hash = hashed_key;
    int bucket_number = hashed_key % table->capacity;
    
    if (table->buckets[bucket_number] != NULL) {
        // if there are more entries in one bucket
        if (put_on_next(table->buckets[bucket_number], node)) {
            table->length++;
        }
    } else {
        table->buckets[bucket_number] = node;
        table->length++;
    }

    double percentage = ((double)table->length / table->capacity) * 100.0 ;

    if (percentage >= 75.0) {
       resize(table);
    }

}




KeyDirNode *get(KeyDir *table, const uint8_t *key, uint32_t ksz) {
    uint32_t hashed_key = hashcode(key, ksz);
    int bucket_number = hashed_key % table->capacity;
    KeyDirNode *bucket = table->buckets[bucket_number];
    if (bucket == NULL) {
        return NULL;
    }
    if (bucket->hash == hashed_key && *bucket->ksz == ksz && memcmp(bucket->key, key, ksz) == 0) {
        return bucket;
    }
    KeyDirNode *curr = bucket->next;
    while (curr != NULL) {
        if (curr->hash == hashed_key && *curr->ksz == ksz && memcmp(curr->key, key, ksz) == 0) {
            return curr;
        }
        curr = curr->next;
    }
    return NULL;
}

int remove_key(KeyDir *table, const uint8_t *key, uint32_t ksz) {
    uint32_t hashed_key = hashcode(key, ksz);
    size_t bucket_number = hashed_key % table->capacity;
    KeyDirNode **bucket = &table->buckets[bucket_number];

    while (*bucket != NULL) {
        KeyDirNode *node = *bucket;
        if (node->hash == hashed_key && *node->ksz == ksz &&
            memcmp(node->key, key, ksz) == 0) {
            *bucket = node->next;
            free(node->tstamp);
            free(node->ksz);
            free(node->value_sz);
            free(node->key);
            free(node->value_offset);
            free(node);
            table->length--;
            return 1;
        }

        bucket = &node->next;
    }

    return 0;
}

char *get_keys(KeyDir *table) {
    size_t total_len = 1;
    for (size_t i = 0; i < table->capacity; i++) {
        KeyDirNode *curr = table->buckets[i];
        while (curr != NULL) {
            total_len += *curr->ksz + 1;
            curr = curr->next;
        }
    }

    char *keys = malloc(total_len);
    if (keys == NULL) {
        return NULL;
    }

    size_t pos = 0;
    for (size_t i = 0; i < table->capacity; i++) {
        KeyDirNode *curr = table->buckets[i];
        while (curr != NULL) {
            size_t klen = *curr->ksz;
            memcpy(keys + pos, curr->key, klen);
            pos += klen;
            keys[pos++] = '\n';
            curr = curr->next;
        }
    }
    keys[pos] = '\0';

    return keys;
}