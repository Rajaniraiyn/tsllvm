#ifdef __APPLE__
#include <mach/mach.h>
#include <sys/sysctl.h>
#endif

#if defined(__linux__) || defined(__APPLE__)
static void node_os_append_cpu(tsv result, tsstr *model, uint64_t speed,
                               const uint64_t counts[5]) {
  tsv times = tsllvm_rt_object_new();
  static const char *const names[] = {"user", "nice", "sys", "idle", "irq"};
  for (unsigned i = 0; i < 5; ++i)
    define(as_object(times), ascii(names[i]), from_d((double)counts[i]),
           DATA_PROPERTY);
  tsv cpu = tsllvm_rt_object_new();
  define(as_object(cpu), ascii("model"), from_str(model), DATA_PROPERTY);
  define(as_object(cpu), ascii("speed"), from_d((double)speed), DATA_PROPERTY);
  define(as_object(cpu), ascii("times"), times, DATA_PROPERTY);
  tsllvm_rt_array_append(result, cpu);
}
#endif

#ifdef __linux__
static tsstr *node_os_cpu_model(void) {
  FILE *info = fopen("/proc/cpuinfo", "r");
  if (!info)
    return ascii("unknown");
  char line[512];
  tsstr *model = NULL;
  while (fgets(line, sizeof line, info)) {
    if (strncmp(line, "model name", sizeof "model name" - 1) != 0)
      continue;
    char *start = strchr(line, ':');
    if (!start)
      continue;
    do {
      ++start;
    } while (*start == ' ' || *start == '\t');
    model = decode_utf8((const uint8_t *)start, strcspn(start, "\n"));
    break;
  }
  fclose(info);
  return model ? model : ascii("unknown");
}

static uint64_t node_os_cpu_speed(unsigned index) {
  char path[128];
  snprintf(path, sizeof path,
           "/sys/devices/system/cpu/cpu%u/cpufreq/scaling_cur_freq", index);
  FILE *info = fopen(path, "r");
  if (!info)
    return 0;
  uint64_t speed = 0;
  if (fscanf(info, "%" SCNu64, &speed) != 1)
    speed = 0;
  fclose(info);
  return speed / 1000;
}
#endif

NODE_OS_NATIVE(cpus) {
  tsv result = tsllvm_rt_array_new();
#ifdef __linux__
  FILE *stats = fopen("/proc/stat", "r");
  if (!stats)
    return result;
  long ticks = sysconf(_SC_CLK_TCK);
  if (ticks <= 0) {
    fclose(stats);
    return result;
  }
  tsstr *model = node_os_cpu_model();
  char line[512];
  while (fgets(line, sizeof line, stats)) {
    if (strncmp(line, "cpu", 3) != 0)
      break;
    unsigned id;
    uint64_t user, nice, sys, idle, irq;
    int fields = sscanf(line,
                        "cpu%u %" SCNu64 " %" SCNu64 " %" SCNu64 " %" SCNu64
                        " %*" SCNu64 " %" SCNu64,
                        &id, &user, &nice, &sys, &idle, &irq);
    if (fields != 6 || line[3] < '0' || line[3] > '9')
      continue;
    uint64_t counts[] = {user, nice, sys, idle, irq};
    for (unsigned i = 0; i < 5; ++i)
      counts[i] = counts[i] * 1000 / ticks;
    node_os_append_cpu(result, model, node_os_cpu_speed(id), counts);
  }
  fclose(stats);
#elif defined(__APPLE__)
  long ticks = sysconf(_SC_CLK_TCK);
  if (ticks <= 0)
    return result;
  char brand[512];
  size_t size = sizeof brand;
  if (sysctlbyname("machdep.cpu.brand_string", brand, &size, NULL, 0) < 0) {
    size = sizeof brand;
    if (sysctlbyname("hw.model", brand, &size, NULL, 0) < 0)
      return result;
  }
  uint64_t speed = 0;
  size = sizeof speed;
  if (sysctlbyname("hw.cpufrequency", &speed, &size, NULL, 0) < 0 || !speed)
    // Node's libuv uses this value when Apple Silicon exposes no frequency.
    speed = UINT64_C(2400000000);

  natural_t cpus;
  processor_info_array_t info;
  mach_msg_type_number_t count;
  mach_port_t host = mach_host_self();
  kern_return_t status =
      host_processor_info(host, PROCESSOR_CPU_LOAD_INFO, &cpus, &info, &count);
  mach_port_deallocate(mach_task_self(), host);
  if (status != KERN_SUCCESS)
    return result;

  tsstr *model =
      decode_utf8((const uint8_t *)brand, strnlen(brand, sizeof brand));
  const processor_cpu_load_info_data_t *loads =
      (const processor_cpu_load_info_data_t *)info;
  // Match the millisecond conversion used by libuv on Darwin.
  uint64_t milliseconds = 1000 / ticks;
  for (natural_t i = 0; i < cpus; ++i) {
    const natural_t *load = loads[i].cpu_ticks;
    uint64_t counts[] = {load[CPU_STATE_USER] * milliseconds,
                         load[CPU_STATE_NICE] * milliseconds,
                         load[CPU_STATE_SYSTEM] * milliseconds,
                         load[CPU_STATE_IDLE] * milliseconds, 0};
    node_os_append_cpu(result, model, speed / 1000000, counts);
  }
  vm_deallocate(mach_task_self(), (vm_address_t)info,
                (vm_size_t)count * sizeof *info);
#endif
  return result;
}
