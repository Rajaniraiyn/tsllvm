//! JS-semantics conversions over vendored `ryu` (pure Rust, no_std).
//!
//! - [`ts_f64_to_js`]: `Number::toString` (shortest digits + the
//!   `-6 < k <= 21` plain-vs-exponential rule).
//! - [`ts_str_to_f64`]: `ToNumber(string)` (trim, hex/bin/oct,
//!   Infinity, exact decimal via `ryu::s2d`).
//! - [`ts_str_cmp`]: lexicographic byte order as -1/0/1.
//! - [`ts_buf_*`]: growable byte buffer (string building).

use crate::ryu;
use core::slice;

// ---------------------------------------------------------------------------
// f64 → JS string.
// ---------------------------------------------------------------------------

/// Format a double exactly like JS. Writes into `out` (needs ≥ 32 bytes);
/// returns bytes written.
#[no_mangle]
pub extern "C" fn ts_f64_to_js(v: f64, out: *mut u8) -> u64 {
    // SAFETY: caller guarantees 32 writable bytes (all call sites do).
    unsafe { ts_f64_to_js_inner(v, out) }
}

unsafe fn ts_f64_to_js_inner(v: f64, out: *mut u8) -> u64 {
    #[inline(always)]
    fn emit(out: *mut u8, at: &mut u64, b: u8) {
        unsafe { *out.add(*at as usize) = b };
        *at += 1;
    }
    #[inline(always)]
    fn emit_slice(out: *mut u8, at: &mut u64, s: &[u8]) {
        unsafe { core::ptr::copy_nonoverlapping(s.as_ptr(), out.add(*at as usize), s.len()) };
        *at += s.len() as u64;
    }
    #[inline(always)]
    fn emit_raw(out: *mut u8, at: &mut u64, p: *const u8, len: usize) {
        if len == 0 {
            return;
        }
        unsafe { core::ptr::copy_nonoverlapping(p, out.add(*at as usize), len) };
        *at += len as u64;
    }
    let mut n = 0u64;
    if v.is_nan() {
        emit_slice(out, &mut n, b"NaN");
        return n;
    }
    if v == 0.0 {
        emit(out, &mut n, b'0');
        return n;
    }
    if v.is_infinite() {
        if v < 0.0 {
            emit_slice(out, &mut n, b"-Infinity");
        } else {
            emit_slice(out, &mut n, b"Infinity");
        }
        return n;
    }
    let neg = v < 0.0;
    let a = if neg { -v } else { v };
    if neg {
        emit(out, &mut n, b'-');
    }
    // Shortest digits, possibly with `e±XX`.
    // Use raw pointer access to avoid bounds-check panics (no_std bitcode
    // links without `core::panicking` otherwise).
    let mut rbuf = ryu::Buffer::new();
    let s = rbuf.format_finite(a);
    let bytes = s.as_bytes();
    let bptr = bytes.as_ptr();
    let blen = bytes.len();
    // Split mantissa / exponent.
    let mut epos = blen;
    let mut i = 0;
    while i < blen {
        let c = unsafe { *bptr.add(i) };
        if c == b'e' || c == b'E' {
            epos = i;
            break;
        }
        i += 1;
    }
    let mut exp10: i32 = 0;
    if epos < blen {
        let mut j = epos + 1;
        let mut neg_e = false;
        if j < blen {
            let c = unsafe { *bptr.add(j) };
            if c == b'-' {
                neg_e = true;
                j += 1;
            } else if c == b'+' {
                j += 1;
            }
        }
        while j < blen {
            let c = unsafe { *bptr.add(j) };
            exp10 = exp10 * 10 + (c - b'0') as i32;
            j += 1;
        }
        if neg_e {
            exp10 = -exp10;
        }
    }
    // Compact mantissa digits (strip '.'); `dot` = digits before the
    // point. Rust ryu prints integers as "1.0" (C ryu gave "1E0"), so
    // k must derive from `dot`, and the fractional trailing zero trimmed
    // (value-preserving: D/10 with k fixed) to reach JS "1".
    let mut m = [0u8; 32];
    let mut nd = 0usize;
    let mut dot = 0usize;
    let mut seen_dot = false;
    let mut j = 0;
    while j < epos {
        let c = unsafe { *bptr.add(j) };
        if c == b'.' {
            seen_dot = true;
        } else {
            if !seen_dot {
                dot += 1;
            }
            unsafe { *m.as_mut_ptr().add(nd) = c };
            nd += 1;
        }
        j += 1;
    }
    // Strip value-preserving trailing zeros (keep ≥1 digit).
    while nd > 1 {
        let last = unsafe { *m.as_ptr().add(nd - 1) };
        if last != b'0' {
            break;
        }
        nd -= 1;
    }
    // Point position k: digits D with value = D[0..k].D[k..] × 10^exp10.
    let k = exp10 + dot as i32;
    if k > -6 && k <= 21 {
        if k <= 0 {
            emit_slice(out, &mut n, b"0.");
            let mut z = 0;
            while z < -k {
                emit(out, &mut n, b'0');
                z += 1;
            }
            if nd > 0 {
                emit_raw(out, &mut n, m.as_ptr(), nd);
            }
        } else if (k as usize) >= nd {
            if nd > 0 {
                emit_raw(out, &mut n, m.as_ptr(), nd);
            }
            let mut z = 0;
            while z < (k as usize) - nd {
                emit(out, &mut n, b'0');
                z += 1;
            }
        } else {
            let ku = k as usize;
            emit_raw(out, &mut n, m.as_ptr(), ku);
            emit(out, &mut n, b'.');
            let p2 = unsafe { m.as_ptr().add(ku) };
            emit_raw(out, &mut n, p2, nd - ku);
        }
    } else {
        let c0 = unsafe { *m.as_ptr().add(0) };
        emit(out, &mut n, c0);
        if nd > 1 {
            emit(out, &mut n, b'.');
            let p = unsafe { m.as_ptr().add(1) };
            emit_raw(out, &mut n, p, nd - 1);
        }
        emit(out, &mut n, b'e');
        let mut e = k - 1;
        if e < 0 {
            emit(out, &mut n, b'-');
            e = -e;
        } else {
            emit(out, &mut n, b'+');
        }
        // Exponent without leading zeros.
        if e == 0 {
            emit(out, &mut n, b'0');
        } else {
            let mut eb = [0u8; 16];
            let mut en = 0usize;
            while e > 0 {
                unsafe { *eb.as_mut_ptr().add(en) = b'0' + (e % 10) as u8 };
                en += 1;
                e /= 10;
            }
            while en > 0 {
                en -= 1;
                let c = unsafe { *eb.as_ptr().add(en) };
                emit(out, &mut n, c);
            }
        }
    }
    n
}

