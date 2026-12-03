#ifndef TSLLVM_BANNED_LIBC_H
#define TSLLVM_BANNED_LIBC_H

#include <stdio.h>
#include <string.h>

// Drop fortified libc macros before poisoning their names as well.
#undef strcpy
#undef stpcpy
#undef strncpy
#undef stpncpy
#undef strcat
#undef strncat
#undef sprintf
#undef vsprintf
#undef gets
#pragma GCC poison strcpy stpcpy strncpy stpncpy strcat strncat sprintf vsprintf gets

#endif
