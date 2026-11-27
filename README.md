# Bitcask Storage Engine (C)

A persistent, low-latency, log-structured key-value storage engine implemented from scratch in C, based on Riak's [Bitcask paper](https://riak.com/assets/bitcask-intro.pdf).

## Architecture & Data Format

A Bitcask instance maps to a single directory containing a sequence of append-only data files. When the bitcask instance is initialized (open - create_handler), only one file is active for writes. Once the active file reaches a specific size threshold, it close and becomes immutable, it can never be opened for writing again and a new active file is created.

Files are append-only, records are never modified or deleted in place:
- **Updates** append a new record to the active file and update the in-memory (in keydir) pointer.
- **Deletions** append a tombstone record (`value_size = UINT32_MAX`) to the active file. Stale values and tombstones are later reclaimed via compaction/merging (in progress).

### Binary Record Layout

Every record is serialized sequentially to disk in the following binary format:

```text
+-------------+---------------+---------------+----------------+---------------+-----------------+
| CRC32 (4B)  | Timestamp (4B)| Key Size (4B) | Value Size (4B)| Key (ksz B)   | Value (vsz B)   |
+-------------+---------------+---------------+----------------+---------------+-----------------+

```
Note that the crc field can be any number of bytes based on the choosen algorithm



## Benchmarks

| Operation | Operations | Time | Throughput |
| --- | ---: | ---: | ---: |
| Write | 10,000 | 0.031 s | 318,005 ops/s |
| Read | 10,000 | 0.093 s | 107,074 ops/s |


## API

The public API maps to the operations described in the Bitcask paper:

| Bitcask API | Paper operation |
| --- | --- |
| `create_handler(char *directory)` | `open(directory)` |
| `db_put(BitCaskHandle *handler, char *key, char *value)` | `put(handler, key, value)` |
| `db_get(BitCaskHandle *handler, char *key)` | `get(handler, key)` |
| `db_delete(BitCaskHandle *handler, const char *key)` | `delete(handler, key)` |
| `destroy_handler(BitCaskHandle *handler)` | `close(handler)` |