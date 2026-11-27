#ifndef BITCASK_STORAGE_H
#define BITCASK_STORAGE_H

#include <dirent.h>
#include <stdint.h>
#include <stdio.h>

#include "keydir.h"

#define FILE_SIZE_THRESHOLD (1024 * 1024 * 64)

int read_file_records(const char *filepath, uint32_t file_id, KeyDir *keydir);
void *load_keydir(char *dir_path, DIR *dir, KeyDir keydir);
uint64_t get_file_size(FILE *file);
FILE *get_active_file(DIR *dir, char *dir_path, uint32_t *active_file_id, uint64_t *active_file_size);
int change_active_file(FILE **active_file, uint32_t *active_file_id, uint64_t *active_file_size, const char *dir_path);

#endif
