static const unsigned char *node_os_mac(const struct ifaddrs *interfaces,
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
#endif
  static const unsigned char empty[6] = {0};
  return empty;
}

static const void *node_os_address(const struct sockaddr *address, int family) {
  if (!address)
    return NULL;
  return family == AF_INET
             ? (const void *)&((const struct sockaddr_in *)address)->sin_addr
             : (const void *)&((const struct sockaddr_in6 *)address)->sin6_addr;
}

static int node_os_subnet_length(const uint8_t *mask, unsigned bytes) {
  if (!mask)
    return -1;
  int count = 0;
  bool saw_zero = false;
  for (unsigned i = 0; i < bytes; ++i) {
    for (unsigned bit = 128; bit; bit >>= 1) {
      if (mask[i] & bit) {
        if (saw_zero)
          return -1;
        ++count;
      } else {
        saw_zero = true;
      }
    }
  }
  return count;
}

NODE_OS_NATIVE(networkInterfaces) {
  struct ifaddrs *all;
  if (getifaddrs(&all) < 0)
    return node_os_system_error(errno, "uv_interface_addresses");
  tsv output = tsllvm_rt_object_new();
  for (struct ifaddrs *entry = all; entry; entry = entry->ifa_next) {
    if (!entry->ifa_addr || !(entry->ifa_flags & IFF_UP) ||
        !(entry->ifa_flags & IFF_RUNNING))
      continue;
    int family = entry->ifa_addr->sa_family;
    if (family != AF_INET && family != AF_INET6)
      continue;
    const uint8_t *ip = node_os_address(entry->ifa_addr, family);
    const uint8_t *mask = node_os_address(entry->ifa_netmask, family);
    char address[INET6_ADDRSTRLEN] = {0}, netmask[INET6_ADDRSTRLEN] = {0};
    inet_ntop(family, ip, address, sizeof address);
    if (mask)
      inet_ntop(family, mask, netmask, sizeof netmask);
    const unsigned char *mac = node_os_mac(all, entry->ifa_name);
    char mac_text[18];
    snprintf(mac_text, sizeof mac_text, "%02x:%02x:%02x:%02x:%02x:%02x", mac[0],
             mac[1], mac[2], mac[3], mac[4], mac[5]);
    tsv record = tsllvm_rt_object_new();
    tsobject *object = as_object(record);
    define(object, ascii("address"), from_str(ascii(address)), DATA_PROPERTY);
    define(object, ascii("netmask"), from_str(ascii(netmask)), DATA_PROPERTY);
    define(object, ascii("family"),
           from_str(ascii(family == AF_INET ? "IPv4" : "IPv6")), DATA_PROPERTY);
    define(object, ascii("mac"), from_str(ascii(mac_text)), DATA_PROPERTY);
    define(object, ascii("internal"),
           from_bool(entry->ifa_flags & IFF_LOOPBACK), DATA_PROPERTY);
    int prefix = node_os_subnet_length(mask, family == AF_INET ? 4 : 16);
    tsv cidr = TSV_NULL;
    if (prefix >= 0) {
      char text[INET6_ADDRSTRLEN + 5];
      snprintf(text, sizeof text, "%s/%d", address, prefix);
      cidr = from_str(ascii(text));
    }
    define(object, ascii("cidr"), cidr, DATA_PROPERTY);
    if (family == AF_INET6) {
      const struct sockaddr_in6 *ipv6 =
          (const struct sockaddr_in6 *)entry->ifa_addr;
      define(object, ascii("scopeid"), from_d(ipv6->sin6_scope_id),
             DATA_PROPERTY);
    }
    tsstr *name =
        decode_utf8((const uint8_t *)entry->ifa_name, strlen(entry->ifa_name));
    uint64_t slot = own_slot(as_object(output), name);
    tsv records = slot == MISSING_SLOT
                      ? TSV_UNDEFINED
                      : get_own(as_object(output), slot, output);
    if (records == TSV_UNDEFINED) {
      records = tsllvm_rt_array_new();
      define(as_object(output), name, records, DATA_PROPERTY);
    }
    tsllvm_rt_array_append(records, record);
  }
  freeifaddrs(all);
  return output;
}
