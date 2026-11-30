#![forbid(unsafe_code)]

//! Chunked sending of a parsed job. No unsafe code.

/// Largest number of bytes written to the output in one chunk.
pub const MAX_CHUNK_BYTES: usize = 256;
