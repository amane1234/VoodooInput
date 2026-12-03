/*
 * TrackpointDevice.cpp
 * VoodooTrackpoint
 *
 * Copyright (c) 2019 Leonard Kleinhans <leo-labs>
 *
 */

#include "TrackpointDevice.hpp"

OSDefineMetaClassAndStructors(TrackpointDevice, IOHIPointing);

#define MIDDLE_MOUSE_MASK 0x4

// libkern's min()/abs() work on unsigned/int with surprising conversions; keep the math signed.
static inline SInt64 absValue(SInt64 value) {
    return value < 0 ? -value : value;
}

// Pulls a delta towards zero by the dead zone (a negative dead zone is treated as none)
static inline SInt32 applyDeadzone(SInt32 value, int deadzone) {
    if (deadzone <= 0)
        return value;
    if (absValue(value) <= deadzone)
        return 0;
    return value > 0 ? value - deadzone : value + deadzone;
}

static inline short clampShort(SInt64 value) {
    if (value > SHRT_MAX)
        return SHRT_MAX;
    if (value < SHRT_MIN)
        return SHRT_MIN;
    return (short)value;
}

UInt32 TrackpointDevice::deviceType() {
    return NX_EVS_DEVICE_TYPE_MOUSE;
}

UInt32 TrackpointDevice::interfaceID() {
    return NX_EVS_DEVICE_INTERFACE_BUS_ACE;
}

IOItemCount TrackpointDevice::buttonCount() {
    return btnCount;
};

IOFixed TrackpointDevice::resolution() {
    return 400 << 16;
};

bool TrackpointDevice::start(IOService* provider) {
    if (!super::start(provider)) {
        return false;
    }
    
    updateTrackpointProperties();

    setProperty(kIOHIDScrollAccelerationTypeKey, kIOHIDTrackpadScrollAccelerationKey);
    setProperty(kIOHIDScrollResolutionKey, 400 << 16, 32);
    setProperty("HIDScrollResolutionX", 400 << 16, 32);
    setProperty("HIDScrollResolutionY", 400 << 16, 32);

    registerService();
    return true;
}

void TrackpointDevice::getOSIntValue(OSDictionary *dict, int *val, const char *key) {
    OSNumber *osnum = OSDynamicCast(OSNumber, dict->getObject(key));
    if (osnum != nullptr) *val = osnum->unsigned32BitValue();
}

void TrackpointDevice::getOSShortValue(OSDictionary *dict, short *val, const char *key) {
    OSNumber *osnum = OSDynamicCast(OSNumber, dict->getObject(key));
    if (osnum != nullptr) *val = osnum->unsigned16BitValue();
}

void TrackpointDevice::updateTrackpointProperties() {
    OSObject *obj = getProperty(VOODOO_TRACKPOINT_KEY, gIOServicePlane);
    OSDictionary *dict = OSDynamicCast(OSDictionary, obj);
    
    if (dict == nullptr) return;
    
    getOSIntValue(dict, &btnCount, VOODOO_TRACKPOINT_BTN_CNT);
    getOSIntValue(dict, &trackpointDeadzone, VOODOO_TRACKPOINT_DEADZONE);
    getOSIntValue(dict, &trackpointMultX, VOODOO_TRACKPOINT_MOUSE_MULT_X);
    getOSIntValue(dict, &trackpointMultY, VOODOO_TRACKPOINT_MOUSE_MULT_Y);
    getOSIntValue(dict, &trackpointDivX, VOODOO_TRACKPOINT_MOUSE_DIV_X);
    getOSIntValue(dict, &trackpointDivY, VOODOO_TRACKPOINT_MOUSE_DIV_Y);
    
    getOSShortValue(dict, &trackpointScrollMultX, VOODOO_TRACKPOINT_SCROLL_MULT_X);
    getOSShortValue(dict, &trackpointScrollMultY, VOODOO_TRACKPOINT_SCROLL_MULT_Y);
    getOSShortValue(dict, &trackpointScrollDivX, VOODOO_TRACKPOINT_SCROLL_DIV_X);
    getOSShortValue(dict, &trackpointScrollDivY, VOODOO_TRACKPOINT_SCROLL_DIV_Y);
    
    if (trackpointDivX == 0) trackpointDivX = 1;
    if (trackpointDivY == 0) trackpointDivY = 1;
    if (trackpointScrollDivX == 0) trackpointScrollDivX = 1;
    if (trackpointScrollDivY == 0) trackpointScrollDivY = 1;
}

void TrackpointDevice::stop(IOService* provider) {
    super::stop(provider);
}

void TrackpointDevice::reportPacket(TrackpointReport &report) {
    SInt32 dx = report.dx;
    SInt32 dy = report.dy;
    UInt32 buttons = report.buttons;
    AbsoluteTime timestamp = report.timestamp;

    dx = applyDeadzone(dx, trackpointDeadzone);
    dy = applyDeadzone(dy, trackpointDeadzone);

    bool middleBtnNotPressed = (buttons & MIDDLE_MOUSE_MASK) == 0;
    
    // Do not tell macOS about the middle button until it's been released
    // Scrolling with the button down can result in the button being spammed
    switch (middleBtnState) {
        case NOT_PRESSED:
            if (middleBtnNotPressed) {
                break;
            }
            
            middleBtnState = PRESSED;
            /* fallthrough */
        case PRESSED:
            if (middleBtnNotPressed) {
                // Released without scrolling: a middle click.
                // Two reports are needed to send the middle button - this is the first
                // The second one below is sent with the button released.
                // It carries the other buttons, else a held left/right button would be released for one
                // report. It carries no movement: the second report sends it (scaled). Movement in the
                // release report used to be sent twice, once unscaled here and once below.
                dispatchRelativePointerEvent(0, 0, buttons | MIDDLE_MOUSE_MASK, timestamp);
                middleBtnState = NOT_PRESSED;
            } else if (dx || dy) {
                middleBtnState = SCROLLED;
            }
            break;
        case SCROLLED:
            if (middleBtnNotPressed) {
                middleBtnState = NOT_PRESSED;
            }
            break;
    }

    buttons &= ~MIDDLE_MOUSE_MASK;
    
    if (middleBtnState == SCROLLED) {
        // The X settings scale horizontal scrolling and the Y settings vertical scrolling (they were swapped).
        // 64-bit intermediate and clamping: a large multiplier used to overflow the short.
        short scrollY = clampShort((SInt64)dy * trackpointScrollMultY / trackpointScrollDivY);
        short scrollX = clampShort((SInt64)dx * trackpointScrollMultX / trackpointScrollDivX);
        
        dispatchScrollWheelEvent(scrollY, scrollX, 0, timestamp);
    } else {
        int mulDx = (int)((SInt64)dx * trackpointMultX / trackpointDivX);
        int mulDy = (int)((SInt64)dy * trackpointMultY / trackpointDivY);
        
        dispatchRelativePointerEvent(mulDx, mulDy, buttons, timestamp);
    }
}

void TrackpointDevice::updateRelativePointer(int dx, int dy, int buttons, uint64_t timestamp) {
    dispatchRelativePointerEvent(dx, dy, buttons, timestamp);
};

void TrackpointDevice::updateScrollwheel(short deltaAxis1, short deltaAxis2, short deltaAxis3, uint64_t timestamp) {
    dispatchScrollWheelEvent(deltaAxis1, deltaAxis2, deltaAxis3, timestamp);
}

bool TrackpointDevice::willTerminate(IOService* provider, IOOptionBits options) {
    return  super::willTerminate(provider, options);
}
