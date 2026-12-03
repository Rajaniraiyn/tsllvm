#ifndef TSLLVM_COLD_PATH_H
#define TSLLVM_COLD_PATH_H

#define RT_COLD __attribute__((cold, noinline))
#if defined(__clang__) && defined(__linux__) &&                                \
    (defined(__x86_64__) || defined(__aarch64__))
#define RT_COLD_PATH RT_COLD __attribute__((preserve_most))
#else
#define RT_COLD_PATH RT_COLD
#endif

#endif
