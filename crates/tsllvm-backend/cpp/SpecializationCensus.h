#ifndef TSLLVM_SPECIALIZATION_CENSUS_H
#define TSLLVM_SPECIALIZATION_CENSUS_H

#include <memory>

namespace llvm {
class DiagnosticHandler;
class Module;
class raw_ostream;
} // namespace llvm

namespace tsllvm::backend {

// `--print specialization`: per runtime entry point, how many program call
// sites LLVM inlined or deleted, left on a cold path, or left general, and
// what blocked the general ones. Tagging adds metadata and one string
// attribute, so a census build is not byte-identical to a normal one.
class SpecializationCensus {
public:
  struct State;
  SpecializationCensus();
  ~SpecializationCensus();
  // Number the runtime calls of the lowered program, before linking.
  void tagProgram(llvm::Module &program);
  // Tag the calls runtime bodies make, after linking and before optimization.
  void tagLinked(llvm::Module &mod);
  // Collects optimization remarks while it is the context's handler.
  std::unique_ptr<llvm::DiagnosticHandler> handler();
  // One `tsllvm specialization {json}` line, after optimization.
  void report(llvm::Module &mod, llvm::raw_ostream &os);

private:
  std::unique_ptr<State> state;
};

} // namespace tsllvm::backend

#endif
