# plotview

A native desktop HPGL viewer and simulated vinyl cutter: a **Qt 6 Widgets (C++23)** app drawn with
`QPainter`, over a **Rust** core, joined by a hand-written C ABI.

## Features

- **HPGL parser (Rust):** `IN`, `PU`, `PD`, `PA` and `SP`, 40 plotter units per millimetre, exact
  integer coordinates, a bounding box of the cut paths, and parse errors with the exact byte offset
  (unknown command, odd number of coordinates, number out of range, missing `;`). It never panics.
- **Canvas (`QPainter`):** solid cut paths, dashed travel moves (View menu toggle), a millimetre grid,
  top and left rulers, and the bounding box with its width x height in mm. Zoom to the cursor with
  the wheel, pan by dragging, fit to window with `F`. The geometry is drawn into a pixmap sized for
  the device pixel ratio, so it stays sharp on HiDPI screens, and a 50,000-segment file stays smooth.
- **Simulated cutter send:** File > Send to File writes the job on a worker thread in chunks of at
  most 256 bytes on command boundaries, with a progress bar and a Cancel button. A cancelled stream
  always ends in `PU;` so the knife lifts.
- **C ABI:** `core/include/plotview_core.h` states who owns every buffer and how errors, progress
  and cancellation cross the boundary. The C++ side wraps it in `std::expected`, `std::span` and
  `std::jthread`.

## Prerequisites

- Rust (stable) with `cargo`, `rustfmt` and `clippy`
- CMake 3.29 or newer, and Ninja on Linux
- Qt 6 with the Widgets and Test modules (`qt6-base-dev` on Debian and Ubuntu)
- A C++23 compiler: MSVC 2022, Apple Clang from a recent Xcode, or GCC 13 / Clang 16 or newer
- Python 3 (optional, only to regenerate `samples/big.plt`)
- Git and network access: CMake fetches Corrosion on the first configure

## Build, run and test

### Linux and macOS

```bash
cargo test --manifest-path core/Cargo.toml
cargo clippy --manifest-path core/Cargo.toml --all-targets -- -D warnings

cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
QT_QPA_PLATFORM=offscreen ctest --test-dir build --output-on-failure

build/bin/plotview samples/two-shapes.plt
```

On macOS point CMake at Qt if it is not found, for example
`-DCMAKE_PREFIX_PATH="$(brew --prefix qt)"`; the generator can be left at the default.

### Windows (Visual Studio 2022, from a developer prompt)

```bat
cargo test --manifest-path core/Cargo.toml

cmake -B build -G "Visual Studio 17 2022" -A x64 -DCMAKE_PREFIX_PATH=C:\Qt\6.8.2\msvc2022_64
cmake --build build --config Release
set QT_QPA_PLATFORM=offscreen
ctest --test-dir build -C Release --output-on-failure

build\bin\Release\plotview.exe samples\two-shapes.plt
```

### Sample files

`samples/` holds `square.plt`, `two-shapes.plt`, `broken.plt` (shows a parse error with its offset) and
`big.plt` (more than 50,000 cut segments). Regenerate the big one with
`python3 samples/generate_big.py`.

### Full local gate (Linux, Clang 21)

`./scripts/check.sh` runs formatting, the toolchain and structure checks, clippy and `cargo test`,
the AddressSanitizer + UBSan, ThreadSanitizer and release builds with their tests, cppcheck and
clang-tidy. It takes no arguments. `./tests/gates/run.sh` proves each of those checks fails on a
seeded defect.

## Continuous integration

`.github/workflows/ci.yml` runs the Rust checks, builds, and runs the Qt tests (offscreen) on Linux,
macOS and Windows (MSVC).
