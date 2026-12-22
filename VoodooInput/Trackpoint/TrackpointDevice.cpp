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
static_assert(offsetof(TrackpointReport, timestamp) == offsetof(vi_trackpoint_packet, timestamp), "vi_trackpoint_packet mismatch");
static_assert(offsetof(TrackpointReport, dx) == offsetof(vi_trackpoint_packet, dx), "vi_trackpoint_packet mismatch");
static_assert(offsetof(TrackpointReport, dy) == offsetof(vi_trackpoint_packet, dy), "vi_trackpoint_packet mismatch");
static_assert(offsetof(TrackpointReport, buttons) == offsetof(vi_trackpoint_packet, buttons), "vi_trackpoint_packet mismatch");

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
    // IOHIPointing::start() reads buttonCount() and registers the service, so configure first
    updateTrackpointProperties();

    setProperty(kIOHIDScrollAccelerationTypeKey, kIOHIDTrackpadScrollAccelerationKey);
    setProperty(kIOHIDScrollResolutionKey, 400 << 16, 32);
    setProperty("HIDScrollResolutionX", 400 << 16, 32);
    setProperty("HIDScrollResolutionY", 400 << 16, 32);

    if (!super::start(provider)) {
        return false;
    }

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
    // Retained: another thread may replace the property while it is being read
    OSObject *obj = copyProperty(VOODOO_TRACKPOINT_KEY, gIOServicePlane);
    OSDictionary *dict = OSDynamicCast(OSDictionary, obj);
    
    if (dict == nullptr) {
        OSSafeReleaseNULL(obj);
        return;
    }
    
    // Read and validate on a copy, then publish: reportPacket() runs on another thread and must never see a
    // divisor of 0, not even for the moment between reading the property and correcting it.
    vi_trackpoint_config next = config;
    int count = btnCount;

    getOSIntValue(dict, &count, VOODOO_TRACKPOINT_BTN_CNT);
    // A button count outside 1..32 (or a negative one read from an unsigned 32 bit property) breaks the pointing device
    if (count < 1 || count > 32) count = 3;
    getOSIntValue(dict, &next.deadzone, VOODOO_TRACKPOINT_DEADZONE);
    getOSIntValue(dict, &next.mult_x, VOODOO_TRACKPOINT_MOUSE_MULT_X);
    getOSIntValue(dict, &next.mult_y, VOODOO_TRACKPOINT_MOUSE_MULT_Y);
    getOSIntValue(dict, &next.div_x, VOODOO_TRACKPOINT_MOUSE_DIV_X);
    getOSIntValue(dict, &next.div_y, VOODOO_TRACKPOINT_MOUSE_DIV_Y);
    
    getOSShortValue(dict, &next.scroll_mult_x, VOODOO_TRACKPOINT_SCROLL_MULT_X);
    getOSShortValue(dict, &next.scroll_mult_y, VOODOO_TRACKPOINT_SCROLL_MULT_Y);
    getOSShortValue(dict, &next.scroll_div_x, VOODOO_TRACKPOINT_SCROLL_DIV_X);
    getOSShortValue(dict, &next.scroll_div_y, VOODOO_TRACKPOINT_SCROLL_DIV_Y);
    
    if (next.div_x == 0) next.div_x = 1;
    if (next.div_y == 0) next.div_y = 1;
    if (next.scroll_div_x == 0) next.scroll_div_x = 1;
    if (next.scroll_div_y == 0) next.scroll_div_y = 1;

    config = next;
    btnCount = count;
    setProperty(kIOHIDPointerButtonCountKey, count, 32);
    OSSafeReleaseNULL(obj);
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
