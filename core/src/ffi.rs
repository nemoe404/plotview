#![deny(unsafe_op_in_unsafe_fn)]

//! The only module allowed to contain unsafe code: the C ABI entry points.
//!
//! Every entry point runs inside `catch_unwind`, so a panic never unwinds into the caller.

use crate::parser::{ParseErrorKind, parse_hpgl};
use crate::sender::{SendOutcome, SendProgress, send_job};
use crate::{BoundingBox, PlotJob, PointMm, TravelMove};
use std::ffi::{CStr, CString, c_char, c_void};
use std::fs::File;
use std::panic::{AssertUnwindSafe, catch_unwind};
use std::ptr;
use std::sync::atomic::{AtomicBool, Ordering};
use std::time::Duration;

#[repr(C)]
#[derive(Debug, Clone, Copy)]
pub struct PlotPolylineView {
    pub points: *const PointMm,
    pub len: usize,
    pub pen: i32,
}

#[repr(C)]
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum PlotErrorCode {
    None = 0,
    UnknownCommand = 1,
    OddCoordinateCount = 2,
    NumberOutOfRange = 3,
    MissingSemicolon = 4,
    InvalidSyntax = 5,
    Io = 6,
    InvalidArgument = 7,
    Internal = 8,
}

#[repr(C)]
pub struct PlotError {
    pub code: PlotErrorCode,
    pub byte_offset: usize,
    pub message: *mut c_char,
}

#[repr(C)]
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum PlotSendStatus {
    Ok = 0,
    Cancelled = 1,
    Error = 2,
}

pub type PlotProgressCallback = Option<extern "C" fn(SendProgress, *mut c_void)>;

/// The opaque `PlotJob*` of the C header. The views point into `job` and are filled in after the
/// handle has its final heap address.
pub struct PlotJobHandle {
    job: PlotJob,
    cut_views: Vec<PlotPolylineView>,
}

/// The opaque `PlotCancelToken*` of the C header.
pub struct PlotCancelToken {
    flag: AtomicBool,
}

fn error_code(kind: ParseErrorKind) -> PlotErrorCode {
    match kind {
        ParseErrorKind::UnknownCommand => PlotErrorCode::UnknownCommand,
        ParseErrorKind::OddCoordinateCount => PlotErrorCode::OddCoordinateCount,
        ParseErrorKind::NumberOutOfRange => PlotErrorCode::NumberOutOfRange,
        ParseErrorKind::MissingSemicolon => PlotErrorCode::MissingSemicolon,
        ParseErrorKind::InvalidSyntax => PlotErrorCode::InvalidSyntax,
    }
}

fn write_error(out_err: *mut PlotError, code: PlotErrorCode, offset: usize, message: &str) {
    if out_err.is_null() {
        return;
    }
    let text = CString::new(message.replace('\0', "?")).unwrap_or_default();
    // SAFETY: the caller passes a valid, zero-initialised PlotError.
    unsafe {
        (*out_err).code = code;
        (*out_err).byte_offset = offset;
        (*out_err).message = text.into_raw();
    }
}

fn internal_error(out_err: *mut PlotError) {
    write_error(out_err, PlotErrorCode::Internal, 0, "internal error");
}

/// Returns the core API version, or 0 if the call panicked.
#[unsafe(no_mangle)]
pub extern "C" fn plotview_core_version() -> u32 {
    catch_unwind(crate::parser::version).unwrap_or(0)
}

/// # Safety
/// `err` is NULL or points to a `PlotError` whose message came from this library.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn plot_error_free(err: *mut PlotError) {
    let _ = catch_unwind(AssertUnwindSafe(|| {
        if err.is_null() {
            return;
        }
        // SAFETY: see the function contract.
        unsafe {
            if !(*err).message.is_null() {
                drop(CString::from_raw((*err).message));
            }
            (*err).message = ptr::null_mut();
            (*err).code = PlotErrorCode::None;
            (*err).byte_offset = 0;
        }
    }));
}

