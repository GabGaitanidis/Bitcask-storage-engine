#include "bitcask_storage.h"

#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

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

        if (value_size == UINT32_MAX) {
            remove_key(keydir, key_buffer, key_size);
            free(key_buffer);
            current_offset += (4 * sizeof(uint32_t)) + key_size;
            continue;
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
    if (dir == NULL) {
        return NULL;
    }

    (void)keydir;
    struct dirent *entry;
    char full_path[512];

    while ((entry = readdir(dir)) != NULL) {
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) {
            continue;
        }

        snprintf(full_path, sizeof(full_path), "%s/%s", dir_path, entry->d_name);
    }

    return NULL;
}

uint64_t get_file_size(FILE *file) {
    if (file == NULL) {
        return 0;
    }

    struct stat st;
    if (fstat(fileno(file), &st) != 0) {
        return 0;
    }

    return (uint64_t)st.st_size;
}

FILE *get_active_file(DIR *dir, char *dir_path, uint32_t *active_file_id,
                      uint64_t *active_file_size) {
    rewinddir(dir);

    struct dirent *entry;
    uint32_t max_id = 0;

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
        if (stat(full_path, &st) == 0 && S_ISREG(st.st_mode) &&
            st.st_size < FILE_SIZE_THRESHOLD) {
            FILE *file = fopen(full_path, "ab+");

            if (file) {
                *active_file_id = id;
                *active_file_size = get_file_size(file);
                return file;
            }
        }
    }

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

int change_active_file(FILE **active_file, uint32_t *active_file_id,
                       uint64_t *active_file_size, const char *dir_path) {
    uint32_t next_id = *active_file_id + 1;

    char next_path[512];
    int len = snprintf(next_path, sizeof(next_path), "%s/%u.data", dir_path, next_id);
    if (len < 0 || (size_t)len >= sizeof(next_path)) {
        return -1;
    }

    FILE *next_file = fopen(next_path, "ab+");
    if (next_file == NULL) {
        perror("fopen");
        return -1;
    }

    if (*active_file != NULL) {
        fclose(*active_file);
    }

    *active_file = next_file;
    *active_file_id = next_id;
    *active_file_size = 0;

    return 0;
}
