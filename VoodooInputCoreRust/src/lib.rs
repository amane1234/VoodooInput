//! VoodooInputCore in Rust.
//!
//! The same functions, structs and behaviour as `VoodooInput/VoodooInputCore/VoodooInputCore.{h,c}`, with the same C
//! ABI, so the IOKit classes can link either one. `no_std`, no allocation, no globals, no panics on any path.
//!
//! The structs mirror the C ones (`#[repr(C)]`; the offsets are checked at compile time below). Where C has a `bool`
//! the Rust side reads a `u8` and tests it against 0: another value in a Rust `bool` would be undefined behaviour.
#![cfg_attr(not(test), no_std)]
#![allow(non_camel_case_types)]
#![deny(unsafe_op_in_unsafe_fn)]

use core::cell::Cell;
use core::ffi::c_void;
use core::mem::{offset_of, size_of, MaybeUninit};

pub const VI_MT2_MAX_X: u32 = 8134;
pub const VI_MT2_MAX_Y: u32 = 5206;
pub const VI_MAX_TRANSDUCERS: usize = 10;
pub const VI_TOUCH_SLOTS: usize = 15;

const TOUCH_STATE_INACTIVE: u32 = 0x0;
const TOUCH_STATE_START: u32 = 0x3;
const TOUCH_STATE_ACTIVE: u32 = 0x4;
const TOUCH_STATE_STOP: u32 = 0x7;

const FINGER_UNDEFINED: u32 = 0;

const TRANSFORM_SWAP_AXES: u8 = 0x1;
const TRANSFORM_INVERT_X: u8 = 0x2;
const TRANSFORM_INVERT_Y: u8 = 0x4;

const TRANSDUCER_STYLUS: u32 = 0;

pub const VI_MIDDLE_MOUSE_MASK: u32 = 0x4;
pub const VI_MIDDLE_NOT_PRESSED: u32 = 0;
pub const VI_MIDDLE_PRESSED: u32 = 1;
pub const VI_MIDDLE_SCROLLED: u32 = 2;

/// Size of the report header and of one finger in a Magic Trackpad input report
pub const VI_REPORT_HEADER: usize = 12;
pub const VI_REPORT_FINGER: usize = 9;
pub const VI_REPORT_CAPACITY: usize = VI_REPORT_HEADER + VI_REPORT_FINGER * VI_MAX_TRANSDUCERS;
pub const VI_FEATURE_REPLY_CAPACITY: usize = 96;

#[repr(C)]
#[derive(Clone, Copy)]
pub struct vi_coordinates {
    pub x: u32,
    pub y: u32,
    pub pressure: u8,
    pub width: u8,
}

#[repr(C)]
#[derive(Clone, Copy)]
pub struct vi_transducer {
    pub timestamp: u64,
    pub finger_type: u32,
    pub secondary_id: u32,
    pub r#type: u32,
    /// C bool
    pub is_valid: u8,
    /// C bool
    pub is_physical_button_down: u8,
    /// C bool
    pub is_transducer_active: u8,
    /// C bool
    pub supports_pressure: u8,
    pub current: vi_coordinates,
    pub previous: vi_coordinates,
    pub max_pressure: u32,
}

#[repr(C)]
#[derive(Clone, Copy)]
pub struct vi_event {
    pub contact_count: u8,
    pub timestamp: u64,
    pub transducers: [vi_transducer; VI_MAX_TRANSDUCERS],
}

#[repr(C)]
#[derive(Clone, Copy)]
pub struct vi_simulator {
    /// C bool[15]
    pub touch_active: [u8; VI_TOUCH_SLOTS],
}

#[repr(C)]
#[derive(Clone, Copy)]
pub struct vi_surface {
    pub transform: u8,
    pub logical_max_x: u32,
    pub logical_max_y: u32,
}

