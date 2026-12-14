# VoodooInputCoreRust

`VoodooInputCore.c` in Rust: the same five functions with the same C ABI as `../VoodooInput/VoodooInputCore/VoodooInputCore.h`
(`vi_scale_coordinate`, `vi_construct_report`, `vi_build_feature_reply`, `vi_trackpoint_defaults`, `vi_trackpoint_report_packet`).
`no_std`, no allocation, no globals, no panic path in the generated code.

**Status:** the Rust core passes the same tests as the C core. The kext does **not** use it yet: the Xcode project still
compiles `VoodooInputCore.c`, and the Rust object has not been linked into a kext or loaded on macOS.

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

## Using it in the kext (not done)

1. `TARGET=x86_64-apple-darwin ./build-object.sh` (needs `rustup target add x86_64-apple-darwin`).
2. In the Xcode project, replace `VoodooInputCore.c` by the object (Other Linker Flags or a build phase), keep `VoodooInputCore.h`.
3. `vi_construct_report` is declared with a `vi_report *` in the header; the pointer type does not change the ABI.
4. Check that the kext still loads (`kextlibs`, `kextutil -n`) and test on hardware.

Things to look at there: the object is built with the default Rust `x86_64-apple-darwin` code model (red zone and SSE are
allowed; the generated code has no stack use below the stack pointer, but that is a property of this build, not a guarantee),
and `-mkernel` has no Rust equivalent.
