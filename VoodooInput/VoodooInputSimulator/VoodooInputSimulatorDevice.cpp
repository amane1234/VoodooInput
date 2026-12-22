//
//  VoodooInputSimulatorDevice.cpp
//  VoodooInput
//
//  Copyright © 2018 Alexandre Daoud and Kishor Prins. All rights reserved.
//

#include "VoodooInput.hpp"
#include "VoodooInputSimulatorDevice.hpp"
#include "../VoodooInputMultitouch/MultitouchHelpers.h"
#include "VoodooInputIDs.hpp"

#include <IOKit/IOWorkLoop.h>
#include <IOKit/IOCommandGate.h>

#define super IOHIDDevice
OSDefineMetaClassAndStructors(VoodooInputSimulatorDevice, IOHIDDevice);


// Maps a coordinate in [0, logical_max] to [0, range] with integer math. Coordinates past the logical
// maximum are clamped: the 13-bit signed X/Y fields of the finger packet would otherwise wrap around and
// make the pointer jump to the opposite edge.
// The C core reads the event through its own mirror of these structs
static_assert(sizeof(VoodooInputTransducer) == sizeof(vi_transducer), "vi_transducer mismatch");
static_assert(sizeof(VoodooInputEvent) == sizeof(vi_event), "vi_event mismatch");
static_assert(offsetof(VoodooInputEvent, transducers) == offsetof(vi_event, transducers), "vi_event mismatch");
static_assert(offsetof(VoodooInputEvent, timestamp) == offsetof(vi_event, timestamp), "vi_event mismatch");
static_assert(offsetof(VoodooInputTransducer, isValid) == offsetof(vi_transducer, is_valid), "vi_transducer mismatch");
static_assert(offsetof(VoodooInputTransducer, currentCoordinates) == offsetof(vi_transducer, current), "vi_transducer mismatch");
static_assert(offsetof(VoodooInputTransducer, maxPressure) == offsetof(vi_transducer, max_pressure), "vi_transducer mismatch");
static_assert(offsetof(VoodooInputEvent, contact_count) == offsetof(vi_event, contact_count), "vi_event mismatch");
static_assert(sizeof(TouchCoordinates) == sizeof(vi_coordinates), "vi_coordinates mismatch");
static_assert(offsetof(TouchCoordinates, x) == offsetof(vi_coordinates, x), "vi_coordinates mismatch");
static_assert(offsetof(TouchCoordinates, y) == offsetof(vi_coordinates, y), "vi_coordinates mismatch");
static_assert(offsetof(TouchCoordinates, pressure) == offsetof(vi_coordinates, pressure), "vi_coordinates mismatch");
static_assert(offsetof(TouchCoordinates, width) == offsetof(vi_coordinates, width), "vi_coordinates mismatch");
static_assert(offsetof(VoodooInputTransducer, timestamp) == offsetof(vi_transducer, timestamp), "vi_transducer mismatch");
static_assert(offsetof(VoodooInputTransducer, fingerType) == offsetof(vi_transducer, finger_type), "vi_transducer mismatch");
static_assert(offsetof(VoodooInputTransducer, secondaryId) == offsetof(vi_transducer, secondary_id), "vi_transducer mismatch");
static_assert(offsetof(VoodooInputTransducer, type) == offsetof(vi_transducer, type), "vi_transducer mismatch");
static_assert(offsetof(VoodooInputTransducer, isPhysicalButtonDown) == offsetof(vi_transducer, is_physical_button_down), "vi_transducer mismatch");
static_assert(offsetof(VoodooInputTransducer, isTransducerActive) == offsetof(vi_transducer, is_transducer_active), "vi_transducer mismatch");
static_assert(offsetof(VoodooInputTransducer, supportsPressure) == offsetof(vi_transducer, supports_pressure), "vi_transducer mismatch");
static_assert(offsetof(VoodooInputTransducer, previousCoordinates) == offsetof(vi_transducer, previous), "vi_transducer mismatch");
static_assert(sizeof(MT2FingerType) == sizeof(uint32_t) && sizeof(VoodooInputTransducerType) == sizeof(uint32_t), "enum size differs");
static_assert(sizeof(AbsoluteTime) == sizeof(uint64_t), "AbsoluteTime is not 64 bit");
static_assert(sizeof(MAGIC_TRACKPAD_INPUT_REPORT) == 12, "Unexpected MAGIC_TRACKPAD_INPUT_REPORT size");
static_assert(sizeof(MAGIC_TRACKPAD_INPUT_REPORT_FINGER) == 9, "Unexpected MAGIC_TRACKPAD_INPUT_REPORT_FINGER size");
static_assert(kTouchStateStart == VI_TOUCH_STATE_START && kTouchStateActive == VI_TOUCH_STATE_ACTIVE &&
              kTouchStateStop == VI_TOUCH_STATE_STOP, "touch states differ");