// ---------------------------------------------------------------------------
// String → f64 (JS ToNumber).
// ---------------------------------------------------------------------------

fn is_ws_byte(b: u8) -> bool {
    matches!(b, b' ' | b'\t' | b'\n' | 0x0B | 0x0C | b'\r')
}

/// JS `ToNumber` for byte strings. ASCII whitespace + U+00A0/U+FEFF
/// trimming; empty → +0; hex/bin/oct; Infinity; exact decimal.
#[no_mangle]
pub extern "C" fn ts_str_to_f64(s: *const u8, len: u64) -> f64 {
    // SAFETY: caller guarantees `len` readable bytes.
    let bytes = unsafe { slice::from_raw_parts(s, len as usize) };
    let mut p = 0usize;
    let mut end = bytes.len();
    while p < end && is_ws_byte(bytes[p]) {
        p += 1;
    }
    // U+00A0 / U+FEFF trims (UTF-8 sequences).
    loop {
        let mut moved = false;
        while p < end && is_ws_byte(bytes[p]) {
            p += 1;
            moved = true;
        }
        if end - p >= 2 && bytes[p] == 0xC2 && bytes[p + 1] == 0xA0 {
            p += 2;
            moved = true;
        }
        if end - p >= 3 && bytes[p] == 0xEF && bytes[p + 1] == 0xBB && bytes[p + 2] == 0xBF
        {
            p += 3;
            moved = true;
        }
        if !moved {
            break;
        }
    }
    while end > p {
        let c = bytes[end - 1];
        if is_ws_byte(c) {
            end -= 1;
            continue;
        }
        if end - p >= 2 && bytes[end - 2] == 0xC2 && bytes[end - 1] == 0xA0 {
            end -= 2;
            continue;
        }
        if end - p >= 3
            && bytes[end - 3] == 0xEF
            && bytes[end - 2] == 0xBB
            && bytes[end - 1] == 0xBF
        {
            end -= 3;
            continue;
        }
        break;
    }
    if p >= end {
        return 0.0;
    }
    let mut sign = 1.0f64;
    if bytes[p] == b'+' || bytes[p] == b'-' {
        if bytes[p] == b'-' {
            sign = -1.0;
        }
        p += 1;
        if p >= end {
            return f64::NAN;
        }
    }
    let body = &bytes[p..end];
    // Infinity.
    if body == b"Infinity" {
        return if sign < 0.0 {
            f64::NEG_INFINITY
        } else {
            f64::INFINITY
        };
    }
    // Hex / binary / octal.
    if body.len() > 2 && body[0] == b'0'
        && (body[1] == b'x' || body[1] == b'X' || body[1] == b'b' || body[1] == b'B' || body[1] == b'o' || body[1] == b'O')
    {
        let base: u64 = match body[1] {
            b'x' | b'X' => 16,
            b'b' | b'B' => 2,
            _ => 8,
        };
        let mut acc: u64 = 0;
        let mut any = false;
        for &c in &body[2..] {
            let d = if c.is_ascii_digit() {
                (c - b'0') as u64
            } else if c.is_ascii_hexdigit() {
                (c.to_ascii_lowercase() - b'a' + 10) as u64
            } else {
                return f64::NAN;
            };
            if d >= base {
                return f64::NAN;
            }
            any = true;
            acc = acc.wrapping_mul(base).wrapping_add(d);
        }
        if !any {
            return f64::NAN;
        }
        let v = acc as f64;
        return if sign < 0.0 { -v } else { v };
    }
    // Decimal: exact via ryu s2d (rejects trailing garbage).
    match ryu::s2d(body) {
        Ok(v) => {
            if v == 0.0 {
                // Preserve -0.0 for "-0".
                if sign < 0.0 {
                    -0.0
                } else {
                    0.0
                }
            } else if sign < 0.0 {
                -v
            } else {
                v
            }
        }
        Err(_) => f64::NAN,
    }
}