/// `send` may be called with `context` (VoodooInputCore.h), which is why it is safe to call here: the fields are
/// private, so the tables come from C
#[repr(C)]
#[derive(Clone, Copy)]
pub struct vi_report_ops {
    context: *mut c_void,
    /// Sends the first `length` bytes of the report buffer to the HID system
    send: extern "C" fn(context: *mut c_void, length: usize),
}

#[repr(C)]
#[derive(Clone, Copy)]
pub struct vi_trackpoint_config {
    pub mult_x: i32,
    pub mult_y: i32,
    pub div_x: i32,
    pub div_y: i32,
    pub scroll_mult_x: i16,
    pub scroll_mult_y: i16,
    pub scroll_div_x: i16,
    pub scroll_div_y: i16,
    pub deadzone: i32,
}

#[repr(C)]
#[derive(Clone, Copy)]
pub struct vi_trackpoint_state {
    /// vi_middle_state (a C enum: 4 bytes). Unknown values are left alone, as the C switch does.
    pub middle: u32,
}

#[repr(C)]
#[derive(Clone, Copy)]
pub struct vi_trackpoint_packet {
    pub timestamp: u64,
    pub dx: i32,
    pub dy: i32,
    pub buttons: u32,
}

/// The callbacks may be called with `context`, as for vi_report_ops
#[repr(C)]
#[derive(Clone, Copy)]
pub struct vi_trackpoint_ops {
    context: *mut c_void,
    relative_pointer: extern "C" fn(context: *mut c_void, dx: i32, dy: i32, buttons: i32, timestamp: u64),
    scroll_wheel: extern "C" fn(context: *mut c_void, axis1: i16, axis2: i16, axis3: i16, timestamp: u64),
}

