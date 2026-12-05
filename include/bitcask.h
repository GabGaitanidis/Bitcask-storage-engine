#ifndef BITCASK_H
#define BITCASK_H

typedef struct BitCaskHandle BitCaskHandle;

BitCaskHandle *create_handler(char *directory);
void *destroy_handler(BitCaskHandle *handler);
int db_put(BitCaskHandle *handler, char *key, char *value);
char *db_get(BitCaskHandle *handler, char *key);
int db_delete(BitCaskHandle *handler, const char *key);
char *list_keys(BitCaskHandle *handler);

#endif
