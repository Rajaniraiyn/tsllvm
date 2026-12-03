#![no_std]

use core::alloc::{GlobalAlloc, Layout};
use core::ffi::c_void;
use core::panic::PanicInfo;

pub use temporal_capi::*;

struct CAllocator;

unsafe extern "C" {
    fn posix_memalign(result: *mut *mut c_void, alignment: usize, size: usize) -> i32;
    fn free(ptr: *mut c_void);
    fn abort() -> !;
}

unsafe impl GlobalAlloc for CAllocator {
    unsafe fn alloc(&self, layout: Layout) -> *mut u8 {
        let mut result = core::ptr::null_mut();
        let alignment = layout.align().max(core::mem::size_of::<*mut c_void>());
        if unsafe { posix_memalign(&mut result, alignment, layout.size()) } == 0 {
            result.cast()
        } else {
            core::ptr::null_mut()
        }
    }

    unsafe fn dealloc(&self, ptr: *mut u8, _layout: Layout) {
        unsafe { free(ptr.cast()) };
    }
}

#[global_allocator]
static ALLOCATOR: CAllocator = CAllocator;

#[panic_handler]
fn panic(_: &PanicInfo<'_>) -> ! {
    unsafe { abort() }
}