// The layout the C side has (VoodooInputCore.h, and the static_asserts of the IOKit classes)
const _: () = {
    assert!(size_of::<vi_coordinates>() == 12);
    assert!(size_of::<vi_transducer>() == 56);
    assert!(offset_of!(vi_transducer, r#type) == 16);
    assert!(offset_of!(vi_transducer, is_valid) == 20);
    assert!(offset_of!(vi_transducer, current) == 24);
    assert!(offset_of!(vi_transducer, previous) == 36);
    assert!(offset_of!(vi_transducer, max_pressure) == 48);
    assert!(offset_of!(vi_event, transducers) == 16);
    assert!(size_of::<vi_event>() == 16 + 56 * VI_MAX_TRANSDUCERS);
    assert!(size_of::<vi_simulator>() == 15);
    assert!(size_of::<vi_surface>() == 12);
    assert!(size_of::<vi_trackpoint_config>() == 28);
    assert!(size_of::<vi_trackpoint_state>() == 4);
    assert!(size_of::<vi_trackpoint_packet>() == 24);
    assert!(cfg!(target_endian = "little"));
};

/// Scales value in [0, logical_max] to [0, range]; values beyond logical_max are clamped.
/// The C function requires logical_max != 0 (it would trap); here 0 gives 0.
#[no_mangle]
pub extern "C" fn vi_scale_coordinate(value: u32, logical_max: u32, range: u32) -> i32 {
    if logical_max == 0 {
        return 0;
    }
    let scaled = value as u64 * range as u64 / logical_max as u64;
    (if scaled > range as u64 { range as u64 } else { scaled }) as i32
}

/// The report: 12 header bytes and 9 bytes per finger. The C struct has bit fields; the fields are written
/// at the bit positions a packed little-endian C compiler gives them.
///
///   bytes 0..4: x (13 bits) | y (13 bits) << 13 | finger (3) << 26 | state (3) << 29
///   byte 4 touch_major, 5 touch_minor, 6 size, 7 pressure
///   byte 8: identifier (4 bits) | angle (3 bits) << 5
/// The report buffer. `send` reads it through its own pointer while it is borrowed here, so it is a buffer of cells,
/// not a unique `&mut`.
type Report = [Cell<u8>; VI_REPORT_CAPACITY];

#[derive(Clone, Copy)]
struct Finger<'a>(&'a [Cell<u8>; VI_REPORT_FINGER]);

impl<'a> Finger<'a> {
    /// The `index`th finger of the report, or None past its end
    fn of(report: &'a Report, index: usize) -> Option<Self> {
        let start = VI_REPORT_HEADER + VI_REPORT_FINGER * index;
        report.get(start..start + VI_REPORT_FINGER)?.try_into().ok().map(Finger)
    }
    fn bits(self) -> u32 {
        u32::from_le_bytes([self.0[0].get(), self.0[1].get(), self.0[2].get(), self.0[3].get()])
    }
    fn put(self, shift: u32, width: u32, value: u32) {
        let mask = ((1u32 << width) - 1) << shift;
        let word = (self.bits() & !mask) | ((value << shift) & mask);
        for (cell, byte) in self.0.iter().zip(word.to_le_bytes()) {
            cell.set(byte);
        }
    }
    fn set_x(self, value: i32) {
        self.put(0, 13, value as u32)
    }
    fn set_y(self, value: i32) {
        self.put(13, 13, value as u32)
    }
    fn set_finger(self, value: u32) {
        self.put(26, 3, value)
    }
    fn set_state(self, value: u32) {
        self.put(29, 3, value)
    }
    fn set_touch_major(self, value: u8) {
        self.0[4].set(value)
    }
    fn set_touch_minor(self, value: u8) {
        self.0[5].set(value)
    }
    fn set_size(self, value: u8) {
        self.0[6].set(value)
    }
    fn set_pressure(self, value: u8) {
        self.0[7].set(value)
    }
    fn set_identifier_and_angle(self, identifier: u8, angle: u8) {
        // bit 4 is unused and keeps its value
        self.0[8].set((self.0[8].get() & 0x10) | (identifier & 0xF) | ((angle & 0x7) << 5));
    }
}

fn write_timestamp(report: &Report, milli: u64) {
    report[9].set(((milli << 0x3) | 0x4) as u8);
    report[10].set(((milli >> 0x5) & 0xFF) as u8);
    report[11].set(((milli >> 0xd) & 0xFF) as u8);
}

fn clear(report: &Report, length: usize) {
    report.iter().take(length).for_each(|byte| byte.set(0));
}

/// Turns an event into Magic Trackpad reports in `report` (VI_REPORT_CAPACITY bytes) and sends them through ops.
/// relative_ns: nanoseconds since the simulator started, for the report timestamps.
/// The report buffer is cleared again before returning. Does nothing if a pointer is NULL.
#[no_mangle]
pub extern "C" fn vi_construct_report(
    sim: Option<&mut vi_simulator>,
    report: Option<&Report>,
    event: Option<&vi_event>,
    surface: Option<&vi_surface>,
    relative_ns: u64,
    ops: Option<&vi_report_ops>,
) {
    let (Some(sim), Some(report), Some(event), Some(surface), Some(ops)) = (sim, report, event, surface, ops) else {
        return;
    };
    let send = |length| (ops.send)(ops.context, length);

    report[0].set(0x02);
    for byte in &report[2..7] {
        byte.set(0);
    }
    // physical button
    let button = (event.transducers[0].is_physical_button_down != 0) as u8;
    report[1].set(button);

    let transform = surface.transform;
    let logical_max_x = surface.logical_max_x;
    let logical_max_y = surface.logical_max_y;
    if logical_max_x == 0 || logical_max_y == 0 {
        // Nothing can be scaled
        clear(report, VI_REPORT_HEADER);
        return;
    }

    // contact_count comes from the client: never index past the event's transducers or the report buffer
    let contact_count = (event.contact_count as usize).min(VI_MAX_TRANSDUCERS);

    report[8].set(0x31); // Magic

    let mut milli = relative_ns / 1_000_000;
    write_timestamp(report, milli);

    let mut input_active = button != 0;
    let mut is_error_input_active = false;
    // skipped contacts must not leave empty fingers in the report, so fingers have their own index
    let mut finger_count = 0;
    let previous_active = sim.touch_active;

    for i in 0..contact_count {
        let Some(transducer) = event.transducers.get(i) else { break };

        if transducer.is_valid == 0 {
            continue;
        }
        if transducer.r#type == TRANSDUCER_STYLUS {
            continue;
        }

        // in case the obtained id is greater than 14, usually 0~4 for common devices.
        let touch_id = (transducer.secondary_id % VI_TOUCH_SLOTS as u32) as usize;
        input_active |= transducer.is_transducer_active != 0;

        // there is one finger per contact at most, so this is within the report
        let Some(finger) = Finger::of(report, finger_count) else { break };
        finger_count += 1;

        let mut scaled_x = vi_scale_coordinate(transducer.current.x, logical_max_x, VI_MT2_MAX_X);
        let mut scaled_y = vi_scale_coordinate(transducer.current.y, logical_max_y, VI_MT2_MAX_Y);

        if scaled_x < 1 && scaled_y >= VI_MT2_MAX_Y as i32 {
            is_error_input_active = true;
        }

        if transform != 0 {
            if transform & TRANSFORM_SWAP_AXES != 0 {
                scaled_x = vi_scale_coordinate(transducer.current.y, logical_max_y, VI_MT2_MAX_X);
                scaled_y = vi_scale_coordinate(transducer.current.x, logical_max_x, VI_MT2_MAX_Y);
            }
            if transform & TRANSFORM_INVERT_X != 0 {
                scaled_x = VI_MT2_MAX_X as i32 - scaled_x;
            }
            if transform & TRANSFORM_INVERT_Y != 0 {
                scaled_y = VI_MT2_MAX_Y as i32 - scaled_y;
            }
        }

        let slot = sim.touch_active.get_mut(touch_id);
        let was_active = slot.as_ref().map_or(false, |slot| **slot != 0);
        finger.set_state(if was_active { TOUCH_STATE_ACTIVE } else { TOUCH_STATE_START });
        if let Some(slot) = slot {
            *slot = (transducer.is_transducer_active != 0 || transducer.is_physical_button_down != 0) as u8;
        }

        finger.set_finger(transducer.finger_type);

        if transducer.supports_pressure != 0 {
            finger.set_pressure(transducer.current.pressure);
            finger.set_size(transducer.current.width);
            finger.set_touch_major(transducer.current.width);
            finger.set_touch_minor(transducer.current.width);
        } else {
            finger.set_pressure(5);
            finger.set_size(10);
            finger.set_touch_major(20);
            finger.set_touch_minor(20);
        }

        if button != 0 {
            finger.set_pressure(120);
        }

        if transducer.is_transducer_active == 0 && transducer.is_physical_button_down == 0 {
            finger.set_state(TOUCH_STATE_STOP);
            finger.set_size(0);
            finger.set_pressure(0);
            finger.set_touch_minor(0);
            finger.set_touch_major(0);
        }

        finger.set_x((scaled_x - (VI_MT2_MAX_X / 2) as i32) as i16 as i32);
        finger.set_y(((scaled_y - (VI_MT2_MAX_Y / 2) as i32) as i16 as i32).wrapping_mul(-1) as i16 as i32);
        // angle 0x4 is pi/2
        finger.set_identifier_and_angle((touch_id + 1) as u8, 0x4);
    }

    report[7].set(if input_active { 0x3 } else { 0x2 });

    let total_length = VI_REPORT_HEADER + VI_REPORT_FINGER * finger_count;

    if !is_error_input_active {
        send(total_length);
    } else {
        // nothing was sent, so no touch has started or ended
        sim.touch_active = previous_active;
    }

    if !input_active {
        sim.touch_active = [0; VI_TOUCH_SLOTS];

        if let Some(first) = Finger::of(report, 0) {
            first.set_size(0);
            first.set_pressure(0);
            first.set_touch_major(0);
            first.set_touch_minor(0);

            milli = milli.wrapping_add(10);
            write_timestamp(report, milli);
            send(total_length);

            first.set_finger(FINGER_UNDEFINED);
            first.set_state(TOUCH_STATE_INACTIVE);
            send(total_length);

            milli = milli.wrapping_add(10);
            write_timestamp(report, milli);
            send(VI_REPORT_HEADER);
        }
    }

    clear(report, total_length);
}

