// Native file metadata, normalized before constructing Node Stats objects.
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif

#include "tsllvm_node_fs_stat_target.h"

#include <errno.h>
#include <sys/stat.h>
#include <unistd.h>

#ifdef __linux__
#include <sys/syscall.h>
#include <sys/sysmacros.h>

#include "tsllvm_linux_statx.h"
#endif

int node_stat_at(int dir, const char *path, int flags, bool descriptor,
                 tsnode_stat *out) {
#ifdef SYS_statx
  tsstatx record;
  int statx_flags = descriptor ? TSLLVM_STATX_EMPTY_PATH : flags;
  if (syscall(SYS_statx, dir, path, statx_flags,
              TSLLVM_STATX_BASIC_STATS | TSLLVM_STATX_BTIME, &record) == 0) {
    const tsstatx *s = &record;
    bool have_birth = s->mask & TSLLVM_STATX_BTIME;
    *out = (tsnode_stat){
        .fields = {makedev(s->dev_major, s->dev_minor), s->mode, s->link_count,
                   s->uid, s->gid, makedev(s->rdev_major, s->rdev_minor),
                   s->block_size, s->inode, s->size, s->blocks},
        .time = {{s->access.seconds, s->access.nanoseconds},
                 {s->modify.seconds, s->modify.nanoseconds},
                 {s->change.seconds, s->change.nanoseconds},
                 {have_birth ? s->birth.seconds : 0,
                  have_birth ? s->birth.nanoseconds : 0}},
    };
    return 0;
  }
  if (errno != ENOSYS && errno != EPERM)
    return errno;
#endif
  struct stat info;
  int status =
      descriptor ? fstat(dir, &info) : fstatat(dir, path, &info, flags);
  if (status < 0)
    return errno;
  *out = (tsnode_stat){
      .fields = {info.st_dev, info.st_mode, info.st_nlink, info.st_uid,
                 info.st_gid, info.st_rdev, info.st_blksize, info.st_ino,
                 info.st_size, info.st_blocks},
#ifdef __APPLE__
      .time = {info.st_atimespec, info.st_mtimespec, info.st_ctimespec,
               info.st_birthtimespec},
#else
      .time = {info.st_atim, info.st_mtim, info.st_ctim, {0, 0}},
#endif
  };
  return 0;
}
