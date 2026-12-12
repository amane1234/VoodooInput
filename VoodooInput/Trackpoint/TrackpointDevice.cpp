/*
 * TrackpointDevice.cpp
 * VoodooTrackpoint
 *
 * Copyright (c) 2019 Leonard Kleinhans <leo-labs>
 *
 */

#include "TrackpointDevice.hpp"

OSDefineMetaClassAndStructors(TrackpointDevice, IOHIPointing);

static_assert(sizeof(AbsoluteTime) == sizeof(uint64_t), "AbsoluteTime is not 64 bit");
static_assert(sizeof(TrackpointReport) == sizeof(vi_trackpoint_packet), "vi_trackpoint_packet mismatch");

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
    // A button count outside 1..32 (or a negative one read from an unsigned 32 bit property) breaks the pointing device
    if (btnCount < 1 || btnCount > 32) btnCount = 3;
    getOSIntValue(dict, &config.deadzone, VOODOO_TRACKPOINT_DEADZONE);
    getOSIntValue(dict, &config.mult_x, VOODOO_TRACKPOINT_MOUSE_MULT_X);
    getOSIntValue(dict, &config.mult_y, VOODOO_TRACKPOINT_MOUSE_MULT_Y);
    getOSIntValue(dict, &config.div_x, VOODOO_TRACKPOINT_MOUSE_DIV_X);
    getOSIntValue(dict, &config.div_y, VOODOO_TRACKPOINT_MOUSE_DIV_Y);
    
    getOSShortValue(dict, &config.scroll_mult_x, VOODOO_TRACKPOINT_SCROLL_MULT_X);
    getOSShortValue(dict, &config.scroll_mult_y, VOODOO_TRACKPOINT_SCROLL_MULT_Y);
    getOSShortValue(dict, &config.scroll_div_x, VOODOO_TRACKPOINT_SCROLL_DIV_X);
    getOSShortValue(dict, &config.scroll_div_y, VOODOO_TRACKPOINT_SCROLL_DIV_Y);
    
    if (config.div_x == 0) config.div_x = 1;
    if (config.div_y == 0) config.div_y = 1;
    if (config.scroll_div_x == 0) config.scroll_div_x = 1;
    if (config.scroll_div_y == 0) config.scroll_div_y = 1;
}

void TrackpointDevice::stop(IOService* provider) {
    super::stop(provider);
}

void TrackpointDevice::relativePointerThunk(void* context, int dx, int dy, int buttons, uint64_t timestamp) {
    static_cast<TrackpointDevice*>(context)->dispatchRelativePointerEvent(dx, dy, buttons, timestamp);
}

void TrackpointDevice::scrollWheelThunk(void* context, short axis1, short axis2, short axis3, uint64_t timestamp) {
    static_cast<TrackpointDevice*>(context)->dispatchScrollWheelEvent(axis1, axis2, axis3, timestamp);
}

void TrackpointDevice::reportPacket(TrackpointReport &report) {
    vi_trackpoint_packet packet = {report.timestamp, report.dx, report.dy, report.buttons};
    vi_trackpoint_ops ops = { this, &TrackpointDevice::relativePointerThunk, &TrackpointDevice::scrollWheelThunk };
    vi_trackpoint_report_packet(&state, &config, &packet, &ops);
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