/// Appends to the feature reply; bytes that would not fit are dropped (the callers never come near the capacity)
struct Reply<'a> {
    out: &'a mut [MaybeUninit<u8>],
    length: usize,
}

impl Reply<'_> {
    fn append(&mut self, bytes: &[u8]) {
        if let Some(to) = self.out.get_mut(self.length..self.length + bytes.len()) {
            for (to, &byte) in to.iter_mut().zip(bytes) {
                to.write(byte);
            }
            self.length += bytes.len();
        }
    }

    /// Sensor surface description shared by report 0xD9 and the 0xDB summary; dimensions are in 0.01 mm
    fn surface_description(&mut self, width: u32, height: u32) {
        self.append(&[
            0xD9,
            (width & 0xff) as u8,
            ((width >> 8) & 0xff) as u8,
            0x00,
            0x00,
            (height & 0xff) as u8,
            ((height >> 8) & 0xff) as u8,
            0x00,
            0x00,
            0x44,
            0xE3,
            0x52,
            0xFF,
            0xBD,
            0x1E,
            0xE4,
            0x26,
        ]);
    }
}

const D3: [u8; 13] = [0xD3, 0x01, 0x16, 0x1E, 0x03, 0x95, 0x00, 0x14, 0x1E, 0x62, 0x05, 0x00, 0x00]; // rows 0x16, columns 0x1e
const D0: [u8; 16] = [
    0xD0, 0x02, 0x01, 0x00, 0x14, 0x01, 0x00, 0x1E, 0x00, 0x02, 0x14, 0x02, 0x01, 0x0E, 0x02, 0x00,
];
const A1: [u8; 7] = [0xA1, 0x00, 0x00, 0x05, 0x00, 0xFC, 0x01];

