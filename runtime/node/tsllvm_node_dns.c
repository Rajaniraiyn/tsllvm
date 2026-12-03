#include <arpa/inet.h>
#include <net/if.h>
#include <netdb.h>

typedef struct {
  tsworker_request worker;
  tsv promise;
  struct sockaddr_storage endpoint;
  socklen_t endpoint_size;
  char hostname[NI_MAXHOST], service[NI_MAXSERV];
  int error, system_error;
} tsdns_service_request;

static socklen_t dns_parse_address(tsstr *text, struct sockaddr_storage *out) {
  char address[INET6_ADDRSTRLEN];
  uint32_t length = 0;
  while (length < text->len && text->units[length] != '%') {
    uint16_t unit = text->units[length];
    if (!unit || unit > 127 || length == sizeof address - 1)
      return 0;
    address[length++] = (char)unit;
  }
  address[length] = '\0';
  struct sockaddr_in v4 = {.sin_family = AF_INET};
  if (length == text->len && inet_pton(AF_INET, address, &v4.sin_addr) == 1) {
#ifdef __APPLE__
    v4.sin_len = sizeof v4;
#endif
    memcpy(out, &v4, sizeof v4);
    return sizeof v4;
  }

  struct sockaddr_in6 v6 = {.sin6_family = AF_INET6};
  if (inet_pton(AF_INET6, address, &v6.sin6_addr) != 1)
    return 0;
  if (length < text->len) {
    char zone[IF_NAMESIZE];
    uint32_t start = length + 1;
    uint32_t count = text->len - start;
    if (!count)
      return 0;
    for (uint32_t i = 0; i < count; ++i) {
      uint16_t unit = text->units[start + i];
      if (!((unit >= '0' && unit <= '9') || (unit >= 'a' && unit <= 'z') ||
            (unit >= 'A' && unit <= 'Z') || unit == '-' || unit == '.' ||
            unit == ':'))
        return 0;
      if (i < sizeof zone)
        zone[i] = (char)unit;
    }
    if (count < sizeof zone) {
      zone[count] = '\0';
      v6.sin6_scope_id = if_nametoindex(zone);
    }
  }
#ifdef __APPLE__
  v6.sin6_len = sizeof v6;
#endif
  memcpy(out, &v6, sizeof v6);
  return sizeof v6;
}

static double dns_port_value(tsv port) {
  if (is_str(port)) {
    tsstr *text = as_str(port);
    uint32_t index = 0;
    while (index < text->len && is_js_ws(text->units[index]))
      ++index;
    if (index == text->len)
      return NAN;
  } else if (!is_num(port)) {
    return NAN;
  }
  return to_number(port);
}

static tsv dns_bad_port(tsv port) {
  CONSOLE_LINE(message);
  put_cstr(&message, "Port should be >= 0 and < 65536. Received ");
  node_received(&message, port);
  put_unit(&message, '.');
  tsv error = node_error(RANGE_ERROR, "ERR_SOCKET_BAD_PORT", &message);
  dispose_line(&message);
  return error;
}

static void execute_dns_service(tsworker_request *worker) {
  tsdns_service_request *request = (tsdns_service_request *)worker;
  request->error = getnameinfo((const struct sockaddr *)&request->endpoint,
                               request->endpoint_size, request->hostname,
                               sizeof request->hostname, request->service,
                               sizeof request->service, NI_NAMEREQD);
  if (request->error == EAI_SYSTEM)
    request->system_error = errno;
}

// Node exposes fixed resolver error numbers regardless of the host EAI ABI.
static tsv dns_service_error(int error, int system_error) {
  int number = 4094;
  const char *code = "UNKNOWN";
  if (error == EAI_SYSTEM) {
    number = system_error;
    code = node_system_errno(system_error).name;
  } else {
    static const struct {
      int native, node;
      const char *code;
    } errors[] = {
        {EAI_AGAIN, 3001, "EAI_AGAIN"},
        {EAI_BADFLAGS, 3002, "EAI_BADFLAGS"},
        {EAI_FAIL, 3004, "EAI_FAIL"},
        {EAI_FAMILY, 3005, "EAI_FAMILY"},
        {EAI_MEMORY, 3006, "EAI_MEMORY"},
#ifdef EAI_NODATA
        {EAI_NODATA, 3007, "ENOTFOUND"},
#endif
        {EAI_NONAME, 3008, "ENOTFOUND"},
        {EAI_OVERFLOW, 3009, "EAI_OVERFLOW"},
        {EAI_SERVICE, 3010, "EAI_SERVICE"},
        {EAI_SOCKTYPE, 3011, "EAI_SOCKTYPE"},
    };
    for (size_t i = 0; i < sizeof errors / sizeof *errors; ++i) {
      if (errors[i].native == error) {
        number = errors[i].node;
        code = errors[i].code;
        break;
      }
    }
  }
  CONSOLE_LINE(message);
  put_cstr(&message, "getnameinfo ");
  put_cstr(&message, code);
  tsv result = node_make_system_error(&message);
  node_define_system_fields(
      as_object(result),
      node_system_fields(number, (tsnode_errno){.name = code}, "getnameinfo"),
      NULL);
  return result;
}

static void complete_dns_service(tsjob *job) {
  tsdns_service_request *request = (tsdns_service_request *)job;
  tsv result;
  if (request->error) {
    result = dns_service_error(request->error, request->system_error);
  } else {
    result = tsllvm_rt_object_new();
    define(as_object(result), ascii("hostname"),
           from_str(ascii(request->hostname)), DATA_PROPERTY);
    define(as_object(result), ascii("service"),
           from_str(ascii(request->service)), DATA_PROPERTY);
  }
  settle(as_promise(request->promise), request->error != 0, result);
  free(request);
}

static tsv node_dns_lookupService(tsv self __attribute__((unused)),
                                  tsv receiver __attribute__((unused)),
                                  const tsv *args, uint64_t n,
                                  NATIVE_NEW_TARGET) {
  if (n != 2)
    return node_error_ascii(
        TYPE_ERROR, "ERR_MISSING_ARGS",
        "The \"address\" and \"port\" arguments must be specified");
  tsv address = args[0], port = args[1];
  if (!is_str(address))
    return node_invalid_type("The \"address\" argument must be of type string",
                             address);
  struct sockaddr_storage endpoint = {0};
  socklen_t length = dns_parse_address(as_str(address), &endpoint);
  if (!length)
    return node_invalid_value("address", "is invalid", address);
  double value = dns_port_value(port);
  if (!(value >= 0 && value <= 65535 && trunc(value) == value))
    return dns_bad_port(port);
  if (endpoint.ss_family == AF_INET)
    ((struct sockaddr_in *)&endpoint)->sin_port = htons((uint16_t)value);
  else
    ((struct sockaddr_in6 *)&endpoint)->sin6_port = htons((uint16_t)value);

  activate_dynamic_dispatcher();
  init_promise();
  tspromise *promise = new_promise(promise_prototype);
  tsdns_service_request *request = xrealloc(NULL, sizeof *request);
  *request = (tsdns_service_request){
      .worker = {.host.completion.run = complete_dns_service,
                 .execute = execute_dns_service},
      .promise = boxed_object(promise),
      .endpoint = endpoint,
      .endpoint_size = length,
  };
  int error =
      host_submit_in_lane(&worker_dns, &request->worker, &request->promise, 1);
  if (error) {
    request->error = EAI_SYSTEM;
    request->system_error = error;
    complete_dns_service(&request->worker.host.completion);
  }
  return boxed_object(promise);
}
