#![deny(unsafe_op_in_unsafe_fn)]

//! The only module allowed to contain unsafe code: the C ABI entry points.

/// Returns the core API version, or 0 if the call panicked.
#[unsafe(no_mangle)]
pub extern "C" fn plotview_core_version() -> u32 {
    std::panic::catch_unwind(crate::parser::version).unwrap_or(0)
}
