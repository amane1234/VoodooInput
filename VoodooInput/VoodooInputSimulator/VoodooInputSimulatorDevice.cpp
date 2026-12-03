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
static inline SInt32 scaleCoordinate(UInt32 value, UInt32 logical_max, UInt32 range) {
    UInt64 scaled = (UInt64)value * range / logical_max;
    return (SInt32)(scaled > range ? range : scaled);
}

static inline void writeTimestamp(MAGIC_TRACKPAD_INPUT_REPORT* report, UInt64 milli_timestamp) {
    report->timestamp_buffer[0] = (milli_timestamp << 0x3) | 0x4;
    report->timestamp_buffer[1] = (milli_timestamp >> 0x5) & 0xFF;
    report->timestamp_buffer[2] = (milli_timestamp >> 0xd) & 0xFF;
}

const unsigned char report_descriptor[] = {0x05, 0x01, 0x09, 0x02, 0xa1, 0x01, 0x09, 0x01, 0xa1, 0x00, 0x05, 0x09, 0x19, 0x01, 0x29, 0x03, 0x15, 0x00, 0x25, 0x01, 0x85, 0x02, 0x95, 0x03, 0x75, 0x01, 0x81, 0x02, 0x95, 0x01, 0x75, 0x05, 0x81, 0x01, 0x05, 0x01, 0x09, 0x30, 0x09, 0x31, 0x15, 0x81, 0x25, 0x7f, 0x75, 0x08, 0x95, 0x02, 0x81, 0x06, 0x95, 0x04, 0x75, 0x08, 0x81, 0x01, 0xc0, 0xc0, 0x05, 0x0d, 0x09, 0x05, 0xa1, 0x01, 0x06, 0x00, 0xff, 0x09, 0x0c, 0x15, 0x00, 0x26, 0xff, 0x00, 0x75, 0x08, 0x95, 0x10, 0x85, 0x3f, 0x81, 0x22, 0xc0, 0x06, 0x00, 0xff, 0x09, 0x0c, 0xa1, 0x01, 0x06, 0x00, 0xff, 0x09, 0x0c, 0x15, 0x00, 0x26, 0xff, 0x00, 0x85, 0x44, 0x75, 0x08, 0x96, 0x6b, 0x05, 0x81, 0x00, 0xc0};

void VoodooInputSimulatorDevice::constructReport(const VoodooInputEvent& multitouch_event) {
    if (!ready_for_reports)
        return;

    command_gate->runAction(OSMemberFunctionCast(IOCommandGate::Action, this, &VoodooInputSimulatorDevice::constructReportGated), (void*)&multitouch_event);
}

void VoodooInputSimulatorDevice::sendReport() {
#if DEBUG
    size_t fingerCount = (input_report_buffer->getLength() - sizeof(MAGIC_TRACKPAD_INPUT_REPORT)) / sizeof(MAGIC_TRACKPAD_INPUT_REPORT_FINGER);
    IOLog("Sending report with touch active %d, button %d, finger count %zu\n", input_report->TouchActive, input_report->Button, fingerCount);
    for (size_t i = 0; i < fingerCount; i++) {
        MAGIC_TRACKPAD_INPUT_REPORT_FINGER &f = input_report->FINGERS[i];
        IOLog("[%zu] (%d, %d) F%d St%d Maj%d Min%d Sz%d P%d ID%d A%d\n", i, f.X, f.Y, f.Finger, f.State, f.Touch_Major, f.Touch_Minor, f.Size, f.Pressure, f.Identifier, f.Angle);
    }
#endif
    handleReport(input_report_buffer, kIOHIDReportTypeInput);
}

