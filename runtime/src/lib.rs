//! tsllvm native runtime — `no_std`, zero dependencies, x86_64 Linux.
//!
//! SAFETY CONTRACT (audited, kept small on purpose):
//! - No `std`, no `libc` crate: raw syscalls via `core::arch::asm!` only
//!   on Linux/x86_64, portable `extern "C"` libc fallback elsewhere.
//! - `unsafe` only for: inline asm syscalls, raw pointer bump arithmetic.
//! - No panicking constructs in hot paths (no slicing/indexing/`unwrap`;
//!   explicit `ud2` traps instead) so bitcode stays lean.
//! - All heap memory is arena-bump (never freed) — matches the compiler's
//!   `ts_alloc` model exactly; the GC seam stays at this boundary.
//! - JS conversions (`ts_f64_to_js`, …) live in `convert` over vendored
//!   pure-Rust `ryu` (`ryu/`): bitcode-linking inlines them per call site.
//!
//! INTEGRATION: tsllvm's `build.rs` emits this crate as LLVM bitcode
//! (`runtime.bc`), linked into every program module — LLVM inlines the
//! small functions and drops the rest. Globals below (queues, timers,
//! bump cursor) are found by name; codegen never redefines them.

#![no_std]
#![deny(unsafe_op_in_unsafe_fn)]

use core::arch::asm;
#[cfg(not(test))]
use core::panic::PanicInfo;

pub mod convert;
#[allow(unsafe_op_in_unsafe_fn)]
pub mod ryu;

// ---------------------------------------------------------------------------
// Panics: abort loudly (a runtime panic is always a compiler bug).
// ---------------------------------------------------------------------------

#[cfg(not(test))]
#[panic_handler]
fn panic_handler(_: &PanicInfo) -> ! {
    sys_exit(134);
}

// ---------------------------------------------------------------------------
// Platform syscalls: fast raw `syscall` on Linux/x86_64, portable `extern C`
// fallback elsewhere. Zero dependencies, no `libc` crate needed — the
// bitcode links against the host's C library only on non-Linux targets.
// LLVM still inlines the small wrappers (`ts_bump_alloc`, `ts_write`, …)
// and DCEs the unused path per-target.
// ---------------------------------------------------------------------------

/// Deterministic trap (matches the compiler's `llvm.trap` SIGILL).
#[inline(always)]
fn trap() -> ! {
    unsafe { asm!("ud2", options(noreturn, nostack)) }
}

// --- Linux x86_64: inline `syscall` (no PLT, no libc) ---------------------

#[cfg(all(target_os = "linux", target_arch = "x86_64"))]
#[inline(always)]
unsafe fn syscall3(n: usize, a: usize, b: usize, c: usize) -> isize {
    let r: isize;
    unsafe {
        asm!(
            "syscall",
            inlateout("rax") n => r,
            in("rdi") a,
            in("rsi") b,
            in("rdx") c,
            out("rcx") _,
            out("r11") _,
            options(nostack),
        );
    }
    r
}

#[cfg(all(target_os = "linux", target_arch = "x86_64"))]
#[inline(always)]
unsafe fn syscall6(
    n: usize,
    a: usize,
    b: usize,
    c: usize,
    d: usize,
    e: usize,
    f: usize,
) -> isize {
    let r: isize;
    unsafe {
        asm!(
            "syscall",
            inlateout("rax") n => r,
            in("rdi") a,
            in("rsi") b,
            in("rdx") c,
            in("r10") d,
            in("r8") e,
            in("r9") f,
            out("rcx") _,
            out("r11") _,
            options(nostack),
        );
    }
    r
}

#[cfg(all(target_os = "linux", target_arch = "x86_64"))]
fn sys_exit(code: i32) -> ! {
    unsafe { syscall3(60, code as usize, 0, 0) };
    trap()
}

// --- Portable fallback: `extern C` against the host libc ------------------

#[cfg(not(all(target_os = "linux", target_arch = "x86_64")))]
mod plat {
    #[link(name = "c")]
    extern "C" {
        pub fn write(fd: i32, buf: *const u8, n: usize) -> isize;
        pub fn mmap(
            addr: *mut u8,
            len: usize,
            prot: i32,
            flags: i32,
            fd: i32,
            offset: i64,
        ) -> *mut u8;
        pub fn clock_gettime(clk_id: i32, tp: *mut super::Timespec) -> i32;
        pub fn nanosleep(req: *const super::Timespec, rem: *mut super::Timespec) -> i32;
        pub fn _exit(code: i32) -> !;
    }
    pub const MAP_FAILED: *mut u8 = !0 as *mut u8;
}

#[cfg(not(all(target_os = "linux", target_arch = "x86_64")))]
fn sys_exit(code: i32) -> ! {
    unsafe { plat::_exit(code) }
}

