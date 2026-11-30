#ifndef TSLLVM_LINK_FEATURES_H
#define TSLLVM_LINK_FEATURES_H

// The compiler fixes these bits before LLVM internalization. Standalone
// runtime bitcode starts with all features available.
enum {
  TSLLVM_LINK_OBJECTS = 1U << 0,
  TSLLVM_LINK_BIGINT = 1U << 1,
  TSLLVM_LINK_PROXY = 1U << 2,
  TSLLVM_LINK_ALL = TSLLVM_LINK_OBJECTS | TSLLVM_LINK_BIGINT |
      TSLLVM_LINK_PROXY,
};

#endif
