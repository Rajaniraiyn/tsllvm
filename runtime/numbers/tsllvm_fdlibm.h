#ifndef TSLLVM_FDLIBM_H
#define TSLLVM_FDLIBM_H

#define TSLLVM_FDLIBM_HIDDEN __attribute__((visibility("hidden")))

TSLLVM_FDLIBM_HIDDEN double fdlibm_acos(double x);
TSLLVM_FDLIBM_HIDDEN double fdlibm_acosh(double x);
TSLLVM_FDLIBM_HIDDEN double fdlibm_asin(double x);
TSLLVM_FDLIBM_HIDDEN double fdlibm_asinh(double x);
TSLLVM_FDLIBM_HIDDEN double fdlibm_atan(double x);
TSLLVM_FDLIBM_HIDDEN double fdlibm_atan2(double y, double x);
TSLLVM_FDLIBM_HIDDEN double fdlibm_atanh(double x);
TSLLVM_FDLIBM_HIDDEN double fdlibm_cbrt(double x);
TSLLVM_FDLIBM_HIDDEN double fdlibm_cos(double x);
TSLLVM_FDLIBM_HIDDEN double fdlibm_cosh(double x);
TSLLVM_FDLIBM_HIDDEN double fdlibm_exp(double x);
TSLLVM_FDLIBM_HIDDEN double fdlibm_expm1(double x);
TSLLVM_FDLIBM_HIDDEN double fdlibm_log(double x);
TSLLVM_FDLIBM_HIDDEN double fdlibm_log10(double x);
TSLLVM_FDLIBM_HIDDEN double fdlibm_log1p(double x);
TSLLVM_FDLIBM_HIDDEN double fdlibm_log2(double x);
TSLLVM_FDLIBM_HIDDEN double fdlibm_sin(double x);
TSLLVM_FDLIBM_HIDDEN double fdlibm_sinh(double x);
TSLLVM_FDLIBM_HIDDEN double fdlibm_tan(double x);
TSLLVM_FDLIBM_HIDDEN double fdlibm_tanh(double x);

#undef TSLLVM_FDLIBM_HIDDEN

#endif