#[repr(C)]
struct Timespec {
    sec: i64,
    nsec: i64,
}

// ---------------------------------------------------------------------------
// Bump allocator: one 1 GiB mmap'd arena, cursor global, trap on exhaust.
// Exported as `ts_bump_alloc` — the compiler's `ts_alloc` lowers to this
// and LLVM inlines it at call sites (the fast path is ~10 instructions).
// ---------------------------------------------------------------------------

const ARENA_LEN: usize = 1 << 30;
// Linux constants; macOS overrides MAP_ANON below.
const PROT_READ_WRITE_I32: i32 = 0x1 | 0x2;
#[cfg(target_os = "macos")]
const MAP_PRIVATE_ANON_I32: i32 = 0x02 | 0x1000;
#[cfg(not(target_os = "macos"))]
const MAP_PRIVATE_ANON_I32: i32 = 0x02 | 0x20;
// Legacy aliases for the fast path.
const PROT_READ_WRITE: usize = PROT_READ_WRITE_I32 as usize;
const MAP_PRIVATE_ANON: usize = MAP_PRIVATE_ANON_I32 as usize;

#[no_mangle]
pub static mut TS_BUMP_BASE: usize = 0;
#[no_mangle]
pub static mut TS_BUMP_CURSOR: usize = 0;
#[no_mangle]
pub static mut TS_BUMP_END: usize = 0;

/// Allocate `size` bytes, 8-aligned. Never returns null (traps instead).
/// Forced-inline into callers: the fast path becomes ~10 instructions
/// at each allocation site, exactly as if hand-written in LLVM IR.
#[inline(always)]
#[no_mangle]
pub extern "C" fn ts_bump_alloc(size: u64) -> *mut u8 {
    let size = ((size as usize) + 7) & !7;
    unsafe {
        if TS_BUMP_BASE == 0 {
            #[cfg(all(target_os = "linux", target_arch = "x86_64"))]
            let base_ptr = {
                let base = syscall6(
                    9,
                    0,
                    ARENA_LEN,
                    PROT_READ_WRITE,
                    MAP_PRIVATE_ANON,
                    usize::MAX, // -1 fd
                    0,
                );
                if base < 0 {
                    trap();
                }
                base as usize
            };
            #[cfg(not(all(target_os = "linux", target_arch = "x86_64")))]
            let base_ptr = {
                let p = plat::mmap(
                    core::ptr::null_mut(),
                    ARENA_LEN,
                    PROT_READ_WRITE_I32,
                    MAP_PRIVATE_ANON_I32,
                    -1,
                    0,
                );
                if p == plat::MAP_FAILED || p.is_null() {
                    trap();
                }
                p as usize
            };
            TS_BUMP_BASE = base_ptr;
            TS_BUMP_CURSOR = base_ptr;
            TS_BUMP_END = base_ptr.wrapping_add(ARENA_LEN);
        }
        let out = TS_BUMP_CURSOR;
        let next = out.wrapping_add(size);
        if next > TS_BUMP_END || next < out {
            trap(); // arena exhausted (1 GiB) — loud, not silent null
        }
        TS_BUMP_CURSOR = next;
        out as *mut u8
    }
}

// ---------------------------------------------------------------------------
// Shared queue/timer globals (defined once here; codegen finds by name).
// Layouts mirror `promise.rs` / `timers.rs` exactly.
// ---------------------------------------------------------------------------

#[no_mangle]
pub static mut __ts_mt_kind: [i64; 4096] = [0; 4096];
#[no_mangle]
pub static mut __ts_mt_fn: [i64; 4096] = [0; 4096];
#[no_mangle]
pub static mut __ts_mt_arg: [f64; 4096] = [0.0; 4096];
#[no_mangle]
pub static mut __ts_mt_aux: [i64; 4096] = [0; 4096];
#[no_mangle]
pub static mut __ts_mt_arity: [i64; 4096] = [0; 4096];
#[no_mangle]
pub static mut __ts_mt_head: i64 = 0;
#[no_mangle]
pub static mut __ts_mt_tail: i64 = 0;
#[no_mangle]
pub static mut __ts_mt_env: [i64; 4096] = [0; 4096];
#[no_mangle]
pub static mut __ts_unhandled: i64 = 0;

// ---------------------------------------------------------------------------
// Exceptions: explicit propagation (no LLVM landing pads — zero cost when
// nothing throws). `throw` stores the payload + sets the flag; generated
// code checks the flag after calls in may-throw regions (try bodies route
// to handlers, plain frames return a dummy upward). Kinds mirror ValKind
// discriminants (1=num, 2=str, 3=arr, 4=obj, 5=func); ptr payloads travel
// as address integers (exact for 48-bit addresses).
// ---------------------------------------------------------------------------

