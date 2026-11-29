add_mlir_library(TsllvmConversion
  DynToLLVM.cpp

  DEPENDS
  TsllvmConversionPassIncGen

  LINK_LIBS PUBLIC
  TsllvmDyn
  MLIRArithToLLVM
  MLIRControlFlowToLLVM
  MLIRFuncToLLVM
  MLIRLLVMCommonConversion
  MLIRLLVMDialect
  MLIRPass
  MLIRTransforms
)
