# plotview
A native desktop HPGL viewer and simulated vinyl cutter built with **Qt 6 Widgets (C++23)** over a **Rust** core.

# plotview

## Features
- **HPGL Parser (Rust):** Parses `IN`, `PU`, `PD`, `PA`, and `SP` commands (40 plotter units = 1 mm), computes cut-path bounding boxes, and reports parse errors with exact byte offsets without panicking.
- **Smooth HiDPI Canvas (`QPainter`):** Custom `QWidget` with offscreen `devicePixelRatio`-aware `QPixmap` caching, zoom-to-cursor, drag panning, fit-to-window (`F`), millimeter grid/rulers, and a toggle for travel moves. Handles 50,000+ cut segments smoothly.
- **Simulated Cutter Send:** Streams HPGL on a background `std::jthread` in <=256-byte chunks aligned to command boundaries with live progress and thread-safe cancellation (appends `PU;` on cancel to lift the knife).
- **Explicit C ABI Boundary:** Hand-written `core/include/plotview_core.h` with documented ownership and zero-copy geometry views wrapped in C++23 (`std::expected`, `std::span`, `std::stop_token`).

## Prerequisites
- **Rust** (stable toolchain, `cargo` & `rustc`)
- **CMake** >= 3.25
- **Qt 6** (`Qt6::Widgets`)
- **C++23 compiler:** MSVC 2022 (Windows), Apple Clang / LLVM (macOS), or GCC 13+ / Clang 16+ (Linux)
- **Python 3** (optional, to regenerate `samples/big.plt`)

## Build, Run, and Test

### 1. Run Rust Unit Tests
```bash
cargo test --manifest-path core/Cargo.toml
```