#[no_mangle]
pub static mut __ts_exn_flag: i64 = 0;
#[no_mangle]
pub static mut __ts_exn_kind: i64 = 0;
#[no_mangle]
pub static mut __ts_exn_num: f64 = 0.0;
#[no_mangle]
pub static mut __ts_exn_ptr: i64 = 0;

#[no_mangle]
pub static mut __ts_tm_deadline: [f64; 64] = [0.0; 64];
#[no_mangle]
pub static mut __ts_tm_fn: [i64; 64] = [0; 64];
#[no_mangle]
pub static mut __ts_tm_arg: [f64; 64] = [0.0; 64];
#[no_mangle]
pub static mut __ts_tm_arity: [i64; 64] = [0; 64];
#[no_mangle]
pub static mut __ts_tm_live: [i64; 64] = [0; 64];
#[no_mangle]
pub static mut __ts_tm_env: [i64; 64] = [0; 64];

// ---------------------------------------------------------------------------
// Small native helpers exposed to generated code.
// ---------------------------------------------------------------------------

/// `write(fd, ptr, len)` returning bytes written (or -1 raw).
#[no_mangle]
pub extern "C" fn ts_write(fd: u64, ptr: *const u8, len: u64) -> i64 {
    #[cfg(all(target_os = "linux", target_arch = "x86_64"))]
    return unsafe { syscall3(1, fd as usize, ptr as usize, len as usize) as i64 };
    #[cfg(not(all(target_os = "linux", target_arch = "x86_64")))]
    return unsafe { plat::write(fd as i32, ptr, len as usize) as i64 };
}

/// Monotonic milliseconds.
#[no_mangle]
pub extern "C" fn ts_now_ms() -> f64 {
    let mut ts = Timespec { sec: 0, nsec: 0 };
    #[cfg(all(target_os = "linux", target_arch = "x86_64"))]
    let r = unsafe { syscall3(228, 1, core::ptr::addr_of_mut!(ts) as usize, 0) };
    #[cfg(all(target_os = "linux", target_arch = "aarch64"))]
    let r = unsafe { syscall3(228, 1, core::ptr::addr_of_mut!(ts) as usize, 0) }; // same nr on aarch64
    #[cfg(target_os = "macos")]
    let r = unsafe { plat::clock_gettime(6 /* CLOCK_MONOTONIC */, &mut ts) as isize }; // macOS: 6
    #[cfg(not(any(
        all(target_os = "linux", target_arch = "x86_64"),
        all(target_os = "linux", target_arch = "aarch64"),
        target_os = "macos"
    )))]
    let r = unsafe { plat::clock_gettime(1 /* CLOCK_MONOTONIC linux */, &mut ts) as isize };
    if r < 0 {
        trap();
    }
    ts.sec as f64 * 1000.0 + ts.nsec as f64 / 1e6
}

/// Sleep `ms` milliseconds (nanosleep; negative clamps to 0).
#[no_mangle]
pub extern "C" fn ts_sleep_ms(ms: f64) {
    let ms = if ms < 0.0 { 0.0 } else { ms };
    let sec = (ms / 1000.0) as i64;
    let nsec = ((ms - sec as f64 * 1000.0) * 1e6) as i64;
    let ts = Timespec { sec, nsec };
    #[cfg(all(target_os = "linux", target_arch = "x86_64"))]
    unsafe { syscall3(35, core::ptr::addr_of!(ts) as usize, 0, 0) };
    #[cfg(not(all(target_os = "linux", target_arch = "x86_64")))]
    unsafe { plat::nanosleep(&ts, core::ptr::null_mut()) };
}

/// Exit the process (wires `process.exit` without libc).
#[no_mangle]
pub extern "C" fn ts_exit(code: i32) -> ! {
    sys_exit(code);
}

/// Byte compare with JS numeric result (-1/0/1).
#[no_mangle]
pub extern "C" fn ts_memcmp(a: *const u8, alen: u64, b: *const u8, blen: u64) -> i32 {
    let n = if alen < blen { alen } else { blen };
    let mut i = 0u64;
    while i < n {
        unsafe {
            let x = *a.add(i as usize);
            let y = *b.add(i as usize);
            if x != y {
                return if x < y { -1 } else { 1 };
            }
        }
        i += 1;
    }
    if alen < blen {
        -1
    } else if alen > blen {
        1
    } else {
        0
    }
}

/// Byte copy (memcpy shape for call-site compatibility).
#[no_mangle]
pub extern "C" fn ts_memcpy(dst: *mut u8, src: *const u8, n: u64) -> *mut u8 {
    unsafe {
        core::ptr::copy_nonoverlapping(src, dst, n as usize);
    }
    dst
}