/// The reply to a getReport() for feature report `report_id`. `request` is what setReport() stored last
/// (0x100 | request id); it only matters for report 0x1. Returns the length, 0 for unknown reports.
/// width and height are the physical dimensions in 0.01 mm.
///
/// # Safety
/// `out` must point to `capacity` writable bytes.
#[no_mangle]
pub unsafe extern "C" fn vi_build_feature_reply(
    report_id: u8,
    request: u16,
    width: u32,
    height: u32,
    out: *mut u8,
    capacity: usize,
) -> usize {
    if out.is_null() || capacity < VI_FEATURE_REPLY_CAPACITY {
        return 0;
    }
    // SAFETY: not null, the caller passes `capacity` writable bytes; they may be uninitialised
    let out = unsafe { core::slice::from_raw_parts_mut(out.cast::<MaybeUninit<u8>>(), capacity) };
    let mut r = Reply { out, length: 0 };

    match report_id {
        0x0 => r.append(&[0x0, 0x01]),
        0x1 => {
            // Reply to the last request made through setReport()
            match (request & 0xFF) as u8 {
                0xDB => r.append(&[0x1, 0xDB, 0x00, 0x49, 0x00]),
                0xD1 => r.append(&[0x1, 0xD1, 0x00, 0x01, 0x00]),
                0xD3 => r.append(&[0x1, 0xD3, 0x00, 0x0C, 0x00]),
                0xD0 => r.append(&[0x1, 0xD0, 0x00, 0x0F, 0x00]),
                0xA1 => r.append(&[0x1, 0xA1, 0x00, 0x06, 0x00]),
                0xD9 => r.surface_description(width, height),
                0x7F => r.append(&[0x1, 0x7F, 0x00, 0x04, 0x00]),
                0xC8 => r.append(&[0x1, 0xC8, 0x00, 0x01, 0x00]),
                _ => {}
            }
        }
        0xD1 => r.append(&[0xD1, 0x81]), // Family ID
        0xD3 => r.append(&D3),
        0xD0 => r.append(&D0),
        0xA1 => r.append(&A1),
        0xD9 => r.surface_description(width, height),
        0x7F => r.append(&[0x7F, 0x00, 0x00, 0x00, 0x00]),
        0xC8 => r.append(&[0xC8, 0x08]),
        0x2 => r.append(&[0x02, 0x01]),
        0xDB => {
            r.append(&[0xDB, 0x01, 0x02, 0x00]);
            r.append(&[0xD1, 0x81]);
            r.append(&[0x0D, 0x00]);
            r.append(&D3);
            r.append(&[0x10, 0x00]);
            r.append(&D0);
            r.append(&[0x07, 0x00]);
            r.append(&A1);
            r.append(&[0x11, 0x00]);
            r.surface_description(width, height);
            r.append(&[0x7F, 0x00, 0x00, 0x00, 0x00]);
        }
        _ => {}
    }
    r.length
}

