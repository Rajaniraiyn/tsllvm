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
    tsv times = tsllvm_rt_object_new();
    static const char *const names[] = {"user", "nice", "sys", "idle", "irq"};
    uint64_t counts[] = {user, nice, sys, idle, irq};
    for (unsigned i = 0; i < 5; ++i)
      define(as_object(times), ascii(names[i]),
             from_d((double)(counts[i] * 1000 / ticks)), DATA_PROPERTY);
    tsv cpu = tsllvm_rt_object_new();
    define(as_object(cpu), ascii("model"), from_str(model), DATA_PROPERTY);
    define(as_object(cpu), ascii("speed"),
           from_d((double)node_os_cpu_speed(id)), DATA_PROPERTY);
    define(as_object(cpu), ascii("times"), times, DATA_PROPERTY);
    tsllvm_rt_array_append(result, cpu);
  }
  fclose(stats);
#endif
  return result;
}