void VoodooInputSimulatorDevice::constructReportGated(const VoodooInputEvent& multitouch_event) {
    AbsoluteTime timestamp = multitouch_event.timestamp;

    input_report->ReportID = 0x02;
    input_report->Unused[0] = 0;
    input_report->Unused[1] = 0;
    input_report->Unused[2] = 0;
    input_report->Unused[3] = 0;
    input_report->Unused[4] = 0;

    const VoodooInputTransducer* transducer = &multitouch_event.transducers[0];

    // physical button
    input_report->Button = transducer->isPhysicalButtonDown;
    
    // touch active

    // rotation check
    
    UInt8 transform = engine->getTransformKey();
    // Read once per report: the provider can change the dimensions while we run
    const UInt32 logical_max_x = engine->getLogicalMaxX();
    const UInt32 logical_max_y = engine->getLogicalMaxY();
    if (!logical_max_x || !logical_max_y) {
        // Nothing can be scaled; the old float math divided by zero here
        memset(input_report, 0, sizeof(MAGIC_TRACKPAD_INPUT_REPORT));
        return;
    }

    // contact_count comes from the client: never index past the event's transducers or the report buffer
    const UInt8 contact_count = multitouch_event.contact_count < VOODOO_INPUT_MAX_TRANSDUCERS ?
        multitouch_event.contact_count : VOODOO_INPUT_MAX_TRANSDUCERS;

    // multitouch report id
    input_report->multitouch_report_id = 0x31; // Magic
    
    // timestamp
    AbsoluteTime relative_timestamp = timestamp;
    
    SUB_ABSOLUTETIME(&relative_timestamp, &start_timestamp);
    
    UInt64 milli_timestamp;
    
    absolutetime_to_nanoseconds(relative_timestamp, &milli_timestamp);
    
    milli_timestamp /= 1000000;
    
    writeTimestamp(input_report, milli_timestamp);
    
    // finger data
    bool input_active = input_report->Button;
    bool is_error_input_active = false;
    
    for (int i = 0; i < contact_count; i++) {
        const VoodooInputTransducer* transducer = &multitouch_event.transducers[i];

        if (!transducer || !transducer->isValid)
            continue;

        if (transducer->type == VoodooInputTransducerType::STYLUS) {
            continue;
        }

        // in case the obtained id is greater than 14, usually 0~4 for common devices.
        UInt16 touch_id = transducer->secondaryId % 15;
        input_active |= transducer->isTransducerActive;

        MAGIC_TRACKPAD_INPUT_REPORT_FINGER& finger_data = input_report->FINGERS[i];

        IOFixed scaled_x = scaleCoordinate(transducer->currentCoordinates.x, logical_max_x, MT2_MAX_X);
        IOFixed scaled_y = scaleCoordinate(transducer->currentCoordinates.y, logical_max_y, MT2_MAX_Y);

        if (scaled_x < 1 && scaled_y >= MT2_MAX_Y) {
            is_error_input_active = true;
        }
        
        if (transform) {
            if (transform & kIOFBSwapAxes) {
                scaled_x = scaleCoordinate(transducer->currentCoordinates.y, logical_max_y, MT2_MAX_X);
                scaled_y = scaleCoordinate(transducer->currentCoordinates.x, logical_max_x, MT2_MAX_Y);
            }
            
            if (transform & kIOFBInvertX) {
                scaled_x = MT2_MAX_X - scaled_x;
            }
            if (transform & kIOFBInvertY) {
                scaled_y = MT2_MAX_Y - scaled_y;
            }
        }

        finger_data.State = touch_active[touch_id] ? kTouchStateActive : kTouchStateStart;
        touch_active[touch_id] = transducer->isTransducerActive || transducer->isPhysicalButtonDown;

        finger_data.Finger = transducer->fingerType;

        if (transducer->supportsPressure) {
            finger_data.Pressure = transducer->currentCoordinates.pressure;
            finger_data.Size = transducer->currentCoordinates.width;
            finger_data.Touch_Major = transducer->currentCoordinates.width;
            finger_data.Touch_Minor = transducer->currentCoordinates.width;
        } else {
            finger_data.Pressure = 5;
            finger_data.Size = 10;
            finger_data.Touch_Major = 20;
            finger_data.Touch_Minor = 20;
        }
        
        if (input_report->Button) {
            finger_data.Pressure = 120;
        }
        
        if (!transducer->isTransducerActive && !transducer->isPhysicalButtonDown) {
            finger_data.State = kTouchStateStop;
            finger_data.Size = 0x0;
            finger_data.Pressure = 0x0;
            finger_data.Touch_Minor = 0;
            finger_data.Touch_Major = 0;
        }

        finger_data.X = (SInt16)(scaled_x - (MT2_MAX_X / 2));
        finger_data.Y = (SInt16)(scaled_y - (MT2_MAX_Y / 2)) * -1;
        
        finger_data.Angle = 0x4; // pi/2
        finger_data.Identifier = touch_id + 1;
    }

    if (input_active)
        input_report->TouchActive = 0x3;
    else
        input_report->TouchActive = 0x2;

    vm_size_t total_report_len = sizeof(MAGIC_TRACKPAD_INPUT_REPORT) +
        sizeof(MAGIC_TRACKPAD_INPUT_REPORT_FINGER) * contact_count;

    if (!is_error_input_active) {
        input_report_buffer->setLength(total_report_len);
        sendReport();
    }
    
    if (!input_active) {
        memset(touch_active, false, sizeof(touch_active));

        input_report->FINGERS[0].Size = 0x0;
        input_report->FINGERS[0].Pressure = 0x0;
        input_report->FINGERS[0].Touch_Major = 0x0;
        input_report->FINGERS[0].Touch_Minor = 0x0;

        milli_timestamp += 10;

        writeTimestamp(input_report, milli_timestamp);
        input_report_buffer->setLength(total_report_len);
        sendReport();

        input_report->FINGERS[0].Finger = kMT2FingerTypeUndefined;
        input_report->FINGERS[0].State = kTouchStateInactive;
        input_report_buffer->setLength(total_report_len);
        sendReport();

        milli_timestamp += 10;

        writeTimestamp(input_report, milli_timestamp);
        input_report_buffer->setLength(sizeof(MAGIC_TRACKPAD_INPUT_REPORT));
        sendReport();
    }

    memset(input_report, 0, total_report_len);
}

