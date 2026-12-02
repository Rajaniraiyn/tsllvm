// Lowering of intl services and their native providers.

#include "IntlProviderABI.h"
#include "LoweringRuntime.h"

namespace tsllvm::lowering {

#include "IntlDateLowering.inc"
#include "IntlDisplayLowering.inc"
#include "IntlListLowering.inc"
#include "IntlLocaleLowering.inc"
#include "IntlLowering.inc"
#include "IntlNumberLowering.inc"
#include "IntlPluralLowering.inc"
#include "IntlProviderCalls.inc"
#include "IntlRelativeLowering.inc"
#include "IntlSegmenterLowering.inc"

} // namespace tsllvm::lowering