/// # Safety
/// `data` is NULL or points to `len` readable bytes; `out_err` is NULL or a zero-initialised
/// `PlotError`.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn plot_parse_hpgl(
    data: *const u8,
    len: usize,
    out_err: *mut PlotError,
) -> *mut PlotJobHandle {
    catch_unwind(AssertUnwindSafe(|| {
        if data.is_null() && len > 0 {
            write_error(
                out_err,
                PlotErrorCode::InvalidArgument,
                0,
                "null input with a non-zero length",
            );
            return ptr::null_mut();
        }
        let bytes: &[u8] = if len == 0 {
            &[]
        } else {
            // SAFETY: see the function contract.
            unsafe { std::slice::from_raw_parts(data, len) }
        };
        match parse_hpgl(bytes) {
            Ok(job) => {
                let mut handle = Box::new(PlotJobHandle {
                    job,
                    cut_views: Vec::new(),
                });
                let views: Vec<PlotPolylineView> = handle
                    .job
                    .cut_paths
                    .iter()
                    .map(|path| PlotPolylineView {
                        points: path.points.as_ptr(),
                        len: path.points.len(),
                        pen: path.pen,
                    })
                    .collect();
                handle.cut_views = views;
                Box::into_raw(handle)
            }
            Err(e) => {
                write_error(out_err, error_code(e.kind), e.offset, &e.message);
                ptr::null_mut()
            }
        }
    }))
    .unwrap_or_else(|_| {
        internal_error(out_err);
        ptr::null_mut()
    })
}

/// # Safety
/// `job` is NULL or came from `plot_parse_hpgl` and is freed at most once.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn plot_job_free(job: *mut PlotJobHandle) {
    let _ = catch_unwind(AssertUnwindSafe(|| {
        if !job.is_null() {
            // SAFETY: see the function contract.
            drop(unsafe { Box::from_raw(job) });
        }
    }));
}

fn set_count(out_count: *mut usize, count: usize) {
    if !out_count.is_null() {
        // SAFETY: the caller passes NULL or a writable size_t.
        unsafe { *out_count = count };
    }
}

/// # Safety
/// `job` is NULL or a live job; `out_count` is NULL or writable.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn plot_job_cut_paths(
    job: *const PlotJobHandle,
    out_count: *mut usize,
) -> *const PlotPolylineView {
    catch_unwind(AssertUnwindSafe(|| {
        set_count(out_count, 0);
        if job.is_null() {
            return ptr::null();
        }
        // SAFETY: see the function contract.
        let handle = unsafe { &*job };
        if handle.cut_views.is_empty() {
            return ptr::null();
        }
        set_count(out_count, handle.cut_views.len());
        handle.cut_views.as_ptr()
    }))
    .unwrap_or_else(|_| {
        set_count(out_count, 0);
        ptr::null()
    })
}

/// # Safety
/// `job` is NULL or a live job; `out_count` is NULL or writable.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn plot_job_travel_moves(
    job: *const PlotJobHandle,
    out_count: *mut usize,
) -> *const TravelMove {
    catch_unwind(AssertUnwindSafe(|| {
        set_count(out_count, 0);
        if job.is_null() {
            return ptr::null();
        }
        // SAFETY: see the function contract.
        let handle = unsafe { &*job };
        if handle.job.travel_moves.is_empty() {
            return ptr::null();
        }
        set_count(out_count, handle.job.travel_moves.len());
        handle.job.travel_moves.as_ptr()
    }))
    .unwrap_or_else(|_| {
        set_count(out_count, 0);
        ptr::null()
    })
}

/// # Safety
/// `job` is NULL or a live job.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn plot_job_bounding_box(job: *const PlotJobHandle) -> BoundingBox {
    catch_unwind(AssertUnwindSafe(|| {
        if job.is_null() {
            return BoundingBox::empty();
        }
        // SAFETY: see the function contract.
        unsafe { (*job).job.bounding_box }
    }))
    .unwrap_or_else(|_| BoundingBox::empty())
}

#[unsafe(no_mangle)]
pub extern "C" fn plot_cancel_token_new() -> *mut PlotCancelToken {
    catch_unwind(|| {
        Box::into_raw(Box::new(PlotCancelToken {
            flag: AtomicBool::new(false),
        }))
    })
    .unwrap_or(ptr::null_mut())
}

/// # Safety
/// `token` is NULL or a live token.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn plot_cancel_token_cancel(token: *const PlotCancelToken) {
    let _ = catch_unwind(AssertUnwindSafe(|| {
        if !token.is_null() {
            // SAFETY: see the function contract.
            unsafe { (*token).flag.store(true, Ordering::Release) };
        }
    }));
}

