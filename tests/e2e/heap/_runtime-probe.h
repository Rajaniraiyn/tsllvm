// These C-only probes use the standalone codec without the backend linker.
#define TSLLVM_SCALAR_TEXT
#define main tsllvm_runtime_main
#include "../../../runtime/tsllvm_rt.c"
#undef main
#include "../../../runtime/heap/tsllvm_heap_native_roots.c"
#include "../../../runtime/node/tsllvm_node_fs_stat_target.c"
#include "../../../runtime/node/tsllvm_node_os_memory.c"
#include "../../../runtime/node/tsllvm_node_os_network_target.c"
#include "../../../runtime/numbers/tsllvm_decimal.c"
#include "../../../runtime/numbers/tsllvm_fdlibm.c"
#include "../../../runtime/numbers/tsllvm_math.c"
#include "../../../runtime/numbers/tsllvm_shortest_decimal.c"
#include "../../../runtime/strings/tsllvm_normalize.c"
#include "../../../runtime/strings/tsllvm_utf8.c"
