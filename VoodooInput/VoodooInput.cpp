//
//  VoodooInput.сpp
//  VoodooInput
//
//  Copyright © 2019 Kishor Prins. All rights reserved.
// Copyright (c) 2020 Leonard Kleinhans <leo-labs>
//

#include "VoodooInput.hpp"
#include "VoodooInputIDs.hpp"
#include "VoodooInputMultitouch/VoodooInputMessages.h"
#include "VoodooInputSimulator/VoodooInputActuatorDevice.hpp"
#include "VoodooInputSimulator/VoodooInputSimulatorDevice.hpp"
#include "Trackpoint/TrackpointDevice.hpp"

#include "libkern/version.h"

#define super IOService
OSDefineMetaClassAndStructors(VoodooInput, IOService);

// Stops, detaches and releases a child nub. Safe for a child that was never attached or started.
template <typename T>
static void releaseChild(T*& child, IOService* parent, bool started) {
    if (!child)
        return;
    if (started)
        child->stop(parent);
    if (child->isParent(parent, gIOServicePlane))
        child->detach(parent);
    OSSafeReleaseNULL(child);
}

// init(), attach() and start() a freshly allocated child. On failure the child is left unattached.
static bool startChild(IOService* child, IOService* parent) {
    if (!child->init(NULL) || !child->attach(parent))
        return false;
    if (!child->start(parent)) {
        child->detach(parent);
        return false;
    }
    return true;
}

bool VoodooInput::start(IOService *provider) {
    if (!super::start(provider)) {
        IOLog("Kishor VoodooInput could not super::start!\n");
        return false;
    }
    
    parentProvider = provider;

    if (!updateProperties()) {
        IOLog("VoodooInput could not get provider properties!\n");
        super::stop(provider);
        return false;
    }

    // Allocate the simulator and actuator devices
    simulator = OSTypeAlloc(VoodooInputSimulatorDevice);
    actuator = OSTypeAlloc(VoodooInputActuatorDevice);
    trackpoint = OSTypeAlloc(TrackpointDevice);
    
    if (!simulator || !actuator || !trackpoint) {
        IOLog("VoodooInput could not alloc simulator, actuator or trackpoint!\n");
        OSSafeReleaseNULL(simulator);
        OSSafeReleaseNULL(actuator);
        OSSafeReleaseNULL(trackpoint);
        super::stop(provider);
        return false;
    }

    // stop() is not called when start() fails, so every exit below must undo what was set up so far.
    // Previously the started nubs stayed attached and all three objects leaked.
    bool simulatorStarted = false, actuatorStarted = false, trackpointStarted = false;

    if (!(simulatorStarted = startChild(simulator, this))) {
        IOLog("VoodooInput could not init, attach or start simulator!\n");
        goto exit;
    }

    if (!(actuatorStarted = startChild(actuator, this))) {
        IOLog("VoodooInput could not init, attach or start actuator!\n");
        goto exit;
    }

    if (!(trackpointStarted = startChild(trackpoint, this))) {
        IOLog("VoodooInput could not init, attach or start trackpoint!\n");
        goto exit;
    }
    
    setProperty(VOODOO_INPUT_IDENTIFIER, kOSBooleanTrue);
    
    if (!parentProvider->open(this)) {
        IOLog("VoodooInput could not open!\n");
        goto exit;
    }
    
    return true;

exit:
    releaseChild(trackpoint, this, trackpointStarted);
    releaseChild(actuator, this, actuatorStarted);
    releaseChild(simulator, this, simulatorStarted);
    super::stop(provider);
    return false;
}

bool VoodooInput::willTerminate(IOService* provider, IOOptionBits options) {
    if (parentProvider && parentProvider->isOpen(this)) {
        parentProvider->close(this);
    }

    return super::willTerminate(provider, options);
}

void VoodooInput::stop(IOService *provider) {
    // Normally closed in willTerminate(); make sure the provider stops messaging us either way
    if (parentProvider && parentProvider->isOpen(this)) {
        parentProvider->close(this);
    }

    // Refuse new messages, then let those that are already inside the children finish (bounded: about one second)
    __atomic_store_n(&stopping, true, __ATOMIC_SEQ_CST);
    for (int i = 0; i < 1000 && __atomic_load_n(&messagesInFlight, __ATOMIC_SEQ_CST) > 0; i++)
        IOSleep(1);

    releaseChild(simulator, this, true);
    releaseChild(actuator, this, true);
    releaseChild(trackpoint, this, true);
    
    super::stop(provider);
}