// ---- Trackpoint ----

/// Pulls a delta towards zero by the dead zone (a negative dead zone is treated as none)
fn apply_deadzone(value: i32, deadzone: i32) -> i32 {
    if deadzone <= 0 {
        return value;
    }
    if (value as i64).abs() <= deadzone as i64 {
        return 0;
    }
    if value > 0 {
        value - deadzone
    } else {
        value + deadzone
    }
}

/// A divisor of 0 would trap the kernel; the configuration is validated when it is read, this is the last line of defence
fn non_zero(divisor: i64) -> i64 {
    if divisor != 0 {
        divisor
    } else {
        1
    }
}

fn clamp_short(value: i64) -> i16 {
    value.clamp(i16::MIN as i64, i16::MAX as i64) as i16
}

fn clamp_int(value: i64) -> i32 {
    value.clamp(i32::MIN as i64, i32::MAX as i64) as i32
}

/// The defaults of a TrackpointDevice before its properties were read
#[no_mangle]
pub extern "C" fn vi_trackpoint_defaults(config: Option<&mut MaybeUninit<vi_trackpoint_config>>) {
    if let Some(config) = config {
        config.write(vi_trackpoint_config {
            mult_x: 1,
            mult_y: 1,
            div_x: 1,
            div_y: 1,
            scroll_mult_x: 1,
            scroll_mult_y: 1,
            scroll_div_x: 1,
            scroll_div_y: 1,
            deadzone: 1,
        });
    }
}