static_assert(MT2_MAX_X == VI_MT2_MAX_X && MT2_MAX_Y == VI_MT2_MAX_Y, "surface size differs");
static_assert(VOODOO_INPUT_MAX_TRANSDUCERS == VI_MAX_TRANSDUCERS, "transducer count differs");
static_assert(kIOFBSwapAxes == VI_TRANSFORM_SWAP_AXES && kIOFBInvertX == VI_TRANSFORM_INVERT_X &&
              kIOFBInvertY == VI_TRANSFORM_INVERT_Y, "transform bits differ");

static const unsigned char report_descriptor[] = {0x05, 0x01, 0x09, 0x02, 0xa1, 0x01, 0x09, 0x01, 0xa1, 0x00, 0x05, 0x09, 0x19, 0x01, 0x29, 0x03, 0x15, 0x00, 0x25, 0x01, 0x85, 0x02, 0x95, 0x03, 0x75, 0x01, 0x81, 0x02, 0x95, 0x01, 0x75, 0x05, 0x81, 0x01, 0x05, 0x01, 0x09, 0x30, 0x09, 0x31, 0x15, 0x81, 0x25, 0x7f, 0x75, 0x08, 0x95, 0x02, 0x81, 0x06, 0x95, 0x04, 0x75, 0x08, 0x81, 0x01, 0xc0, 0xc0, 0x05, 0x0d, 0x09, 0x05, 0xa1, 0x01, 0x06, 0x00, 0xff, 0x09, 0x0c, 0x15, 0x00, 0x26, 0xff, 0x00, 0x75, 0x08, 0x95, 0x10, 0x85, 0x3f, 0x81, 0x22, 0xc0, 0x06, 0x00, 0xff, 0x09, 0x0c, 0xa1, 0x01, 0x06, 0x00, 0xff, 0x09, 0x0c, 0x15, 0x00, 0x26, 0xff, 0x00, 0x85, 0x44, 0x75, 0x08, 0x96, 0x6b, 0x05, 0x81, 0x00, 0xc0};

void VoodooInputSimulatorDevice::constructReport(const VoodooInputEvent& multitouch_event) {
    // stop() waits for reports_in_flight to drain before it frees the command gate
    OSIncrementAtomic(&reports_in_flight);
    if (__atomic_load_n(&ready_for_reports, __ATOMIC_SEQ_CST))
        command_gate->runAction(OSMemberFunctionCast(IOCommandGate::Action, this, &VoodooInputSimulatorDevice::constructReportGated), (void*)&multitouch_event);
    OSDecrementAtomic(&reports_in_flight);
}

void VoodooInputSimulatorDevice::sendReport() {
#if DEBUG
    size_t fingerCount = (input_report_buffer->getLength() - sizeof(MAGIC_TRACKPAD_INPUT_REPORT)) / sizeof(MAGIC_TRACKPAD_INPUT_REPORT_FINGER);
    IOLog("Sending report with touch active %d, button %d, finger count %zu\n", input_report->touch_active, input_report->button, fingerCount);
    for (size_t i = 0; i < fingerCount; i++) {
        MAGIC_TRACKPAD_INPUT_REPORT_FINGER &f = input_report->fingers[i];
        IOLog("[%zu] (%d, %d) F%d St%d Maj%d Min%d Sz%d P%d ID%d A%d\n", i, f.x, f.y, f.finger, f.state, f.touch_major, f.touch_minor, f.size, f.pressure, f.identifier, f.angle);
    }
#endif
    handleReport(input_report_buffer, kIOHIDReportTypeInput);
}

