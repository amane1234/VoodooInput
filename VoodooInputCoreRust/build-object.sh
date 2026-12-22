#!/bin/sh
# Builds target/obj/voodoo_input_core.o: one object with the five vi_* functions and nothing else,
# the file to link into the kext in place of VoodooInputCore.c.
#
#   ./build-object.sh                              # for the host (tests)
#   TARGET=x86_64-apple-darwin ./build-object.sh   # for the kext (needs the target installed: rustup target add ...)
#
# It fails if the object needs a symbol the kernel does not export: the compiler may call the memory
# functions below (they are in libkern); anything else (panic, unwinding, formatting, 128-bit division, ...)
# means a code change pulled in the Rust runtime.
set -eu
cd "$(dirname "$0")"
mkdir -p target/obj
rm -f target/obj/voodoo_input_core.o
# cargo does not run rustc again for an unchanged crate, and then no object is written
touch src/lib.rs
# no-redzone: kernel interrupts would overwrite a red zone below the stack pointer
# fat LTO folds the used part of core into this object and drops the rest
cargo rustc --release --lib --crate-type=staticlib ${TARGET:+--target "$TARGET"} -- \
    -C lto=fat -C embed-bitcode=yes -C no-redzone=yes --emit=obj=target/obj/voodoo_input_core.o
undefined=$(nm -u target/obj/voodoo_input_core.o | awk '{print $NF}' | sort -u)
echo "undefined symbols: $(echo $undefined | tr '\n' ' ')"
for symbol in $undefined; do
    case $symbol in
        memset|memcpy|memmove|memcmp|bcmp|___bzero|_memset|_memcpy|_memmove|_memcmp|_bcmp) ;;
        *) echo "unexpected undefined symbol: $symbol" >&2; exit 1 ;;
    esac
done
defined=$(nm -g --defined-only target/obj/voodoo_input_core.o | awk '{print $NF}' | sort | tr '\n' ' ')
echo "exported symbols: $defined"
