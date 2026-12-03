// These C-only probes use the standalone codec without the backend linker.
#define TSLLVM_SCALAR_TEXT
#define main tsllvm_runtime_main
#include "../../../runtime/tsllvm_rt.c"
#undef main
#include "../../../runtime/numbers/tsllvm_fdlibm.c"
#include "../../../runtime/strings/tsllvm_normalize.c"