bool VoodooInputSimulatorDevice::start(IOService* provider) {
    if (!super::start(provider))
        return false;
    ready_for_reports = false;

    input_report_buffer = IOBufferMemoryDescriptor::inTaskWithOptions(kernel_task, 0,
        sizeof(MAGIC_TRACKPAD_INPUT_REPORT) + sizeof(MAGIC_TRACKPAD_INPUT_REPORT_FINGER) * VOODOO_INPUT_MAX_TRANSDUCERS);
    if (!input_report_buffer) {
        IOLog("%s Could not allocate IOBufferMemoryDescriptor\n", getName());
        return false;
    }
    input_report = (MAGIC_TRACKPAD_INPUT_REPORT *) input_report_buffer->getBytesNoCopy();

    clock_get_uptime(&start_timestamp);
    
    engine = OSDynamicCast(VoodooInput, provider);
    
    if (!engine) {
        releaseResources();
        return false;
    }

    work_loop = this->getWorkLoop();
    if (!work_loop) {
        IOLog("%s Could not get a IOWorkLoop instance\n", getName());
        releaseResources();
        return false;
    }
    
    work_loop->retain();
    
    command_gate = IOCommandGate::commandGate(this);
    if (!command_gate || (work_loop->addEventSource(command_gate) != kIOReturnSuccess)) {
        IOLog("%s Could not open command gate\n", getName());
        releaseResources();
        return false;
    }

    PMinit();
    provider->joinPMtree(this);
    registerPowerDriver(this, PMPowerStates, kIOPMNumberPowerStates);
        
    feature_request = 0;
    
    ready_for_reports = true;
    
    return true;
}

void VoodooInputSimulatorDevice::stop(IOService* provider) {
    ready_for_reports = false;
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

// Sensor surface description shared by report 0xD9 and the 0xDB summary; dimensions are in 0.01 mm
static size_t appendSurfaceDescription(UInt8* out, UInt32 width, UInt32 height) {
    const UInt8 description[] = {0xD9, (UInt8)(width & 0xff), (UInt8)((width >> 8) & 0xff), 0x00, 0x00,
        (UInt8)(height & 0xff), (UInt8)((height >> 8) & 0xff), 0x00, 0x00,
        0x44, 0xE3, 0x52, 0xFF, 0xBD, 0x1E, 0xE4, 0x26};
    memcpy(out, description, sizeof(description));
    return sizeof(description);
}

#define APPEND(...) do { \
        const UInt8 bytes[] = {__VA_ARGS__}; \
        memcpy(out + length, bytes, sizeof(bytes)); \
        length += sizeof(bytes); \
    } while (0)

// Builds the reply to a feature report request. Byte for byte what the previous OSData based code sent.
// capacity must be at least kFeatureReplyCapacity.
static constexpr size_t kFeatureReplyCapacity = 96;