/// # Safety
/// `token` is NULL or came from `plot_cancel_token_new`, is freed at most once, and is not used by
/// a running send.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn plot_cancel_token_free(token: *mut PlotCancelToken) {
    let _ = catch_unwind(AssertUnwindSafe(|| {
        if !token.is_null() {
            // SAFETY: see the function contract.
            drop(unsafe { Box::from_raw(token) });
        }
    }));
}

/// # Safety
/// `job` is a live job, `output_path` a NUL-terminated string, `cancel_token` NULL or a live token,
/// `out_err` NULL or a zero-initialised `PlotError`; `user_data` is whatever the callback expects.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn plot_job_send_to_file(
    job: *const PlotJobHandle,
    output_path: *const c_char,
    chunk_delay_ms: u32,
    cancel_token: *const PlotCancelToken,
    on_progress: PlotProgressCallback,
    user_data: *mut c_void,
    out_err: *mut PlotError,
) -> PlotSendStatus {
    catch_unwind(AssertUnwindSafe(|| {
        if job.is_null() || output_path.is_null() {
            write_error(
                out_err,
                PlotErrorCode::InvalidArgument,
                0,
                "job and output_path must not be null",
            );
            return PlotSendStatus::Error;
        }
        // SAFETY: see the function contract.
        let Ok(path) = unsafe { CStr::from_ptr(output_path) }.to_str() else {
            write_error(
                out_err,
                PlotErrorCode::InvalidArgument,
                0,
                "output_path is not valid UTF-8",
            );
            return PlotSendStatus::Error;
        };
        let mut file = match File::create(path) {
            Ok(file) => file,
            Err(e) => {
                write_error(out_err, PlotErrorCode::Io, 0, &e.to_string());
                return PlotSendStatus::Error;
            }
        };
        let never_cancelled = AtomicBool::new(false);
        let cancel = if cancel_token.is_null() {
            &never_cancelled
        } else {
            // SAFETY: see the function contract.
            unsafe { &(*cancel_token).flag }
        };
        // SAFETY: see the function contract.
        let handle = unsafe { &*job };
        let delay = Duration::from_millis(u64::from(chunk_delay_ms));
        match send_job(&handle.job, &mut file, delay, cancel, |progress| {
            if let Some(callback) = on_progress {
                callback(progress, user_data);
            }
        }) {
            Ok(SendOutcome::Completed) => PlotSendStatus::Ok,
            Ok(SendOutcome::Cancelled) => PlotSendStatus::Cancelled,
            Err(e) => {
                write_error(out_err, PlotErrorCode::Io, 0, &e.to_string());
                PlotSendStatus::Error
            }
        }
    }))
    .unwrap_or_else(|_| {
        internal_error(out_err);
        PlotSendStatus::Error
    })
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::sync::atomic::AtomicUsize;

    const SQUARE: &[u8] = b"IN;SP1;PU0,0;PD4000,0,4000,4000,0,4000,0,0;PU;";

    fn zeroed_error() -> PlotError {
        PlotError {
            code: PlotErrorCode::None,
            byte_offset: 0,
            message: ptr::null_mut(),
        }
    }

    fn temp_path(tag: &str) -> std::path::PathBuf {
        std::env::temp_dir().join(format!("plotview-ffi-{}-{tag}.plt", std::process::id()))
    }

    #[test]
    fn parse_exposes_views_and_frees_cleanly() {
        let mut err = zeroed_error();
        // SAFETY: valid buffer and error slot; the job is freed once.
        unsafe {
            let job = plot_parse_hpgl(SQUARE.as_ptr(), SQUARE.len(), &mut err);
            assert!(!job.is_null());
            let mut count = 99;
            let views = plot_job_cut_paths(job, &mut count);
            assert_eq!(count, 1);
            assert!(!views.is_null());
            assert_eq!((*views).len, 5);
            assert_eq!((*views).pen, 1);
            let mut travel_count = 99;
            assert!(plot_job_travel_moves(job, &mut travel_count).is_null());
            assert_eq!(travel_count, 0);
            let bbox = plot_job_bounding_box(job);
            assert!(bbox.valid);
            assert_eq!(bbox.max_x_mm, 100.0);
            plot_job_free(job);
        }
    }

    #[test]
    fn empty_job_has_null_views_and_an_invalid_box() {
        let mut err = zeroed_error();
        // SAFETY: valid error slot; the job is freed once.
        unsafe {
            let job = plot_parse_hpgl(ptr::null(), 0, &mut err);
            assert!(!job.is_null());
            let mut count = 99;
            assert!(plot_job_cut_paths(job, &mut count).is_null());
            assert_eq!(count, 0);
            assert!(!plot_job_bounding_box(job).valid);
            plot_job_free(job);
        }
    }

    #[test]
    fn parse_failure_fills_the_error_and_it_can_be_freed() {
        let input = b"IN;PU0,0;PD4000,0,4000;ZZ12;";
        let mut err = zeroed_error();
        // SAFETY: valid buffer and error slot.
        unsafe {
            let job = plot_parse_hpgl(input.as_ptr(), input.len(), &mut err);
            assert!(job.is_null());
            assert_eq!(err.code, PlotErrorCode::OddCoordinateCount);
            assert_eq!(err.byte_offset, 9);
            assert!(!err.message.is_null());
            plot_error_free(&mut err);
            assert!(err.message.is_null());
            assert_eq!(err.code, PlotErrorCode::None);
            plot_error_free(&mut err);
        }
    }

    #[test]
    fn null_arguments_are_rejected_without_crashing() {
        let mut err = zeroed_error();
        // SAFETY: only null pointers and a valid error slot are passed.
        unsafe {
            assert!(plot_parse_hpgl(ptr::null(), 4, &mut err).is_null());
            assert_eq!(err.code, PlotErrorCode::InvalidArgument);
            plot_error_free(&mut err);
            assert!(plot_parse_hpgl(ptr::null(), 4, ptr::null_mut()).is_null());
            assert_eq!(
                plot_job_send_to_file(
                    ptr::null(),
                    ptr::null(),
                    0,
                    ptr::null(),
                    None,
                    ptr::null_mut(),
                    &mut err
                ),
                PlotSendStatus::Error
            );
            plot_error_free(&mut err);
            plot_job_free(ptr::null_mut());
            plot_cancel_token_free(ptr::null_mut());
            plot_cancel_token_cancel(ptr::null());
            assert!(!plot_job_bounding_box(ptr::null()).valid);
        }
    }

    extern "C" fn count_progress(_progress: SendProgress, user_data: *mut c_void) {
        // SAFETY: the tests pass a pointer to a live AtomicUsize.
        let counter = unsafe { &*(user_data as *const AtomicUsize) };
        counter.fetch_add(1, Ordering::Relaxed);
    }

    #[test]
    fn send_writes_the_job_and_reports_progress() {
        let path = temp_path("send");
        let c_path = CString::new(path.to_str().expect("utf-8 path")).expect("no NUL");
        let counter = AtomicUsize::new(0);
        let mut err = zeroed_error();
        // SAFETY: valid pointers throughout; job and token freed once.
        unsafe {
            let job = plot_parse_hpgl(SQUARE.as_ptr(), SQUARE.len(), &mut err);
            let token = plot_cancel_token_new();
            let status = plot_job_send_to_file(
                job,
                c_path.as_ptr(),
                0,
                token,
                Some(count_progress),
                &counter as *const AtomicUsize as *mut c_void,
                &mut err,
            );
            assert_eq!(status, PlotSendStatus::Ok);
            assert!(counter.load(Ordering::Relaxed) >= 1);
            plot_cancel_token_free(token);
            plot_job_free(job);
        }
        let written = std::fs::read(&path).expect("output exists");
        assert!(written.ends_with(b"PU;"));
        let _ = std::fs::remove_file(&path);
    }

    #[test]
    fn cancelled_send_leaves_a_lifted_knife() {
        let path = temp_path("cancel");
        let c_path = CString::new(path.to_str().expect("utf-8 path")).expect("no NUL");
        let mut err = zeroed_error();
        // SAFETY: valid pointers throughout; job and token freed once.
        unsafe {
            let job = plot_parse_hpgl(SQUARE.as_ptr(), SQUARE.len(), &mut err);
            let token = plot_cancel_token_new();
            plot_cancel_token_cancel(token);
            let status = plot_job_send_to_file(
                job,
                c_path.as_ptr(),
                0,
                token,
                None,
                ptr::null_mut(),
                &mut err,
            );
            assert_eq!(status, PlotSendStatus::Cancelled);
            plot_cancel_token_free(token);
            plot_job_free(job);
        }
        assert_eq!(std::fs::read(&path).expect("output exists"), b"PU;");
        let _ = std::fs::remove_file(&path);
    }
}
