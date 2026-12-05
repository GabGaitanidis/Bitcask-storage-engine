#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dirent.h>
#include <inttypes.h>
#include <time.h>
#include "crc.h"
#include "keydir.h"
#include "bitcask.h"
#include "bitcask_storage.h"

typedef struct BitCaskHandle {
    DIR *dir;
    char *dir_path;
    FILE *active_file;
    uint32_t active_file_id;
    uint64_t active_file_size;
    KeyDir *keydir;
} BitCaskHandle;

void *destroy_handler(BitCaskHandle *handler) {
    if (handler == NULL) {
        return NULL;
    }

    if (handler->keydir != NULL) {
        destroy(handler->keydir);
    }

    if (handler->active_file != NULL) {
        fclose(handler->active_file);
    }

    if (handler->dir != NULL) {
        closedir(handler->dir);
    }

    free(handler->dir_path);
    free(handler);

    return NULL;
}




static int cmp_u32(const void *a, const void *b) {
    uint32_t ua = *(const uint32_t *)a;
    uint32_t ub = *(const uint32_t *)b;
    return (ua > ub) - (ua < ub);
}

static int recover_keydir(BitCaskHandle *handler) {
    rewinddir(handler->dir);

    size_t cap = 16, count = 0;
    uint32_t *ids = (uint32_t *)malloc(cap * sizeof(uint32_t));
    if (!ids) return -1;

    struct dirent *entry;
    while ((entry = readdir(handler->dir)) != NULL) {
        uint32_t id;
        char extra;
        if (sscanf(entry->d_name, "%u.data%c", &id, &extra) == 1) {
            if (count == cap) {
                cap *= 2;
                uint32_t *tmp = (uint32_t *)realloc(ids, cap * sizeof(uint32_t));
                if (!tmp) { free(ids); return -1; }
                ids = tmp;
            }
            ids[count++] = id;
        }
    }

    qsort(ids, count, sizeof(uint32_t), cmp_u32);

    char filepath[512];
    for (size_t i = 0; i < count; i++) {
        snprintf(filepath, sizeof(filepath), "%s/%u.data", handler->dir_path, ids[i]);
        if (read_file_records(filepath, ids[i], handler->keydir) != 0) {
            free(ids);
            return -1;
        }
    }

    free(ids);
    return 0;
}



// Initialize bitcask instance
BitCaskHandle *create_handler(char *directory) {
    if (directory == NULL) {
        return NULL;
    }
    BitCaskHandle *handler = (BitCaskHandle *)calloc(1, sizeof(BitCaskHandle));
    if (handler == NULL) {
        return NULL;
    }

    handler->dir = opendir(directory);
    if (handler->dir == NULL) {
        destroy_handler(handler);
        return NULL;
    }
    handler->dir_path = (char *)malloc(strlen(directory) + 1);
    if (handler->dir_path == NULL) {
        destroy_handler(handler);
        return NULL;
    }
    strcpy(handler->dir_path, directory);
    
    handler->active_file = get_active_file(
        handler->dir, handler->dir_path, &handler->active_file_id,
        &handler->active_file_size);

    if (handler->active_file == NULL) {
        destroy_handler(handler);
        return NULL;
    }
    
    // Initialize hashmap instance
    handler->keydir = create_table();
    if (handler->keydir == NULL) {
        destroy_handler(handler);
        return NULL;
    }  

    if (recover_keydir(handler) != 0) {
        destroy_handler(handler);
        return NULL;
    }

    return handler;
}


int db_put(BitCaskHandle *handler, char *key, char *value) {
    if (handler == NULL || key == NULL || value == NULL) {
        return -1;
    }
    // fixed byte fields
    uint32_t tstamp = (uint32_t)time(NULL);
    uint32_t ksz = (uint32_t)strlen(key);
    uint32_t value_sz = (uint32_t)strlen(value);
    uint32_t crc;
    // if value is tombstone we cant compute crc32
    if (value_sz != UINT32_MAX || value != NULL) {
        crc = compute_crc32(&tstamp, &ksz, &value_sz, (uint8_t *)key, (uint8_t *)value);
    }


    // Each entry consists of the following sequance of bytes
    // CRC 4 bytes
    // Timestamp 4 bytes
    // ksz 4 bytes (as assigned)
    // value_sz 4 bytes (as assigned)
    // Starting counting from the start of the binary file we have the bytes of the whole file plus a fixed length of 16 bytes = 128 bits = fixed_length
    // fixed_length plus ksz  gives us the starting position of value

    uint64_t record_size = (4 * sizeof(uint32_t)) + ksz + value_sz;

    if (handler->active_file_size + record_size >= FILE_SIZE_THRESHOLD) {
        if (change_active_file(&handler->active_file, &handler->active_file_id, &handler->active_file_size, handler->dir_path) != 0) {
            return -1;
        }
    }



    uint64_t entry_offset = handler->active_file_size + 16 + ksz;
    if (fwrite(&crc, sizeof(uint32_t), 1, handler->active_file) != 1 ||
        fwrite(&tstamp, sizeof(uint32_t), 1, handler->active_file) != 1 ||
        fwrite(&ksz, sizeof(uint32_t), 1, handler->active_file) != 1 ||
        fwrite(&value_sz, sizeof(uint32_t), 1, handler->active_file) != 1 ||
        fwrite(key, sizeof(char), ksz, handler->active_file) != ksz ||
        fwrite(value, sizeof(char), value_sz, handler->active_file) != value_sz) {
        return -1;
    }
    fflush(handler->active_file);
    fflush(handler->active_file);



    handler->active_file_size += record_size;

   

    KeyDirNode *node = (KeyDirNode *)malloc(sizeof(KeyDirNode));
    node->tstamp = (uint32_t *)malloc(sizeof(uint32_t));
    node->ksz = (uint32_t *)malloc(sizeof(uint32_t));
    node->value_sz = (uint32_t *)malloc(sizeof(uint32_t));
    node->value_offset = (uint64_t *)malloc(sizeof(uint64_t));
    node->key = (uint8_t *)malloc(ksz);

    node->file_id = handler->active_file_id;
    *node->tstamp = tstamp;
    *node->ksz = ksz;
    *node->value_sz = value_sz;
    *node->value_offset = entry_offset;
    memcpy(node->key, key, ksz);

    put(handler->keydir, node);
    return 1;
}