void VoodooInputSimulatorDevice::sendReportThunk(void* context, size_t length) {
    VoodooInputSimulatorDevice* self = static_cast<VoodooInputSimulatorDevice*>(context);
    self->input_report_buffer->setLength(length);
    self->sendReport();
}

void VoodooInputSimulatorDevice::constructReportGated(const VoodooInputEvent& multitouch_event) {
    // Read once per report: the provider can change the dimensions while we run
    vi_surface surface;
    surface.transform = engine->getTransformKey();
    surface.logical_max_x = engine->getLogicalMaxX();
    surface.logical_max_y = engine->getLogicalMaxY();

    // An event stamped before the simulator started would wrap to a huge timestamp
    AbsoluteTime relative_timestamp = multitouch_event.timestamp;
    UInt64 relative_ns = 0;
    if (relative_timestamp > start_timestamp) {
        SUB_ABSOLUTETIME(&relative_timestamp, &start_timestamp);
        absolutetime_to_nanoseconds(relative_timestamp, &relative_ns);
    }

    vi_report_ops ops = { this, &VoodooInputSimulatorDevice::sendReportThunk };
    vi_construct_report(&sim, input_report, reinterpret_cast<const vi_event*>(&multitouch_event), &surface, relative_ns, &ops);
}

bool VoodooInputSimulatorDevice::start(IOService* provider) {
    if (!super::start(provider))
        return false;
    ready_for_reports = false;

    input_report_buffer = IOBufferMemoryDescriptor::inTaskWithOptions(kernel_task, 0,
        sizeof(MAGIC_TRACKPAD_INPUT_REPORT) + sizeof(MAGIC_TRACKPAD_INPUT_REPORT_FINGER) * VOODOO_INPUT_MAX_TRANSDUCERS);
    if (!input_report_buffer) {
        IOLog("%s Could not allocate IOBufferMemoryDescriptor\n", getName());
        super::stop(provider);
        return false;
    }
    input_report = (MAGIC_TRACKPAD_INPUT_REPORT *) input_report_buffer->getBytesNoCopy();

    clock_get_uptime(&start_timestamp);
    
    engine = OSDynamicCast(VoodooInput, provider);
    
    if (!engine) {
        releaseResources();
        super::stop(provider);
        return false;
    }

    work_loop = this->getWorkLoop();
    if (!work_loop) {
        IOLog("%s Could not get a IOWorkLoop instance\n", getName());
        releaseResources();
        super::stop(provider);
        return false;
    }
    
    work_loop->retain();
    
    command_gate = IOCommandGate::commandGate(this);
    if (!command_gate || (work_loop->addEventSource(command_gate) != kIOReturnSuccess)) {
        IOLog("%s Could not open command gate\n", getName());
        releaseResources();
        super::stop(provider);
        return false;
    }

    PMinit();
    provider->joinPMtree(this);
    registerPowerDriver(this, PMPowerStates, kIOPMNumberPowerStates);
        
    feature_request = 0;
    
    __atomic_store_n(&ready_for_reports, true, __ATOMIC_RELEASE);
    
    return true;
}

void VoodooInputSimulatorDevice::stop(IOService* provider) {
    // SEQ_CST: the counter must not be read before this store is visible
    __atomic_store_n(&ready_for_reports, false, __ATOMIC_SEQ_CST);
    // Let a report that is inside runAction() finish before the gate goes away (bounded: about one second)
    for (int i = 0; i < 1000 && __atomic_load_n(&reports_in_flight, __ATOMIC_SEQ_CST) > 0; i++)
        IOSleep(1);
    releaseResources();
    
    PMstop();
    
    super::stop(provider);
}

IOReturn VoodooInputSimulatorDevice::setPowerState(unsigned long whichState, IOService* whatDevice) {
    // The return value is the time in microseconds until the change is done, not an error code
    if (whatDevice != this)
        return kIOPMAckImplied;
    if (whichState == 0) {
        // ready_for_reports = false;
    } else {
        // ready_for_reports = true;
    }
    return kIOPMAckImplied;
}

