#ifndef TSLLVM_LINUX_STATX_H
#define TSLLVM_LINUX_STATX_H

#include <stddef.h>
#include <stdint.h>

// Linux exposes a fixed 256-byte statx syscall record. Some target sysroots
// provide the syscall number without the kernel's UAPI headers.
enum {
  TSLLVM_STATX_BASIC_STATS = 0x07ff,
  TSLLVM_STATX_BTIME = 0x0800,
  TSLLVM_STATX_EMPTY_PATH = 0x1000,
};

typedef struct {
  int64_t seconds;
  uint32_t nanoseconds;
  int32_t reserved;
} tsstatx_time;

typedef struct {
  uint32_t mask, block_size;
  uint64_t attributes;
  uint32_t link_count, uid, gid;
  uint16_t mode, reserved;
  uint64_t inode, size, blocks, attributes_mask;
  tsstatx_time access, birth, change, modify;
  uint32_t rdev_major, rdev_minor, dev_major, dev_minor;
  uint8_t extension[112];
} tsstatx;

_Static_assert(sizeof(tsstatx_time) == 16, "statx timestamp size");
_Static_assert(offsetof(tsstatx, access) == 0x40, "statx timestamp offset");
_Static_assert(offsetof(tsstatx, rdev_major) == 0x80, "statx device offset");
_Static_assert(sizeof(tsstatx) == 256, "statx record size");

#endif
