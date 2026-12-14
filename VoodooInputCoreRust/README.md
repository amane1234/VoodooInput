# VoodooInputCoreRust

`VoodooInputCore.c` in Rust: the same five functions with the same C ABI as `../VoodooInput/VoodooInputCore/VoodooInputCore.h`
(`vi_scale_coordinate`, `vi_construct_report`, `vi_build_feature_reply`, `vi_trackpoint_defaults`, `vi_trackpoint_report_packet`).
`no_std`, no allocation, no globals, no panic path in the generated code.

**Status:** the kext uses this crate: the Xcode project has a "Build Rust core" phase that runs
`TARGET=x86_64-apple-darwin build-object.sh`, and the object is linked through `OTHER_LDFLAGS`; `VoodooInputCore.c` is no
longer compiled into the kext (it stays in the repository as the reference the tests compare against, and `make test` still
runs the tests on it). The Rust core passes the same host tests as the C core. The kext build on macOS, the load of the
kext and its behaviour on hardware have **not** been verified: the first CI run of the `Build` job is the first time
the object is built for x86_64-apple-darwin.

## Build and test

    ./build-object.sh                       # target/obj/voodoo_input_core.o, checks its undefined symbols
    cargo test --lib                        # Rust unit tests
    make -C ../Tests test-rust              # CoreUnit, CoreDiff (5 million comparisons) and the fuzz replay, linked to the Rust object

`build-object.sh` emits one object (about 3 KB of code) with the five `vi_*` symbols. Its only undefined symbol is `memset`
(libkern). The script fails if anything else appears, for example a panic, unwinding, formatting or 128-bit division
helper, which would mean a change pulled in the Rust runtime. The test targets link this object, so what is tested is what
a kext would link.

## What differs from the C core

- `vi_scale_coordinate(…, logical_max = 0)` returns 0; the C function traps (division by zero).
- Null pointers make each function return without doing anything; C dereferences them.
- C `bool` fields are read as bytes and tested against 0, so no value can be undefined behaviour on the Rust side.
- `vi_construct_report` takes the report buffer as `uint8_t *`: Rust has no bit fields, the report fingers are written
  with the bit positions of the packed little-endian C layout (x:13, y:13, finger:3, state:3 in the first four bytes).
  The differential test compares the bytes with the original code.

## How the kext uses it

1. The "Build Rust core" run-script phase (first build phase of the VoodooInput target) runs
   `TARGET=x86_64-apple-darwin VoodooInputCoreRust/build-object.sh`. It needs `cargo` and the target
   (`rustup target add x86_64-apple-darwin`); the script adds `~/.cargo/bin` and the Homebrew paths to `PATH`.
2. `OTHER_LDFLAGS` of both configurations links `VoodooInputCoreRust/target/obj/voodoo_input_core.o`.
3. `VoodooInputCore.h` is unchanged. `vi_construct_report` is declared with a `vi_report *`; the Rust side takes a byte
   pointer, which is the same ABI.

To check after a build: `kextlibs -xml VoodooInput.kext` and `kextutil -n -t VoodooInput.kext` must not report undefined
symbols, then load it and use the trackpad.

Things to look at: the object is built with the default Rust `x86_64-apple-darwin` code generation (red zone and SSE are
allowed; the code generated on Linux has no stack use below the stack pointer, but that is a property of that build, not a
guarantee), and `-mkernel` has no Rust equivalent.