bool VoodooInput::updateProperties() {
    OSNumber* transformNumber = OSDynamicCast(OSNumber, getProperty(VOODOO_INPUT_TRANSFORM_KEY, gIOServicePlane));
    OSNumber* logicalMaxXNumber = OSDynamicCast(OSNumber, getProperty(VOODOO_INPUT_LOGICAL_MAX_X_KEY, gIOServicePlane));
    OSNumber* logicalMaxYNumber = OSDynamicCast(OSNumber, getProperty(VOODOO_INPUT_LOGICAL_MAX_Y_KEY, gIOServicePlane));
    OSNumber* physicalMaxXNumber = OSDynamicCast(OSNumber, getProperty(VOODOO_INPUT_PHYSICAL_MAX_X_KEY, gIOServicePlane));
    OSNumber* physicalMaxYNumber = OSDynamicCast(OSNumber, getProperty(VOODOO_INPUT_PHYSICAL_MAX_Y_KEY, gIOServicePlane));

    if (transformNumber == nullptr || logicalMaxXNumber == nullptr || logicalMaxYNumber == nullptr ||
        physicalMaxXNumber == nullptr || physicalMaxYNumber == nullptr) {
        return false;
    }

    transformKey = transformNumber->unsigned8BitValue();
    logicalMaxX = logicalMaxXNumber->unsigned32BitValue();
    logicalMaxY = logicalMaxYNumber->unsigned32BitValue();
    physicalMaxX = physicalMaxXNumber->unsigned32BitValue();
    physicalMaxY = physicalMaxYNumber->unsigned32BitValue();

    return true;
}

UInt8 VoodooInput::getTransformKey() {
    return transformKey;
}

UInt32 VoodooInput::getPhysicalMaxX() {
    return physicalMaxX;
}

UInt32 VoodooInput::getPhysicalMaxY() {
    return physicalMaxY;
}

UInt32 VoodooInput::getLogicalMaxX() {
    return logicalMaxX;
}

UInt32 VoodooInput::getLogicalMaxY() {
    return logicalMaxY;
}

IOReturn VoodooInput::message(UInt32 type, IOService *provider, void *argument) {
    // Counted before `stopping` is read, so stop() either sees this call or this call sees `stopping`
    __atomic_fetch_add(&messagesInFlight, 1, __ATOMIC_SEQ_CST);
    IOReturn ret = __atomic_load_n(&stopping, __ATOMIC_SEQ_CST) ? kIOReturnNotReady : dispatchMessage(type, provider, argument);
    __atomic_fetch_sub(&messagesInFlight, 1, __ATOMIC_SEQ_CST);
    return ret;
}

IOReturn VoodooInput::dispatchMessage(UInt32 type, IOService *provider, void *argument) {
    switch (type) {
        case kIOMessageVoodooInputMessage:
            if (provider == parentProvider && argument && simulator)
                simulator->constructReport(*(VoodooInputEvent*)argument);
            return kIOReturnSuccess;
            
        case kIOMessageVoodooInputUpdateDimensionsMessage:
            if (provider == parentProvider && argument) {
                const VoodooInputDimensions& dimensions = *(VoodooInputDimensions*)argument;
                // An empty or inverted range would make every coordinate scale by zero (or wrap around)
                if (dimensions.max_x > dimensions.min_x && dimensions.max_y > dimensions.min_y) {
                    // 64 bit: max - min overflows an SInt32 for extreme values
                    logicalMaxX = (UInt32)((SInt64)dimensions.max_x - dimensions.min_x);
                    logicalMaxY = (UInt32)((SInt64)dimensions.max_y - dimensions.min_y);
                }
            }
            return kIOReturnSuccess;
            
        case kIOMessageVoodooInputUpdatePropertiesNotification:
            updateProperties();
            return kIOReturnSuccess;
            
        // The trackpoint messages carry a payload too; a NULL argument used to be dereferenced.
        case kIOMessageVoodooTrackpointRelativePointer:
            if (trackpoint && argument) {
                const RelativePointerEvent& event = *(RelativePointerEvent*)argument;
                trackpoint->updateRelativePointer(event.dx, event.dy, event.buttons, event.timestamp);
            }
            return kIOReturnSuccess;

        case kIOMessageVoodooTrackpointScrollWheel:
            if (trackpoint && argument) {
                const ScrollWheelEvent& event = *(ScrollWheelEvent*)argument;
                trackpoint->updateScrollwheel(event.deltaAxis1, event.deltaAxis2, event.deltaAxis3, event.timestamp);
            }
            return kIOReturnSuccess;

        case kIOMessageVoodooTrackpointMessage:
            if (trackpoint && argument) {
                trackpoint->reportPacket(*(TrackpointReport *)argument);
            }
            return kIOReturnSuccess;

        case kIOMessageVoodooTrackpointUpdatePropertiesNotification:
            if (trackpoint) {
                trackpoint->updateTrackpointProperties();
            }
            return kIOReturnSuccess;
    }

    return super::message(type, provider, argument);
}

int VoodooInputGetProductId() {
    if (version_major >= kVoodooInputVersionMonterey) {
        return kVoodooInputProductMacbookAir10_1;
    }
    
    return kVoodooInputProductMacbook8_1;
}
