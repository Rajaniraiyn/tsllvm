// RUN: tsllvm-opt %s --tsllvm-lower-to-llvm | FileCheck %s --check-prefix=TYPED
// RUN: tsllvm-opt %s '--tsllvm-lower-to-llvm=slot-facts=false' | FileCheck %s --check-prefix=BOXED

// TYPED-LABEL: llvm.func @owner(
// TYPED: %[[REF:.*]] = llvm.call @tsllvm_rt_string_ref_lit
// TYPED: %[[BITS:.*]] = llvm.ptrtoint %[[REF]]
// TYPED: llvm.call @tsllvm_rt_frame_store({{.*}}, %[[BITS]])
// BOXED-LABEL: llvm.func @owner(
// BOXED: %[[BOX:.*]] = llvm.call @tsllvm_rt_string_lit
// BOXED: llvm.call @tsllvm_rt_frame_store({{.*}}, %[[BOX]])
func.func @owner() -> !dyn.value {
  %frame = dyn.async.frame @resume, [!dyn.value]
  %saved = dyn.string "prefix"
  dyn.frame.save %frame, %saved, 0 {entry = @resume} : !dyn.value
  %result = dyn.async.run %frame
  return %result : !dyn.value
}

// TYPED-LABEL: llvm.func @resume(
// TYPED: %[[WORD:.*]] = llvm.call @tsllvm_rt_frame_load
// TYPED: %[[VALUE:.*]] = llvm.inttoptr %[[WORD]]
// TYPED: llvm.call @tsllvm_rt_string_ref_truthy(%[[VALUE]])
// BOXED-LABEL: llvm.func @resume(
// BOXED: llvm.call @tsllvm_rt_truthy
func.func @resume(%frame: !dyn.ref, %state: i64, %kind: i64, %input: !dyn.value) -> !dyn.value {
  %saved = dyn.frame.restore %frame, 0 {entry = @resume} : !dyn.value
  %truthy = dyn.truthy %saved
  cf.cond_br %truthy, ^yes, ^no
^yes:
  return %saved : !dyn.value
^no:
  return %input : !dyn.value
}
