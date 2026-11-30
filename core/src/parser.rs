#![forbid(unsafe_code)]

//! Pure HPGL parsing. No I/O and no unsafe code.

/// Version of the core API reported through the C ABI.
pub fn version() -> u32 {
    1
}

#[cfg(test)]
mod tests {
    use super::version;

    #[test]
    fn reports_api_version_one() {
        assert_eq!(version(), 1);
    }
}
