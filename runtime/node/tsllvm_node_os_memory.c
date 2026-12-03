// Physical memory queries for the host OS.
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif

#include "tsllvm_node_os_target.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#if defined(__APPLE__)
#include <mach/mach.h>
#include <sys/sysctl.h>

uint64_t node_os_memory(bool available) {
  if (!available) {
    uint64_t bytes;
    size_t size = sizeof bytes;
    int query[] = {CTL_HW, HW_MEMSIZE};
    return sysctl(query, 2, &bytes, &size, NULL, 0) == 0 ? bytes : 0;
  }

  vm_statistics64_data_t info;
  mach_msg_type_number_t count = HOST_VM_INFO64_COUNT;
  mach_port_t host = mach_host_self();
  kern_return_t status =
      host_statistics64(host, HOST_VM_INFO64, (host_info64_t)&info, &count);
  mach_port_deallocate(mach_task_self(), host);
  long page_size = sysconf(_SC_PAGESIZE);
  return status == KERN_SUCCESS && page_size > 0
             ? (uint64_t)info.free_count * page_size
             : 0;
}
#else
#ifdef __linux__
#include <sys/sysinfo.h>
#endif

uint64_t node_os_memory(bool available) {
#ifdef __linux__
  FILE *memory = fopen("/proc/meminfo", "r");
  if (memory) {
    char line[128];
    uint64_t found = 0;
    const char *key = available ? "MemAvailable:" : "MemTotal:";
    size_t length = strlen(key);
    while (fgets(line, sizeof line, memory)) {
      if (strncmp(line, key, length) == 0 &&
          sscanf(line + length, "%" SCNu64, &found) == 1) {
        fclose(memory);
        return found * 1024;
      }
    }
    fclose(memory);
  }
  struct sysinfo info;
  if (sysinfo(&info) == 0)
    return (uint64_t)(available ? info.freeram : info.totalram) * info.mem_unit;
#endif
  long pages = sysconf(available ? _SC_AVPHYS_PAGES : _SC_PHYS_PAGES);
  long size = sysconf(_SC_PAGESIZE);
  return pages > 0 && size > 0 ? (uint64_t)pages * size : 0;
}
#endif
