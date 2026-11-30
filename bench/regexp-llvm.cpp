// Measurement-only backend for the standalone matcher ABI. Use one native LLVM
// target and lower the matcher graph directly to LLVM IR, without MLIR.
extern "C" {
#include "tsllvm_regexp_native.h"
}

#include "llvm/ExecutionEngine/Orc/LLJIT.h"
#include "llvm/IR/IRBuilder.h"
#include "llvm/Support/TargetSelect.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

using namespace llvm;
using namespace llvm::orc;

static std::unique_ptr<LLJIT> makeCompiler() {
  if (InitializeNativeTarget() || InitializeNativeTargetAsmPrinter())
    return nullptr;
  auto jit = LLJITBuilder()
                 .setLinkProcessSymbolsByDefault(false)
                 .setPlatformSetUp(setUpInactivePlatform)
                 .create();
  if (!jit) {
    logAllUnhandledErrors(jit.takeError(), errs());
    return nullptr;
  }
  return std::move(*jit);
}

extern "C" uintptr_t tsllvm_regexp_emit_llvm(const tsllvm_rx_block *graph,
                                             size_t count, size_t entry,
                                             const uintptr_t *helpers,
                                             size_t helperCount) {
  static auto jit = makeCompiler();
  static unsigned serial = 0;
  if (!jit || helperCount != RX_HELPER_COUNT)
    return 0;
  auto ctx = std::make_unique<LLVMContext>();
  std::string name = "match" + std::to_string(serial++);
  auto module = std::make_unique<Module>(name, *ctx);
  module->setDataLayout(jit->getDataLayout());
  module->setTargetTriple(jit->getTargetTriple());
  IRBuilder<> ir(*ctx);
  auto *i64 = ir.getInt64Ty();
  auto *ptr = ir.getPtrTy();
  auto *matchType = FunctionType::get(ir.getInt32Ty(), {ptr}, false);
  auto *helperType = FunctionType::get(i64, {ptr, i64, i64}, false);
  auto *charType = FunctionType::get(i64, {ptr, ptr, i64, i64}, false);
  auto *matcher =
      Function::Create(matchType, GlobalValue::ExternalLinkage, name, *module);
  auto *state = matcher->getArg(0);
  auto *head = BasicBlock::Create(*ctx, "entry", matcher);
  std::vector<BasicBlock *> blocks;
  for (size_t i = 0; i < count; ++i)
    blocks.push_back(BasicBlock::Create(*ctx, "", matcher));
  ir.SetInsertPoint(head);
  ir.CreateBr(blocks[entry]);

  auto helper = [&](size_t slot) {
    return ConstantExpr::getIntToPtr(ir.getInt64(helpers[slot]), ptr);
  };
  for (size_t i = 0; i < count; ++i) {
    ir.SetInsertPoint(blocks[i]);
    std::vector<Value *> results;
    auto value = [&](tsllvm_rx_operand operand) -> Value * {
      if (operand.slot == SIZE_MAX)
        return ir.getInt64(operand.immediate);
      return results[operand.slot];
    };
    for (size_t n = 0; n < graph[i].count; ++n) {
      const auto &op = graph[i].instructions[n];
      if (op.op < RX_CHARACTER) {
        results.push_back(ir.CreateCall(helperType,
                                        helper(tsllvm_rx_step_helper(op.op)),
                                        {state, value(op.a), value(op.b)}));
        continue;
      }
      if (op.op == RX_CHARACTER) {
        auto *data = ir.CreateGlobalString(
            StringRef(reinterpret_cast<const char *>(op.ranges),
                      op.range_count * 8),
            "", 0, module.get(), false);
        results.push_back(ir.CreateCall(
            charType, helper(RX_HELPER_character),
            {state, data, ir.getInt64(op.range_count), value(op.a)}));
        continue;
      }
      Value *a = value(op.a), *b = value(op.b);
      switch (op.op) {
      case RX_NOT_EQUAL:
        results.push_back(ir.CreateZExt(ir.CreateICmpNE(a, b), i64));
        break;
      case RX_LESS:
        results.push_back(ir.CreateZExt(ir.CreateICmpULT(a, b), i64));
        break;
      case RX_AT_LEAST:
        results.push_back(ir.CreateZExt(ir.CreateICmpUGE(a, b), i64));
        break;
      case RX_OR:
        results.push_back(ir.CreateOr(a, b));
        break;
      case RX_ADD:
        results.push_back(ir.CreateAdd(a, b));
        break;
      }
    }
    const auto &exit = graph[i].exit;
    switch (exit.op) {
    case RX_RETURN:
      ir.CreateRet(ir.CreateTrunc(value(exit.value), ir.getInt32Ty()));
      break;
    case RX_JUMP:
      ir.CreateBr(blocks[exit.target]);
      break;
    case RX_BRANCH:
      ir.CreateCondBr(ir.CreateICmpNE(value(exit.value), ir.getInt64(0)),
                      blocks[exit.target], blocks[exit.otherwise]);
      break;
    case RX_SWITCH: {
      auto *branches = ir.CreateSwitch(value(exit.value),
                                       blocks[exit.otherwise], exit.case_count);
      for (size_t n = 0; n < exit.case_count; ++n)
        branches->addCase(ir.getInt64(exit.cases[n].value),
                          blocks[exit.cases[n].target]);
      break;
    }
    }
  }

  if (auto error = jit->addIRModule(
          ThreadSafeModule(std::move(module), std::move(ctx)))) {
    logAllUnhandledErrors(std::move(error), errs());
    return 0;
  }
  auto address = jit->lookup(name);
  if (!address) {
    logAllUnhandledErrors(address.takeError(), errs());
    return 0;
  }
  return address->getValue();
}
