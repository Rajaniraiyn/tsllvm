#ifndef TSLLVM_NODE_FS_STAT_TARGET_H
#define TSLLVM_NODE_FS_STAT_TARGET_H

#include <stdbool.h>
#include <stdint.h>
#include <time.h>

enum { FS_ATIME, FS_MTIME, FS_CTIME, FS_BTIME, FS_DATE_COUNT };
enum {
  FS_DEV,
  FS_MODE,
  FS_NLINK,
  FS_UID,
  FS_GID,
  FS_RDEV,
  FS_BLKSIZE,
  FS_INO,
  FS_SIZE,
  FS_BLOCKS,
  FS_FIELD_COUNT
};

typedef struct {
  uint64_t fields[FS_FIELD_COUNT];
  struct timespec time[FS_DATE_COUNT];
} tsnode_stat;

__attribute__((visibility("hidden"))) int
node_stat_at(int dir, const char *path, int flags, bool descriptor,
             tsnode_stat *out);

#endif