// TODO handle error return values better
char *db_get(BitCaskHandle *handler, char *key) {


    if (handler == NULL) {
        return NULL;
    }
    // check if directory and file are opened 
    if (handler->dir == NULL || handler->dir_path == NULL) {
        return NULL;
    }

    if (handler->active_file == NULL) {
        return NULL;
    }

    uint32_t ksz = (uint32_t)strlen(key);
    KeyDirNode *node = get(handler->keydir, (uint8_t*)key, ksz);
    // check if that specific node exists 
    if (node == NULL) {
        return NULL;
    }
    // node now has all the information we need to find the value 
    uint32_t file_id = node->file_id;
    uint64_t offset = *node->value_offset;
    uint32_t value_size = *node->value_sz;
    uint32_t key_size = *node->ksz;
    uint32_t tsatmp = *node->tstamp;
    
    // get file the node->file_id points to
    char filename[512];
    snprintf(filename, sizeof(filename), "%s/%u.data", handler->dir_path, file_id);

    // open only for reading
    FILE *file = fopen(filename, "rb");
    if (file == NULL) {
        return NULL;
    }

    if (fseek(file, (long)offset, SEEK_SET) != 0) {
        fclose(file);
        return NULL;
    }

    char *buffer = (char *)malloc(value_size + 1);
    if (buffer == NULL) {
        fclose(file);
        return NULL;
    }

    // read the exact bytes of the value
    // read the exact bytes of the value
    size_t value_bytes = fread(buffer, 1, value_size, file);

    if (value_bytes != (size_t)value_size) {
        free(buffer);
        fclose(file);
        return NULL;
    }

    buffer[value_size] = '\0';
    // Starting from the first byte of value field calculate the offset to get to the entries crc field 
    // | offset - key_size - 4 - 4 - 4 - 4| bytes to reach at the start of the crc field
    uint64_t crc_offset = offset - 16 - key_size;
    if (fseek(file, (long)crc_offset, SEEK_SET) != 0) {
        free(buffer);
        fclose(file);
        return NULL;
    }
    uint32_t crc_buffer;
    size_t crc_bytes = fread(&crc_buffer, sizeof(uint32_t), 1, file);
    if (crc_bytes != 1) {
        free(buffer);
        fclose(file);
        return NULL;
    }

    // calculate the crc we expect 
    uint32_t crc = compute_crc32(&tsatmp, &ksz, &value_size, (uint8_t*)key, (uint8_t*)buffer);

    // check if they are equal
    if (crc_buffer != crc) {
        free(buffer);
        fclose(file);
        return NULL;
    }
    fclose(file);
    return buffer;
}

int db_delete(BitCaskHandle *handler, const char *key) {
    if (handler == NULL || key == NULL || handler->active_file == NULL || handler->keydir == NULL) {
        return -1;
    }

    uint32_t ksz = (uint32_t)strlen(key);
    KeyDirNode *node = get(handler->keydir, (uint8_t *)key, ksz);
    if (node == NULL) {
        return -1;
    }

    uint32_t tstamp = (uint32_t)time(NULL);
    uint32_t value_sz = UINT32_MAX;
    uint32_t zero_val_sz = 0;
    uint32_t crc = compute_crc32(&tstamp, &ksz, &zero_val_sz, (uint8_t *)key, (uint8_t *)"");
    uint64_t record_size = (4 * sizeof(uint32_t)) + ksz;

    if (handler->active_file_size > 0 && handler->active_file_size + record_size >= FILE_SIZE_THRESHOLD) {
        if (change_active_file(&handler->active_file, &handler->active_file_id, &handler->active_file_size, handler->dir_path) != 0) {
            return -1;
        }
    }

    if (fwrite(&crc, sizeof(uint32_t), 1, handler->active_file) != 1 ||
        fwrite(&tstamp, sizeof(uint32_t), 1, handler->active_file) != 1 ||
        fwrite(&ksz, sizeof(uint32_t), 1, handler->active_file) != 1 ||
        fwrite(&value_sz, sizeof(uint32_t), 1, handler->active_file) != 1 ||
        fwrite(key, sizeof(char), ksz, handler->active_file) != ksz) {
        return -1;
    }
    fflush(handler->active_file);

    handler->active_file_size += record_size;
    remove_key(handler->keydir, (uint8_t *)key, ksz);

    return 0;
}

char *list_keys(BitCaskHandle *handler) {
    return get_keys(handler->keydir);
}
