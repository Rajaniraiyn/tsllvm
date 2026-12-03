#ifndef TSLLVM_NULLABILITY_H
#define TSLLVM_NULLABILITY_H

#ifdef __clang__
#define TSLLVM_NONNULL _Nonnull
#define TSLLVM_NULLABLE _Nullable
#else
#define TSLLVM_NONNULL
#define TSLLVM_NULLABLE
#endif

#endif
