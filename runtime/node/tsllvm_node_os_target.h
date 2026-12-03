#ifndef TSLLVM_NODE_OS_TARGET_H
#define TSLLVM_NODE_OS_TARGET_H

#include <ifaddrs.h>
#include <stdbool.h>
#include <stdint.h>

__attribute__((visibility("hidden"))) uint64_t node_os_memory(bool available);
__attribute__((visibility("hidden"))) const unsigned char *
node_os_mac(const struct ifaddrs *interfaces, const char *name);

#endif
