#include "tsllvm_icu_provider.h"

#include <pthread.h>
#include <unicode/udata.h>

static pthread_once_t provider_once = PTHREAD_ONCE_INIT;
static bool provider_ready;

static void select_linked_data(void) {
  UErrorCode status = U_ZERO_ERROR;
  udata_setFileAccess(UDATA_NO_FILES, &status);
  provider_ready = U_SUCCESS(status);
}

bool tsllvm_icu_init(void) {
  return pthread_once(&provider_once, select_linked_data) == 0 &&
         provider_ready;
}
