// The binary around a program: C's main, which hands the arguments to
// the runtime and calls the program's main.  Trusted; the program is not.
#![no_std]
#![no_main]

extern crate hypervm;
extern crate program;

#[no_mangle]
pub extern "C" fn main(argc: i32, argv: *const *const u8) -> i32 {
    unsafe { hypervm::init(argc, argv) };
    program::__hypervm_main();
    0
}
