#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include "bitcask.h"

static double now_sec(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec + ts.tv_nsec * 1e-9;
} 

int main(void) {
    const char *dir = "./test_db";
    mkdir(dir, 0755);

    BitCaskHandle *db = create_handler((char *)dir);
    assert(db != NULL);

    assert(db_put(db, "user:1", "Alice") == 1);
    assert(db_put(db, "user:2", "Bob") == 1);

    char *v1 = db_get(db, "user:1");
    assert(v1 != NULL && strcmp(v1, "Alice") == 0);
    free(v1);

    assert(db_put(db, "user:1", "Alice_Updated") == 1);
    char *v1_updated = db_get(db, "user:1");
    assert(v1_updated != NULL && strcmp(v1_updated, "Alice_Updated") == 0);
    free(v1_updated);

    assert(db_delete(db, "user:2") == 0);
    assert(db_get(db, "user:2") == NULL);
    assert(db_delete(db, "user:2") == -1);
    printf("[PASS] Put, Overwrite, Get, Delete\n");

    destroy_handler(db);
    db = create_handler((char *)dir);
    assert(db != NULL);

    char *recovered = db_get(db, "user:1");
    if (recovered != NULL && strcmp(recovered, "Alice_Updated") == 0) {
        printf("[PASS] Persistence across restart\n");
        free(recovered);
    } else {
        printf("[FAIL] Persistence across restart (create_handler needs replay loop)\n");
        free(recovered);
    }
    assert(db_get(db, "user:2") == NULL);

    const int N = 10000;
    char key[64];
    char val[128];

    double t0 = now_sec();
    for (int i = 0; i < N; i++) {
        snprintf(key, sizeof(key), "bench_key_%d", i);
        snprintf(val, sizeof(val), "bench_value_payload_%d", i);
        assert(db_put(db, key, val) == 1);
    }
    double write_sec = now_sec() - t0;

    double t1 = now_sec();
    for (int i = 0; i < N; i++) {
        snprintf(key, sizeof(key), "bench_key_%d", i);
        char *res = db_get(db, key);
        assert(res != NULL);
        free(res);
    }
    double read_sec = now_sec() - t1;

    printf("[BENCH] %d writes in %.3fs (%.0f ops/s)\n", N, write_sec, N / write_sec);
    printf("[BENCH] %d reads  in %.3fs (%.0f ops/s)\n", N, read_sec, N / read_sec);

    destroy_handler(db);
    return 0;
}