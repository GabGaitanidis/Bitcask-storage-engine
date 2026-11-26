#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dirent.h>
#include <inttypes.h>
#include <time.h>
#include "crc.h"
#include "keydir.h"
#include <sys/stat.h>

// 64 mb
#define FILE_SIZE_THRESHOLD 1024 * 1024 * 64

// A bitcask instance refers to a directory where all entries will be stored in the active file
// Where each instance will have each own in memory hash-map named here KeyDir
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

// Initialize bitcask instance
BitCaskHandle *create_handler(char *directory) {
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
    
    handler->active_file = get_active_file(handler->dir, handler->dir_path, &handler->active_file_id);

    if (handler->active_file == NULL) {
        destroy_handler(handler);
    }
    
    // Initialize instances hashmap
    handler->keydir = create_table();
    if (handler->keydir == NULL) {
        destroy_handler(handler);
    }  

    
    return handler;
}


KeyDirNode *db_put(BitCaskHandle *handler, char *key, char *value) {
    if (handler == NULL) {
        return NULL;
    }

    // check if file_size reached threshold


    if (handler->active_file_size >= FILE_SIZE_THRESHOLD) {
        change_active_file(handler);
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

    uint64_t record_size = (4 * sizeof(uint32_t)) + ksz + value_sz;

    if (handler->active_file_size + record_size >= FILE_SIZE_THRESHOLD) {
        if (change_active_file(handler) != 0) {
            return NULL;
        }
    }
    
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
// Todo: use the return error codes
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
    // since we know each fields size, we can iterate trough the file, storing each field
    // moving the fseek by x bytes and keeping all bytes in between
    while (fread(&crc, sizeof(uint32_t), 1, file) == 1) {
        if (fread(&tstamp, sizeof(uint32_t), 1, file) != 1 ||
            fread(&key_size, sizeof(uint32_t), 1, file) != 1 ||
            fread(&value_size, sizeof(uint32_t), 1, file) != 1) {
            fclose(file);
            return -1;
        }
        // the only difference if with key and value, where their bytes depends on
        // key_size and value_size so we handle them differently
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
        // getting values offeset so we can store it in keydir
        uint64_t value_offset = current_offset + (4 * sizeof(uint32_t)) + key_size;
        current_offset = value_offset + value_size;


        // storing values in keydir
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

uint64_t get_file_size(FILE *file) {
    if (file == NULL) {
        return 0;
    }
    // if empty;
    struct stat st;
    if (fstat(fileno(file), &st) != 0) {
        return 0;
    }

    return (uint64_t)st.st_size;
}

FILE *get_active_file(DIR *dir, char *dir_path, uint32_t *active_file_id, uint64_t *active_file_size) {
    rewinddir(dir);

    struct dirent *entry;
    // see below why we keep this
    uint32_t max_id = 0;

    // since the relathionship between one file reaching size threshold and 
    // and creating a +1.data new active file is linear, we can ignore for now the case where there
    // are two file whose size is below threshold
    while ((entry = readdir(dir)) != NULL) {
        uint32_t id;
        if (sscanf(entry->d_name, "%u.data", &id) != 1) {
            continue;
        }

        if (id > max_id) {
            max_id = id;
        }

        char full_path[512];
        snprintf(full_path, sizeof(full_path), "%s/%s", dir_path, entry->d_name);
        struct stat st;
        // check if current entry is full (64 mb although 2gb would also work as it the upper bound) 
        if (stat(full_path, &st) == 0 && S_ISREG(st.st_mode) && st.st_size < (1024 * 1024 * 64)) {
            FILE *file = fopen(full_path, "ab+");
            
            if (file) {
                *active_file_id = id;
                *active_file_size = get_file_size(file);
                return file;
            }
        }
    }
    // if no optimal file was found, create a new one
    uint32_t new_id = max_id + 1;
    char new_path[512];
    snprintf(new_path, sizeof(new_path), "%s/%u.data", dir_path, new_id);

    FILE *new_file = fopen(new_path, "ab+");
    if (new_file == NULL) {
        return NULL;
    }
    *active_file_id = new_id;
    *active_file_size = 0;
    return new_file;
}


// the idea behind this function is when the handler->active_file_size reaches the threshold
// (which will be checked inside db_put and when it reaches then we call change) we change 
// in O(1) time the active_file, without checking for other optimal files (see in function get_active_file) 
int change_active_file(BitCaskHandle *handler) {
    uint32_t next_id = handler->active_file_id + 1;

    char next_path[512];
    int len = snprintf(next_path, sizeof(next_path), "%s/%u.data", handler->dir_path, next_id);
    if (len < 0 || (size_t)len >= sizeof(next_path)) {
        return -1;
    }

    FILE *next_file = fopen(next_path, "ab+");
    if (next_file == NULL) {
        perror("fopen");
        return -1;
    }

    if (handler->active_file != NULL) {
        fclose(handler->active_file);
    }

    handler->active_file = next_file;
    handler->active_file_id = next_id;
    handler->active_file_size = 0;

    return 0;
}