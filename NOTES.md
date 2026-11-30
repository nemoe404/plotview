# Engineering Notes

## Scope & Next Steps
Finished: the HPGL subset parser with exact byte-offset errors, a 256-byte command-aligned chunked
sender with cancellation that always ends the stream in `PU;`, the C ABI, the Qt 6 `QPainter` canvas
(zoom to cursor, pan, fit, grid, rulers, bounding box, travel toggle, HiDPI cache, raster time in the
status bar), Open with the parse error and offset shown in the window, Send with a progress bar and
Cancel, the sample files with a generator for the 50,000-segment one, Rust and Qt tests, a local gate
(sanitizers, clang-tidy, cppcheck) and a three-OS CI workflow. Only Linux was built and run locally;
the Windows and macOS runs happen in CI.

With more time I would:
1. Add a spatial index for files with 500k+ segments when zoomed far in; today chunked polylines are
   culled by their bounding rectangles, which is enough for 50,000.
2. Support multi-pen colours (`SP n;` is recorded per path already) and a live cut-progress overlay.
3. Add a real serial-port backend behind the same `std::io::Write` writer.
4. Add the `PR` relative move: the parser keeps the position in exact integer units, so it is one new
   command arm that calls the existing absolute move.

## Rust / C++ Boundary Choice
I chose a **hand-written `extern "C"` ABI** (`core/include/plotview_core.h`) over `cxx` or `cbindgen`:
- Ownership is readable in one header: `PlotJob*` is an opaque handle freed once with `plot_job_free`;
  the geometry getters return borrowed read-only views valid until then (an empty list is `NULL` with a
  count of 0); errors fill a caller-owned `PlotError` whose message is released by `plot_error_free`;
  the cancel token is a separate handle that is safe to trip from any thread.
- No code generation step to keep in sync across MSVC, Apple Clang and GCC.
- Every entry point runs inside `catch_unwind`, so a panic comes back as an error code and never
  unwinds into C++. Unsafe Rust lives in `ffi.rs` only.
- The C++ side wraps the C API once, in `plotview_app_core` (no Qt widget code): `PlotJob` owns the
  handle and returns `std::expected` and `std::span`; `SendSession` owns a `std::jthread` and ties its
  stop token to the cancel token. The UI never sees a C type or a raw owning pointer, and the pure
  viewport maths sits in the same library, so it is unit-tested under every sanitizer.

## AI Tools Used & Bug Caught
Used Google Antigravity for boilerplate scaffolding (Qt widget layout, CMake/Corrosion setup, and initial unit test cases).


**Catching an AI mistake:**
- **Rust FFI aliasing and panic boundary:** An early draft built `PlotPolylineView` raw pointers from boxed point slices *before* moving `PlotJob` into `Box::new(PlotJobHandle)`, omitted `std::panic::catch_unwind` on `extern "C"` entry points, and returned `Vec::as_ptr()` (a non-null dangling pointer) for empty slices. Fixed by boxing `PlotJobHandle` first before populating views, wrapping every `extern "C"` entry point in `catch_unwind`, and returning `NULL` with a count of `0` for empty slices.
- **Qt send-loop throttling and canvas edge cases:** An early UI draft queued an unthrottled `QMetaObject::invokeMethod` per 256-byte chunk (flooding the event loop on `big.plt`) and let stale progress callbacks overwrite the `Cancelling...` status; `wheelEvent` also treated `angleDelta().y() == 0` (horizontal trackpad scroll) as zoom-out, and grid/ruler ticks stepped a `double` directly (`x += step`), risking float drift (`-0`) at extreme zoom. Fixed with 40 ms worker-side throttling and generation-guarded UI updates, ignoring `deltaY == 0` with proportional zoom, and integer-indexed `std::views::iota` tick generation capped at 2,000 ticks.
- **Sanitizer and Qt 6.10 test-gate traps:** Qt 6.10 formats skipped tests as `SKIP   :` (three spaces), which slipped past a single-space ctest skip regex, and TSan reported a QtTest watchdog thread leak at exit (`exit 66`) that ctest masked when a test skipped. Fixed with an unanchored `SKIP +: ` pattern, log-based skip counting in `scripts/check.sh`, and targeted `TSAN_OPTIONS=report_thread_leaks=0`.
