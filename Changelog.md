VoodooInput Changelog
=====================
#### v1.1.7
- Fixed the trackpoint "Button Count" setting being read after the pointing device was published
- Fixed provider properties being read without a reference
- Fixed skipped contacts (invalid, stylus) leaving empty fingers in the report
- Fixed a report dropped by the corner glitch filter still marking the touch as started
- Fixed a possible race between a report and the simulator stopping
- The Rust core is built without a red zone, as kernel code requires
- The computation (reports, feature replies, trackpoint) is built from the Rust crate `VoodooInputCoreRust` (needs `rustup target add x86_64-apple-darwin`); `VoodooInputCore.c` remains as the reference for the host tests
- Fixed out-of-bounds access when a client sends more than 10 contacts
- Fixed pointer jumping to the opposite edge for coordinates past the logical maximum
- Fixed division by zero for a zero logical size
- Fixed crashes on trackpoint messages without a payload
- Fixed leaks and still-attached nubs when start fails
- Fixed a possible use-after-free between feature report requests and replies
- Fixed held trackpoint buttons being released for one report on a middle click
- Fixed movement being sent twice in the report that releases the middle button
- Fixed trackpoint scroll multipliers/divisors applying to the wrong axis
- Fixed wrong setPowerState return value
- Replaced floating point coordinate scaling with integer math

#### v1.1.6
- Lowered macOS requirements to 10.10

#### v1.1.5
- Use MacbookAir10,1 ID instead of SPI touchpad ID on macOS 12+

#### v1.1.4
- Added palm/invalid finger type

#### v1.1.3
- Added trackpoint logic improvements by @1Revenger1
- Seperated X and Y axis
- Switched to higher resolution (400)
- Added divisor for scroll and mouse movement
- Workaround crashes with USB devices on macOS 13, thx @kprinssu

#### v1.1.2
- Improved touch state abstraction

#### v1.1.1
- Remove angle calculation

#### v1.1.0
- Eliminate leftover scaling of physical dimensions by x10

#### v1.0.9
- Add trackpoint device from VoodooTrackpoint

#### v1.0.8
- Initial MacKernelSDK and Xcode 12 compatibility

#### v1.0.7
- Allowed to set finger type externally to fix swiping desktops when holding a dragged item
- Added a message to allow client to set gesture orientation when rotating a touchscreen (thx @Goshin)

#### v1.0.6
- Reduced memory consumption and CPU usage
- Fixed dragging issues on some touchpads

#### v1.0.5
- Don't read extra finger if there is no stylus
- Improve handling of slow to respond devices 

#### v1.0.4
- Improved compatibility with MT2 emulation (thx @Goshin)
- Improved compatibility with VoodooI2C (thx @kprinssu)
- Fix dragging/selection instability while touchpad button is pressed
- Bundle SDK in resources for DEBUG builds

#### v1.0.3
- Fixed interpreting transducer type data

#### v1.0.2
- Minor deployment fixes
- Resolved loading issues on some configurations (thx @Sniki)

#### v1.0.1
- Added support for macOS versions prior to 10.15

#### v1.0.0
- Initial release
