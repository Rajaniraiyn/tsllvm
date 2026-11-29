add_llvm_executable(tsllvm-opt tsllvm-opt.cpp)
llvm_update_compile_flags(tsllvm-opt)
target_link_libraries(tsllvm-opt PRIVATE
  TsllvmDyn
  MLIRArithDialect
  MLIRFuncDialect
  MLIROptLib
  MLIRTransforms
)
mlir_check_all_link_libraries(tsllvm-opt)