/// Does nothing if a pointer is NULL
#[no_mangle]
pub extern "C" fn vi_trackpoint_report_packet(
    state: Option<&mut vi_trackpoint_state>,
    config: Option<&vi_trackpoint_config>,
    packet: Option<&vi_trackpoint_packet>,
    ops: Option<&vi_trackpoint_ops>,
) {
    let (Some(state), Some(config), Some(packet), Some(ops)) = (state, config, packet, ops) else {
        return;
    };

    let dx = apply_deadzone(packet.dx, config.deadzone);
    let dy = apply_deadzone(packet.dy, config.deadzone);
    let mut buttons = packet.buttons;
    let timestamp = packet.timestamp;

    let middle_not_pressed = buttons & VI_MIDDLE_MOUSE_MASK == 0;

    // Do not tell macOS about the middle button until it's been released.
    // Scrolling with the button down can result in the button being spammed.
    let pressed = |state: &mut vi_trackpoint_state| {
        if middle_not_pressed {
            // Released without scrolling: a middle click. Two reports are needed; this is the first, the
            // second one below is sent with the button released. It carries the other buttons and no
            // movement, which the second report sends (scaled).
            (ops.relative_pointer)(ops.context, 0, 0, (buttons | VI_MIDDLE_MOUSE_MASK) as i32, timestamp);
            state.middle = VI_MIDDLE_NOT_PRESSED;
        } else if dx != 0 || dy != 0 {
            state.middle = VI_MIDDLE_SCROLLED;
        }
    };
    match state.middle {
        VI_MIDDLE_NOT_PRESSED => {
            if !middle_not_pressed {
                state.middle = VI_MIDDLE_PRESSED;
                pressed(state);
            }
        }
        VI_MIDDLE_PRESSED => pressed(state),
        VI_MIDDLE_SCROLLED => {
            if middle_not_pressed {
                state.middle = VI_MIDDLE_NOT_PRESSED;
            }
        }
        _ => {}
    }

    buttons &= !VI_MIDDLE_MOUSE_MASK;

    if state.middle == VI_MIDDLE_SCROLLED {
        // The X settings scale horizontal scrolling and the Y settings vertical scrolling
        let scroll_y = clamp_short(dy as i64 * config.scroll_mult_y as i64 / non_zero(config.scroll_div_y as i64));
        let scroll_x = clamp_short(dx as i64 * config.scroll_mult_x as i64 / non_zero(config.scroll_div_x as i64));

        (ops.scroll_wheel)(ops.context, scroll_y, scroll_x, 0, timestamp);
    } else {
        let mul_dx = clamp_int(dx as i64 * config.mult_x as i64 / non_zero(config.div_x as i64));
        let mul_dy = clamp_int(dy as i64 * config.mult_y as i64 / non_zero(config.div_y as i64));

        (ops.relative_pointer)(ops.context, mul_dx, mul_dy, buttons as i32, timestamp);
    }
}

#[cfg(not(test))]
#[panic_handler]
fn panic(_: &core::panic::PanicInfo) -> ! {
    // Nothing above can panic. Should one slip in, trap (a kernel panic with a fault address) instead of hanging.
    #[cfg(target_arch = "x86_64")]
    // SAFETY: ud2 only traps
    unsafe {
        core::arch::asm!("ud2", options(noreturn))
    }
    #[cfg(not(target_arch = "x86_64"))]
    loop {}
}

#[cfg(test)]
mod tests {
    use super::*;
    use core::cell::RefCell;
    use core::ptr::null_mut;

    // what the callbacks were given; one list per test thread, so the contexts are unused
    thread_local! {
        static SENT: RefCell<Vec<usize>> = const { RefCell::new(Vec::new()) };
        static LOG: RefCell<Vec<(i32, i32, i32)>> = const { RefCell::new(Vec::new()) };
    }

    extern "C" fn collect(_: *mut c_void, length: usize) {
        SENT.with_borrow_mut(|sent| sent.push(length))
    }

    extern "C" fn rel(_: *mut c_void, dx: i32, dy: i32, b: i32, _t: u64) {
        LOG.with_borrow_mut(|log| log.push((dx, dy, b)))
    }

    extern "C" fn scr(_: *mut c_void, a: i16, b: i16, _z: i16, _t: u64) {
        LOG.with_borrow_mut(|log| log.push((a as i32, b as i32, -1)))
    }

    #[test]
    fn scale_clamps_and_survives_zero() {
        assert_eq!(vi_scale_coordinate(0, 100, 8134), 0);
        assert_eq!(vi_scale_coordinate(50, 100, 8134), 4067);
        assert_eq!(vi_scale_coordinate(1000, 100, 8134), 8134);
        assert_eq!(vi_scale_coordinate(u32::MAX, 1, 8134), 8134);
        assert_eq!(vi_scale_coordinate(5, 0, 8134), 0);
    }

    fn reply(id: u8, width: u32, height: u32, out: &mut [u8]) -> usize {
        // SAFETY: a slice is writable for its length
        unsafe { vi_build_feature_reply(id, 0, width, height, out.as_mut_ptr(), out.len()) }
    }

