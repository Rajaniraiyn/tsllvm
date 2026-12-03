use crate::{llvm_config::Installation, run, runtime_abi};
use std::{path::Path, process::Command};

pub fn generate(llvm: &Installation, inc: &Path, gen_inc: &Path, runtime_abi_td: &Path) {
    let tblgen = llvm.bindir.join("mlir-tblgen");
    let tg = |td: &Path, args: &[&str], dest: &Path| {
        std::fs::create_dir_all(dest.parent().unwrap()).unwrap();
        run(Command::new(&tblgen)
            .args(args)
            .arg("-I")
            .arg(inc)
            .arg("-I")
            .arg(&llvm.includedir)
            .arg(td)
            .arg("-o")
            .arg(dest));
    };
    let dyn_td = inc.join("tsllvm/Dialect/Dyn/DynOps.td");
    let dyn_out = gen_inc.join("tsllvm/Dialect/Dyn");
    for (args, file) in [
        (&["-gen-op-decls"][..], "DynOps.h.inc"),
        (&["-gen-op-defs"], "DynOps.cpp.inc"),
        (&["-gen-enum-decls"], "DynEnums.h.inc"),
        (&["-gen-enum-defs"], "DynEnums.cpp.inc"),
        (
            &["-gen-attrdef-decls", "-attrdefs-dialect=dyn"],
            "DynAttrs.h.inc",
        ),
        (
            &["-gen-attrdef-defs", "-attrdefs-dialect=dyn"],
            "DynAttrs.cpp.inc",
        ),
        (
            &["-gen-dialect-decls", "-dialect=dyn"],
            "DynOpsDialect.h.inc",
        ),
        (
            &["-gen-dialect-defs", "-dialect=dyn"],
            "DynOpsDialect.cpp.inc",
        ),
        (
            &["-gen-typedef-decls", "-typedefs-dialect=dyn"],
            "DynOpsTypes.h.inc",
        ),
        (
            &["-gen-typedef-defs", "-typedefs-dialect=dyn"],
            "DynOpsTypes.cpp.inc",
        ),
    ] {
        tg(&dyn_td, args, &dyn_out.join(file));
    }
    tg(
        &inc.join("tsllvm/Conversion/Passes.td"),
        &["-gen-pass-decls", "-name", "Conversion"],
        &gen_inc.join("tsllvm/Conversion/Passes.h.inc"),
    );
    tg(
        &inc.join("tsllvm/Dialect/Dyn/Transforms/Passes.td"),
        &["-gen-pass-decls", "-name", "DynTransforms"],
        &gen_inc.join("tsllvm/Dialect/Dyn/Transforms/Passes.h.inc"),
    );
    runtime_abi::generate(&llvm.bindir.join("llvm-tblgen"), runtime_abi_td, gen_inc);
}
