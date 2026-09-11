// Build the tsllvm native runtime: Rust `no_std` bitcode (bump allocator,
// syscalls, queues + vendored Rust `ryu`) linked into every program
// module so LLVM inlines/prunes across the boundary. No C, no static lib.
fn main() {

    // Bitcode MUST come from the same rustc/LLVM (22.1.8) — enforced by
    // using cargo's own RUSTC.
    let rustc = std::env::var("RUSTC").expect("RUSTC set by cargo");
    let target = std::env::var("TARGET").expect("TARGET set by cargo");
    let out_dir = std::env::var("OUT_DIR").expect("OUT_DIR set by cargo");
    let bc = format!("{out_dir}/runtime.bc");
    let status = std::process::Command::new(&rustc)
        .args([
            "--edition=2021",
            "--crate-name",
            "tsrt_runtime",
            "--crate-type=lib",
            "--emit=llvm-bc",
            "-O",
            "-C",
            "debuginfo=0",
            "-C",
            "panic=abort",
            "-C",
            "overflow-checks=off",
            "--target",
            &target,
            "runtime/src/lib.rs",
            "-o",
            &bc,
        ])
        .status()
        .expect("spawn rustc for runtime.bc");
    assert!(status.success(), "runtime bitcode build failed");
    // Stub any remaining `core::panicking` / `core::fmt` symbols that
    // `no_std` bitcode still references (bounds checks, debug_assert).
    // They never fire — trap (ud2) is correct for a compiler bug.
    // Generated dynamically so the crate-hash in the mangled names need
    // not be hard-coded.
    {
        let nm_out = std::process::Command::new("llvm-nm")
            .arg(&bc)
            .output()
            .unwrap_or_else(|_| std::process::Command::new("nm").arg(&bc).output().expect("nm"));
        let txt = String::from_utf8_lossy(&nm_out.stdout);
        let mut stubs = String::new();
        stubs.push_str("; auto stubs for missing core symbols\n");
        for line in txt.lines() {
            // llvm-nm: "                 U _RNv..."  |  nm: "                 U _RNv..."
            // Only stub undefined symbols; defined ones (`T`/`R`/`D`/`W`) must be kept.
            if !line.contains(" U ") && !line.contains(" U\t") {
                continue;
            }
            let sym = line.split_whitespace().last().unwrap_or("");
            if sym.is_empty() {
                continue;
            }
            let is_panic = sym.contains("panicking") || sym.contains("slice_index_fail") || sym.contains("slice::index");
            let is_fmt = sym.contains("core3fmt") || sym.contains("Formatter9write_str");
            let is_eh = sym == "rust_eh_personality" || sym == "_rust_eh_personality" || sym.contains("eh_personality");
            if !(is_panic || is_fmt || is_eh) {
                continue;
            }
            // Already defined in the bitcode? `T`/`D` etc — skip.
            // We only saw `U`, so safe to define.
            if is_eh {
                stubs.push_str("define i32 @rust_eh_personality(ptr %a, ...) { ret i32 0 }\n");
                continue;
            }
            // Generic varargs trap stub — LLVM `...` accepts any arity.
            // Define as `ptr, ...` (≥1 arg) so all call sites match.
            stubs.push_str(&format!(
                "define void @\"{sym}\"(ptr %a, ...) {{\n  call void @llvm.trap()\n  unreachable\n}}\n"
            ));
        }
        if stubs.contains("@\"_RNv") || stubs.contains("rust_eh_personality") {
            stubs = String::from("declare void @llvm.trap()\n") + &stubs;
            let stub_ll = format!("{out_dir}/runtime-stubs.ll");
            std::fs::write(&stub_ll, stubs).expect("write stubs");
            let stub_bc = format!("{out_dir}/runtime-stubs.bc");
            let as_status = std::process::Command::new("llvm-as")
                .args([&stub_ll, "-o", &stub_bc])
                .status()
                .unwrap_or_else(|_| {
                    std::process::Command::new("llvm-as-22")
                        .args([&stub_ll, "-o", &stub_bc])
                        .status()
                        .expect("llvm-as")
                });
            assert!(as_status.success(), "llvm-as stubs failed");
            // link stubs into runtime.bc
            let link_status = std::process::Command::new("llvm-link")
                .args([&bc, &stub_bc, "-o", &bc])
                .status()
                .unwrap_or_else(|_| {
                    std::process::Command::new("llvm-link-22")
                        .args([&bc, &stub_bc, "-o", &bc])
                        .status()
                        .expect("llvm-link")
                });
            assert!(link_status.success(), "llvm-link stubs failed");
        }
    }
    println!("cargo:rerun-if-changed=runtime/src/lib.rs");
    println!("cargo:rerun-if-changed=runtime/src/convert.rs");
    println!("cargo:rerun-if-changed=runtime/src/ryu/mod.rs");
}