    #[test]
    fn feature_reply_lengths() {
        let mut out = [0u8; VI_FEATURE_REPLY_CAPACITY];
        assert_eq!(reply(0xD9, 0x1234, 0x5678, &mut out), 17);
        assert_eq!(&out[..9], &[0xD9, 0x34, 0x12, 0, 0, 0x78, 0x56, 0, 0]);
        let n = reply(0xDB, 1, 1, &mut out);
        assert!(n > 0 && n <= VI_FEATURE_REPLY_CAPACITY);
        assert_eq!(reply(0x55, 1, 1, &mut out), 0);
        assert_eq!(reply(0xD9, 1, 1, &mut out[..10]), 0);
    }

    #[test]
    fn lift_off_sends_four_reports() {
        let mut sim = vi_simulator { touch_active: [0; VI_TOUCH_SLOTS] };
        let none = vi_coordinates { x: 0, y: 0, pressure: 0, width: 0 };
        let mut event = vi_event {
            contact_count: 1,
            timestamp: 0,
            transducers: [vi_transducer {
                timestamp: 0,
                finger_type: 0,
                secondary_id: 0,
                r#type: TRANSDUCER_STYLUS,
                is_valid: 0,
                is_physical_button_down: 0,
                is_transducer_active: 0,
                supports_pressure: 0,
                current: none,
                previous: none,
                max_pressure: 0,
            }; VI_MAX_TRANSDUCERS],
        };
        event.transducers[0].is_valid = 1;
        event.transducers[0].r#type = 1;
        let surface = vi_surface { transform: 0, logical_max_x: 100, logical_max_y: 100 };
        let ops = vi_report_ops { context: null_mut(), send: collect };
        let report: Report = core::array::from_fn(|_| Cell::new(0));
        vi_construct_report(Some(&mut sim), Some(&report), Some(&event), Some(&surface), 0, Some(&ops));
        // the finger is neither active nor pressed: the report, then the three lift-off reports
        SENT.with_borrow(|sent| assert_eq!(sent[..], [21, 21, 21, 12]));
        assert!(report.iter().all(|b| b.get() == 0));
    }

    fn defaults() -> vi_trackpoint_config {
        let mut config = MaybeUninit::uninit();
        vi_trackpoint_defaults(Some(&mut config));
        // SAFETY: just written
        unsafe { config.assume_init() }
    }

    #[test]
    fn middle_button_click_and_scroll() {
        let cfg = defaults();
        let mut state = vi_trackpoint_state { middle: VI_MIDDLE_NOT_PRESSED };
        let ops = vi_trackpoint_ops { context: null_mut(), relative_pointer: rel, scroll_wheel: scr };
        let mut feed = |dx, dy, buttons| {
            let p = vi_trackpoint_packet { timestamp: 0, dx, dy, buttons };
            vi_trackpoint_report_packet(Some(&mut state), Some(&cfg), Some(&p), Some(&ops));
        };
        feed(0, 0, 4); // pressed: macOS is not told yet, the pointer report carries the button released
        feed(0, 0, 0); // released without moving: a middle click (two reports)
        assert_eq!(LOG.take(), [(0, 0, 0), (0, 0, 4), (0, 0, 0)]);
        feed(0, 0, 4);
        feed(5, 7, 4); // moving with the button down scrolls
        feed(0, 0, 0);
        assert_eq!(LOG.take().iter().filter(|e| e.2 == -1).count(), 1);
        assert_eq!(state.middle, VI_MIDDLE_NOT_PRESSED);
    }

    #[test]
    fn zero_divisor_is_survivable() {
        let cfg = vi_trackpoint_config { mult_x: 3, mult_y: 3, div_x: 0, div_y: 0, deadzone: 0, ..defaults() };
        let mut state = vi_trackpoint_state { middle: 0 };
        let ops = vi_trackpoint_ops { context: null_mut(), relative_pointer: rel, scroll_wheel: scr };
        let p = vi_trackpoint_packet { timestamp: 0, dx: 5, dy: -5, buttons: 0 };
        vi_trackpoint_report_packet(Some(&mut state), Some(&cfg), Some(&p), Some(&ops));
        assert_eq!(LOG.take(), [(15, -15, 0)]);
    }
}
