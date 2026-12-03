#include "LoweringRuntime.h"

#include "llvm/ADT/STLExtras.h"
#include "llvm/Support/ErrorHandling.h"
#include <iterator>

namespace tsllvm::lowering {
namespace {

enum class RuntimeType { Void, Word, I32, F64, Ptr };

struct RuntimeEntry {
  StringLiteral name;
  RuntimeType result;
  ArrayRef<RuntimeType> params;
  bool cold;
  bool noreturn;
};

#include "RuntimeEntries.inc"

Type runtimeType(Runtime &rt, RuntimeType type) {
  switch (type) {
  case RuntimeType::Void:
    return rt.voidTy();
  case RuntimeType::Word:
    return rt.i64();
  case RuntimeType::I32:
    return rt.i32();
  case RuntimeType::F64:
    return Float64Type::get(rt.module.getContext());
  case RuntimeType::Ptr:
    return rt.ptr();
  }
  llvm_unreachable("invalid runtime ABI type");
}

} // namespace

LLVM::LLVMFuncOp Runtime::declare(OpBuilder &b, StringRef name) {
  auto entry = llvm::lower_bound(entries, name,
                                 [](const RuntimeEntry &entry, StringRef key) {
                                   return entry.name < key;
                                 });
  if (entry == std::end(entries) || entry->name != name)
    llvm::report_fatal_error(Twine("missing runtime ABI entry: ") + name);

  SmallVector<Type> params;
  for (RuntimeType param : entry->params)
    params.push_back(runtimeType(*this, param));
  auto function = declare(b, name, runtimeType(*this, entry->result), params);
  if (entry->cold)
    function.setColdAttr(b.getUnitAttr());
  if (entry->noreturn)
    function.setNoreturnAttr(b.getUnitAttr());
  return function;
}

} // namespace tsllvm::lowering
