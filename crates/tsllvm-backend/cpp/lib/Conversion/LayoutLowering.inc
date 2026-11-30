// Derive MLIR ABI types from the declarations checked by the C compiler.
template <typename T> static Type layoutType(Runtime &rt) {
  if constexpr (std::is_void_v<T>)
    return rt.voidTy();
  else if constexpr (std::is_pointer_v<T>)
    return rt.ptr();
  else {
    static_assert(std::is_integral_v<T>);
    return IntegerType::get(rt.module.getContext(), sizeof(T) * CHAR_BIT);
  }
}

template <typename Result, typename... Args>
static Value callLayout(Runtime &rt, OpBuilder &b, Location loc, StringRef name,
                        Result (*)(Args...), ValueRange args) {
  SmallVector<Type, sizeof...(Args)> types{layoutType<Args>(rt)...};
  auto fn = rt.declare(b, name, layoutType<Result>(rt), types);
  auto call = LLVM::CallOp::create(b, loc, fn, args);
  if constexpr (!std::is_void_v<Result>)
    return call.getResult();
  return {};
}

// The pointer appears only in an unevaluated expression. The compiler never
// links a native runtime entry to emit a declaration for it.
#define CALL_LAYOUT(entry, ...)                                                \
  callLayout(rt, rw, loc, #entry, static_cast<decltype(&entry)>(nullptr),      \
             ValueRange{__VA_ARGS__})
