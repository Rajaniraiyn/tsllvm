// Link-layer addresses from the host's getifaddrs list.
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif

#include "tsllvm_node_os_target.h"

#include <net/if.h>
#include <string.h>

static const unsigned char node_os_empty_mac[6] = {0};
#if defined(__APPLE__)
#include <net/if_dl.h>

const unsigned char *node_os_mac(const struct ifaddrs *interfaces,
                                 const char *name) {
  const unsigned char *mac = node_os_empty_mac;
  for (const struct ifaddrs *cursor = interfaces; cursor;
       cursor = cursor->ifa_next) {
    if (!cursor->ifa_addr || cursor->ifa_addr->sa_family != AF_LINK ||
        !(cursor->ifa_flags & IFF_UP) || !(cursor->ifa_flags & IFF_RUNNING) ||
        strcmp(cursor->ifa_name, name) != 0)
      continue;
    const struct sockaddr_dl *link =
        (const struct sockaddr_dl *)cursor->ifa_addr;
    if (link->sdl_alen >= 6)
      mac = (const unsigned char *)LLADDR(link);
  }
  return mac;
}
#else
#ifdef __linux__
#include <netpacket/packet.h>
#endif

const unsigned char *node_os_mac(const struct ifaddrs *interfaces,
                                 const char *name) {
#ifdef __linux__
  for (const struct ifaddrs *cursor = interfaces; cursor;
       cursor = cursor->ifa_next) {
    if (!cursor->ifa_addr || cursor->ifa_addr->sa_family != AF_PACKET ||
        strcmp(cursor->ifa_name, name) != 0)
      continue;
    const struct sockaddr_ll *link =
        (const struct sockaddr_ll *)cursor->ifa_addr;
    if (link->sll_halen >= 6)
      return link->sll_addr;
  }
#else
  (void)interfaces;
  (void)name;
#endif
  return node_os_empty_mac;
}
#endif