// ---------------------------------------------------------------------------
// Byte compare + growable buffer.
// ---------------------------------------------------------------------------

/// Lexicographic byte order as -1/0/1.
#[no_mangle]
pub extern "C" fn ts_str_cmp(a: *const u8, alen: u64, b: *const u8, blen: u64) -> i32 {
    // SAFETY: caller guarantees readable ranges.
    let (a, b) = unsafe {
        (
            slice::from_raw_parts(a, alen as usize),
            slice::from_raw_parts(b, blen as usize),
        )
    };
    let n = a.len().min(b.len());
    let mut i = 0;
    while i < n {
        if a[i] != b[i] {
            return if a[i] < b[i] { -1 } else { 1 };
        }
        i += 1;
    }
    if a.len() < b.len() {
        -1
    } else if a.len() > b.len() {
        1
    } else {
        0
    }
}

/// Growable byte buffer (string building: concat, templates, JSON).
#[repr(C)]
pub struct TsBuf {
    pub p: *mut u8,
    pub len: u64,
    pub cap: u64,
}

fn buf_grow(b: *mut TsBuf, need: u64) {
    // SAFETY: bump-allocated growth; fields maintained by owner.
    unsafe {
        let len = (*b).len;
        let cap = (*b).cap;
        if len + need <= cap {
            return;
        }
        let mut ncap = if cap == 0 { 16 } else { cap * 2 };
        while ncap < len + need {
            ncap *= 2;
        }
        let np = super::ts_bump_alloc(ncap) as *mut u8;
        if len > 0 {
            core::ptr::copy_nonoverlapping((*b).p, np, len as usize);
        }
        (*b).p = np;
        (*b).cap = ncap;
    }
}

/// Initialize with capacity (min 16).
#[no_mangle]
pub extern "C" fn ts_buf_init(b: *mut TsBuf, cap: u64) {
    unsafe {
        let cap = if cap < 16 { 16 } else { cap };
        (*b).p = super::ts_bump_alloc(cap) as *mut u8;
        (*b).len = 0;
        (*b).cap = cap;
    }
}

/// Append bytes.
#[no_mangle]
pub extern "C" fn ts_buf_putn(b: *mut TsBuf, s: *const u8, n: u64) {
    buf_grow(b, n);
    unsafe {
        core::ptr::copy_nonoverlapping(s, (*b).p.add((*b).len as usize), n as usize);
        (*b).len += n;
    }
}

/// Append one byte.
#[no_mangle]
pub extern "C" fn ts_buf_putc(b: *mut TsBuf, c: u8) {
    ts_buf_putn(b, &c, 1);
}

/// Append a JS-formatted double.
#[no_mangle]
pub extern "C" fn ts_buf_putf64(b: *mut TsBuf, v: f64) {
    let mut tmp = [0u8; 32];
    let n = ts_f64_to_js(v, tmp.as_mut_ptr());
    ts_buf_putn(b, tmp.as_ptr(), n);
}

/// Finish: NUL-terminate, hand over the pointer (arena-owned).
#[no_mangle]
pub extern "C" fn ts_buf_finish(b: *mut TsBuf) -> *mut u8 {
    ts_buf_putc(b, 0);
    unsafe { (*b).p }
}

/// Decode one UTF-8 sequence length from its lead byte (1–4).
#[no_mangle]
pub extern "C" fn ts_utf8_len(lead: u8) -> u64 {
    if lead < 0x80 {
        1
    } else if lead < 0xE0 {
        2
    } else if lead < 0xF0 {
        3
    } else {
        4
    }
}
