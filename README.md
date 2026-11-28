# OpenVoodoo

OpenVoodoo is a small clean-room compatibility layer with the API surface of dgVoodoo2: DirectDraw, Direct3D 7/8/9, Glide, configuration, a stable C ABI, and a Rust wrapper. It builds as a dependency-free C++17 static library and shared library.

Wine headers and upstream dgVoodoo2 were used as ABI and signature references only. No upstream source code is included.

## Build and test

Requirements: a C++17 compiler, CMake 3.16 or newer, and Rust with 2021 edition support.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
ctest --test-dir build --output-on-failure
cd rust && cargo test
```

The CMake build produces `build/libov_core.a` and `build/libopenvoodoo.so`. The shared library exports `DirectDrawCreate`, `DirectDrawCreateEx`, `DirectDrawCreateClipper`, `Direct3DCreate7`, `Direct3DCreate8`, `Direct3DCreate9`, the Glide entry points, and the `ov_*` C ABI.

## Usage

Link against `libopenvoodoo.so` for the compatibility entry points, or against `libov_core.a` for direct C++ use. Rust users can add this repository as a path dependency:

```toml
[dependencies]
ov = { path = "../rust" }
```

The C ABI is declared in `include/ov/ov.h`. It covers surface creation, blitting, software rasterization, and INI-style configuration. The Rust crate wraps the same ABI.

## Scope

The rasterizer is software-only and dependency-free. It supports PAL8, L8, RGB555, RGB565, RGB888, and ARGB8888 surfaces, clipping, depth testing, textures, fog, blending, and lighting. COM vtables have the correct sizes and argument counts for the supported interfaces; methods outside the supported subset return `E_NOTIMPL`.

See `docs/COVERAGE.md` for the interface matrix and known limits.

## License

MIT. See `LICENSE`.
