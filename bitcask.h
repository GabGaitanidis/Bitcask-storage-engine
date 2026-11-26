#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dirent.h>
#include <inttypes.h>
#include <time.h>
#include "crc.h"
#include "keydir.h"
#include <sys/stat.h>

// A bitcask instance refers to a directory where all entries will be stored in the active file
// Where each instance will have each own in memory hash-map named here KeyDir
typedef struct BitCaskHandle {
    DIR *dir;
    char *dir_path;
    FILE *active_file; 
    uint32_t active_file_id;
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

// Initialize bitcask instance
BitCaskHandle *create_handler(char *filename, char *directory) {
    BitCaskHandle *handler = (BitCaskHandle *)malloc(sizeof(BitCaskHandle));
    if (handler == NULL) {
        return NULL;
    }
    // TODO
    // must check which file should be selected
    handler->active_file_id = 0;

    handler->dir = opendir(directory);
    if (handler->dir == NULL) {
        destroy_handler(handler);
    }
    handler->dir_path = (char *)malloc(strlen(directory) + 1);
    if (handler->dir_path == NULL) {
        destroy_handler(handler);
    }
    strcpy(handler->dir_path, directory);
    // Todo implement the function

    handler->active_file = get_active_file(handler->dir, handler->dir_path, &handler->active_file_id);

    if (handler->active_file == NULL) {
        destroy_handler();
    }
    
    // Initialize instances hashmap
    handler->keydir = create_table();
    if (handler->keydir == NULL) {
        destroy_handler();
    }

    return handler;
}


KeyDirNode *db_put(BitCaskHandle *handler, char *key, char *value) {
    if (handler == NULL) {
        return NULL;
    }
    
    // fixed byte fields
    uint32_t tstamp = (uint32_t)time(NULL);
    uint32_t ksz = (uint32_t)strlen(key);
    uint32_t value_sz = (uint32_t)strlen(value);
    uint32_t crc = compute_crc32(&tstamp, &ksz, &value_sz, (uint8_t *)key, (uint8_t *)value);

    // Go to the end of the file and store its size in bytes 
    fseek(handler->active_file, 0, SEEK_END);
    long file_size = ftell(handler->active_file);

    // Each entry consists of the following sequance of bytes
    // CRC 4 bytes
    // Timestamp 4 bytes
    // ksz 4 bytes (as assigned)
    // value_sz 4 bytes (as assigned)
    // Starting counting from the start of the binary file we have the bytes of the whole file plus a fixed length of 16 bytes = 128 bits = fixed_length
    // fixed_length plus ksz  gives us the starting position of value
    int fixed_length = 16; // bytes
    uint64_t entry_offset = file_size + 16 + ksz;
    fwrite(&crc, sizeof(uint32_t), 1, handler->active_file);
    fwrite(&tstamp, sizeof(uint32_t), 1, handler->active_file);
    fwrite(&ksz, sizeof(uint32_t), 1, handler->active_file);
    fwrite(&value_sz, sizeof(uint32_t), 1, handler->active_file);
    fwrite(key, sizeof(char), ksz, handler->active_file);
    fwrite(value, sizeof(char), value_sz, handler->active_file);
    fflush(handler->active_file);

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
    return node;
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
int read_file_records(const char *filepath, uint32_t file_id, KeyDir *keydir) {
    FILE *file = fopen(filepath, "rb");
    if (!file) {
        perror("fopen");
        return -1;
    }

    uint32_t crc;
    uint32_t tstamp;
    uint32_t key_size;
    uint32_t value_size;
    uint64_t current_offset = 0;

    while (fread(&crc, sizeof(uint32_t), 1, file) == 1) {
        if (fread(&tstamp, sizeof(uint32_t), 1, file) != 1 ||
            fread(&key_size, sizeof(uint32_t), 1, file) != 1 ||
            fread(&value_size, sizeof(uint32_t), 1, file) != 1) {
            fclose(file);
            return -1;
        }

        uint8_t *key_buffer = (uint8_t *)malloc(key_size);
        if (key_buffer == NULL) {
            fclose(file);
            return -1;
        }

        if (fread(key_buffer, 1, key_size, file) != key_size) {
            free(key_buffer);
            fclose(file);
            return -1;
        }

        if (fseek(file, (long)value_size, SEEK_CUR) != 0) {
            free(key_buffer);
            fclose(file);
            return -1;
        }

        uint64_t value_offset = current_offset + (4 * sizeof(uint32_t)) + key_size;
        current_offset = value_offset + value_size;

        KeyDirNode *node = (KeyDirNode *)malloc(sizeof(KeyDirNode));
        uint32_t *p_tstamp = (uint32_t *)malloc(sizeof(uint32_t));
        uint32_t *p_ksz = (uint32_t *)malloc(sizeof(uint32_t));
        uint32_t *p_value_sz = (uint32_t *)malloc(sizeof(uint32_t));
        uint64_t *p_value_offset = (uint64_t *)malloc(sizeof(uint64_t));

        if (!node || !p_tstamp || !p_ksz || !p_value_sz || !p_value_offset) {
            free(key_buffer);
            free(node);
            free(p_tstamp);
            free(p_ksz);
            free(p_value_sz);
            free(p_value_offset);
            fclose(file);
            return -1;
        }

        *p_tstamp = tstamp;
        *p_ksz = key_size;
        *p_value_sz = value_size;
        *p_value_offset = value_offset;

        node->file_id = file_id;
        node->tstamp = p_tstamp;
        node->ksz = p_ksz;
        node->value_sz = p_value_sz;
        node->value_offset = p_value_offset;
        node->key = key_buffer;

        put(keydir, node);
    }

    int status = ferror(file) ? -1 : 0;
    fclose(file);
    return status;
}
void *load_keydir(char *dir_path, DIR *dir, KeyDir keydir) {
    // check is directory is open
    if (dir == NULL) {
        return NULL;
    }

    struct dirent *entry;
    char full_path[512];

    while ((entry = readdir(dir)) != NULL) {
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) {
            continue;
        }

        snprintf(full_path, sizeof(full_path), "%s/%s", dir_path, entry->d_name);
        
    }

} 

