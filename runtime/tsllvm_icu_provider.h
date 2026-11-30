#ifndef TSLLVM_ICU_PROVIDER_H
#define TSLLVM_ICU_PROVIDER_H

#include <stdbool.h>

// Select the linked common data before any ICU data access in this process.
bool tsllvm_icu_init(void);

#endif
