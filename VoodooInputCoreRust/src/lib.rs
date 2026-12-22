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

use core::ffi::c_void;
use core::mem::{offset_of, size_of};
use core::ptr;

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

#[repr(C)]
#[derive(Clone, Copy)]
pub struct vi_report_ops {
    pub context: *mut c_void,
    /// Sends the first `length` bytes of the report buffer to the HID system
    pub send: unsafe extern "C" fn(context: *mut c_void, length: usize),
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

#[repr(C)]
#[derive(Clone, Copy)]
pub struct vi_trackpoint_ops {
    pub context: *mut c_void,
    pub relative_pointer:
        unsafe extern "C" fn(context: *mut c_void, dx: i32, dy: i32, buttons: i32, timestamp: u64),
    pub scroll_wheel:
        unsafe extern "C" fn(context: *mut c_void, axis1: i16, axis2: i16, axis3: i16, timestamp: u64),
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
#[derive(Clone, Copy)]
struct Finger(*mut u8);

impl Finger {
    unsafe fn bits(self) -> u32 {
        u32::from_le(unsafe { ptr::read_unaligned(self.0 as *const u32) })
    }
    unsafe fn set_bits(self, value: u32) {
        unsafe { ptr::write_unaligned(self.0 as *mut u32, value.to_le()) }
    }
    unsafe fn put(self, shift: u32, width: u32, value: u32) {
        let mask = ((1u32 << width) - 1) << shift;
        let word = unsafe { self.bits() };
        unsafe { self.set_bits((word & !mask) | ((value << shift) & mask)) }
    }
    unsafe fn set_x(self, value: i32) {
        unsafe { self.put(0, 13, value as u32) }
    }
    unsafe fn set_y(self, value: i32) {
        unsafe { self.put(13, 13, value as u32) }
    }
    unsafe fn set_finger(self, value: u32) {
        unsafe { self.put(26, 3, value) }
    }
    unsafe fn set_state(self, value: u32) {
        unsafe { self.put(29, 3, value) }
    }
    unsafe fn set_byte(self, index: usize, value: u8) {
        unsafe { *self.0.add(index) = value }
    }
    unsafe fn set_touch_major(self, value: u8) {
        unsafe { self.set_byte(4, value) }
    }
    unsafe fn set_touch_minor(self, value: u8) {
        unsafe { self.set_byte(5, value) }
    }
    unsafe fn set_size(self, value: u8) {
        unsafe { self.set_byte(6, value) }
    }
    unsafe fn set_pressure(self, value: u8) {
        unsafe { self.set_byte(7, value) }
    }
    unsafe fn set_identifier_and_angle(self, identifier: u8, angle: u8) {
        unsafe {
            let old = *self.0.add(8);
            // bit 4 is unused and keeps its value
            *self.0.add(8) = (old & 0x10) | (identifier & 0xF) | ((angle & 0x7) << 5);
        }
    }
}

unsafe fn write_timestamp(report: *mut u8, milli: u64) {
    unsafe {
        *report.add(9) = ((milli << 0x3) | 0x4) as u8;
        *report.add(10) = ((milli >> 0x5) & 0xFF) as u8;
        *report.add(11) = ((milli >> 0xd) & 0xFF) as u8;
    }
}

unsafe fn send(ops: *const vi_report_ops, length: usize) {
    unsafe { ((*ops).send)((*ops).context, length) }
}

/// Turns an event into Magic Trackpad reports in `report` (VI_REPORT_CAPACITY bytes) and sends them through ops.
/// relative_ns: nanoseconds since the simulator started, for the report timestamps.
/// The report buffer is cleared again before returning.
///
/// # Safety
/// All pointers must be valid; `report` must have VI_REPORT_CAPACITY bytes.
#[no_mangle]
pub unsafe extern "C" fn vi_construct_report(
    sim: *mut vi_simulator,
    report: *mut u8,
    event: *const vi_event,
    surface: *const vi_surface,
    relative_ns: u64,
    ops: *const vi_report_ops,
) {
    if sim.is_null() || report.is_null() || event.is_null() || surface.is_null() || ops.is_null() {
        return;
    }
    let sim = unsafe { &mut *sim };
    let event = unsafe { &*event };
    let surface = unsafe { &*surface };

    unsafe {
        *report = 0x02;
        ptr::write_bytes(report.add(2), 0, 5);
        // physical button
        *report.add(1) = (event.transducers[0].is_physical_button_down != 0) as u8;
    }
    let button = unsafe { *report.add(1) };

    let transform = surface.transform;
    let logical_max_x = surface.logical_max_x;
    let logical_max_y = surface.logical_max_y;
    if logical_max_x == 0 || logical_max_y == 0 {
        // Nothing can be scaled
        unsafe { ptr::write_bytes(report, 0, VI_REPORT_HEADER) };
        return;
    }

    // contact_count comes from the client: never index past the event's transducers or the report buffer
    let contact_count = (event.contact_count as usize).min(VI_MAX_TRANSDUCERS);

    unsafe { *report.add(8) = 0x31 }; // Magic

    let mut milli = relative_ns / 1_000_000;
    unsafe { write_timestamp(report, milli) };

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

        let finger = Finger(unsafe { report.add(VI_REPORT_HEADER + VI_REPORT_FINGER * finger_count) });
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
        unsafe { finger.set_state(if was_active { TOUCH_STATE_ACTIVE } else { TOUCH_STATE_START }) };
        if let Some(slot) = slot {
            *slot = (transducer.is_transducer_active != 0 || transducer.is_physical_button_down != 0) as u8;
        }

        unsafe { finger.set_finger(transducer.finger_type) };

        unsafe {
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
    }

    unsafe { *report.add(7) = if input_active { 0x3 } else { 0x2 } };

    let total_length = VI_REPORT_HEADER + VI_REPORT_FINGER * finger_count;

    if !is_error_input_active {
        unsafe { send(ops, total_length) };
    } else {
        // nothing was sent, so no touch has started or ended
        sim.touch_active = previous_active;
    }

    if !input_active {
        sim.touch_active = [0; VI_TOUCH_SLOTS];

        let first = Finger(unsafe { report.add(VI_REPORT_HEADER) });
        unsafe {
            first.set_size(0);
            first.set_pressure(0);
            first.set_touch_major(0);
            first.set_touch_minor(0);
        }

        milli = milli.wrapping_add(10);
        unsafe {
            write_timestamp(report, milli);
            send(ops, total_length);
        }

        unsafe {
            first.set_finger(FINGER_UNDEFINED);
            first.set_state(TOUCH_STATE_INACTIVE);
            send(ops, total_length);
        }

        milli = milli.wrapping_add(10);
        unsafe {
            write_timestamp(report, milli);
            send(ops, VI_REPORT_HEADER);
        }
    }

    unsafe { ptr::write_bytes(report, 0, total_length) };
}

/// Appends to the feature reply; bytes that would not fit are dropped (the callers never come near the capacity)
struct Reply {
    out: *mut u8,
    capacity: usize,
    length: usize,
}

impl Reply {
    fn append(&mut self, bytes: &[u8]) {
        if bytes.len() <= self.capacity - self.length {
            unsafe { ptr::copy_nonoverlapping(bytes.as_ptr(), self.out.add(self.length), bytes.len()) };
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
    let mut r = Reply { out, capacity, length: 0 };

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
///
/// # Safety
/// `config` must be valid for writes.
#[no_mangle]
pub unsafe extern "C" fn vi_trackpoint_defaults(config: *mut vi_trackpoint_config) {
    if config.is_null() {
        return;
    }
    unsafe {
        *config = vi_trackpoint_config {
            mult_x: 1,
            mult_y: 1,
            div_x: 1,
            div_y: 1,
            scroll_mult_x: 1,
            scroll_mult_y: 1,
            scroll_div_x: 1,
            scroll_div_y: 1,
            deadzone: 1,
        };
    }
}

/// # Safety
/// All pointers must be valid.
#[no_mangle]
pub unsafe extern "C" fn vi_trackpoint_report_packet(
    state: *mut vi_trackpoint_state,
    config: *const vi_trackpoint_config,
    packet: *const vi_trackpoint_packet,
    ops: *const vi_trackpoint_ops,
) {
    if state.is_null() || config.is_null() || packet.is_null() || ops.is_null() {
        return;
    }
    let (state, config, packet, ops) = unsafe { (&mut *state, &*config, &*packet, &*ops) };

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
            unsafe { (ops.relative_pointer)(ops.context, 0, 0, (buttons | VI_MIDDLE_MOUSE_MASK) as i32, timestamp) };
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

        unsafe { (ops.scroll_wheel)(ops.context, scroll_y, scroll_x, 0, timestamp) };
    } else {
        let mul_dx = clamp_int(dx as i64 * config.mult_x as i64 / non_zero(config.div_x as i64));
        let mul_dy = clamp_int(dy as i64 * config.mult_y as i64 / non_zero(config.div_y as i64));

        unsafe { (ops.relative_pointer)(ops.context, mul_dx, mul_dy, buttons as i32, timestamp) };
    }
}

#[cfg(not(test))]
#[panic_handler]
fn panic(_: &core::panic::PanicInfo) -> ! {
    // Nothing above can panic. Should one slip in, trap (a kernel panic with a fault address) instead of hanging.
    #[cfg(target_arch = "x86_64")]
    unsafe {
        core::arch::asm!("ud2", options(noreturn))
    }
    #[cfg(not(target_arch = "x86_64"))]
    loop {}
}

#[cfg(test)]
mod tests {
    use super::*;

    unsafe extern "C" fn collect(context: *mut c_void, length: usize) {
        unsafe { (*(context as *mut Vec<usize>)).push(length) }
    }

    #[test]
    fn scale_clamps_and_survives_zero() {
        assert_eq!(vi_scale_coordinate(0, 100, 8134), 0);
        assert_eq!(vi_scale_coordinate(50, 100, 8134), 4067);
        assert_eq!(vi_scale_coordinate(1000, 100, 8134), 8134);
        assert_eq!(vi_scale_coordinate(u32::MAX, 1, 8134), 8134);
        assert_eq!(vi_scale_coordinate(5, 0, 8134), 0);
    }

    #[test]
    fn feature_reply_lengths() {
        let mut out = [0u8; VI_FEATURE_REPLY_CAPACITY];
        let n = unsafe { vi_build_feature_reply(0xD9, 0, 0x1234, 0x5678, out.as_mut_ptr(), out.len()) };
        assert_eq!(n, 17);
        assert_eq!(&out[..9], &[0xD9, 0x34, 0x12, 0, 0, 0x78, 0x56, 0, 0]);
        let n = unsafe { vi_build_feature_reply(0xDB, 0, 1, 1, out.as_mut_ptr(), out.len()) };
        assert!(n > 0 && n <= VI_FEATURE_REPLY_CAPACITY);
        assert_eq!(unsafe { vi_build_feature_reply(0x55, 0, 1, 1, out.as_mut_ptr(), out.len()) }, 0);
        assert_eq!(unsafe { vi_build_feature_reply(0xD9, 0, 1, 1, out.as_mut_ptr(), 10) }, 0);
    }

    #[test]
    fn lift_off_sends_four_reports() {
        let mut sim = vi_simulator { touch_active: [0; VI_TOUCH_SLOTS] };
        let mut event: vi_event = unsafe { core::mem::zeroed() };
        event.contact_count = 1;
        event.transducers[0].is_valid = 1;
        event.transducers[0].r#type = 1;
        let surface = vi_surface { transform: 0, logical_max_x: 100, logical_max_y: 100 };
        let mut sent: Vec<usize> = Vec::new();
        let ops = vi_report_ops { context: &mut sent as *mut _ as *mut c_void, send: collect };
        let mut report = [0u8; VI_REPORT_CAPACITY];
        unsafe { vi_construct_report(&mut sim, report.as_mut_ptr(), &event, &surface, 0, &ops) };
        // the finger is neither active nor pressed: the report, then the three lift-off reports
        assert_eq!(sent, [21, 21, 21, 12]);
        assert!(report.iter().all(|&b| b == 0));
    }

    #[test]
    fn middle_button_click_and_scroll() {
        unsafe extern "C" fn rel(c: *mut c_void, dx: i32, dy: i32, b: i32, _t: u64) {
            unsafe { (*(c as *mut Vec<(i32, i32, i32)>)).push((dx, dy, b)) }
        }
        unsafe extern "C" fn scr(c: *mut c_void, a: i16, b: i16, _z: i16, _t: u64) {
            unsafe { (*(c as *mut Vec<(i32, i32, i32)>)).push((a as i32, b as i32, -1)) }
        }
        let mut cfg = unsafe { core::mem::zeroed() };
        unsafe { vi_trackpoint_defaults(&mut cfg) };
        let mut state = vi_trackpoint_state { middle: VI_MIDDLE_NOT_PRESSED };
        let mut log: Vec<(i32, i32, i32)> = Vec::new();
        let ops = vi_trackpoint_ops { context: &mut log as *mut _ as *mut c_void, relative_pointer: rel, scroll_wheel: scr };
        let mut feed = |dx, dy, buttons| {
            let p = vi_trackpoint_packet { timestamp: 0, dx, dy, buttons };
            unsafe { vi_trackpoint_report_packet(&mut state, &cfg, &p, &ops) };
        };
        feed(0, 0, 4); // pressed: macOS is not told yet, the pointer report carries the button released
        feed(0, 0, 0); // released without moving: a middle click (two reports)
        assert_eq!(log, [(0, 0, 0), (0, 0, 4), (0, 0, 0)]);
        log.clear();
        feed(0, 0, 4);
        feed(5, 7, 4); // moving with the button down scrolls
        feed(0, 0, 0);
        assert_eq!(log.iter().filter(|e| e.2 == -1).count(), 1);
        assert_eq!(state.middle, VI_MIDDLE_NOT_PRESSED);
    }

    #[test]
    fn zero_divisor_is_survivable() {
        unsafe extern "C" fn rel(c: *mut c_void, dx: i32, dy: i32, _b: i32, _t: u64) {
            unsafe { *(c as *mut (i32, i32)) = (dx, dy) }
        }
        unsafe extern "C" fn scr(_: *mut c_void, _: i16, _: i16, _: i16, _: u64) {}
        let mut cfg = unsafe { core::mem::zeroed::<vi_trackpoint_config>() };
        cfg.mult_x = 3;
        cfg.mult_y = 3;
        let mut state = vi_trackpoint_state { middle: 0 };
        let mut got = (0, 0);
        let ops = vi_trackpoint_ops { context: &mut got as *mut _ as *mut c_void, relative_pointer: rel, scroll_wheel: scr };
        let p = vi_trackpoint_packet { timestamp: 0, dx: 5, dy: -5, buttons: 0 };
        unsafe { vi_trackpoint_report_packet(&mut state, &cfg, &p, &ops) };
        assert_eq!(got, (15, -15));
    }
}
