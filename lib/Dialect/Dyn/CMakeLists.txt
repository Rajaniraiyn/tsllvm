add_mlir_dialect_library(TsllvmDyn
  DynDialect.cpp
  DynOps.cpp

  ADDITIONAL_HEADER_DIRS
  ${PROJECT_SOURCE_DIR}/include/tsllvm/Dialect/Dyn

  DEPENDS
  MLIRDynOpsIncGen

  LINK_LIBS PUBLIC
  MLIRIR
  MLIRBytecodeOpInterface
  MLIRSideEffectInterfaces
)
