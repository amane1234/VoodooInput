# Host tests for the C core

VoodooInput's computation lives in `VoodooInput/VoodooInputCore/VoodooInputCore.{h,c}` (C11, no IOKit):

| Function | Replaces |
|---|---|
| `vi_construct_report` | `VoodooInputSimulatorDevice::constructReportGated` |
| `vi_build_feature_reply` | `VoodooInputSimulatorDevice::buildFeatureReply` |
| `vi_trackpoint_report_packet` | `TrackpointDevice::reportPacket` |

The IOKit classes only keep the state (work loop, command gate, report buffer, properties) and call the core through the
`vi_report_ops` / `vi_trackpoint_ops` callbacks. They `static_assert` that their structs have the layout of the core's mirrors.

    make test CC=clang CXX=clang++     # about 15 s
    python3 -I mutation.py             # about 3 min
    make test-rust CC=clang CXX=clang++   # the same tests against ../VoodooInputCoreRust (needs cargo)

- `CoreUnit.c`: hand-checked expectations (report bytes, rotation, glitch filter, feature replies, middle button, saturation).
- `CoreDiff.cpp`: the core against `Reference.hpp`, which is the code of commit 0d8c526 with fakes in place of IOKit. 3000 random
  sessions of 40 events, every feature report id x every request x 5 surface sizes x 4 buffer sizes, 4000 trackpoint sessions of 60 packets.
- `Fuzz.c`: libFuzzer entry point plus a replay driver (Apple clang has no libFuzzer): 100000 random inputs, buffers of exactly
  the capacity so ASan sees any overrun. Build with `-fsanitize=fuzzer` and without `-DFUZZ_REPLAY_ONLY` for the real thing.
- `mutation.py`: 35 changes to the core, each must make the tests fail. Changes that cannot alter a result are not listed.

All run under ASan and UBSan with `-Wall -Wextra -Werror`.

## Where the core differs from the code it replaced

Deliberate differences, also applied to `Reference.hpp`: skipped contacts take no room in the report, and a report
dropped by the glitch filter does not change the touch state.

One more, not in `Reference.hpp`: trackpoint deltas that do not fit an `int` after the multiplier saturate (before, the
conversion from 64 bit wrapped). The differential test keeps its values small enough that this never applies;
`CoreUnit.c` pins the new behaviour down.