void VoodooInputSimulatorDevice::releaseResources() {
    if (command_gate) {
        work_loop->removeEventSource(command_gate);
        OSSafeReleaseNULL(command_gate);
    }
    input_report = nullptr;

    OSSafeReleaseNULL(work_loop);

    OSSafeReleaseNULL(input_report_buffer);
}

IOReturn VoodooInputSimulatorDevice::setReport(IOMemoryDescriptor* report, IOHIDReportType reportType, IOOptionBits options) {
    UInt32 report_id = options & 0xFF;
    
    if (report_id == 0x1) {
        // Only the request id (byte 1) matters. The old code copied the whole report into an unchecked
        // IOMalloc() buffer, read byte 1 even from shorter reports and leaked the buffer on one error path.
        UInt8 request[2] = {};
        if (!report || report->getLength() < sizeof(request))
            return kIOReturnBadArgument;
        if (report->prepare() != kIOReturnSuccess)
            return kIOReturnError;
        IOByteCount read = report->readBytes(0, request, sizeof(request));
        report->complete();
        if (read != sizeof(request))
            return kIOReturnError;
        __atomic_store_n(&feature_request, (UInt16)(0x100 | request[1]), __ATOMIC_RELEASE);
    }
    
    return kIOReturnSuccess;
}

IOReturn VoodooInputSimulatorDevice::getReport(IOMemoryDescriptor* report, IOHIDReportType reportType, IOOptionBits options) {
    UInt32 report_id = options & 0xFF;

    if (!report || !engine)
        return kIOReturnNotReady;
    if (report_id == 0x1 && !__atomic_load_n(&feature_request, __ATOMIC_ACQUIRE))
        return kIOReturnNoResources;

    UInt8 reply[VI_FEATURE_REPLY_CAPACITY];
    size_t length = vi_build_feature_reply((UInt8)report_id, __atomic_load_n(&feature_request, __ATOMIC_ACQUIRE),
        engine->getPhysicalMaxX(), engine->getPhysicalMaxY(), reply, sizeof(reply));
    report->writeBytes(0, reply, length);

    return kIOReturnSuccess;
}

IOReturn VoodooInputSimulatorDevice::newReportDescriptor(IOMemoryDescriptor** descriptor) const {
    IOBufferMemoryDescriptor* report_descriptor_buffer = IOBufferMemoryDescriptor::inTaskWithOptions(kernel_task, 0, sizeof(report_descriptor));
    
    if (!report_descriptor_buffer) {
        IOLog("%s Could not allocate buffer for report descriptor\n", getName());
        return kIOReturnNoResources;
    }
    
    report_descriptor_buffer->writeBytes(0, report_descriptor, sizeof(report_descriptor));
    *descriptor = report_descriptor_buffer;
    
    return kIOReturnSuccess;
}

OSString* VoodooInputSimulatorDevice::newManufacturerString() const {
    return OSString::withCString("Apple Inc.");
}

OSNumber* VoodooInputSimulatorDevice::newPrimaryUsageNumber() const {
    return OSNumber::withNumber(kHIDUsage_GD_Mouse, 32);
}

OSNumber* VoodooInputSimulatorDevice::newPrimaryUsagePageNumber() const {
    return OSNumber::withNumber(kHIDPage_GenericDesktop, 32);
}

OSNumber* VoodooInputSimulatorDevice::newProductIDNumber() const {
    return OSNumber::withNumber(VoodooInputGetProductId(), 32);
}

OSString* VoodooInputSimulatorDevice::newProductString() const {
    return OSString::withCString("Magic Trackpad 2");
}

OSString* VoodooInputSimulatorDevice::newSerialNumberString() const {
    return OSString::withCString("Voodoo Magic Trackpad 2 Simulator");
}

OSString* VoodooInputSimulatorDevice::newTransportString() const {
    return OSString::withCString("I2C");
}

OSNumber* VoodooInputSimulatorDevice::newVendorIDNumber() const {
    return OSNumber::withNumber(kVoodooInputVendorApple, 16);
}

OSNumber* VoodooInputSimulatorDevice::newLocationIDNumber() const {
    return OSNumber::withNumber(0x14400000, 32);
}

OSNumber* VoodooInputSimulatorDevice::newVersionNumber() const {
    return OSNumber::withNumber(0x804, 32);
}
