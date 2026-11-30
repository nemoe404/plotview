# Engineering Notes

## Scope & Next Steps
Implemented the full HPGL subset parser, 256-byte command-aligned chunked sender with thread-safe cancellation, C ABI boundary, C++23/Qt 6 `QPainter` canvas with HiDPI offscreen caching, and cross-platform CI (Windows MSVC, macOS, Linux).

With more time, I would:
1. Add tile-based or spatial-index (R-tree) culling for files with 500k+ segments when zoomed in deeply.
2. Support multi-pen color mapping (`SP n;`) and a live "cut progress" overlay synced with the sender thread.
3. Add a real serial-port backend (`serialport-rs`) behind the existing `std::io::Write` trait.

## Rust / C++ Boundary Choice
I chose a **hand-written `extern "C"` ABI** (`core/include/plotview_core.h`) over `cxx` or `cbindgen` because:
- Ownership and lifetimes are immediately auditable in a single 100-line header: `PlotJob*` is an opaque Rust-owned handle, geometry getters return borrowed `const` slices valid until `plot_job_free`, and `PlotError` messages have a dedicated `plot_error_free`.
- Zero build-time codegen fragility across MSVC, Clang, and GCC.
- On the C++23 side (`CoreBridge.h`), the raw C API is wrapped into `std::expected`, `std::span`, and `std::jthread` + `std::stop_callback` so application code never touches raw owning pointers.

## AI Tools Used & Bug Caught
Used Google Antigravity for boilerplate scaffolding (Qt widget layout, CMake/Corrosion setup, and initial unit test cases).
