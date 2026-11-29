#ifndef TSLLVM_DIALECT_DYN_DYNCLASSOPS_TD
#define TSLLVM_DIALECT_DYN_DYNCLASSOPS_TD

def Dyn_ClassParentOp : Dyn_ObjectUnary<"class.parent"> {
  let summary = "Validate heritage and read the instance prototype parent";
}

def Dyn_ClassCreateOp : Dyn_Op<"class.create"> {
  let summary = "Make a class constructor and its prototype";
  let arguments = (ins Dyn_ValueType:$body, Dyn_ValueType:$name, Dyn_ValueType:$source,
                       Dyn_ValueType:$heritage, Dyn_ValueType:$parent);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$body `,` $name `,` $source `,` $heritage `,` $parent attr-dict";
}

def Dyn_FunctionSetNameOp : Dyn_ObjectBinary<"function.set_name">;

def Dyn_ClassStaticKeyOp : Dyn_ObjectUnary<"class.static_key">;

def Dyn_ClassPrototypeOp : Dyn_ObjectUnary<"class.prototype">;

def Dyn_ClassMethodOp : Dyn_Op<"class.method"> {
  let summary = "Install a method, getter or setter with its home object";
  let arguments = (ins Dyn_ValueType:$classValue, Dyn_ValueType:$home, Dyn_ValueType:$key,
                       Dyn_ValueType:$function, I64Attr:$mode);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$classValue `,` $home `,` $key `,` $function `,` $mode attr-dict";
}

def Dyn_ClassFieldOp : Dyn_ObjectWrite<"class.field"> {
  let summary = "Register an instance field initializer in source order";
}
def Dyn_ClassStaticOp : Dyn_ObjectWrite<"class.static"> {
  let summary = "Evaluate and define a static field or run a static block";
}

def Dyn_HomeSetOp : Dyn_Op<"home.set"> {
  let arguments = (ins Dyn_ValueType:$function, Dyn_ValueType:$home);
  let assemblyFormat = "$function `,` $home attr-dict";
}
def Dyn_HomeGetOp : Dyn_ObjectUnary<"home.get">;
def Dyn_HomeBaseOp : Dyn_ObjectUnary<"home.base">;

class Dyn_ClassReference<string mnemonic> : Dyn_Op<mnemonic> {
  let arguments = (ins Dyn_ValueType:$receiver, Dyn_ValueType:$base, Dyn_ValueType:$key);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$receiver `,` $base `,` $key attr-dict";
}

def Dyn_PrivateHasOp : Dyn_ClassReference<"private.has">;
def Dyn_PrivateGetOp : Dyn_ClassReference<"private.get">;
def Dyn_SuperGetOp : Dyn_ClassReference<"super.get">;

def Dyn_PrivateSetOp : Dyn_Op<"private.set"> {
  let arguments = (ins Dyn_ValueType:$receiver, Dyn_ValueType:$brand,
                       Dyn_ValueType:$key, Dyn_ValueType:$value);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$receiver `,` $brand `,` $key `,` $value attr-dict";
}

def Dyn_SuperSetOp : Dyn_Op<"super.set"> {
  let arguments = (ins Dyn_ValueType:$receiver, Dyn_ValueType:$base,
                       Dyn_ValueType:$key, Dyn_ValueType:$value, I64Attr:$mode);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$receiver `,` $base `,` $key `,` $value `,` $mode attr-dict";
}
def Dyn_SuperDeleteOp : Dyn_ObjectUnary<"super.delete">;

def Dyn_SuperCallOp : Dyn_Op<"super.call"> {
  let summary = "Construct the base and initialize the derived this binding";
  let arguments = (ins Dyn_ValueType:$base, Dyn_ValueType:$constructor,
                       Dyn_ValueType:$newTarget, Dyn_RefType:$receiver,
                       Variadic<Dyn_ValueType>:$args);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$base `,` $constructor `,` $newTarget `,` $receiver `(` $args `)` attr-dict";
}

def Dyn_ConstructorThisOp : Dyn_ObjectUnary<"constructor.this">;
def Dyn_ConstructorReturnOp : Dyn_ObjectBinary<"constructor.return">;

#endif // TSLLVM_DIALECT_DYN_DYNCLASSOPS_TD
