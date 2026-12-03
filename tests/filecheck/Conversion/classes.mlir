// RUN: %tsllvm build %e2e/classes/class_initialization.js --emit=dyn -o - | FileCheck %s --check-prefix=EVAL
// RUN: %tsllvm build %e2e/classes/class_initialization.js --emit=mlir-llvm -o - | FileCheck %s --check-prefix=HOME
// RUN: %tsllvm build %e2e/classes/class_private.js --emit=mlir-llvm -o - | FileCheck %s --check-prefix=PRIVATE
// RUN: %tsllvm build %e2e/classes/class_construction.js --emit=dyn -o - | FileCheck %s --check-prefix=CTOR
// RUN: %tsllvm build %e2e/classes/class_construction.js --emit=mlir-llvm -o - | FileCheck %s --check-prefix=ABI
// RUN: exe=$(mktemp) && trap 'rm -f "$exe"' EXIT && %tsllvm build %e2e/classes/class_shapes.js -o "$exe" && TSLLVM_DISABLE_CLASS_LAYOUT_PREDICTION=1 "$exe" | FileCheck %s --check-prefix=SHAPE

// EVAL-LABEL: func.func @{{(mod[0-9]+\.eval|tsjs_main)}}
// EVAL: dyn.class.parent
// EVAL: dyn.class.create
// EVAL: dyn.class.prototype
// EVAL: dyn.class.field
// EVAL: dyn.class.method
// EVAL: dyn.class.parent
// EVAL: %[[SUB:[^ ]+]] = dyn.class.create
// EVAL: dyn.class.field %[[SUB]],
// EVAL: dyn.class.static_key
// EVAL: dyn.class.method %[[SUB]], %[[SUB]],
// EVAL: dyn.class.static %[[SUB]], {{.*}}, 0
// EVAL: dyn.class.static %[[SUB]], {{.*}}, 2

// HOME-LABEL: llvm.func @{{(mod[0-9]+\.eval|tsjs_main)}}
// HOME: llvm.call @tsllvm_rt_home_set
// HOME: llvm.call @tsllvm_rt_home_get
// HOME: llvm.call @tsllvm_rt_home_base
// HOME: llvm.call @tsllvm_rt_super_get
// HOME: llvm.call @tsllvm_rt_super_set

// PRIVATE-LABEL: llvm.func @{{(mod[0-9]+\.)?}}tsjs_factory_
// PRIVATE: llvm.call @tsllvm_rt_class_field
// PRIVATE: llvm.call @tsllvm_rt_class_method
// PRIVATE: llvm.call @tsllvm_rt_class_static
// PRIVATE: llvm.call @tsllvm_rt_private_get
// PRIVATE: llvm.call @tsllvm_rt_private_set
// PRIVATE: llvm.call @tsllvm_rt_private_has

// CTOR-LABEL: func.func @{{(mod[0-9]+\.)?}}tsjs_closure.3(
// CTOR-SAME: %new_target: !dyn.value
// CTOR: %lexthis = dyn.cell
// CTOR: dyn.closure {{.*}} (%lexthis{{(, %wrapper)?}}) : (!dyn.ref
// CTOR: dyn.super.call {{.*}}, %self, %new_target, %lexthis(
// CTOR: dyn.constructor.return
// CTOR-LABEL: func.func @{{(mod[0-9]+\.)?}}tsjs_closure.4(
// CTOR: %lexthis = dyn.capture %self, 0 {environment = @{{(mod[0-9]+\.)?}}tsjs_closure.4.entry} : !dyn.ref
// CTOR: dyn.constructor.this
// CTOR-LABEL: func.func @{{(mod[0-9]+\.)?}}tsjs_closure.5(
// CTOR: dyn.super.call {{.*}}, %ctor, %new_target, %lexthis(

// ABI: llvm.call @tsllvm_rt_super_call({{.*}}) : (i64, i64, i64, !llvm.ptr, !llvm.ptr, i64) -> i64
// ABI: llvm.call @tsllvm_rt_constructor_return
// ABI: llvm.call @tsllvm_rt_constructor_this

// SHAPE: Layout
// SHAPE: extra: true
// SHAPE: 2 2 changed 2

// RUN: %tsllvm build %e2e/classes/class_objects.js --emit=dyn -o - | FileCheck %s --check-prefix=NAMED
// NAMED: dyn.function.set_name {{.*}}, %field_key
// NAMED: dyn.class.create {{[^,]+}}, %field_key,
// SHAPE: undefined 17 undefined
// SHAPE-NEXT: 5 true null undefined first,second,third,fourth 7
// SHAPE-NEXT: 5 true null undefined first,second,third,fourth 7
// SHAPE-NEXT: define a 1
// SHAPE-NEXT: define b 2
// SHAPE-NEXT: 2

// RUN: %tsllvm build %e2e/modules/modules-classes/main.mjs --emit=dyn -o - | FileCheck %s --check-prefix=LINK
// LINK: dyn.check_init {{.*}}, "Cyclic"
// LINK: dyn.closure {{.*}}, "initialize", "() => super()", 0, false (%lexthis, %wrapper, %new_target, %self)
// LINK: dyn.closure {{.*}}, "() => super.read()", 0, false (%receiver, %wrapper, %home)

// RUN: %tsllvm build %e2e/classes/class_objects.js --emit=mlir-llvm -o - | FileCheck %s --check-prefix=INSPECT
// INSPECT: llvm.call @tsllvm_rt_console(
// INSPECT: %[[STATUS:[^ ]+]] = llvm.call @tsllvm_rt_console_status()
// INSPECT: llvm.icmp "eq" %[[STATUS]],
// INSPECT: llvm.cond_br