size_t VoodooInputSimulatorDevice::buildFeatureReply(UInt8 report_id, UInt8* out, size_t capacity) const {
    if (capacity < kFeatureReplyCapacity)
        return 0;
    size_t length = 0;
    const UInt32 width = engine->getPhysicalMaxX();
    const UInt32 height = engine->getPhysicalMaxY();

    switch (report_id) {
        case 0x0:
            APPEND(0x0, 0x01);
            break;
        case 0x1: {
            // Reply to the last request made through setReport()
            const UInt16 request = __atomic_load_n(&feature_request, __ATOMIC_ACQUIRE);
            switch (request & 0xFF) {
                case 0xDB: APPEND(0x1, 0xDB, 0x00, 0x49, 0x00); break;
                case 0xD1: APPEND(0x1, 0xD1, 0x00, 0x01, 0x00); break;
                case 0xD3: APPEND(0x1, 0xD3, 0x00, 0x0C, 0x00); break;
                case 0xD0: APPEND(0x1, 0xD0, 0x00, 0x0F, 0x00); break;
                case 0xA1: APPEND(0x1, 0xA1, 0x00, 0x06, 0x00); break;
                case 0xD9:
                    // Sensor Surface Width = 0x3cf0 (0xf0, 0x3c) = 15.600 cm
                    // Sensor Surface Height = 0x2b20 (0x20, 0x2b) = 11.040 cm
                    length += appendSurfaceDescription(out + length, width, height);
                    break;
                case 0x7F: APPEND(0x1, 0x7F, 0x00, 0x04, 0x00); break;
                case 0xC8: APPEND(0x1, 0xC8, 0x00, 0x01, 0x00); break;
            }
            break;
        }
        case 0xD1:
            // Family ID = 0x81
            APPEND(0xD1, 0x81);
            break;
        case 0xD3:
            // Sensor Rows = 0x16
            // Sensor Columns = 0x1e
            APPEND(0xD3, 0x01, 0x16, 0x1E, 0x03, 0x95, 0x00, 0x14, 0x1E, 0x62, 0x05, 0x00, 0x00);
            break;
        case 0xD0:
            // Sensor Region Description
            APPEND(0xD0, 0x02, 0x01, 0x00, 0x14, 0x01, 0x00, 0x1E, 0x00, 0x02, 0x14, 0x02, 0x01, 0x0E, 0x02, 0x00);
            break;
        case 0xA1:
            // Sensor Region Param
            APPEND(0xA1, 0x00, 0x00, 0x05, 0x00, 0xFC, 0x01);
            break;
        case 0xD9:
            length += appendSurfaceDescription(out + length, width, height);
            break;
        case 0x7F:
            APPEND(0x7F, 0x00, 0x00, 0x00, 0x00);
            break;
        case 0xC8:
            APPEND(0xC8, 0x08);
            break;
        case 0x2:
            APPEND(0x02, 0x01);
            break;
        case 0xDB:
            APPEND(0xDB, 0x01, 0x02, 0x00);
            /* 0xD1 */ APPEND(0xD1, 0x81);
            APPEND(0x0D, 0x00);
            /* 0xD3 */ APPEND(0xD3, 0x01, 0x16, 0x1E, 0x03, 0x95, 0x00, 0x14, 0x1E, 0x62, 0x05, 0x00, 0x00);
            APPEND(0x10, 0x00);
            /* 0xD0 */ APPEND(0xD0, 0x02, 0x01, 0x00, 0x14, 0x01, 0x00, 0x1E, 0x00, 0x02, 0x14, 0x02, 0x01, 0x0E, 0x02, 0x00);
            APPEND(0x07, 0x00);
            /* 0xA1 */ APPEND(0xA1, 0x00, 0x00, 0x05, 0x00, 0xFC, 0x01);
            APPEND(0x11, 0x00);
            /* 0xD9 */ length += appendSurfaceDescription(out + length, width, height);
            /* 0x7F */ APPEND(0x7F, 0x00, 0x00, 0x00, 0x00);
            break;
    }
    return length;
}

#undef APPEND

IOReturn VoodooInputSimulatorDevice::getReport(IOMemoryDescriptor* report, IOHIDReportType reportType, IOOptionBits options) {
    UInt32 report_id = options & 0xFF;

    if (!report || !engine)
        return kIOReturnNotReady;
    if (report_id == 0x1 && !__atomic_load_n(&feature_request, __ATOMIC_ACQUIRE))
        return kIOReturnNoResources;

    UInt8 reply[kFeatureReplyCapacity];
    size_t length = buildFeatureReply((UInt8)report_id, reply, sizeof(reply));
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
