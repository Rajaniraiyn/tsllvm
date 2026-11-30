// This type belongs to the Clang TBAA family so its accesses can be
// distinguished from the runtime's heap fields. A proven private binding
// can only be accessed by generated slot operations. Shared cells, indirect
// references and unknown callers use untagged accesses.
static ArrayAttr privateSlotTbaa(OpBuilder &builder) {
  auto *ctx = builder.getContext();
  auto root =
      LLVM::TBAARootAttr::get(ctx, builder.getStringAttr("Simple C/C++ TBAA"));
  auto bytes = LLVM::TBAATypeDescriptorAttr::get(
      ctx, "omnipotent char", {LLVM::TBAAMemberAttr::get(root, 0)});
  auto slot = LLVM::TBAATypeDescriptorAttr::get(
      ctx, "tsllvm private binding", {LLVM::TBAAMemberAttr::get(bytes, 0)});
  return builder.getArrayAttr({LLVM::TBAATagAttr::get(slot, slot, 0)});
}
