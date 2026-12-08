//! The runtime for Rust programs on hypervm, and the only door out of one.
//!
//! A program is compiled with no `std`, no `unsafe`, and this crate as
//! the one library beyond `core` and `alloc`.  So it can compute and
//! allocate, and it can touch the world only through what this file
//! exports: stdin, stdout, stderr, its arguments and environment, and
//! exit.  The wall is the type checker; the kernel's sandbox around the
//! process is the backstop for the compiler's own bugs.
//!
//! What a program sees:
//!
//!     use hypervm::{println, eprintln, read_to_string, read_line, args, env, exit};
//!     extern crate alloc;           // Vec, String, Box, as usual
//!
//!     fn main() {
//!         let input = read_to_string();
//!         println!("{} bytes, self {}", input.len(), env("HYPERVM_SELF").unwrap_or_default());
//!     }
//!
//! `panic!` prints the message to stderr and exits 101, as std does.
#![no_std]

extern crate alloc;

use alloc::string::String;
use alloc::vec::Vec;
use core::fmt;

// ---- the few libc calls this runtime is made of ---------------------------

mod sys {
    extern "C" {
        pub fn read(fd: i32, buf: *mut u8, n: usize) -> isize;
        pub fn write(fd: i32, buf: *const u8, n: usize) -> isize;
        pub fn _exit(code: i32) -> !;
        pub fn malloc(n: usize) -> *mut u8;
        pub fn free(p: *mut u8);
        pub fn posix_memalign(out: *mut *mut u8, align: usize, n: usize) -> i32;
        pub static environ: *const *const u8;
    }
}

struct Libc;

unsafe impl core::alloc::GlobalAlloc for Libc {
    unsafe fn alloc(&self, layout: core::alloc::Layout) -> *mut u8 {
        if layout.align() <= 16 {
            sys::malloc(layout.size().max(1))
        } else {
            let mut p: *mut u8 = core::ptr::null_mut();
            if sys::posix_memalign(&mut p, layout.align(), layout.size().max(1)) != 0 {
                return core::ptr::null_mut();
            }
            p
        }
    }
    unsafe fn dealloc(&self, p: *mut u8, _layout: core::alloc::Layout) {
        sys::free(p)
    }
}

#[global_allocator]
static ALLOCATOR: Libc = Libc;

// The toolchain's `alloc` was built to unwind and refers to this symbol;
// with panics aborting it is never called, and the linker only wants it
// to exist.
#[no_mangle]
pub extern "C" fn rust_eh_personality() {}

#[no_mangle]
pub extern "C" fn _Unwind_Resume() -> ! {
    exit(134)
}

#[panic_handler]
fn panic(info: &core::panic::PanicInfo) -> ! {
    use core::fmt::Write;
    let _ = writeln!(stderr(), "panic: {}", info);
    exit(101)
}

// ---- arguments and environment --------------------------------------------

static mut ARGC: i32 = 0;
static mut ARGV: *const *const u8 = core::ptr::null();

/// Called once by the driver, before the program's `main`.
#[doc(hidden)]
pub unsafe fn init(argc: i32, argv: *const *const u8) {
    ARGC = argc;
    ARGV = argv;
}

unsafe fn cstr(p: *const u8) -> &'static str {
    let mut n = 0;
    while *p.add(n) != 0 {
        n += 1;
    }
    core::str::from_utf8_unchecked(core::slice::from_raw_parts(p, n))
}

/// The program's arguments: its code file, then what the request passed
/// (`--hyper <json>`).
pub fn args() -> Vec<&'static str> {
    let mut v = Vec::new();
    unsafe {
        for i in 0..ARGC as usize {
            v.push(cstr(*ARGV.add(i)));
        }
    }
    v
}

/// An environment variable: `HYPERVM_SELF`, `HYPERVM_PARENT`, ...
pub fn env(name: &str) -> Option<&'static str> {
    unsafe {
        let mut p = sys::environ;
        if p.is_null() {
            return None;
        }
        while !(*p).is_null() {
            let entry = cstr(*p);
            if let Some(rest) = entry.strip_prefix(name) {
                if let Some(value) = rest.strip_prefix('=') {
                    return Some(value);
                }
            }
            p = p.add(1);
        }
    }
    None
}

// ---- stdin ----------------------------------------------------------------

/// All of stdin.
pub fn read_all() -> Vec<u8> {
    let mut v = Vec::new();
    let mut buf = [0u8; 4096];
    loop {
        let n = unsafe { sys::read(0, buf.as_mut_ptr(), buf.len()) };
        if n <= 0 {
            break;
        }
        v.extend_from_slice(&buf[..n as usize]);
    }
    v
}

/// All of stdin as text; what is not UTF-8 is replaced.
pub fn read_to_string() -> String {
    String::from_utf8_lossy(&read_all()).into_owned()
}

/// One line of stdin, without its newline; `None` at end of input.
pub fn read_line() -> Option<String> {
    let mut v = Vec::new();
    let mut b = [0u8; 1];
    loop {
        let n = unsafe { sys::read(0, b.as_mut_ptr(), 1) };
        if n <= 0 {
            return if v.is_empty() { None } else { Some(String::from_utf8_lossy(&v).into_owned()) };
        }
        if b[0] == b'\n' {
            return Some(String::from_utf8_lossy(&v).into_owned());
        }
        v.push(b[0]);
    }
}

// ---- stdout, stderr -------------------------------------------------------

/// A writer: `write!(hypervm::stdout(), ...)`, or the macros below.
pub struct Fd(i32);

impl fmt::Write for Fd {
    fn write_str(&mut self, s: &str) -> fmt::Result {
        let mut bytes = s.as_bytes();
        while !bytes.is_empty() {
            let n = unsafe { sys::write(self.0, bytes.as_ptr(), bytes.len()) };
            if n <= 0 {
                return Err(fmt::Error);
            }
            bytes = &bytes[n as usize..];
        }
        Ok(())
    }
}

pub fn stdout() -> Fd {
    Fd(1)
}

pub fn stderr() -> Fd {
    Fd(2)
}

/// Raw bytes to stdout.
pub fn write_bytes(bytes: &[u8]) {
    let mut bytes = bytes;
    while !bytes.is_empty() {
        let n = unsafe { sys::write(1, bytes.as_ptr(), bytes.len()) };
        if n <= 0 {
            return;
        }
        bytes = &bytes[n as usize..];
    }
}

#[macro_export]
macro_rules! print {
    ($($arg:tt)*) => {{ use ::core::fmt::Write; let _ = ::core::write!($crate::stdout(), $($arg)*); }};
}

#[macro_export]
macro_rules! println {
    () => { $crate::print!("\n") };
    ($($arg:tt)*) => {{ use ::core::fmt::Write; let _ = ::core::writeln!($crate::stdout(), $($arg)*); }};
}

#[macro_export]
macro_rules! eprintln {
    ($($arg:tt)*) => {{ use ::core::fmt::Write; let _ = ::core::writeln!($crate::stderr(), $($arg)*); }};
}

// ---- exit -----------------------------------------------------------------

/// End the program with this status.
pub fn exit(code: i32) -> ! {
    unsafe { sys::_exit(code) }
}
